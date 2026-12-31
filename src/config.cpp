#include "config.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <hyprlang.hpp>
#include <sstream>

static const std::pair<const char*, const char*> FORMATS[] = {
    {"clock", "%H:%M %Z"},            {"clock_alt", "%H:%M:%S %A, %-d %B %Y"}, // %Z = time zone, click the clock for the long form
    {"cpu", "{percent}%"},        {"memory", "{percent}%"},
    {"volume", "{percent}%"},     {"volume_muted", "mute"},
    {"brightness", "LCD {percent}%"},
    {"battery", "{percent}%"},    {"battery_charging", "{percent}%"},
    {"layout", "{layout}"},        {"submap", "{name}"},
};

// {level} is the battery percentage rounded to 10. See main.cpp for {cpu}, {volume} and {signal}.
// Icons come from your theme, with built-in drawings as the fallback.
static const std::pair<const char*, const char*> ICONS[] = {
    {"cpu", "indicator-cpufreq{cpu},cpu-symbolic"}, // {cpu}: "", -25, -50, -75, -100 depending on load
    {"memory", "ram-symbolic,memory-symbolic"},
    {"volume", "audio-volume-{volume}-symbolic,audio-volume-high-symbolic"}, // {volume}: low | medium | high
    {"volume_muted", "audio-volume-muted-symbolic"},
    {"battery", "battery-level-{level}-symbolic"},
    {"battery_charging", "battery-level-{level}-charging-symbolic"},
    {"power", "ac-adapter-symbolic"},
    {"net_ethernet", "network-wired-symbolic"},
    {"net_usb", "network-usb-symbolic"},
    {"net_offline", "network-offline-symbolic,network-wired-disconnected-symbolic"},
    {"wifi", "network-wireless-signal-{signal}-symbolic"},
    {"wifi_off", "network-wireless-disabled-symbolic,network-wireless-offline-symbolic"},
    {"microphone", "audio-input-microphone-symbolic"},
    {"brightness_low", "display-brightness-low-symbolic,brightness-low-symbolic"},
    {"brightness_medium", "display-brightness-medium-symbolic,brightness-medium-symbolic"},
    {"brightness_high", "display-brightness-high-symbolic,brightness-high-symbolic"},
    {"microphone_muted", "microphone-sensitivity-muted-symbolic,microphone-disabled-symbolic"},
    {"notification", "notification-symbolic,preferences-system-notifications-symbolic"},
    {"notification_silent", "notification-disabled-symbolic,notifications-disabled-symbolic"},
};

static std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream        ss(s);
    for (std::string item; std::getline(ss, item, ',');) {
        const auto a = item.find_first_not_of(" \t");
        if (a != std::string::npos)
            out.push_back(item.substr(a, item.find_last_not_of(" \t") - a + 1));
    }
    return out;
}

std::string Config::defaultPath() {
    const char* xdg  = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    const std::string base = xdg && *xdg ? xdg : std::string(home ? home : ".") + "/.config";
    return base + "/hypr/hyprstat.conf";
}

Config Config::load(const std::string& path) {
    Config c;
    for (auto& [k, v] : FORMATS)
        c.format[k] = v;
    for (auto& [k, v] : ICONS)
        c.icons[k] = v;
    c.left   = split("workspaces,submap,title");
    c.center = split("clock");
    c.right  = split("cpu,memory,tray,wifi,battery,volume,notification");

    if (!std::filesystem::exists(path))
        return c;

    Hyprlang::SConfigOptions opts;
    opts.throwAllErrors = true;
    Hyprlang::CConfig cfg(path.c_str(), opts);

    auto addI = [&](const char* n, int64_t v) { cfg.addConfigValue(n, Hyprlang::INT{v}); };
    auto addS = [&](const std::string& n, const std::string& v) { cfg.addConfigValue(n.c_str(), Hyprlang::STRING{v.c_str()}); };

    addI("bar:height", c.height);
    addS("bar:position", "top");
    addI("bar:margin", c.margin);
    addI("bar:rounding", c.rounding);
    addI("bar:padding", c.padding);
    addI("bar:icon_size", c.iconSize);
    addI("bar:interval", c.interval);
    addI("bar:persistent_workspaces", c.persistentWorkspaces);
    addI("bar:follow_accent", 1);
    addI("bar:glass", 1);
    addI("bar:hover_border", 1);
    addS("bar:font", c.font);
    addS("tray:icon_theme", "");
    addS("audio:mixer", c.mixer);
    addS("modules:left", "workspaces,submap,title");
    addS("modules:center", "clock");
    addS("modules:right", "cpu,memory,tray,wifi,battery,volume,notification");

    const std::pair<const char*, uint32_t*> colors[] = {
        {"color:background", &c.background}, {"color:foreground", &c.foreground}, {"color:muted", &c.muted},
        {"color:accent", &c.accent},         {"color:accent2", &c.accent2},       {"color:urgent", &c.urgent},
        {"color:on_accent", &c.onAccent}, {"color:glass", &c.glassTint}};
    for (auto& [name, ptr] : colors)
        addI(name, *ptr);
    for (auto& [k, v] : FORMATS)
        addS(std::string("format:") + k, v);

    for (auto& [k, v] : ICONS)
        addS(std::string("icon:") + k, v);

    cfg.commence();
    const auto result = cfg.parse();
    if (result.error)
        fprintf(stderr, "hyprstat: error config:\n%s\n", result.getError());

    auto getI = [&](const char* n) { return std::any_cast<Hyprlang::INT>(cfg.getConfigValue(n)); };
    auto getS = [&](const std::string& n) { return std::string(std::any_cast<Hyprlang::STRING>(cfg.getConfigValue(n.c_str()))); };
    auto clamp = [](int64_t v, int lo, int hi) { return (int)(v < lo ? lo : v > hi ? hi : v); };

    c.height               = clamp(getI("bar:height"), 16, 200);
    c.bottom               = getS("bar:position") == "bottom";
    c.margin               = clamp(getI("bar:margin"), -1, 200);
    c.rounding             = clamp(getI("bar:rounding"), -1, 100);
    c.padding              = clamp(getI("bar:padding"), 0, 100);
    c.iconSize             = clamp(getI("bar:icon_size"), 10, 48);
    c.interval             = clamp(getI("bar:interval"), 1, 60);
    c.persistentWorkspaces = clamp(getI("bar:persistent_workspaces"), 0, 20);
    c.followAccent         = getI("bar:follow_accent");
    c.glass                = getI("bar:glass");
    c.hoverBorder          = getI("bar:hover_border");
    c.font                 = getS("bar:font");
    c.iconTheme            = getS("tray:icon_theme");
    c.mixer                = getS("audio:mixer");
    c.left                 = split(getS("modules:left"));
    c.center               = split(getS("modules:center"));
    c.right                = split(getS("modules:right"));
    for (auto& [name, ptr] : colors)
        *ptr = (uint32_t)getI(name);
    for (auto& [k, v] : FORMATS)
        c.format[k] = getS(std::string("format:") + k);
    for (auto& [k, v] : ICONS)
        c.icons[k] = getS(std::string("icon:") + k);
    return c;
}
