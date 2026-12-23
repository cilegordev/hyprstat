#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <vector>

struct Workspace {
    int         id = 0, windows = 0;
    std::string name, monitor, lastTitle;
    bool        fullscreen = false;
    std::string lastClass, lastWindow; // used for the icon next to the title
};
struct Monitor {
    std::string name, specialName;
    int         activeId = 0;
    bool        focused = false;
};
// Style read from the running Hyprland config.
struct HyprStyle {
    bool     hasAccent = false;
    uint32_t accent = 0, accent2 = 0;
    std::vector<uint32_t> borderColors; // every col.active_border color
    int      rounding = 0, gapTop = 8, gapRight = 8, gapBottom = 8, gapLeft = 8;
};
struct HyprState {
    std::vector<Workspace> workspaces;
    std::vector<Monitor>   monitors;
    std::set<int>          urgentWorkspaces;
    std::string            submap, layout, keyboard;
    HyprStyle              style;
};

class Hypr {
  public:
    bool        connect(); // needs $HYPRLAND_INSTANCE_SIGNATURE
    int         eventFd() const { return m_eventFd; }
    // Read available events. false = socket closed (Hyprland exited).
    bool        readEvents(bool& stateDirty, bool& configReloaded);
    void        refresh();
    void        refreshStyle();
    std::string request(const std::string& cmd) const;
    void        dispatch(const std::string& args, const std::string& monitor = "") const;

    HyprState   state;

  private:
    void                  handleEvent(const std::string& name, const std::string& data, bool& dirty, bool& reloaded);
    std::string           m_dir, m_buffer;
    std::set<std::string> m_urgent; // window addresses "0x..."
    int                   m_eventFd = -1;
};
