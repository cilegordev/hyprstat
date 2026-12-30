#pragma once
#include <string>

struct SystemInfo {
    int         cpu = 0, memory = 0;
    int         battery = -1, brightness = -1; // -1 = not available, module is hidden
    bool        charging = false, wireless = false, tether = false; // tether is internet from a phone over USB
    std::string iface;                                             // empty when there is no default route

    bool operator==(const SystemInfo&) const = default;
};

class System {
  public:
    ~System();
    void       update();
    void       updateBrightness();
    void       changeBrightness(int deltaPercent);
    void       setBrightness(int percent);
    SystemInfo info;

  private:
    unsigned long long m_total = 0, m_idle = 0;
    std::string        m_backlight;
    struct sd_bus*     m_bus = nullptr;
};
