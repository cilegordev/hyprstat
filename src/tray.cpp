#include "tray.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <set>
#include <sstream>

namespace fs = std::filesystem;
static const char* WATCHER = "org.kde.StatusNotifierWatcher";
static const char* ITEM    = "org.kde.StatusNotifierItem";
static const char* MENU    = "com.canonical.dbusmenu";

// ---------- icons ----------
static const cairo_user_data_key_t INK_KEY{};

static void attachInk(cairo_surface_t* s) {
    const int      w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s), stride = cairo_image_surface_get_stride(s);
    const uint8_t* data = cairo_image_surface_get_data(s);
    int            x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if ((((const uint32_t*)(data + y * stride))[x] >> 24) >= 24) { // ignore very faint shadows
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    if (x1 < 0)
        return;
    auto* box = new std::array<double, 4>{(double)x0, (double)y0, (double)x1 + 1, (double)y1 + 1};
    cairo_surface_set_user_data(s, &INK_KEY, box, [](void* p) { delete (std::array<double, 4>*)p; });
}

bool surfaceInk(cairo_surface_t* s, double out[4]) {
    const auto* box = (const std::array<double, 4>*)cairo_surface_get_user_data(s, &INK_KEY);
    if (!box)
        return false;
    for (int i = 0; i < 4; ++i)
        out[i] = (*box)[i];
    return true;
}

static Icon newSurface(int w, int h) {
    return Icon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h), cairo_surface_destroy);
}
static uint32_t premultiply(uint32_t a, uint32_t r, uint32_t g, uint32_t b) {
    return a << 24 | (r * a / 255) << 16 | (g * a / 255) << 8 | (b * a / 255);
}
static Icon fromPixbuf(GdkPixbuf* pb) {
    if (!pb)
        return {};
    const int      w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), n = gdk_pixbuf_get_n_channels(pb);
    const int      srcStride = gdk_pixbuf_get_rowstride(pb);
    const uint8_t* src       = gdk_pixbuf_get_pixels(pb);
    Icon           s         = newSurface(w, h);
    cairo_surface_flush(s.get());
    uint8_t*  dst       = cairo_image_surface_get_data(s.get());
    const int dstStride = cairo_image_surface_get_stride(s.get());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = src + y * srcStride + x * n;
            ((uint32_t*)(dst + y * dstStride))[x] = premultiply(n == 4 ? p[3] : 255, p[0], p[1], p[2]);
        }
    cairo_surface_mark_dirty(s.get());
    attachInk(s.get());
    g_object_unref(pb);
    return s;
}

// Base directories that hold icon themes.
static std::vector<fs::path> iconBases() {
    std::vector<fs::path> bases;
    if (const char* home = getenv("HOME")) {
        bases.push_back(fs::path(home) / ".local/share/icons");
        bases.push_back(fs::path(home) / ".icons");
    }
    bases.push_back("/usr/local/share/icons");
    bases.push_back("/usr/share/icons");
    return bases;
}

// Value of "key=a,b,c" from a file (index.theme / settings.ini).
static std::vector<std::string> iniList(const fs::path& file, const std::string& key) {
    std::ifstream            f(file);
    std::vector<std::string> out;
    for (std::string line; std::getline(f, line);) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || line.substr(0, line.find_last_not_of(" \t", eq - 1) + 1) != key)
            continue;
        std::stringstream ss(line.substr(eq + 1));
        for (std::string v; std::getline(ss, v, ',');)
            if (const auto a = v.find_first_not_of(" \t\r"); a != std::string::npos)
                out.push_back(v.substr(a, v.find_last_not_of(" \t\r") - a + 1));
        break;
    }
    return out;
}

// The user's GTK icon theme, used when tray:icon_theme is empty.
static std::string gtkIconTheme() {
    const char* home = getenv("HOME");
    if (!home)
        return "";
    for (const char* file : {".config/gtk-3.0/settings.ini", ".config/gtk-4.0/settings.ini"})
        if (const auto v = iniList(fs::path(home) / file, "gtk-icon-theme-name"); !v.empty())
            return v.front();
    return "";
}

