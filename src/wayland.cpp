#include "wayland.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#define namespace namespace_ // "namespace" is a C++ keyword
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "fractional-scale-v1-client-protocol.h"
#include "hyprland-global-shortcuts-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

void Buffer::destroy() {
    if (buffer)
        wl_buffer_destroy(buffer);
    if (surface)
        cairo_surface_destroy(surface);
    if (data)
        munmap(data, size);
    *this = Buffer{};
}

static const wl_buffer_listener bufferListener = {[](void* d, wl_buffer*) { ((Buffer*)d)->busy = false; }};

static bool allocate(Buffer& b, wl_shm* shm, int w, int h) {
    b.destroy();
    const int    stride = w * 4;
    const size_t size   = (size_t)stride * h;
    const int    fd     = memfd_create("hyprstat", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) {
        if (fd >= 0)
            close(fd);
        return false;
    }
    void* data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    wl_shm_pool* pool = wl_shm_create_pool(shm, fd, size);
    b.buffer          = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    b.surface = cairo_image_surface_create_for_data((unsigned char*)data, CAIRO_FORMAT_ARGB32, w, h, stride);
    b.data    = data;
    b.size    = size;
    b.w       = w;
    b.h       = h;
    wl_buffer_add_listener(b.buffer, &bufferListener, &b);
    return true;
}

void Wayland::render(Output& o) {
    if (!o.configured || !o.surface || o.width <= 0 || o.height <= 0)
        return;
    const bool   frac  = o.fracScale && o.viewport;
    const double scale = frac ? o.fracScale / 120.0 : o.intScale;
    const int    w = std::lround(o.width * scale), h = std::lround(o.height * scale);
    Buffer*      b = !o.buffers[0].busy ? &o.buffers[0] : !o.buffers[1].busy ? &o.buffers[1] : nullptr;
    if (!b) {
        o.dirty = true; // retried in the main loop once a buffer is released
        return;
    }
    if ((b->w != w || b->h != h) && !allocate(*b, shm, w, h))
        return;
    cairo_t* cr = cairo_create(b->surface);
    cairo_scale(cr, scale, scale);
    o.hits = o.isPopup ? drawPopup(cr, o.width, o.height) : o.isMenu ? drawMenu(cr, o.width, o.height) : draw(cr, o.width, o.height, o.name);
    cairo_destroy(cr);
    cairo_surface_flush(b->surface);
    if (frac) {
        wl_surface_set_buffer_scale(o.surface, 1);
        wp_viewport_set_destination(o.viewport, o.width, o.height);
    } else
        wl_surface_set_buffer_scale(o.surface, o.intScale);
    wl_surface_attach(o.surface, b->buffer, 0, 0);
    wl_surface_damage_buffer(o.surface, 0, 0, w, h);
    wl_surface_commit(o.surface);
    b->busy = true;
    o.dirty = false;
}

void Wayland::redraw() {
    for (auto& o : outputs)
        render(*o);
    if (menu)
        render(*menu);
    if (popup)
        render(*popup);
}

void Wayland::showPopups(const std::string& name, int width, int height) {
    const auto close = [&] {
        if (popup) {
            destroySurface(*popup);
            popup.reset();
        }
    };
    if (height <= 0 || !hasGeometry)
        return close();
    if (popup && popupW == width && popupH == height) {
        render(*popup);
        return;
    }
    popupW = width;
    popupH = height;
    if (popup) { // size changed: redraw when configure arrives
        zwlr_layer_surface_v1_set_size(popup->layer, width, height);
        popup->configured = false;
        wl_surface_commit(popup->surface);
        return;
    }
    Output* target = nullptr;
    for (auto& o : outputs)
        if (!target || o->name == name)
            target = o.get();
    if (!target)
        return;
    popup           = std::make_unique<Output>();
    popup->owner    = this;
    popup->output   = target->output;
    popup->name     = target->name;
    popup->intScale = target->intScale;
    popup->isPopup  = true;
    createSurface(*popup);
}

