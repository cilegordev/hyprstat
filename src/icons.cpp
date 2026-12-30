#include "bar.hpp"
#include <cmath>

// Built-in icons, used when the icon theme lacks them. Drawn in a 16x16 box.
void drawFallbackIcon(cairo_t* cr, const std::string& kind, double x, double y, double size, int level) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, size / 16, size / 16);
    cairo_set_line_width(cr, 1.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    auto line = [&](double a, double b, double c, double d) {
        cairo_move_to(cr, a, b);
        cairo_line_to(cr, c, d);
        cairo_stroke(cr);
    };
    auto rect = [&](double a, double b, double w, double h, bool fill) {
        cairo_rectangle(cr, a, b, w, h);
        fill ? cairo_fill(cr) : cairo_stroke(cr);
    };
    if (kind == "cpu") {
        rect(4, 4, 8, 8, false);
        rect(6.5, 6.5, 3, 3, true);
        for (double p : {6.0, 10.0}) {
            line(p, 1.5, p, 3.5);
            line(p, 12.5, p, 14.5);
            line(1.5, p, 3.5, p);
            line(12.5, p, 14.5, p);
        }
    } else if (kind == "memory") {
        rect(1.5, 4.5, 13, 6, false);
        for (double p : {4.0, 7.0, 10.0})
            rect(p, 6.5, 2, 2, true);
        for (double p : {4.0, 8.0, 12.0})
            line(p, 11, p, 12.5);
    } else if (kind == "volume" || kind == "volume_muted") {
        cairo_move_to(cr, 1.5, 6);
        cairo_line_to(cr, 4.5, 6);
        cairo_line_to(cr, 8, 3);
        cairo_line_to(cr, 8, 13);
        cairo_line_to(cr, 4.5, 10);
        cairo_line_to(cr, 1.5, 10);
        cairo_close_path(cr);
        cairo_fill(cr);
        if (kind == "volume_muted") {
            line(10, 6, 14, 10);
            line(14, 6, 10, 10);
        } else
            for (double r : {3.0, 6.0}) {
                cairo_arc(cr, 8, 8, r, -0.8, 0.8);
                cairo_stroke(cr);
            }
    } else if (kind == "microphone" || kind == "microphone_muted") {
        cairo_new_sub_path(cr);
        cairo_arc(cr, 8, 4.5, 2.5, M_PI, 2 * M_PI);
        cairo_arc(cr, 8, 7.5, 2.5, 0, M_PI);
        cairo_close_path(cr);
        cairo_fill(cr);
        cairo_arc(cr, 8, 7.5, 5, 0, M_PI);
        cairo_stroke(cr);
        line(8, 12.5, 8, 14.5);
        line(5.5, 14.5, 10.5, 14.5);
        if (kind == "microphone_muted")
            line(2, 2, 14, 14);
    } else if (kind == "net_usb") { // USB trident
        line(8, 3, 8, 13);
        line(6, 5, 8, 2);
        line(10, 5, 8, 2);
        line(8, 11, 4, 8.5);
        line(4, 8.5, 4, 6.5);
        line(8, 9, 12, 7);
        line(12, 7, 12, 5);
        cairo_arc(cr, 8, 13.5, 1.6, 0, 2 * M_PI);
        cairo_fill(cr);
        cairo_arc(cr, 4, 5.8, 1.3, 0, 2 * M_PI);
        cairo_fill(cr);
        cairo_rectangle(cr, 10.8, 3, 2.4, 2.4);
        cairo_fill(cr);
    } else if (kind == "net_ethernet" || kind == "net_offline") { // three network boxes
        cairo_rectangle(cr, 5.5, 1.5, 5, 4);
        cairo_rectangle(cr, 1, 10.5, 5, 4);
        cairo_rectangle(cr, 10, 10.5, 5, 4);
        cairo_stroke(cr);
        line(8, 5.5, 8, 8);
        line(3.5, 8, 12.5, 8);
        line(3.5, 8, 3.5, 10.5);
        line(12.5, 8, 12.5, 10.5);
        if (kind == "net_offline")
            line(1.5, 1.5, 14.5, 14.5);
    } else if (kind == "wifi" || kind == "wifi_off") { // level 0..4 = number of lit arcs
        double cr_, cg, cb, ca = 1;
        cairo_pattern_get_rgba(cairo_get_source(cr), &cr_, &cg, &cb, &ca);
        auto shade = [&](bool on) { cairo_set_source_rgba(cr, cr_, cg, cb, on ? ca : ca * 0.3); };
        shade(level >= 1);
        cairo_arc(cr, 8, 13, 1.6, 0, 2 * M_PI);
        cairo_fill(cr);
        for (int i = 2; i <= 4; ++i) {
            shade(level >= i);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8, 13, (i - 1) * 3.6, -2.36, -0.78);
            cairo_stroke(cr);
        }
        shade(true);
        if (kind == "wifi_off")
            line(2, 2, 14, 14);
    } else if (kind == "battery") {
        rect(1.5, 4.5, 11, 7, false);
        rect(13.5, 6.5, 1.5, 3, true);
        rect(3, 6, 8.0 * level / 100, 4, true);
    } else if (kind == "power" || kind == "battery_charging") { // lightning bolt
        cairo_move_to(cr, 9.5, 1);
        cairo_line_to(cr, 3.5, 9);
        cairo_line_to(cr, 7.5, 9);
        cairo_line_to(cr, 6.5, 15);
        cairo_line_to(cr, 12.5, 7);
        cairo_line_to(cr, 8.5, 7);
        cairo_close_path(cr);
        cairo_fill(cr);
    } else { // bell
        cairo_move_to(cr, 2.5, 11.5);
        cairo_curve_to(cr, 5, 9, 2.5, 2.5, 8, 2.5);
        cairo_curve_to(cr, 13.5, 2.5, 11, 9, 13.5, 11.5);
        cairo_close_path(cr);
        cairo_stroke(cr);
        cairo_arc(cr, 8, 13.5, 1.4, 0, M_PI);
        cairo_fill(cr);
        if (kind == "notification_silent")
            line(2, 2, 14, 14);
    }
    cairo_restore(cr);
}
