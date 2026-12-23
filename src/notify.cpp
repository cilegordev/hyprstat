#include "notify.hpp"
#include "glass.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <pango/pangocairo.h>
#include <pulse/simple.h>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
static const char* NAME = "org.freedesktop.Notifications";
static const char* PATH = "/org/freedesktop/Notifications";

static fs::path silentFile() {
    const char* state = getenv("XDG_STATE_HOME");
    const char* home  = getenv("HOME");
    return (state && *state ? fs::path(state) : fs::path(home ? home : "/tmp") / ".local/state") / "hyprstat/silent";
}

// Two short tones, generated here so no sound file is needed.
static void chime() {
    std::thread([] {
        const int            rate = 44100;
        std::vector<int16_t> pcm;
        for (double freq : {880.0, 1318.5})
            for (int i = 0, n = rate * 12 / 100; i < n; ++i) {
                const double envelope = std::min(1.0, i / 200.0) * (1.0 - (double)i / n);
                pcm.push_back((int16_t)(9000 * envelope * sin(2 * M_PI * freq * i / rate)));
            }
        const pa_sample_spec spec{PA_SAMPLE_S16NE, (uint32_t)rate, 1};
        pa_simple* s = pa_simple_new(nullptr, "hyprstat", PA_STREAM_PLAYBACK, nullptr, "notification", &spec, nullptr, nullptr, nullptr);
        if (!s)
            return;
        pa_simple_write(s, pcm.data(), pcm.size() * sizeof(int16_t), nullptr);
        pa_simple_drain(s, nullptr);
        pa_simple_free(s);
    }).detach();
}

static std::string stripMarkup(const std::string& s) {
    std::string out;
    bool        tag = false;
    for (char ch : s) {
        if (ch == '<')
            tag = true;
        else if (ch == '>' && tag)
            tag = false;
        else if (!tag)
            out += ch;
    }
    return out;
}

static int onCapabilities(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m, "as", 1, "body");
}
static int onInfo(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m, "ssss", "hyprstat", "hyprstat", "0.3.0", "1.2");
}
static int onClose(sd_bus_message* m, void* data, sd_bus_error*) {
    uint32_t id = 0;
    sd_bus_message_read(m, "u", &id);
    ((Notifications*)data)->close(id, 3);
    return sd_bus_reply_method_return(m, "");
}
static int onNotify(sd_bus_message* m, void* data, sd_bus_error*) {
    auto*        self = (Notifications*)data;
    const char * app, *icon, *summary, *body;
    uint32_t     replaces = 0;
    int32_t      timeout  = -1;
    Notification n;
    bool         quiet = false;
    if (sd_bus_message_read(m, "susss", &app, &replaces, &icon, &summary, &body) < 0)
        return -EINVAL;
    sd_bus_message_skip(m, "as");
    sd_bus_message_enter_container(m, 'a', "{sv}");
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *key, *contents = nullptr;
        sd_bus_message_read(m, "s", &key);
        sd_bus_message_peek_type(m, nullptr, &contents);
        sd_bus_message_enter_container(m, 'v', contents);
        if (!strcmp(key, "urgency") && !strcmp(contents, "y")) {
            uint8_t u = 1;
            sd_bus_message_read(m, "y", &u);
            n.critical = u == 2;
        } else if (!strcmp(key, "suppress-sound") && !strcmp(contents, "b")) {
            int b = 0;
            sd_bus_message_read(m, "b", &b);
            quiet = b;
        } else
            sd_bus_message_skip(m, contents);
        sd_bus_message_exit_container(m);
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    sd_bus_message_read(m, "i", &timeout);
    n.summary = stripMarkup(summary);
    n.body    = stripMarkup(body);
    n.timed   = !n.critical && timeout != 0;
    n.expires = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout > 0 ? std::min(timeout, 30000) : 5000);
    n.id      = replaces ? replaces : self->nextId++;
    const uint32_t id = n.id;
    self->add(std::move(n), replaces, quiet);
    return sd_bus_reply_method_return(m, "u", id);
}

static const sd_bus_vtable VTABLE[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetCapabilities", "", "as", onCapabilities, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetServerInformation", "", "ssss", onInfo, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", onNotify, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("CloseNotification", "u", "", onClose, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
    SD_BUS_VTABLE_END};

void Notifications::start() {
    std::error_code ec;
    m_silent = fs::exists(silentFile(), ec);
    if (sd_bus_open_user(&m_bus) < 0) {
        m_bus = nullptr;
        return;
    }
    sd_bus_add_object_vtable(m_bus, &m_vtable, PATH, NAME, VTABLE, this);
    if (sd_bus_request_name(m_bus, NAME, 0) < 0) {
        fprintf(stderr, "hyprstat: notifications disabled, another daemon is already running (dunst/mako/...). Stop that daemon.\n");
        m_vtable = sd_bus_slot_unref(m_vtable);
        m_bus    = sd_bus_flush_close_unref(m_bus);
    }
}

Notifications::~Notifications() {
    sd_bus_slot_unref(m_vtable);
    sd_bus_flush_close_unref(m_bus);
}

