#include "system.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <systemd/sd-bus.h>

namespace fs = std::filesystem;

static std::string readLine(const fs::path& p) {
    std::ifstream f(p);
    std::string   s;
    std::getline(f, s);
    return s;
}
static long readLong(const fs::path& p) {
    const auto s = readLine(p);
    return s.empty() ? -1 : strtol(s.c_str(), nullptr, 10);
}

System::~System() {
    sd_bus_flush_close_unref(m_bus);
}

void System::update() {
    { // CPU: delta of /proc/stat
        std::ifstream      f("/proc/stat");
        std::string        tag;
        unsigned long long v[8]{}, total = 0;
        f >> tag;
        for (auto& x : v) {
            f >> x;
            total += x;
        }
        const auto idle = v[3] + v[4];
        if (total > m_total && m_total)
            info.cpu = std::clamp<int>(100 - 100 * (long long)(idle - m_idle) / (long long)(total - m_total), 0, 100);
        m_total = total;
        m_idle  = idle;
    }
    { // Memory
        std::ifstream f("/proc/meminfo");
        std::string   key, unit;
        long          val, total = 0, avail = 0;
        while (f >> key >> val) {
            std::getline(f, unit);
            if (key == "MemTotal:")
                total = val;
            else if (key == "MemAvailable:")
                avail = val;
        }
        if (total)
            info.memory = 100 * (total - avail) / total;
    }
    std::error_code ec;
    { // Battery (average of all system batteries)
        int sum = 0, count = 0;
        info.charging = false;
        const char* supplyDir = getenv("HYPRSTAT_POWER_SUPPLY"); // for testing
        for (auto& e : fs::directory_iterator(supplyDir ? supplyDir : "/sys/class/power_supply", ec)) {
            if (readLine(e.path() / "type") != "Battery" || readLine(e.path() / "scope") == "Device")
                continue;
            const long cap = readLong(e.path() / "capacity");
            if (cap < 0)
                continue;
            sum += cap;
            count++;
            // "Full"/"Not charging" = still plugged in, show the charging icon
            const auto status = readLine(e.path() / "status");
            info.charging |= status == "Charging" || status == "Full" || status == "Not charging";
        }
        info.battery = count ? sum / count : -1;
    }
    updateBrightness();
}

void System::updateBrightness() {
    std::error_code ec;
    if (m_backlight.empty())
        for (auto& e : fs::directory_iterator("/sys/class/backlight", ec)) {
            m_backlight = e.path().filename();
            break;
        }
    info.brightness = -1;
    if (m_backlight.empty())
        return;
    const fs::path dir = "/sys/class/backlight/" + m_backlight;
    const long     cur = readLong(dir / "brightness"), max = readLong(dir / "max_brightness");
    if (cur >= 0 && max > 0)
        info.brightness = (cur * 100 + max / 2) / max;
}

void System::changeBrightness(int delta) {
    updateBrightness();
    if (info.brightness >= 0)
        setBrightness(info.brightness + delta);
}

void System::setBrightness(int percent) {
    if (m_backlight.empty())
        return;
    const long max = readLong("/sys/class/backlight/" + m_backlight + "/max_brightness");
    if (max <= 0)
        return;
    const int      pct = std::clamp(percent, 1, 100); // never turn the screen completely black
    const uint32_t raw = std::max(1L, max * pct / 100);
    if (!m_bus && sd_bus_open_system(&m_bus) < 0)
        return;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    if (sd_bus_call_method(m_bus, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto", "org.freedesktop.login1.Session",
                           "SetBrightness", &err, nullptr, "ssu", "backlight", m_backlight.c_str(), raw) < 0)
        fprintf(stderr, "hyprstat: SetBrightness failed: %s\n", err.message ? err.message : "?");
    sd_bus_error_free(&err);
    updateBrightness();
}
