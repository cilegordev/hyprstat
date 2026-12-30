#pragma once
#include "config.hpp"
#include "hypr.hpp"
#include "system.hpp"
#include "tray.hpp"
#include "wifi.hpp"
#include <cairo/cairo.h>
#include <array>
#include <functional>

enum class Action { None, Workspace, Special, Layout, Volume, Brightness, Clock, Tray, MenuEntry, MenuSub, MenuBack, MenuClose, Notification, AudioSlider, AudioMute, AudioMixer,
                    BatteryPanel, BrightnessSlider, Wifi, WifiPower, WifiNetwork, WifiForget, WifiHidden, WifiSubmit, WifiCancel, WifiReveal,
                    RecPause, RecStop };
struct Hit {
    double      x = 0, w = 0;
    Action      action = Action::None;
    std::string arg;
    double      y = 0, h = 1e9;
    std::string label;
};
struct BarData {
    const Config&     config;
    const HyprState&  hypr;
    const SystemInfo& sys;
    int               volume;
    bool              muted, clockAlt;
    const std::map<std::string, TrayItem>& tray;
    bool silent;
    const ::Wifi& wifi;
    // Theme icon for a module. Null means use the built-in drawing.
    std::function<Icon(const std::string& kind, int level, bool& symbolic, std::array<double, 4>& ink)> icon;
    // Application icon for a window class, null when not found.
    std::function<Icon(const std::string& windowClass)> appIcon;
    double glow = 0, glowShift = 0; // flowing border: strength 0..1 and pixel offset
};

// ink != nullptr: scale the icon so its visible part (the ink box, 4 values) fills `size`, then center it.
void paintIcon(cairo_t* cr, cairo_surface_t* icon, double x, double y, double size, uint32_t tint, bool symbolic, const double* ink = nullptr);
void drawFallbackIcon(cairo_t* cr, const std::string& kind, double x, double y, double size, int level);
std::string      clockText(const Config& c, bool alt);
// Draw one bar (logical coordinates) and return its click areas.
std::vector<Hit> drawBar(cairo_t* cr, int width, int height, const std::string& output, const BarData& data);
