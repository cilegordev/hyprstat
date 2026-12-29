#pragma once
#include "bar.hpp"

struct MenuState {
    std::string      key;       // tray item that owns the menu, empty when closed
    MenuItem         root;
    std::vector<std::string> path; // labels of open submenus (ids change when the menu is rebuilt)
    double           anchor = 0; // x of the tray icon (output coordinates)
    int              scroll = 0, hover = -1;
    bool             audio = false; // audio panel, not a tray menu
    bool             light = false; // brightness panel
    bool             wifi = false, hidden = false, reveal = false; // Wi-Fi panel
    std::string      input;                                        // text being typed
};

struct AudioView {
    int  volume, mic; // -1 = not available
    bool muted, micMuted, mixer;
    std::function<Icon(const std::string& kind, int level, bool& symbolic, std::array<double, 4>& ink)> icon;
};
std::vector<Hit> drawWifiPanel(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, MenuState& m,
                               const Wifi& w, double atY, bool above);
std::vector<Hit> drawAudioPanel(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, const MenuState& m,
                                const AudioView& a, double atY, bool above);

// Brightness panel: low/medium/high icon, slider and percentage.
std::vector<Hit> drawBrightnessPanel(cairo_t* cr, int width, const Config& c, const HyprStyle& style, const MenuState& m, int percent,
                                     const AudioView& icons, double atY, bool above);

// Draw the menu on a monitor-sized surface. atY = the menu edge attached to the bar.
std::vector<Hit> drawMenu(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style, MenuState& m,
                          double atY, bool above);