void Wayland::openMenu(const std::string& name, bool keys) {
    closeMenu();
    for (auto& o : outputs)
        if (o->name == name) {
            menu           = std::make_unique<Output>();
            menu->owner    = this;
            menu->output   = o->output;
            menu->name     = o->name;
            menu->intScale = o->intScale;
            menu->isMenu   = true;
            menu->wantKeys = keys;
            createSurface(*menu);
        }
}

void Wayland::closeMenu() {
    if (!menu)
        return;
    dragging = {};
    destroySurface(*menu);
    menu.reset();
    if (menuClosed)
        menuClosed();
}

static const zwlr_layer_surface_v1_listener layerListener = {
    .configure =
        [](void* d, zwlr_layer_surface_v1* s, uint32_t serial, uint32_t w, uint32_t h) {
            auto* o = (Output*)d;
            zwlr_layer_surface_v1_ack_configure(s, serial);
            o->width      = w;
            o->height     = h;
            o->configured = true;
            o->owner->render(*o);
        },
    .closed = [](void* d, zwlr_layer_surface_v1*) { ((Output*)d)->owner->destroySurface(*(Output*)d); }};

static const wp_fractional_scale_v1_listener fractionalListener = {[](void* d, wp_fractional_scale_v1*, uint32_t scale) {
    auto* o = (Output*)d;
    // Hyprland sends this event on EVERY layer surface commit. Only redraw
    // when the value changes, or each commit triggers an event and another commit.
    if (o->fracScale == scale)
        return;
    o->fracScale = scale;
    o->owner->render(*o);
}};

