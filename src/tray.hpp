#pragma once
#include <cairo/cairo.h>
#include <map>
#include <memory>
#include <string>
#include <systemd/sd-bus.h>
#include <vector>

using Icon = std::shared_ptr<cairo_surface_t>;

// Bounding box of the visible (alpha) part of an icon surface: x0,y0,x1,y1 in surface pixels. false = empty.
bool surfaceInk(cairo_surface_t* s, double out[4]);

struct MenuItem {
    int                   id = 0;
    std::string           label;
    bool                  enabled = true, separator = false, submenu = false;
    int                   toggle = -1; // -1 not a toggle, 0 off, 1 on
    Icon                  icon;
    std::vector<MenuItem> children;
};

struct TrayItem {
    std::string   bus, path, menuPath, title;
    bool          itemIsMenu = false, passive = false, symbolic = false, stale = true;
    Icon          icon;
    sd_bus_slot*  signals = nullptr;
    sd_bus_slot*  menuSignals = nullptr;
};

// StatusNotifierWatcher + host, plus a com.canonical.dbusmenu client.
class Tray {
  public:
    ~Tray();
    void start(const std::string& iconTheme);
    int  fd() const { return m_bus ? sd_bus_get_fd(m_bus) : -1; }
    // Process all DBus messages. true = an icon or menu changed.
    bool process();
    bool takeMenuChanged();
    Icon findIcon(const std::string& name, const std::string& extraPath) const;
    void setTheme(const std::string& theme) { m_theme = theme; }
    bool loadMenu(const std::string& key, MenuItem& root, bool opening);
    void menuClicked(const std::string& key, int id);
    void call(const std::string& key, const char* method); // Activate / SecondaryActivate

    std::map<std::string, TrayItem> items; // key = bus + path

    // ---- used by sd-bus callbacks ----
    void add(const char* sender, const char* service);
    void removeBus(const std::string& bus);
    bool changed = false, menuChanged = false;

  private:
    void         refresh(TrayItem& it);
    sd_bus*      m_bus = nullptr;
    sd_bus_slot* m_vtable = nullptr;
    std::string  m_theme;
};
