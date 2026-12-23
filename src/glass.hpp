#pragma once
#include <algorithm>
#include <cairo/cairo.h>
#include <cmath>
#include <cstdint>
#include <vector>
#include <vector>

// Liquid glass look: thin tint, top sheen, bottom reflection and a light-catching rim.
// Hyprland blurs the background (layerrule = blur). Cairo cannot see what is behind the surface.
inline void glassPath(cairo_t* cr, double x, double y, double w, double h, double r) {
    r = std::max(0.0, std::min({r, w / 2, h / 2}));
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
}

inline void paintGlass(cairo_t* cr, double x, double y, double w, double h, double r, uint32_t tint) {
    auto white = [](cairo_pattern_t* p, double at, double a) { cairo_pattern_add_color_stop_rgba(p, at, 1, 1, 1, a); };
    cairo_save(cr);
    glassPath(cr, x, y, w, h, r);
    cairo_set_source_rgba(cr, ((tint >> 16) & 0xff) / 255.0, ((tint >> 8) & 0xff) / 255.0, (tint & 0xff) / 255.0, ((tint >> 24) & 0xff) / 255.0);
    cairo_fill_preserve(cr);

    // Soft sheen on top and a faint reflection at the bottom. Capped so large panels do not wash out.
    const double     band = std::min(h, 40.0);
    cairo_pattern_t* top  = cairo_pattern_create_linear(0, y, 0, y + band);
    white(top, 0, 0.17);
    white(top, 0.5, 0.04);
    white(top, 1, 0);
    cairo_set_source(cr, top);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(top);
    cairo_pattern_t* bottom = cairo_pattern_create_linear(0, y + h - band / 3, 0, y + h);
    white(bottom, 0, 0);
    white(bottom, 1, 0.09);
    cairo_set_source(cr, bottom);
    cairo_fill(cr);
    cairo_pattern_destroy(bottom);

    // Rim: bright top left, dim in the middle, bright again bottom right.
    cairo_pattern_t* rim = cairo_pattern_create_linear(x, y, x + std::min(w, h * 4), y + h);
    white(rim, 0, 0.60);
    white(rim, 0.45, 0.14);
    white(rim, 1, 0.34);
    glassPath(cr, x + 0.5, y + 0.5, w - 1, h - 1, r - 0.5);
    cairo_set_source(cr, rim);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_pattern_destroy(rim);
    cairo_restore(cr);
}

// Flowing border: colors travel around the edge, mixed with white to stay soft like glass.
// `shift` is in pixels and `level` (0..1) fades it in and out.
inline void paintFlowBorder(cairo_t* cr, double w, double h, double r, const std::vector<uint32_t>& colors, double shift, double level) {
    if (colors.empty() || level <= 0)
        return;
    cairo_save(cr);
    cairo_new_path(cr);
    glassPath(cr, 1, 1, w - 2, h - 2, r - 1);
    cairo_path_t* path = cairo_copy_path_flat(cr);
    cairo_new_path(cr);

    struct Seg {
        double x0, y0, x1, y1, at;
    };
    std::vector<Seg> segs;
    double           sx = 0, sy = 0, x = 0, y = 0, total = 0;
    auto             add = [&](double nx, double ny) { // split long lines into short segments
        const double len = std::hypot(nx - x, ny - y);
        const int    n   = std::max(1, (int)std::ceil(len / 8));
        for (int i = 0; i < n && len > 0; ++i) {
            segs.push_back({x + (nx - x) * i / n, y + (ny - y) * i / n, x + (nx - x) * (i + 1) / n, y + (ny - y) * (i + 1) / n, total});
            total += len / n;
        }
        x = nx;
        y = ny;
    };
    for (int i = 0; i < path->num_data; i += path->data[i].header.length) {
        const cairo_path_data_t* d = &path->data[i];
        if (d->header.type == CAIRO_PATH_MOVE_TO) {
            sx = x = d[1].point.x;
            sy = y = d[1].point.y;
        } else if (d->header.type == CAIRO_PATH_LINE_TO)
            add(d[1].point.x, d[1].point.y);
        else if (d->header.type == CAIRO_PATH_CLOSE_PATH)
            add(sx, sy);
    }
    cairo_path_destroy(path);

    // A whole number of color cycles, so the loop has no visible seam.
    const double cycle = total / std::max(1.0, std::round(total / 800));
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    // Paint the colors as a wide band, then cut it with a single stroke for smooth edges.
    cairo_push_group(cr);
    cairo_push_group(cr);
    for (auto& s : segs) {
        const double pos = std::fmod(std::fmod(s.at - shift, cycle) + cycle, cycle) / cycle * colors.size();
        const size_t a   = (size_t)pos % colors.size(), b = (a + 1) % colors.size();
        const double t   = pos - std::floor(pos);
        auto         mix = [&](int bit) {
            const double v = (((colors[a] >> bit) & 0xff) * (1 - t) + ((colors[b] >> bit) & 0xff) * t) / 255.0;
            return v + (1 - v) * 0.30;
        };
        cairo_set_source_rgb(cr, mix(16), mix(8), mix(0));
        cairo_set_line_width(cr, 6);
        cairo_move_to(cr, s.x0, s.y0);
        cairo_line_to(cr, s.x1, s.y1);
        cairo_stroke(cr);
    }
    cairo_pop_group_to_source(cr);
    glassPath(cr, 1, 1, w - 2, h - 2, r - 1);
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, 0.85 * level);
    cairo_restore(cr);
}