// Search one theme: directory order follows Directories= (panel directories first).
static fs::path findInTheme(const std::string& theme, const std::string& name, std::vector<std::string>& queue) {
    std::error_code ec;
    for (const auto& base : iconBases()) {
        const fs::path root = base / theme;
        if (!fs::exists(root / "index.theme", ec))
            continue;
        for (auto& parent : iniList(root / "index.theme", "Inherits"))
            queue.push_back(parent);
        auto dirs = iniList(root / "index.theme", "Directories");
        std::stable_partition(dirs.begin(), dirs.end(), [](const std::string& d) { return d.starts_with("panel"); });
        for (const auto& dir : dirs)
            for (const auto& b : iconBases()) // one theme can be spread over several base directories
                for (const char* ext : {".svg", ".png"})
                    if (const auto p = b / theme / dir / (name + ext); fs::exists(p, ec))
                        return p;
        break;
    }
    return {};
}

Icon Tray::findIcon(const std::string& name, const std::string& extraPath) const {
    if (name.empty())
        return {};
    auto load = [](const fs::path& p) { return fromPixbuf(gdk_pixbuf_new_from_file_at_size(p.c_str(), 48, 48, nullptr)); };
    if (name.front() == '/')
        return load(name);
    std::error_code ec;
    // The user's theme and its parents first, then the application's own directory, finally hicolor.
    std::vector<std::string> queue = {m_theme.empty() ? gtkIconTheme() : m_theme};
    std::set<std::string>    seen  = {"", "hicolor"};
    for (size_t i = 0; i < queue.size() && i < 16; ++i) {
        const std::string theme = queue[i];
        if (seen.insert(theme).second)
            if (const auto p = findInTheme(theme, name, queue); !p.empty())
                return load(p);
    }
    if (!extraPath.empty())
        for (const char* ext : {".svg", ".png"})
            if (const auto p = fs::path(extraPath) / (name + ext); fs::exists(p, ec))
                return load(p);
    for (const std::string theme : {"hicolor", "Adwaita"})
        if (const auto p = findInTheme(theme, name, queue); !p.empty())
            return load(p);
    if (!extraPath.empty()) // theme layout inside the application directory
        for (auto e = fs::recursive_directory_iterator(extraPath, ec); !ec && e != fs::recursive_directory_iterator(); e.increment(ec))
            if (e->path().stem() == name)
                return load(e->path());
    const auto pixmap = fs::path("/usr/share/pixmaps") / (name + ".png");
    return fs::exists(pixmap, ec) ? load(pixmap) : Icon{};
}

