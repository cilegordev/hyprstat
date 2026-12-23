#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// All colors are 0xAARRGGBB (same as Hyprland/hyprlang).
struct Config {
    int      height = 32;
    bool     bottom = false;
    int      margin = -1;            // -1 = follow general:gaps_out
    int      rounding = -1;          // -1 = follow decoration:rounding
    int      padding = 10;
    int      iconSize = 18;          // size of the icon's visible part (px)
    int      interval = 2;           // seconds, refresh interval for cpu/memory/battery
    int      persistentWorkspaces = 5;
    bool     followAccent = true;    // follow general:col.active_border
    bool     glass        = true;       // liquid glass theme
    uint32_t glassTint    = 0x66101722; // bar glass color, menus use a denser version
    bool     hoverBorder  = true;       // flowing border while the pointer is over the bar
    std::string font = "DejaVu Sans 10";

    uint32_t background = 0xe6151a21, foreground = 0xffe6e9ef, muted = 0xff6b7385;
    uint32_t accent = 0xff33ccff, accent2 = 0xff00ff99, urgent = 0xffff5f6d, onAccent = 0xff0d1117;

    std::string mixer = "pavucontrol"; // command for the "Audio mixer…" button
    std::string iconTheme; // tray icon theme, empty follows gtk-icon-theme-name

    std::vector<std::string>           left, center, right;
    std::map<std::string, std::string> format;
    std::map<std::string, std::string> icons; // theme icon names per module, comma separated

    static std::string defaultPath();
    static Config      load(const std::string& path); // on error: use defaults and report to stderr
};
