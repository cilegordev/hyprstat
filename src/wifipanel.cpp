#include "menu.hpp"
#include "glass.hpp"
#include <algorithm>
#include <cmath>
#include <pango/pangocairo.h>

std::vector<Hit> drawWifiPanel(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, MenuState& m,
                               const Wifi& w, double atY, bool above) {
    auto color = [&](uint32_t v) {
        cairo_set_source_rgba(cr, ((v >> 16) & 0xff) / 255.0, ((v >> 8) & 0xff) / 255.0, (v & 0xff) / 255.0, ((v >> 24) & 0xff) / 255.0);
    };
    auto rounded = [&](double x, double y, double wd, double h, double r) {
        r = std::max(0.0, std::min({r, wd / 2, h / 2}));
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + wd - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + wd - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
        cairo_close_path(cr);
    };
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    PangoLayout*          layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(layout, TRUE);

    const double   W = 320, row = 32, pad = 8;
    const double   r      = c.rounding >= 0 ? c.rounding : style.rounding;
    const uint32_t accent = c.followAccent && style.hasAccent ? style.accent : c.accent;
    const bool     input  = m.hidden || !w.asking.empty(); // text input view

    // How many network rows fit.
    const double room    = (above ? atY : height - atY) - 8 - pad * 2 - row * 3;
    const int    visible = std::clamp((int)(room / row), 3, 8);
    const int    count   = (int)w.networks.size();
    m.scroll             = std::clamp(m.scroll, 0, std::max(0, count - visible));
    const int    shown   = std::min(count, visible);
    const bool   list    = w.powered && !input;
    const double H       = pad * 2 + (input ? row * 3.4 : row + (list ? std::max(shown, 1) * row + row : 0)) + (w.message.empty() ? 0 : row);
    const double x       = std::clamp(m.anchor - W / 2, 8.0, std::max(8.0, width - W - 8));
    const double top     = above ? atY - H : atY;

    if (c.glass)
        paintGlass(cr, x, top, W, H, std::max<double>(r, 14), (c.glassTint & 0x00ffffff) | 0xb8000000);
    else {
        rounded(x, top, W, H, r);
        color(c.background | 0xf4000000);
        cairo_fill_preserve(cr);
        color(accent);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }

    auto text = [&](const std::string& s, double tx, double ty, double maxW, uint32_t col) {
        pango_layout_set_width(layout, (int)maxW * PANGO_SCALE);
        pango_layout_set_text(layout, s.c_str(), -1);
        int tw, th;
        pango_layout_get_pixel_size(layout, &tw, &th);
        color(col);
        cairo_move_to(cr, tx, std::floor(ty + (row - th) / 2));
        pango_cairo_show_layout(cr, layout);
    };
    auto separator = [&](double sy) {
        color(c.muted);
        cairo_rectangle(cr, x + 12, std::floor(sy), W - 24, 1);
        cairo_fill(cr);
    };

    std::vector<Hit> hits;
    double           y = top + pad;
    if (input) {
        const bool ssid = m.hidden && w.asking.empty();
        text(ssid ? "Hidden network name" : "Password for " + w.asking, x + 14, y, W - 28, c.foreground);
        y += row;
        rounded(x + 12, y + 2, W - 24, row - 4, 6);
        color(accent);
        cairo_stroke(cr);
        std::string shownText = m.input;
        if (!ssid && !m.reveal) {
            shownText.clear();
            for (unsigned char ch : m.input)
                if ((ch & 0xc0) != 0x80) // one dot per character, not per byte
                    shownText += "•";
        }
        text(shownText + "▏", x + 20, y, W - (ssid ? 40 : 100), c.foreground);
        if (!ssid) {
            text(m.reveal ? "hide" : "show", x + W - 62, y, 50, c.muted);
            hits.push_back({x + W - 72, 60, Action::WifiReveal, "", y, row});
        }
        y += row * 1.3;
        const bool ready = ssid ? !m.input.empty() : m.input.size() >= 8;
        text("Cancel", x + 20, y, 80, c.foreground);
        hits.push_back({x + 8, 90, Action::WifiCancel, "", y, row});
        rounded(x + W - 122, y + 2, 110, row - 4, 6);
        color(ready ? accent : (c.muted & 0x00ffffff) | 0x80000000);
        cairo_fill(cr);
        text(ssid ? "Next" : "Connect", x + W - 110, y, 96, ready ? c.onAccent : c.foreground);
        hits.push_back({x + W - 122, 110, Action::WifiSubmit, "", y, row});
        y += row;
    } else {
        text(w.state == "connecting" ? "Wi-Fi — connecting…" : w.scanning ? "Wi-Fi — scanning…" : "Wi-Fi", x + 14, y, W - 90, c.foreground);
        const double sx = x + W - 52, mid = y + row / 2;
        rounded(sx, mid - 10, 40, 20, 10);
        color(w.powered ? accent : (c.muted & 0x00ffffff) | 0x80000000);
        cairo_fill(cr);
        cairo_arc(cr, sx + (w.powered ? 30 : 10), mid, 7.5, 0, 2 * M_PI);
        color(w.powered ? c.onAccent : c.foreground);
        cairo_fill(cr);
        hits.push_back({sx - 6, 52, Action::WifiPower, "", y, row});
        y += row;
        if (list) {
            separator(y);
            if (!count)
                text("No networks yet", x + 14, y, W - 28, c.muted);
            for (int i = 0; i < shown; ++i) {
                const auto&       n   = w.networks[m.scroll + i];
                const std::string idx = std::to_string(m.scroll + i);
                const uint32_t    fg  = n.connected ? accent : c.foreground;
                color(fg);
                drawFallbackIcon(cr, "wifi", x + 14, y + 8, 16, n.level);
                text(n.name, x + 40, y, W - 40 - 118, fg);
                text(n.connected ? "connected" : n.type == "open" ? "open" : !n.known.empty() ? "saved" : "", x + W - 120, y, 92,
                     c.muted);
                if (!n.known.empty()) {
                    text("✕", x + W - 24, y, 16, c.muted);
                    hits.push_back({x + W - 32, 28, Action::WifiForget, idx, y, row});
                }
                hits.push_back({x, W, Action::WifiNetwork, idx, y, row});
                y += row;
            }
            y += count ? 0 : row;
            separator(y);
            text("Hidden network…", x + 40, y, W - 50, c.foreground);
            hits.push_back({x, W, Action::WifiHidden, "", y, row});
            y += row;
        }
    }
    if (!w.message.empty())
        text(w.message, x + 14, y, W - 28, c.urgent);
    g_object_unref(layout);
    hits.push_back({x, W, Action::None, "", top, H});
    hits.push_back({0, (double)width, Action::MenuClose, "", 0, 1e9});
    return hits;
}