// IconPixmap: a(iiay), ARGB32 big-endian. Pick the largest (max 64px).
static Icon readPixmaps(sd_bus_message* m) {
    Icon best;
    int  bestW = 0;
    if (sd_bus_message_enter_container(m, 'a', "(iiay)") <= 0)
        return best;
    while (sd_bus_message_enter_container(m, 'r', "iiay") > 0) {
        int32_t     w = 0, h = 0;
        const void* data = nullptr;
        size_t      len  = 0;
        sd_bus_message_read(m, "ii", &w, &h);
        sd_bus_message_read_array(m, 'y', &data, &len);
        if (w > bestW && w <= 64 && h > 0 && h <= 64 && len >= (size_t)w * h * 4) {
            Icon s = newSurface(w, h);
            cairo_surface_flush(s.get());
            auto*      dst    = cairo_image_surface_get_data(s.get());
            const int  stride = cairo_image_surface_get_stride(s.get());
            const auto src    = (const uint8_t*)data;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const uint8_t* p = src + (y * w + x) * 4;
                    ((uint32_t*)(dst + y * stride))[x] = premultiply(p[0], p[1], p[2], p[3]);
                }
            cairo_surface_mark_dirty(s.get());
            attachInk(s.get());
            best  = s;
            bestW = w;
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return best;
}

// ---------- watcher ----------
static int onRegisterItem(sd_bus_message* m, void* data, sd_bus_error*) {
    const char* service = nullptr;
    if (sd_bus_message_read(m, "s", &service) >= 0)
        ((Tray*)data)->add(sd_bus_message_get_sender(m), service);
    return sd_bus_reply_method_return(m, "");
}
static int onRegisterHost(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m, "");
}
static int propItems(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* data, sd_bus_error*) {
    sd_bus_message_open_container(reply, 'a', "s");
    for (auto& [key, it] : ((Tray*)data)->items)
        sd_bus_message_append(reply, "s", key.c_str());
    return sd_bus_message_close_container(reply);
}
static int propHost(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*, sd_bus_error*) {
    return sd_bus_message_append(reply, "b", 1);
}
static int propVersion(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void*, sd_bus_error*) {
    return sd_bus_message_append(reply, "i", 0);
}
static const sd_bus_vtable VTABLE[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("RegisterStatusNotifierItem", "s", "", onRegisterItem, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RegisterStatusNotifierHost", "s", "", onRegisterHost, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("RegisteredStatusNotifierItems", "as", propItems, 0, 0),
    SD_BUS_PROPERTY("IsStatusNotifierHostRegistered", "b", propHost, 0, 0),
    SD_BUS_PROPERTY("ProtocolVersion", "i", propVersion, 0, 0),
    SD_BUS_SIGNAL("StatusNotifierItemRegistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierItemUnregistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierHostRegistered", "", 0),
    SD_BUS_VTABLE_END};

static int onNameOwnerChanged(sd_bus_message* m, void* data, sd_bus_error*) {
    const char *name, *oldOwner, *newOwner;
    if (sd_bus_message_read(m, "sss", &name, &oldOwner, &newOwner) >= 0 && !*newOwner)
        ((Tray*)data)->removeBus(name);
    return 0;
}

void Tray::start(const std::string& theme) {
    m_theme = theme;
    if (sd_bus_open_user(&m_bus) < 0) {
        fprintf(stderr, "hyprstat: tray disabled (no DBus session bus)\n");
        return;
    }
    sd_bus_set_method_call_timeout(m_bus, 1000000); // never hang the bar
    sd_bus_add_object_vtable(m_bus, &m_vtable, "/StatusNotifierWatcher", WATCHER, VTABLE, this);
    sd_bus_match_signal(m_bus, nullptr, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                        onNameOwnerChanged, this);
    if (sd_bus_request_name(m_bus, WATCHER, 0) < 0) {
        fprintf(stderr, "hyprstat: tray disabled, %s is already owned by another program\n", WATCHER);
        sd_bus_flush_close_unref(m_bus);
        m_bus = nullptr;
        return;
    }
    sd_bus_emit_signal(m_bus, "/StatusNotifierWatcher", WATCHER, "StatusNotifierHostRegistered", "");
}

Tray::~Tray() {
    for (auto& [k, it] : items) {
        sd_bus_slot_unref(it.signals);
        sd_bus_slot_unref(it.menuSignals);
    }
    sd_bus_slot_unref(m_vtable);
    sd_bus_flush_close_unref(m_bus);
}

static int onItemSignal(sd_bus_message*, void* data, sd_bus_error*) {
    ((TrayItem*)data)->stale = true;
    return 0;
}
static int onMenuSignal(sd_bus_message*, void* data, sd_bus_error*) {
    ((Tray*)data)->menuChanged = true;
    return 0;
}

void Tray::add(const char* sender, const char* service) {
    if (!sender || !service)
        return;
    const std::string path = *service == '/' ? service : "/StatusNotifierItem";
    const std::string key  = sender + path;
    auto&             it   = items[key];
    it.bus   = sender;
    it.path  = path;
    it.stale = true;
    if (!it.signals) {
        const std::string match = "type='signal',sender='" + it.bus + "',path='" + path + "',interface='" + ITEM + "'";
        sd_bus_add_match(m_bus, &it.signals, match.c_str(), onItemSignal, &it);
    }
    sd_bus_emit_signal(m_bus, "/StatusNotifierWatcher", WATCHER, "StatusNotifierItemRegistered", "s", key.c_str());
}

void Tray::removeBus(const std::string& bus) {
    for (auto i = items.begin(); i != items.end();) {
        if (i->second.bus != bus) {
            ++i;
            continue;
        }
        sd_bus_slot_unref(i->second.signals);
        sd_bus_slot_unref(i->second.menuSignals);
        sd_bus_emit_signal(m_bus, "/StatusNotifierWatcher", WATCHER, "StatusNotifierItemUnregistered", "s", i->first.c_str());
        i       = items.erase(i);
        changed = menuChanged = true;
    }
}

void Tray::refresh(TrayItem& it) {
    it.stale = false;
    sd_bus_message* reply = nullptr;
    sd_bus_error    err   = SD_BUS_ERROR_NULL;
    if (sd_bus_call_method(m_bus, it.bus.c_str(), it.path.c_str(), "org.freedesktop.DBus.Properties", "GetAll", &err, &reply, "s", ITEM) < 0) {
        sd_bus_error_free(&err);
        return;
    }
    std::string iconName, attention, themePath, status;
    Icon        pixmap, attentionPixmap;
    sd_bus_message_enter_container(reply, 'a', "{sv}");
    while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
        const char* key      = nullptr;
        const char* contents = nullptr;
        sd_bus_message_read(reply, "s", &key);
        sd_bus_message_peek_type(reply, nullptr, &contents);
        sd_bus_message_enter_container(reply, 'v', contents);
        const std::string k = key, type = contents;
        if (type == "s" || type == "o") {
            const char* v = nullptr;
            sd_bus_message_read_basic(reply, type[0], &v);
            if (k == "IconName")
                iconName = v;
            else if (k == "AttentionIconName")
                attention = v;
            else if (k == "IconThemePath")
                themePath = v;
            else if (k == "Status")
                status = v;
            else if (k == "Title")
                it.title = v;
            else if (k == "Menu")
                it.menuPath = v;
        } else if (k == "ItemIsMenu" && type == "b") {
            int v = 0;
            sd_bus_message_read(reply, "b", &v);
            it.itemIsMenu = v;
        } else if (k == "IconPixmap" && type == "a(iiay)")
            pixmap = readPixmaps(reply);
        else if (k == "AttentionIconPixmap" && type == "a(iiay)")
            attentionPixmap = readPixmaps(reply);
        else
            sd_bus_message_skip(reply, contents);
        sd_bus_message_exit_container(reply);
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);

    const bool attn = status == "NeedsAttention";
    const auto name = attn && !attention.empty() ? attention : iconName;
    it.passive      = status == "Passive";
    it.symbolic     = name.ends_with("-symbolic");
    it.icon         = findIcon(name, themePath);
    if (!it.icon)
        it.icon = attn && attentionPixmap ? attentionPixmap : pixmap;

    if (!it.menuSignals && !it.menuPath.empty()) {
        const std::string match = "type='signal',sender='" + it.bus + "',path='" + it.menuPath + "',interface='" + MENU + "'";
        sd_bus_add_match(m_bus, &it.menuSignals, match.c_str(), onMenuSignal, this);
    }
    changed = true;
}

