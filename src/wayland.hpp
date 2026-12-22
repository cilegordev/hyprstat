#pragma once
#include "bar.hpp"
#include <functional>
#include <memory>
#include <wayland-client.h>
#include <wayland-cursor.h>

struct Buffer {
    wl_buffer*       buffer  = nullptr;
    cairo_surface_t* surface = nullptr;
    void*            data    = nullptr;
    size_t           size    = 0;
    int              w = 0, h = 0;
    bool             busy = false;
    void             destroy();
};

class Wayland;
struct Output {
    Wayland*                     owner   = nullptr;
    wl_output*                   output  = nullptr;
    uint32_t                     global  = 0;
    std::string                  name;
    int                          intScale = 1;
    uint32_t                     fracScale = 0; // units of 1/120, 0 = none
    wl_surface*                  surface = nullptr;
    struct zwlr_layer_surface_v1*  layer = nullptr;
    struct wp_viewport*            viewport = nullptr;
    struct wp_fractional_scale_v1* fractional = nullptr;
    int                          width = 0, height = 0;
    bool                         configured = false, dirty = false, isMenu = false, isPopup = false, wantKeys = false;
    Buffer                       buffers[2];
    std::vector<Hit>             hits;
};

// Bar size and position after merging with the Hyprland style.
struct Geometry {
    int  height, top, right, bottom, left;
    bool atBottom;
    bool operator==(const Geometry&) const = default;
};

class Wayland {
  public:
    ~Wayland();
    bool connect();
    void setGeometry(const Geometry& g); // recreates surfaces when changed
    void toggleVisible();
    void redraw();
    void openMenu(const std::string& output, bool keys = false); // monitor-sized overlay surface
    void closeMenu();
    void showPopups(const std::string& output, int width, int height); // height 0 = close
    std::unique_ptr<Output> popup;
    int                     popupW = 0, popupH = 0;
    std::function<std::vector<Hit>(cairo_t*, int, int)> drawPopup;

    std::function<std::vector<Hit>(cairo_t*, int, int, const std::string&)> draw;
    std::function<std::vector<Hit>(cairo_t*, int, int)>                         drawMenu;
    std::function<void(const std::string& output, const Hit&, uint32_t button)> click;
    std::function<void(const Hit&)>                                             hover;
    std::function<void(const Hit&, double x)>                                   drag; // left button held
    Hit                                                                         dragging;
    std::function<void(uint32_t sym, const std::string& utf8, bool ctrl)>       key;
    wl_keyboard*                                                                keyboard = nullptr;
    struct xkb_context*                                                         xkb = nullptr;
    struct xkb_keymap*                                                          keymap = nullptr;
    struct xkb_state*                                                           xkbState = nullptr;
    std::function<void()>                                                       menuClosed;
    std::unique_ptr<Output>                                                     menu;
    std::function<void(const std::string& output, const Hit&, int step)>        scroll;

    wl_display* display = nullptr;

    // ---- used by listener callbacks ----
    void   createSurface(Output& o);
    void   destroySurface(Output& o);
    void   render(Output& o);
    Hit    hitAt(Output* o, double x, double y) const;

    wl_compositor*                              compositor = nullptr;
    wl_shm*                                     shm = nullptr;
    wl_seat*                                    seat = nullptr;
    wl_pointer*                                 pointer = nullptr;
    struct zwlr_layer_shell_v1*                 layerShell = nullptr;
    struct wp_viewporter*                       viewporter = nullptr;
    struct wp_fractional_scale_manager_v1*      fractionalManager = nullptr;
    struct hyprland_global_shortcuts_manager_v1* shortcuts = nullptr;
    struct hyprland_global_shortcut_v1*         toggleShortcut = nullptr;
    std::vector<std::unique_ptr<Output>>        outputs;
    Geometry                                    geometry{32, 8, 8, 0, 8, false};
    bool                                        hasGeometry = false, visible = true;

    wl_cursor_theme* cursorTheme = nullptr;
    wl_surface*      cursorSurface = nullptr;
    Output*          hovered = nullptr;
    double           px = 0, py = 0, scrollAccum = 0;
};
