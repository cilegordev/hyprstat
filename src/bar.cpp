#include "bar.hpp"
#include "glass.hpp"
#include "recorder.hpp"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <pango/pangocairo.h>

std::string clockText(const Config& c, bool alt) {
    const time_t now = time(nullptr);
    char         buf[128]{};
    strftime(buf, sizeof(buf), c.format.at(alt ? "clock_alt" : "clock").c_str(), localtime(&now));
    return buf;
}

static std::string fill(std::string fmt, const std::string& key, const std::string& value) {
    const std::string token = "{" + key + "}";
    for (size_t p = 0; (p = fmt.find(token, p)) != std::string::npos; p += value.size())
        fmt.replace(p, token.size(), value);
    return fmt;
}

// "English (US)" becomes "US" and "Indonesian" becomes "IN"
static std::string shortLayout(const std::string& s) {
    const auto a = s.find('('), b = s.find(')');
    if (a != std::string::npos && b != std::string::npos && b > a + 1 && b - a <= 5)
        return s.substr(a + 1, b - a - 1);
    std::string out = s.substr(0, 2);
    for (auto& ch : out)
        ch = toupper((unsigned char)ch);
    return out;
}

namespace {
struct Painter {
    cairo_t*     cr;
    PangoLayout* layout;
    int          height;
    bool         shadow = false; // text shadow keeps labels readable on bright glass

