#pragma once
#include "bar.hpp"
#include <chrono>
#include <deque>
#include <systemd/sd-bus.h>

struct Notification {
    uint32_t                              id = 0;
    std::string                           summary, body;
    bool                                  critical = false, timed = true;
    std::chrono::steady_clock::time_point expires;
};

// org.freedesktop.Notifications server: popups and sound.
// Silent mode hides both, except the popups of critical notifications.
class Notifications {
  public:
    ~Notifications();
    void start();
    int  fd() const { return m_bus ? sd_bus_get_fd(m_bus) : -1; }
    bool process();                              // true = the popup list changed
    bool expire();                               // called every second
    void close(uint32_t id, uint32_t reason);    // 1 expired, 2 clicked, 3 requested by the application
    void toggleSilent();
    bool silent() const { return m_silent; }
    bool add(Notification n, uint32_t replaces, bool quiet); // false = hidden by silent mode
    void closed(uint32_t id, uint32_t reason);              // emits NotificationClosed

    std::deque<Notification> list;
    bool                     changed = false;
    uint32_t                 nextId  = 1;

  private:
    sd_bus*      m_bus    = nullptr;
    sd_bus_slot* m_vtable = nullptr;
    bool         m_silent = false;
    std::chrono::steady_clock::time_point m_lastSound{};
};

// Popup surface size and drawing (one Hit per popup, arg = id).
std::pair<int, int> popupSize(const Config& c, const std::deque<Notification>& list);
std::vector<Hit>    drawPopups(cairo_t* cr, int width, int height, const Config& c, const HyprStyle& style,
                               const std::deque<Notification>& list);
