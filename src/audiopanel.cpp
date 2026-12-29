#include "menu.hpp"
#include "glass.hpp"
#include <algorithm>
#include <cmath>
#include <pango/pangocairo.h>

std::vector<Hit> drawAudioPanel(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, const MenuState& m,
                                const AudioView& a, double atY, bool above) {
    auto color = [&](uint32_t v) {
        cairo_set_source_rgba(cr, ((v >> 16) & 0xff) / 255.0, ((v >> 8) & 0xff) / 255.0, (v & 0xff) / 255.0, ((v >> 24) & 0xff) / 255.0);
    };
    auto rounded = [&](double x, double y, double w, double h, double r) {
        r = std::max(0.0, std::min({r, w / 2, h / 2}));
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
        cairo_close_path(cr);
    };
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    const double   W = 280, row = 40, pad = 8;
    const double   H      = pad * 2 + row * 2 + (a.mixer ? row - 4 : 0);
    const double   x      = std::clamp(m.anchor - W / 2, 8.0, std::max(8.0, width - W - 8));
    const double   top    = above ? atY - H : atY;
    const double   r      = c.rounding >= 0 ? c.rounding : style.rounding;
    const uint32_t accent = c.followAccent && style.hasAccent ? style.accent : c.accent;
    (void)height;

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

    std::vector<Hit> hits;
    double           y = top + pad;
    auto             channel = [&](const std::string& id, const std::string& icon, int volume, bool muted) {
        const bool     ok = volume >= 0;
        const uint32_t fg = ok && !muted ? c.foreground : c.muted;
        const double   mid = y + row / 2;

        bool                symbolic = false;
        std::array<double, 4> ink{};
        const Icon          themed = a.icon(icon, std::max(volume, 0), symbolic, ink);
        if (themed)
            paintIcon(cr, themed.get(), x + 14, mid - 9, 18, fg, symbolic, ink[2] > ink[0] ? ink.data() : nullptr);
        else {
            color(fg);
            drawFallbackIcon(cr, icon, x + 14, mid - 8, 16, 0);
        }

        const double tx = x + 44, tw = W - 44 - 68, pos = tx + tw * std::clamp(volume, 0, 100) / 100.0;
        rounded(tx, mid - 2, tw, 4, 2);
        color(c.muted);
        cairo_fill(cr);
        if (ok) {
            rounded(tx, mid - 2, pos - tx, 4, 2);
            color(muted ? c.muted : accent);
            cairo_fill(cr);
            cairo_arc(cr, pos, mid, 7, 0, 2 * M_PI);
            color(fg);
            cairo_fill(cr);
        }

        // Switch: on = not muted.
        const double sx = x + W - 52, on = ok && !muted;
        rounded(sx, mid - 10, 40, 20, 10);
        color(on ? accent : (c.muted & 0x00ffffff) | 0x80000000);
        cairo_fill(cr);
        cairo_arc(cr, sx + (on ? 30 : 10), mid, 7.5, 0, 2 * M_PI);
        color(on ? c.onAccent : c.foreground);
        cairo_fill(cr);

        if (ok) {
            hits.push_back({x + 8, 28, Action::AudioMute, id, y, row});
            hits.push_back({tx - 8, tw + 16, Action::AudioSlider, id, y, row});
            hits.push_back({sx - 4, 48, Action::AudioMute, id, y, row});
        }
        y += row;
    };
    channel("out", a.muted ? "volume_muted" : "volume", a.volume, a.muted);
    channel("in", a.micMuted || a.mic < 0 ? "microphone_muted" : "microphone", a.mic, a.micMuted);

    if (a.mixer) {
        color(c.muted);
        cairo_rectangle(cr, x + 12, y, W - 24, 1);
        cairo_fill(cr);
        PangoLayout*          layout = pango_cairo_create_layout(cr);
        PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
        pango_layout_set_text(layout, "Audio mixer…", -1);
        int tw, th;
        pango_layout_get_pixel_size(layout, &tw, &th);
        color(c.foreground);
        cairo_move_to(cr, x + 44, std::floor(y + (row - 4 - th) / 2));
        pango_cairo_show_layout(cr, layout);
        g_object_unref(layout);
        hits.push_back({x, W, Action::AudioMixer, "", y, row - 4});
    }
    hits.push_back({x, W, Action::None, "", top, H});
    hits.push_back({0, (double)width, Action::MenuClose, "", 0, 1e9});
    return hits;
}

std::vector<Hit> drawBrightnessPanel(cairo_t* cr, int width, const Config& c, const HyprStyle& style, const MenuState& m, int percent,
                                     const AudioView& a, double atY, bool above) {
    auto color = [&](uint32_t v) {
        cairo_set_source_rgba(cr, ((v >> 16) & 0xff) / 255.0, ((v >> 8) & 0xff) / 255.0, (v & 0xff) / 255.0, ((v >> 24) & 0xff) / 255.0);
    };
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    const double   W = 280, H = 56, mid0 = H / 2;
    const double   x      = std::clamp(m.anchor - W / 2, 8.0, std::max(8.0, width - W - 8));
    const double   top    = above ? atY - H : atY;
    const double   mid    = top + mid0;
    const double   r      = c.rounding >= 0 ? c.rounding : style.rounding;
    const uint32_t accent = c.followAccent && style.hasAccent ? style.accent : c.accent;

    if (c.glass)
        paintGlass(cr, x, top, W, H, std::max<double>(r, 14), (c.glassTint & 0x00ffffff) | 0xb8000000);
    else {
        glassPath(cr, x, top, W, H, r);
        color(c.background | 0xf4000000);
        cairo_fill_preserve(cr);
        color(accent);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }

    const std::string     kind = percent < 34 ? "brightness_low" : percent < 67 ? "brightness_medium" : "brightness_high";
    bool                  symbolic = false;
    std::array<double, 4> ink{};
    if (const Icon themed = a.icon(kind, percent, symbolic, ink))
        paintIcon(cr, themed.get(), x + 14, mid - 9, 18, c.foreground, symbolic, ink[2] > ink[0] ? ink.data() : nullptr);
    else { // theme has no icon: draw a simple dot
        color(c.foreground);
        cairo_arc(cr, x + 23, mid, percent < 34 ? 3 : percent < 67 ? 4.5 : 6, 0, 2 * M_PI);
        cairo_fill(cr);
    }

    const double tx = x + 44, tw = W - 44 - 62, pos = tx + tw * std::clamp(percent, 0, 100) / 100.0;
    glassPath(cr, tx, mid - 2, tw, 4, 2);
    color(c.muted);
    cairo_fill(cr);
    glassPath(cr, tx, mid - 2, pos - tx, 4, 2);
    color(accent);
    cairo_fill(cr);
    cairo_arc(cr, pos, mid, 7, 0, 2 * M_PI);
    color(c.foreground);
    cairo_fill(cr);

    PangoLayout*          layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    const std::string label = std::to_string(percent) + "%";
    pango_layout_set_text(layout, label.c_str(), -1);
    int lw, lh;
    pango_layout_get_pixel_size(layout, &lw, &lh);
    color(c.foreground);
    cairo_move_to(cr, x + W - 14 - lw, std::floor(mid - lh / 2.0));
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);

    return {{tx - 8, tw + 16, Action::BrightnessSlider, "", top, H},
            {x, W, Action::None, "", top, H},
            {0, (double)width, Action::MenuClose, "", 0, 1e9}};
}
