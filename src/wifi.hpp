#pragma once
#include <map>
#include <string>
#include <systemd/sd-bus.h>
#include <vector>

struct WifiNetwork {
    std::string path, name, type, known; // type is open, psk or 8021x. known is the KnownNetwork path.
    int         level     = 0;           // 1..4
    bool        connected = false;
};

// iwd (net.connman.iwd) client on the system bus, including the password agent.
class Wifi {
  public:
    ~Wifi();
    void start();
    int  fd() const { return m_bus ? sd_bus_get_fd(m_bus) : -1; }
    bool process(); // true = something changed
    void scan();
    void setPowered(bool on);
    void connect(const WifiNetwork& n);
    void connectHidden(const std::string& ssid);
    void disconnect();
    void forget(const WifiNetwork& n);
    void answer(const std::string& passphrase); // answer to a password request
    void cancelPassword();

    bool                     available = false, powered = false, scanning = false;
    std::string              state;     // connected | connecting | disconnected | ...
    std::string              connected; // connected SSID
    int                      level = 0;
    std::vector<WifiNetwork> networks;
    std::string              asking;  // SSID asking for a password, empty when none
    std::string              message; // last error message

    // ---- used by sd-bus callbacks ----
    bool                               stale = true, changed = false, registerAgent = true;
    sd_bus_message*                    pending = nullptr; // unanswered RequestPassphrase
    std::map<std::string, std::string> names;             // network path to SSID

  private:
    void         refresh();
    void         call(const std::string& path, const char* iface, const char* method);
    sd_bus*      m_bus = nullptr;
    sd_bus_slot* m_agent = nullptr;
    std::string  m_device; // path device/station
};