bool Tray::process() {
    if (!m_bus)
        return false;
    bool again = true;
    while (again) {
        int r;
        while ((r = sd_bus_process(m_bus, nullptr)) > 0)
            ;
        if (r < 0) { // bus lost: disable the tray so poll() does not spin
            for (auto& [k, it] : items) {
                sd_bus_slot_unref(it.signals);
                sd_bus_slot_unref(it.menuSignals);
            }
            items.clear();
            m_vtable = sd_bus_slot_unref(m_vtable);
            m_bus    = sd_bus_unref(m_bus);
            return menuChanged = true;
        }
        again = false;
        for (auto& [k, it] : items)
            if (it.stale) {
                refresh(it);
                again = true; // synchronous calls can queue new messages
                break;
            }
    }
    sd_bus_flush(m_bus);
    const bool c = changed;
    changed      = false;
    return c;
}

bool Tray::takeMenuChanged() {
    const bool c = menuChanged;
    menuChanged  = false;
    return c;
}

// ---------- dbusmenu ----------
static std::string stripMnemonic(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '_' && ++i >= s.size())
            break;
        out += s[i];
    }
    return out;
}

// Read one node (ia{sv}av). Depth is limited so odd data cannot blow up.
static bool readNode(sd_bus_message* m, MenuItem& item, bool& visible, int depth) {
    if (depth > 8 || sd_bus_message_enter_container(m, 'r', "ia{sv}av") <= 0)
        return false;
    sd_bus_message_read(m, "i", &item.id);
    int         toggleState = 0;
    bool        isToggle    = false;
    sd_bus_message_enter_container(m, 'a', "{sv}");
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char* key      = nullptr;
        const char* contents = nullptr;
        sd_bus_message_read(m, "s", &key);
        sd_bus_message_peek_type(m, nullptr, &contents);
        sd_bus_message_enter_container(m, 'v', contents);
        const std::string k = key, type = contents;
        if (type == "s") {
            const char* v = nullptr;
            sd_bus_message_read(m, "s", &v);
            if (k == "label")
                item.label = stripMnemonic(v);
            else if (k == "type")
                item.separator = !strcmp(v, "separator");
            else if (k == "toggle-type")
                isToggle = *v;
            else if (k == "children-display")
                item.submenu = !strcmp(v, "submenu");
        } else if (type == "b") {
            int v = 0;
            sd_bus_message_read(m, "b", &v);
            if (k == "enabled")
                item.enabled = v;
            else if (k == "visible")
                visible = v;
        } else if (type == "i" && k == "toggle-state") {
            sd_bus_message_read(m, "i", &toggleState);
        } else if (type == "ay" && k == "icon-data") {
            const void* data = nullptr;
            size_t      len  = 0;
            sd_bus_message_read_array(m, 'y', &data, &len);
            GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
            if (gdk_pixbuf_loader_write(loader, (const guchar*)data, len, nullptr) && gdk_pixbuf_loader_close(loader, nullptr)) {
                if (GdkPixbuf* pb = gdk_pixbuf_loader_get_pixbuf(loader))
                    item.icon = fromPixbuf((GdkPixbuf*)g_object_ref(pb));
            } else
                gdk_pixbuf_loader_close(loader, nullptr);
            g_object_unref(loader);
        } else
            sd_bus_message_skip(m, contents);
        sd_bus_message_exit_container(m);
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    if (isToggle)
        item.toggle = toggleState == 1;
    sd_bus_message_enter_container(m, 'a', "v");
    while (sd_bus_message_enter_container(m, 'v', "(ia{sv}av)") > 0) {
        MenuItem child;
        bool     childVisible = true;
        if (readNode(m, child, childVisible, depth + 1) && childVisible)
            item.children.push_back(std::move(child));
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    sd_bus_message_exit_container(m);
    return true;
}

bool Tray::loadMenu(const std::string& key, MenuItem& root, bool opening) {
    const auto f = items.find(key);
    if (!m_bus || f == items.end() || f->second.menuPath.empty())
        return false;
    const auto&     it    = f->second;
    sd_bus_message* reply = nullptr;
    sd_bus_error    err   = SD_BUS_ERROR_NULL;
    if (opening) { // only when opening: on refresh it can trigger LayoutUpdated endlessly
        sd_bus_call_method(m_bus, it.bus.c_str(), it.menuPath.c_str(), MENU, "AboutToShow", &err, nullptr, "i", 0);
        sd_bus_error_free(&err);
    }
    if (sd_bus_call_method(m_bus, it.bus.c_str(), it.menuPath.c_str(), MENU, "GetLayout", &err, &reply, "iias", 0, -1, 0) < 0) {
        fprintf(stderr, "hyprstat: GetLayout failed: %s\n", err.message ? err.message : "?");
        sd_bus_error_free(&err);
        return false;
    }
    uint32_t revision = 0;
    sd_bus_message_read(reply, "u", &revision);
    root          = MenuItem{};
    bool visible  = true;
    const bool ok = readNode(reply, root, visible, 0);
    sd_bus_message_unref(reply);
    return ok;
}

void Tray::menuClicked(const std::string& key, int id) {
    const auto f = items.find(key);
    if (!m_bus || f == items.end())
        return;
    // Async: a menu action may open a dialog, do not wait for it.
    sd_bus_call_method_async(m_bus, nullptr, f->second.bus.c_str(), f->second.menuPath.c_str(), MENU, "Event", nullptr, nullptr,
                             "isvu", id, "clicked", "i", 0, (uint32_t)0);
    sd_bus_flush(m_bus);
}

void Tray::call(const std::string& key, const char* method) {
    const auto f = items.find(key);
    if (!m_bus || f == items.end())
        return;
    sd_bus_call_method_async(m_bus, nullptr, f->second.bus.c_str(), f->second.path.c_str(), ITEM, method, nullptr, nullptr, "ii", 0, 0);
    sd_bus_flush(m_bus);
}
