#pragma once
#include <algorithm>
#include <cairo/cairo.h>
#include <cmath>
#include <cstdint>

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