void Notifications::add(Notification n, uint32_t replaces, bool quiet) {
    const auto f = std::find_if(list.begin(), list.end(), [&](auto& x) { return x.id == n.id; });
    if (f != list.end())
        *f = std::move(n);
    else
        list.push_front(std::move(n));
    while (list.size() > 4)
        close(list.back().id, 1);
    changed        = true;
    const auto now = std::chrono::steady_clock::now();
    // no sound for replaced notifications, and at most one per second
    if (!m_silent && !quiet && !(replaces && f != list.end()) && now - m_lastSound > std::chrono::seconds(1)) {
        m_lastSound = now;
        chime();
    }
}

void Notifications::close(uint32_t id, uint32_t reason) {
    const auto f = std::find_if(list.begin(), list.end(), [&](auto& x) { return x.id == id; });
    if (f == list.end())
        return;
    list.erase(f);
    changed = true;
    if (m_bus) {
        sd_bus_emit_signal(m_bus, PATH, NAME, "NotificationClosed", "uu", id, reason);
        sd_bus_flush(m_bus);
    }
}

bool Notifications::process() {
    if (m_bus) {
        int r;
        while ((r = sd_bus_process(m_bus, nullptr)) > 0)
            ;
        if (r < 0) {
            m_vtable = sd_bus_slot_unref(m_vtable);
            m_bus    = sd_bus_unref(m_bus);
        }
    }
    const bool c = changed;
    changed      = false;
    return c;
}

bool Notifications::expire() {
    const auto            now = std::chrono::steady_clock::now();
    std::vector<uint32_t> old;
    for (auto& n : list)
        if (n.timed && now >= n.expires)
            old.push_back(n.id);
    for (auto id : old)
        close(id, 1);
    return !old.empty();
}

void Notifications::toggleSilent() {
    m_silent = !m_silent;
    std::error_code ec;
    const auto      file = silentFile();
    if (m_silent) { // remembered across sessions
        fs::create_directories(file.parent_path(), ec);
        if (FILE* f = fopen(file.c_str(), "w"))
            fclose(f);
    } else
        fs::remove(file, ec);
}

// ---------- popup ----------
static const int POPUP_W = 340, GAP = 8;

static int popupHeight(const Notification& n) {
    return n.body.empty() ? 40 : 78;
}

std::pair<int, int> popupSize(const Config&, const std::deque<Notification>& list) {
    int h = 0;
    for (auto& n : list)
        h += popupHeight(n) + GAP;
    return {POPUP_W, std::max(1, h - GAP)};
}

std::vector<Hit> drawPopups(cairo_t* cr, int width, int, const Config& c, const HyprStyle& style,
                            const std::deque<Notification>& list) {
    auto color = [&](uint32_t v) {
        cairo_set_source_rgba(cr, ((v >> 16) & 0xff) / 255.0, ((v >> 8) & 0xff) / 255.0, (v & 0xff) / 255.0, ((v >> 24) & 0xff) / 255.0);
    };
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    PangoLayout*          layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
    PangoFontDescription* bold   = pango_font_description_copy(font);
    pango_font_description_set_weight(bold, PANGO_WEIGHT_BOLD);
    pango_layout_set_width(layout, (width - 28) * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);

    const double     r      = c.rounding >= 0 ? c.rounding : style.rounding;
    const uint32_t   accent = c.followAccent && style.hasAccent ? style.accent : c.accent;
    std::vector<Hit> hits;
    double           y = 0;
    for (auto& n : list) {
        const double h = popupHeight(n);
        cairo_new_sub_path(cr);
        const double rr = std::min(r, h / 2), x0 = 0.5, y0 = y + 0.5, x1 = width - 0.5, y1 = y + h - 0.5;
        cairo_arc(cr, x1 - rr, y0 + rr, rr, -M_PI / 2, 0);
        cairo_arc(cr, x1 - rr, y1 - rr, rr, 0, M_PI / 2);
        cairo_arc(cr, x0 + rr, y1 - rr, rr, M_PI / 2, M_PI);
        cairo_arc(cr, x0 + rr, y0 + rr, rr, M_PI, 1.5 * M_PI);
        cairo_close_path(cr);
        if (c.glass) {
            cairo_new_path(cr);
            paintGlass(cr, 0, y, width, h, std::max(rr, std::min(16.0, h / 2)), (c.glassTint & 0x00ffffff) | 0xb8000000);
            if (n.critical) { // keep the urgent marker
                glassPath(cr, x0, y0, width - 1, h - 1, std::max(rr, std::min(16.0, h / 2)));
                color(c.urgent);
                cairo_set_line_width(cr, 1.5);
                cairo_stroke(cr);
            }
        } else {
            color(c.background | 0xf4000000);
            cairo_fill_preserve(cr);
            color(n.critical ? c.urgent : accent);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        }

        auto text = [&](const std::string& s, const PangoFontDescription* f, double ty, int lines, uint32_t col) {
            pango_layout_set_font_description(layout, f);
            pango_layout_set_height(layout, -lines);
            pango_layout_set_text(layout, s.c_str(), -1);
            color(col);
            cairo_move_to(cr, 14, ty);
            pango_cairo_show_layout(cr, layout);
        };
        text(n.summary, bold, y + 11, 1, c.foreground);
        if (!n.body.empty())
            text(n.body, font, y + 33, 2, c.foreground);
        hits.push_back({0, (double)width, Action::Notification, std::to_string(n.id), y, h});
        y += h + GAP;
    }
    pango_font_description_free(font);
    pango_font_description_free(bold);
    g_object_unref(layout);
    return hits;
}