void Wayland::createSurface(Output& o) {
    if (o.surface || (!visible && !o.isPopup) || !hasGeometry || o.name.empty())
        return;
    const auto& g = geometry;
    o.surface     = wl_compositor_create_surface(compositor);
    wl_surface_set_user_data(o.surface, &o);
    if (o.isPopup) { // right corner, on the bar's side
        o.layer = zwlr_layer_shell_v1_get_layer_surface(layerShell, o.surface, o.output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "hyprstat-notify");
        zwlr_layer_surface_v1_add_listener(o.layer, &layerListener, &o);
        zwlr_layer_surface_v1_set_size(o.layer, popupW, popupH);
        zwlr_layer_surface_v1_set_anchor(o.layer, (g.atBottom ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) |
                                                      ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_margin(o.layer, 8, g.right, 8, 0);
    } else if (o.isMenu) { // covers the whole monitor so a click outside the menu closes it
        o.layer = zwlr_layer_shell_v1_get_layer_surface(layerShell, o.surface, o.output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "hyprstat-menu");
        zwlr_layer_surface_v1_add_listener(o.layer, &layerListener, &o);
        zwlr_layer_surface_v1_set_size(o.layer, 0, 0);
        zwlr_layer_surface_v1_set_anchor(o.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                      ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(o.layer, -1);
        if (o.wantKeys)
            zwlr_layer_surface_v1_set_keyboard_interactivity(o.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else {
        // namespace "hyprstat" can be used in Hyprland layer rules.
        o.layer = zwlr_layer_shell_v1_get_layer_surface(layerShell, o.surface, o.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "hyprstat");
        zwlr_layer_surface_v1_add_listener(o.layer, &layerListener, &o);
        zwlr_layer_surface_v1_set_size(o.layer, 0, g.height);
        zwlr_layer_surface_v1_set_anchor(o.layer, (g.atBottom ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) |
                                                      ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_margin(o.layer, g.top, g.right, g.bottom, g.left);
        zwlr_layer_surface_v1_set_exclusive_zone(o.layer, g.height);
    }
    if (fractionalManager && viewporter) {
        o.viewport   = wp_viewporter_get_viewport(viewporter, o.surface);
        o.fractional = wp_fractional_scale_manager_v1_get_fractional_scale(fractionalManager, o.surface);
        wp_fractional_scale_v1_add_listener(o.fractional, &fractionalListener, &o);
    }
    wl_surface_commit(o.surface);
}

void Wayland::destroySurface(Output& o) {
    if (hovered == &o)
        hovered = nullptr;
    if (o.fractional)
        wp_fractional_scale_v1_destroy(o.fractional);
    if (o.viewport)
        wp_viewport_destroy(o.viewport);
    if (o.layer)
        zwlr_layer_surface_v1_destroy(o.layer);
    if (o.surface)
        wl_surface_destroy(o.surface);
    for (auto& b : o.buffers)
        b.destroy();
    o.fractional = nullptr;
    o.viewport   = nullptr;
    o.layer      = nullptr;
    o.surface    = nullptr;
    o.configured = o.dirty = false;
    o.fracScale  = 0;
}

void Wayland::setGeometry(const Geometry& g) {
    if (hasGeometry && g == geometry)
        return;
    geometry    = g;
    hasGeometry = true;
    for (auto& o : outputs) {
        destroySurface(*o);
        createSurface(*o);
    }
}

void Wayland::toggleVisible() {
    closeMenu();
    visible = !visible;
    for (auto& o : outputs)
        visible ? createSurface(*o) : destroySurface(*o);
}

static const wl_output_listener outputListener = {
    .geometry = [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    .mode     = [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
    .done =
        [](void* d, wl_output*) {
            auto* o = (Output*)d;
            o->surface ? o->owner->render(*o) : o->owner->createSurface(*o);
        },
    .scale       = [](void* d, wl_output*, int32_t s) { ((Output*)d)->intScale = s; },
    .name        = [](void* d, wl_output*, const char* n) { ((Output*)d)->name = n; },
    .description = [](void*, wl_output*, const char*) {}};

Hit Wayland::hitAt(Output* o, double x, double y) const {
    if (o)
        for (auto& h : o->hits)
            if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h)
                return h;
    return {};
}

static const wl_pointer_listener pointerListener = {
    .enter =
        [](void* d, wl_pointer* p, uint32_t serial, wl_surface* s, wl_fixed_t x, wl_fixed_t y) {
            auto* w        = (Wayland*)d;
            w->hovered     = nullptr;
            w->scrollAccum = 0;
            for (auto& o : w->outputs)
                if (o->surface == s)
                    w->hovered = o.get();
            if (w->menu && w->menu->surface == s)
                w->hovered = w->menu.get();
            if (w->popup && w->popup->surface == s)
                w->hovered = w->popup.get();
            w->px = wl_fixed_to_double(x);
            w->py = wl_fixed_to_double(y);
            if (!w->cursorTheme)
                return;
            wl_cursor* c = wl_cursor_theme_get_cursor(w->cursorTheme, "left_ptr");
            if (!c)
                c = wl_cursor_theme_get_cursor(w->cursorTheme, "default");
            if (!c)
                return;
            wl_cursor_image* img = c->images[0];
            wl_surface_attach(w->cursorSurface, wl_cursor_image_get_buffer(img), 0, 0);
            wl_surface_damage(w->cursorSurface, 0, 0, img->width, img->height);
            wl_surface_commit(w->cursorSurface);
            wl_pointer_set_cursor(p, serial, w->cursorSurface, img->hotspot_x, img->hotspot_y);
        },
    .leave  = [](void* d, wl_pointer*, uint32_t, wl_surface*) { ((Wayland*)d)->hovered = nullptr; },
    .motion =
        [](void* d, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
            auto* w = (Wayland*)d;
            w->px   = wl_fixed_to_double(x);
            w->py   = wl_fixed_to_double(y);
            if (w->dragging.action != Action::None) {
                w->drag(w->dragging, w->px);
                return;
            }
            if (w->hovered && w->hovered->isMenu)
                w->hover(w->hitAt(w->hovered, w->px, w->py));
        },
    .button =
        [](void* d, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
            auto* w = (Wayland*)d;
            if (state == WL_POINTER_BUTTON_STATE_RELEASED && button == BTN_LEFT)
                w->dragging = {};
            if (state == WL_POINTER_BUTTON_STATE_PRESSED && w->hovered)
                {
                // copy: the handler may destroy the menu surface
                const std::string name = w->hovered->name;
                const Hit         hit  = w->hitAt(w->hovered, w->px, w->py);
                if (button == BTN_LEFT && (hit.action == Action::AudioSlider || hit.action == Action::BrightnessSlider)) {
                    w->dragging = hit;
                    w->drag(hit, w->px);
                } else
                    w->click(name, hit, button);
            }
        },
    .axis =
        [](void* d, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) {
            auto* w = (Wayland*)d;
            if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL || !w->hovered)
                return;
            w->scrollAccum += wl_fixed_to_double(value);
            if (std::abs(w->scrollAccum) < 10) // touchpad: accumulate first
                return;
            const int step = w->scrollAccum > 0 ? 1 : -1;
            w->scrollAccum = 0;
            {
                const std::string name = w->hovered->name;
                w->scroll(name, w->hitAt(w->hovered, w->px, w->py), step);
            }
        },
    .frame         = [](void*, wl_pointer*) {},
    .axis_source   = [](void*, wl_pointer*, uint32_t) {},
    .axis_stop     = [](void*, wl_pointer*, uint32_t, uint32_t) {},
    .axis_discrete = [](void*, wl_pointer*, uint32_t, int32_t) {}};

static const wl_keyboard_listener keyboardListener = {
    .keymap =
        [](void* d, wl_keyboard*, uint32_t format, int fd, uint32_t size) {
            auto* w = (Wayland*)d;
            void* map = format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
            close(fd);
            if (map == MAP_FAILED)
                return;
            xkb_state_unref(w->xkbState);
            xkb_keymap_unref(w->keymap);
            w->keymap   = xkb_keymap_new_from_string(w->xkb, (const char*)map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            w->xkbState = w->keymap ? xkb_state_new(w->keymap) : nullptr;
            munmap(map, size);
        },
    .enter = [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {},
    .leave = [](void*, wl_keyboard*, uint32_t, wl_surface*) {},
    .key =
        [](void* d, wl_keyboard*, uint32_t, uint32_t, uint32_t code, uint32_t state) {
            auto* w = (Wayland*)d;
            if (state != WL_KEYBOARD_KEY_STATE_PRESSED || !w->xkbState || !w->key)
                return;
            char buf[16]{};
            xkb_state_key_get_utf8(w->xkbState, code + 8, buf, sizeof(buf));
            w->key(xkb_state_key_get_one_sym(w->xkbState, code + 8), buf,
                   xkb_state_mod_name_is_active(w->xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0);
        },
    .modifiers =
        [](void* d, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
            auto* w = (Wayland*)d;
            if (w->xkbState)
                xkb_state_update_mask(w->xkbState, depressed, latched, locked, 0, 0, group);
        },
    .repeat_info = [](void*, wl_keyboard*, int32_t, int32_t) {}};

static const wl_seat_listener seatListener = {
    .capabilities =
        [](void* d, wl_seat* seat, uint32_t caps) {
            auto*      w   = (Wayland*)d;
            const bool has = caps & WL_SEAT_CAPABILITY_POINTER;
            if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !w->keyboard) {
                w->keyboard = wl_seat_get_keyboard(seat);
                wl_keyboard_add_listener(w->keyboard, &keyboardListener, w);
            } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && w->keyboard) {
                wl_keyboard_release(w->keyboard);
                w->keyboard = nullptr;
            }
            if (has && !w->pointer) {
                w->pointer = wl_seat_get_pointer(seat);
                wl_pointer_add_listener(w->pointer, &pointerListener, w);
            } else if (!has && w->pointer) {
                wl_pointer_release(w->pointer);
                w->pointer = nullptr;
                w->hovered = nullptr;
            }
        },
    .name = [](void*, wl_seat*, const char*) {}};

static const hyprland_global_shortcut_v1_listener shortcutListener = {
    .pressed  = [](void* d, hyprland_global_shortcut_v1*, uint32_t, uint32_t, uint32_t) { ((Wayland*)d)->toggleVisible(); },
    .released = [](void*, hyprland_global_shortcut_v1*, uint32_t, uint32_t, uint32_t) {}};

static const wl_registry_listener registryListener = {
    .global =
        [](void* d, wl_registry* r, uint32_t name, const char* iface, uint32_t ver) {
            auto* w    = (Wayland*)d;
            auto  bind = [&](const wl_interface* i, uint32_t v) { return wl_registry_bind(r, name, i, std::min(v, ver)); };
            auto  is   = [&](const wl_interface& i) { return strcmp(iface, i.name) == 0; };
            if (is(wl_compositor_interface))
                w->compositor = (wl_compositor*)bind(&wl_compositor_interface, 4);
            else if (is(wl_shm_interface))
                w->shm = (wl_shm*)bind(&wl_shm_interface, 1);
            else if (is(wl_seat_interface) && !w->seat) {
                w->seat = (wl_seat*)bind(&wl_seat_interface, 5);
                wl_seat_add_listener(w->seat, &seatListener, w);
            } else if (is(wl_output_interface)) {
                if (ver < 4)
                    return; // needs the "name" event
                auto o    = std::make_unique<Output>();
                o->owner  = w;
                o->global = name;
                o->output = (wl_output*)bind(&wl_output_interface, 4);
                wl_output_add_listener(o->output, &outputListener, o.get());
                w->outputs.push_back(std::move(o));
            } else if (is(zwlr_layer_shell_v1_interface))
                w->layerShell = (zwlr_layer_shell_v1*)bind(&zwlr_layer_shell_v1_interface, 4);
            else if (is(wp_viewporter_interface))
                w->viewporter = (wp_viewporter*)bind(&wp_viewporter_interface, 1);
            else if (is(wp_fractional_scale_manager_v1_interface))
                w->fractionalManager = (wp_fractional_scale_manager_v1*)bind(&wp_fractional_scale_manager_v1_interface, 1);
            else if (is(hyprland_global_shortcuts_manager_v1_interface))
                w->shortcuts = (hyprland_global_shortcuts_manager_v1*)bind(&hyprland_global_shortcuts_manager_v1_interface, 1);
        },
    .global_remove =
        [](void* d, wl_registry*, uint32_t name) {
            auto* w = (Wayland*)d;
            std::erase_if(w->outputs, [&](auto& o) {
                if (o->global != name)
                    return false;
                if (w->menu && w->menu->output == o->output)
                    w->closeMenu();
                if (w->popup && w->popup->output == o->output) {
                    w->destroySurface(*w->popup);
                    w->popup.reset();
                }
                w->destroySurface(*o);
                wl_output_release(o->output);
                return true;
            });
        }};

bool Wayland::connect() {
    display = wl_display_connect(nullptr);
    if (!display) {
        fprintf(stderr, "hyprstat: no Wayland display\n");
        return false;
    }
    xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    wl_registry_add_listener(wl_display_get_registry(display), &registryListener, this);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
    if (!compositor || !shm || !layerShell) {
        fprintf(stderr, "hyprstat: the compositor does not support wlr-layer-shell\n");
        return false;
    }
    const char* size = getenv("XCURSOR_SIZE");
    cursorTheme      = wl_cursor_theme_load(getenv("XCURSOR_THEME"), size ? atoi(size) : 24, shm);
    cursorSurface    = wl_compositor_create_surface(compositor);
    if (shortcuts) {
        // hyprland.conf:  bind = SUPER, B, global, hyprstat:toggle
        toggleShortcut = hyprland_global_shortcuts_manager_v1_register_shortcut(shortcuts, "toggle", "hyprstat", "Show/hide the bar", "");
        hyprland_global_shortcut_v1_add_listener(toggleShortcut, &shortcutListener, this);
    }
    return true;
}

Wayland::~Wayland() {
    menuClosed = nullptr;
    closeMenu();
    showPopups("", 0, 0);
    for (auto& o : outputs)
        destroySurface(*o);
    if (cursorTheme)
        wl_cursor_theme_destroy(cursorTheme);
    if (display)
        wl_display_disconnect(display);
}
