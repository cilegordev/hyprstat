#include "menu.hpp"
#include "glass.hpp"
#include <algorithm>
#include <cmath>
#include <pango/pangocairo.h>

static void color(cairo_t* cr, uint32_t c) {
    cairo_set_source_rgba(cr, ((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0, (c & 0xff) / 255.0, ((c >> 24) & 0xff) / 255.0);
}
static void rounded(cairo_t* cr, double x, double y, double w, double h, double r) {
    r = std::max(0.0, std::min({r, w / 2, h / 2}));
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
}

void paintIcon(cairo_t* cr, cairo_surface_t* icon, double x, double y, double size, uint32_t tint, bool symbolic, const double* ink) {
    const int w = cairo_image_surface_get_width(icon), h = cairo_image_surface_get_height(icon);
    if (w <= 0 || h <= 0)
        return;
    double s = size / std::max(w, h), ox = (size - w * s) / 2, oy = (size - h * s) / 2;
    if (ink && ink[2] > ink[0] && ink[3] > ink[1]) { // normalize the size of the visible part
        const double iw = ink[2] - ink[0], ih = ink[3] - ink[1];
        // Optical correction: square shapes look larger than elongated ones at the same size,
        // so shrink them by up to 15%.
        const double aspect = std::min(iw, ih) / std::max(iw, ih);
        s  = size / std::max(iw, ih) * std::clamp(0.85 + 0.15 * (1 - aspect) / 0.3, 0.85, 1.0);
        ox = size / 2 - (ink[0] + iw / 2) * s;
        oy = size / 2 - (ink[1] + ih / 2) * s;
    }
    cairo_save(cr);
    cairo_translate(cr, x + ox, y + oy);
    cairo_scale(cr, s, s);
    if (symbolic) { // symbolic icons are tinted to match the bar text
        color(cr, tint);
        cairo_mask_surface(cr, icon, 0, 0);
    } else {
        cairo_set_source_surface(cr, icon, 0, 0);
        cairo_paint(cr);
    }
    cairo_restore(cr);
}

std::vector<Hit> drawMenu(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, MenuState& m,
                          double atY, bool above) {
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    // Descend into the currently open submenu.
    const MenuItem* node = &m.root;
    for (size_t i = 0; i < m.path.size(); ++i) {
        const auto f = std::find_if(node->children.begin(), node->children.end(), [&](auto& x) { return x.submenu && x.label == m.path[i]; });
        if (f == node->children.end()) {
            m.path.resize(i);
            break;
        }
        node = &*f;
    }

    PangoLayout*          layout = pango_cairo_create_layout(cr);
    PangoFontDescription* font   = pango_font_description_from_string(c.font.c_str());
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    auto measure = [&](const std::string& s) {
        int w, h;
        pango_layout_set_text(layout, s.c_str(), -1);
        pango_layout_get_pixel_size(layout, &w, &h);
        return std::pair{w, h};
    };

    const double rowH = 26, sepH = 9, pad = 6, gutter = 22;
    struct Row {
        const MenuItem* item; // nullptr = "Back"
        double          h;
    };
    std::vector<Row> rows;
    if (!m.path.empty())
        rows.push_back({nullptr, rowH});
    for (auto& i : node->children) // drop duplicate or trailing separators, like GTK
        if (!i.separator || (!rows.empty() && rows.back().item && !rows.back().item->separator))
            rows.push_back({&i, i.separator ? sepH : rowH});
    while (!rows.empty() && rows.back().item && rows.back().item->separator)
        rows.pop_back();

    double menuW = 200;
    for (auto& r : rows)
        if (r.item)
            menuW = std::max(menuW, measure(r.item->label).first + gutter * 3.0);
    menuW = std::min({menuW, 420.0, width - 16.0});

    // Long menus can be scrolled.
    const double maxH = std::max(rowH * 3, (above ? atY : height - atY) - 8 - pad * 2);
    m.scroll          = std::clamp(m.scroll, 0, std::max(0, (int)rows.size() - 1));
    double total = 0;
    for (auto& r : rows)
        total += r.h;
    if (total <= maxH)
        m.scroll = 0;
    double shown = 0;
    size_t end   = m.scroll;
    while (end < rows.size() && shown + rows[end].h <= maxH)
        shown += rows[end++].h;

    const double menuH = shown + pad * 2;
    const double x     = std::clamp(m.anchor - menuW / 2, 8.0, std::max(8.0, width - menuW - 8));
    const double top   = above ? atY - menuH : atY;
    const double r     = c.rounding >= 0 ? c.rounding : style.rounding;
    const bool   follow = c.followAccent && style.hasAccent;

    if (c.glass)
        paintGlass(cr, x, top, menuW, menuH, std::max<double>(r, 14), (c.glassTint & 0x00ffffff) | 0xb8000000);
    else {
        rounded(cr, x, top, menuW, menuH, r);
        color(cr, c.background | 0xf4000000); // the menu must stay readable
        cairo_fill_preserve(cr);
        color(cr, follow ? style.accent : c.accent);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }

    std::vector<Hit> hits;
    double           y = top + pad;
    for (size_t i = m.scroll; i < end; ++i) {
        const auto& row = rows[i];
        const auto* it  = row.item;
        if (it && it->separator) {
            color(cr, c.muted);
            cairo_rectangle(cr, x + 10, std::floor(y + row.h / 2), menuW - 20, 1);
            cairo_fill(cr);
            y += row.h;
            continue;
        }
        const bool enabled = !it || it->enabled;
        const int  id      = it ? it->id : -2;
        if (enabled && m.hover == id) {
            rounded(cr, x + 4, y, menuW - 8, row.h, std::min(r, 6.0));
            color(cr, follow ? style.accent : c.accent);
            cairo_fill(cr);
        }
        const uint32_t fg = enabled && m.hover == id ? c.onAccent : enabled ? c.foreground : c.muted;
        std::string    label = it ? it->label : "‹  Back";
        pango_layout_set_width(layout, (int)(menuW - gutter * 2 - 12) * PANGO_SCALE);
        const int th = measure(label).second;
        color(cr, fg);
        if (it && it->toggle == 1) { // checked mark
            cairo_arc(cr, x + 13, y + row.h / 2, 3.5, 0, 2 * M_PI);
            cairo_fill(cr);
        }
        cairo_move_to(cr, x + gutter, std::floor(y + (row.h - th) / 2));
        pango_cairo_show_layout(cr, layout);
        if (it && it->icon)
            paintIcon(cr, it->icon.get(), x + menuW - gutter - 4, y + 5, 16, fg, false);
        else if (it && it->submenu) {
            color(cr, fg);
            cairo_move_to(cr, x + menuW - 16, y + row.h / 2 - 4);
            cairo_rel_line_to(cr, 4, 4);
            cairo_rel_line_to(cr, -4, 4);
            cairo_stroke(cr);
        }
        if (enabled)
            hits.push_back({x, menuW, !it ? Action::MenuBack : it->submenu ? Action::MenuSub : Action::MenuEntry, std::to_string(id), y, row.h, it ? it->label : ""});
        y += row.h;
    }
    g_object_unref(layout);
    hits.push_back({x, menuW, Action::None, "", top, menuH});          // empty area of the menu
    hits.push_back({0, (double)width, Action::MenuClose, "", 0, (double)height}); // click outside
    return hits;
}