    void color(uint32_t c) {
        cairo_set_source_rgba(cr, ((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0, (c & 0xff) / 255.0, ((c >> 24) & 0xff) / 255.0);
    }
    double measure(const std::string& s, int maxWidth = -1) {
        pango_layout_set_width(layout, maxWidth < 0 ? -1 : maxWidth * PANGO_SCALE);
        pango_layout_set_text(layout, s.c_str(), -1);
        int w, h;
        pango_layout_get_pixel_size(layout, &w, &h);
        return w;
    }
    void text(const std::string& s, double x, uint32_t c, int maxWidth = -1) {
        measure(s, maxWidth);
        int w, h;
        pango_layout_get_pixel_size(layout, &w, &h);
        if (shadow) {
            cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
            cairo_move_to(cr, x, std::floor((height - h) / 2.0) + 1);
            pango_cairo_show_layout(cr, layout);
        }
        color(c);
        cairo_move_to(cr, x, std::floor((height - h) / 2.0));
        pango_cairo_show_layout(cr, layout);
    }
    void rounded(double x, double y, double w, double h, double r) {
        r = std::max(0.0, std::min({r, w / 2, h / 2}));
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
        cairo_close_path(cr);
    }
};

struct Item {
    std::string text;
    uint32_t    color;
    Action      action = Action::None;
    std::string icon;
    int         level = 0;
};
}

std::vector<Hit> drawBar(cairo_t* cr, int width, int height, const std::string& output, const BarData& d) {
    const auto&      c = d.config;
    const auto&      h = d.hypr;
    std::vector<Hit> hits;

    const bool     follow  = c.followAccent && h.style.hasAccent;
    const uint32_t accent  = follow ? h.style.accent : c.accent;
    const uint32_t accent2 = follow ? h.style.accent2 : c.accent2;
    const int      radius  = c.rounding >= 0 ? c.rounding : h.style.rounding;

    PangoLayout*          layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    Painter p{cr, layout, height, c.glass};

    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    if (c.glass)
        paintGlass(cr, 0, 0, width, height, radius, c.glassTint);
    else {
        p.rounded(0, 0, width, height, radius);
        p.color(c.background);
        cairo_fill(cr);
    }

    const Monitor* mon = nullptr;
    for (auto& m : h.monitors)
        if (m.name == output)
            mon = &m;

    const double pad = c.padding, pillH = height - 8, pillR = std::min<double>(radius, pillH / 2);

    // Plain text modules. Empty string = module is hidden.
    auto item = [&](const std::string& m) -> Item {
        auto pct = [&](const char* key, int v) { return fill(c.format.at(key), "percent", std::to_string(v)); };
        if (m == "clock")
            return {clockText(c, d.clockAlt), c.foreground, Action::Clock};
        if (m == "cpu")
            return {pct("cpu", d.sys.cpu), c.foreground, Action::None, "cpu", d.sys.cpu};
        if (m == "memory")
            return {pct("memory", d.sys.memory), c.foreground, Action::None, "memory"};
        if (m == "volume" && d.volume >= 0)
            return {pct(d.muted ? "volume_muted" : "volume", d.volume), d.muted ? c.muted : c.foreground, Action::Volume,
                    d.muted ? "volume_muted" : "volume", d.volume};
        if (m == "brightness" && d.sys.brightness >= 0)
            return {pct("brightness", d.sys.brightness), c.foreground, Action::Brightness};
        if (m == "battery") {
            if (d.sys.battery < 0) // PC without a battery: power icon only
                return {"", c.foreground, Action::None, "power"};
            const Action open = d.sys.brightness >= 0 ? Action::BatteryPanel : Action::None; // click opens the brightness panel
            return {pct(d.sys.charging ? "battery_charging" : "battery", d.sys.battery),
                    !d.sys.charging && d.sys.battery <= 15 ? c.urgent : c.foreground, open,
                    d.sys.charging ? "battery_charging" : "battery", d.sys.battery};
        }
        if (m == "wifi") { // one connection icon: USB, LAN, Wi-Fi or no network
            const Action panel = d.wifi.available ? Action::Wifi : Action::None;
            if (!d.sys.iface.empty() && !d.sys.wireless)
                return {"", c.foreground, panel, d.sys.tether ? "net_usb" : "net_ethernet"};
            if (d.sys.iface.empty() && (!d.wifi.available || d.wifi.powered))
                return {"", c.foreground, panel, "net_offline"};
            if (!d.wifi.available) // connected over Wi-Fi without iwd
                return {"", c.foreground, panel, "wifi", 4};
            const bool on  = d.wifi.powered;
            const bool up  = on && !d.wifi.connected.empty();
            return {"", up ? c.foreground : c.muted, Action::Wifi, !on ? "wifi_off" : "wifi", up ? d.wifi.level : 0};
        }
        if (m == "notification")
            return {"", d.silent ? c.muted : c.foreground, Action::Notification, d.silent ? "notification_silent" : "notification"};
        if (m == "layout" && !h.layout.empty())
            return {fill(c.format.at("layout"), "layout", shortLayout(h.layout)), c.foreground, Action::Layout};
        if (m == "submap" && !h.submap.empty())
            return {fill(c.format.at("submap"), "name", h.submap), c.urgent};
        return {"", 0};
    };

    auto workspaces = [&](double x, bool paint) -> double {
        const double start = x;
        std::vector<Workspace> list;
        for (auto& w : h.workspaces)
            if (w.monitor == output)
                list.push_back(w);
        // Persistent: ids 1..N that do not exist on any monitor yet.
        for (int id = 1; id <= c.persistentWorkspaces; ++id)
            if (std::none_of(h.workspaces.begin(), h.workspaces.end(), [&](auto& w) { return w.id == id; }))
                list.push_back({id, 0, std::to_string(id), output, "", false});
        // Order: numbered, named (negative id), then special.
        auto rank = [](const Workspace& w) { return w.name.starts_with("special") ? 2 : w.id < 0 ? 1 : 0; };
        std::sort(list.begin(), list.end(), [&](auto& a, auto& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a.id < b.id; });

        for (auto& w : list) {
            const bool  special = rank(w) == 2;
            std::string label   = w.name;
            if (special)
                label = w.name.size() > 8 ? w.name.substr(8) : "special"; // strip "special:"
            const bool active = mon && (special ? mon->specialName == w.name : mon->activeId == w.id);
            const bool urgent = h.urgentWorkspaces.contains(w.id);
            const double wpx  = std::max(pillH, p.measure(label) + 14) + (active ? 10 : 0);
            if (paint) {
                if (active || urgent) {
                    p.rounded(x, 4, wpx, pillH, pillR);
                    if (urgent && !active) {
                        p.color(c.urgent);
                        cairo_fill(cr);
                    } else {
                        // Same gradient as Hyprland's active window border.
                        cairo_pattern_t* g = cairo_pattern_create_linear(x, 0, x + wpx, pillH);
                        auto stop = [&](double at, uint32_t col) {
                            cairo_pattern_add_color_stop_rgb(g, at, ((col >> 16) & 0xff) / 255.0, ((col >> 8) & 0xff) / 255.0, (col & 0xff) / 255.0);
                        };
                        stop(0, accent);
                        stop(1, accent2);
                        cairo_set_source(cr, g);
                        cairo_fill(cr);
                        cairo_pattern_destroy(g);
                        if (c.glass) // gloss on the active pill
                            paintGlass(cr, x, 4, wpx, pillH, pillR, 0);
                    }
                }
                p.text(label, std::floor(x + (wpx - p.measure(label)) / 2), active || urgent ? c.onAccent : w.windows ? c.foreground : c.glass ? 0x8cffffff : c.muted);
                hits.push_back({x, wpx, special ? Action::Special : Action::Workspace,
                                special ? (w.name.size() > 8 ? label : "") : w.id < 0 ? "name:" + w.name : std::to_string(w.id)});
            }
            x += wpx + 2;
        }
        return x - start;
    };

    std::string title, windowClass;
    if (mon) {
        const bool specialOpen = !mon->specialName.empty();
        for (auto& w : h.workspaces)
            if ((specialOpen ? w.name == mon->specialName : w.id == mon->activeId) && w.windows > 0) {
                title       = w.lastTitle;
                windowClass = w.lastClass;
                if (w.fullscreen)
                    title = "[fullscreen]  " + title;
            }
    }

    // Tray icons. Items with "Passive" status are hidden.
    const double iconSize = std::min((double)c.iconSize, height - 4.0);
    const double trayBox  = std::min(iconSize + 2.0, height - 4.0); // other applications' icons are used as they are
    auto tray = [&](double x, bool paint) -> double {
        const double start = x;
        for (auto& [key, t] : d.tray) {
            if (t.passive)
                continue;
            if (paint) {
                if (t.icon)
                    paintIcon(cr, t.icon.get(), x, std::floor((height - trayBox) / 2), trayBox, c.foreground, t.symbolic);
                else
                    p.text(t.title.empty() ? "?" : t.title.substr(0, 1), x + 4, c.foreground);
                hits.push_back({x - 3, trayBox + 6, Action::Tray, key});
            }
            x += trayBox + 8;
        }
        return x > start ? x - start - 8 : 0;
    };

    // hyprcapture indicator, shown only while recording.
    const Recorder rec = Recorder::read();
    auto recorder = [&](double x, bool paint) -> double {
        const std::string label = (rec.paused ? "PAUSE " : "REC ") + rec.time;
        const double tw = p.measure(label), btn = pillH, w = 8 + tw + 8 + btn * 2;
        if (!paint)
            return w;
        p.rounded(x, 4, w, pillH, pillR);
        p.color(rec.paused ? 0xff6b5a20 : 0xffa8242c);
        cairo_fill(cr);
        p.text(label, x + 8, 0xffffffff);
        const double s = pillH * 0.4, top = 4 + (pillH - s) / 2;
        double       bx = x + 16 + tw;
        p.color(0xffffffff);
        if (rec.paused) { // resume icon
            cairo_move_to(cr, bx + (btn - s) / 2, top);
            cairo_line_to(cr, bx + (btn + s) / 2, top + s / 2);
            cairo_line_to(cr, bx + (btn - s) / 2, top + s);
            cairo_close_path(cr);
        } else { // pause icon
            cairo_rectangle(cr, bx + (btn - s) / 2, top, s * 0.35, s);
            cairo_rectangle(cr, bx + (btn - s) / 2 + s * 0.65, top, s * 0.35, s);
        }
        cairo_fill(cr);
        hits.push_back({bx, btn, Action::RecPause, ""});
        bx += btn;
        cairo_rectangle(cr, bx + (btn - s) / 2, top, s, s); // stop icon
        cairo_fill(cr);
        hits.push_back({bx, btn, Action::RecStop, ""});
        return w;
    };

    auto itemWidth = [&](const Item& it) {
        const double text = it.text.empty() ? 0 : p.measure(it.text);
        return it.icon.empty() ? text : iconSize + (text > 0 ? 6 + text : 0);
    };
    auto put = [&](const Item& it, double x, double w) {
        const double size = iconSize, top = std::floor((height - size) / 2);
        double       tx   = x;
        if (!it.icon.empty()) {
            bool                  symbolic = false;
            std::array<double, 4> ink{};
            const Icon            themed = d.icon(it.icon, it.level, symbolic, ink);
            if (themed)
                paintIcon(cr, themed.get(), x, top, size, it.color, symbolic, ink[2] > ink[0] ? ink.data() : nullptr);
            else {
                p.color(it.color);
                drawFallbackIcon(cr, it.icon, x, top, size, it.level);
            }
            tx += size + 6;
        }
        if (!it.text.empty())
            p.text(it.text, tx, it.color);
        if (it.action != Action::None)
            hits.push_back({x - pad / 2, w + pad, it.action, ""});
    };
    auto groupWidth = [&](const std::vector<std::string>& mods) {
        double total = 0;
        for (auto& m : mods) {
            const double w = m == "workspaces" ? workspaces(0, false) : m == "tray" ? tray(0, false) : m == "recorder" ? recorder(0, false) : itemWidth(item(m));
            if (w > 0)
                total += w + (total > 0 ? pad * 1.6 : 0);
        }
        return total;
    };

    // Measure right and center first. Left and title get the remaining space.
    auto right = c.right;
    if (rec.pid)
        right.insert(right.begin(), "recorder");
    const double rightW = groupWidth(right), centerW = groupWidth(c.center);
    const double rightStart = width - pad - rightW;
    const double centerStart = centerW > 0 ? std::max(0.0, std::min((width - centerW) / 2.0, rightStart - pad - centerW)) : rightStart;

    auto drawGroup = [&](const std::vector<std::string>& mods, double x, double limit) {
        for (auto& m : mods) {
            if (m == "workspaces") {
                if (const double w = workspaces(x, true); w > 0)
                    x += w + pad * 1.6;
            } else if (m == "tray") {
                if (const double w = tray(x, true); w > 0)
                    x += w + pad * 1.6;
            } else if (m == "title") {
                const bool   hasIcon = !windowClass.empty();
                const double lead    = hasIcon ? iconSize + 7 : 0;
                const int room    = (int)(limit - x - pad - lead);
                if (!title.empty() && room > 40) {
                    if (hasIcon) {
                        const double top = std::floor((height - iconSize) / 2);
                        if (const Icon app = d.appIcon(windowClass))
                            paintIcon(cr, app.get(), x, top, iconSize, c.foreground, false);
                        else { // fallback: first letter of the class in a small box
                            const char*       s = windowClass.c_str();
                            const std::string first(s, (const char*)g_utf8_next_char(s));
                            p.rounded(x, top, iconSize, iconSize, 5);
                            cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
                            cairo_fill(cr);
                            p.text(first, x + (iconSize - p.measure(first)) / 2, c.foreground);
                        }
                    }
                    p.text(title, x + lead, c.foreground, room);
                    x += lead + p.measure(title, room) + pad * 1.6;
                }
            } else if (m == "recorder") {
                x += recorder(x, true) + pad * 1.6;
            } else {
                const Item it = item(m);
                const double w = itemWidth(it);
                if (w <= 0)
                    continue;
                put(it, x, w);
                x += w + pad * 1.6;
            }
        }
    };
    drawGroup(c.left, c.left.empty() || c.left.front() != "workspaces" ? pad : 4, centerStart);
    drawGroup(c.center, centerStart, rightStart);
    drawGroup(right, rightStart, width);

    if (d.glow > 0) {
        const auto colors = follow && !h.style.borderColors.empty() ? h.style.borderColors : std::vector<uint32_t>{accent, accent2};
        paintFlowBorder(cr, width, height, radius, colors, d.glowShift, d.glow);
    }

    g_object_unref(layout);
    return hits;
}
