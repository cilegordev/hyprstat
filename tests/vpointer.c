// Virtual pointer for tests: reads the commands "move X Y" | "click" | "scroll N" | "sleep MS" from stdin.
#include "vp-client.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

static struct zwlr_virtual_pointer_manager_v1* mgr;
static void global(void* d, struct wl_registry* r, uint32_t name, const char* iface, uint32_t v) {
    (void)d; (void)v;
    if (!strcmp(iface, zwlr_virtual_pointer_manager_v1_interface.name))
        mgr = wl_registry_bind(r, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
}
static void gone(void* d, struct wl_registry* r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg = {global, gone};

int main(void) {
    struct wl_display* dpy = wl_display_connect(NULL);
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg, NULL);
    wl_display_roundtrip(dpy);
    struct zwlr_virtual_pointer_v1* p = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(mgr, NULL);
    wl_display_roundtrip(dpy);
    usleep(300000);
    char cmd[16];
    int  a, b, t = 0;
    while (scanf("%15s", cmd) == 1) {
        if (!strcmp(cmd, "move") && scanf("%d %d", &a, &b) == 2)
            zwlr_virtual_pointer_v1_motion_absolute(p, ++t, a, b, 1280, 720);
        else if (!strcmp(cmd, "click")) {
            zwlr_virtual_pointer_v1_button(p, ++t, 272, 1);
            zwlr_virtual_pointer_v1_frame(p);
            zwlr_virtual_pointer_v1_button(p, ++t, 272, 0);
        } else if (!strcmp(cmd, "down"))
            zwlr_virtual_pointer_v1_button(p, ++t, 272, 1);
        else if (!strcmp(cmd, "up"))
            zwlr_virtual_pointer_v1_button(p, ++t, 272, 0);
        else if (!strcmp(cmd, "scroll") && scanf("%d", &a) == 1)
            zwlr_virtual_pointer_v1_axis(p, ++t, 0, wl_fixed_from_int(a));
        else if (!strcmp(cmd, "sleep") && scanf("%d", &a) == 1)
            usleep(a * 1000);
        zwlr_virtual_pointer_v1_frame(p);
        wl_display_roundtrip(dpy);
        usleep(150000);
    }
    return 0;
}
