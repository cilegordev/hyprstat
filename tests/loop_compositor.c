// Minimal compositor mimicking Hyprland 0.42: preferred_scale is sent on EVERY commit.
// Runs argv[1..] for 5 seconds, then prints the number of commits.
#include "fs-server.h"
#include "ls-server.h"
#include "vpt-server.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wayland-server.h>

static int                 commits, configured;
static struct wl_resource *layer, *fractional, *pending;

static void destroy(struct wl_client* c, struct wl_resource* r) { (void)c; wl_resource_destroy(r); }
static void attach(struct wl_client* c, struct wl_resource* r, struct wl_resource* b, int32_t x, int32_t y) { (void)c; (void)r; (void)x; (void)y; pending = b; }
static void damage(struct wl_client* c, struct wl_resource* r, int32_t x, int32_t y, int32_t w, int32_t h) { (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void set_int(struct wl_client* c, struct wl_resource* r, int32_t v) { (void)c; (void)r; (void)v; }
static void commit(struct wl_client* c, struct wl_resource* r) {
    (void)c; (void)r;
    commits++;
    if (pending) { wl_buffer_send_release(pending); pending = NULL; }
    if (!configured && layer) { configured = 1; zwlr_layer_surface_v1_send_configure(layer, 1, 1256, 32); }
    if (fractional) wp_fractional_scale_v1_send_preferred_scale(fractional, 120);
}
static const struct wl_surface_interface surface_impl = {.destroy = destroy, .attach = attach, .damage = damage, .commit = commit, .set_buffer_scale = set_int, .damage_buffer = damage};

static void create_surface(struct wl_client* c, struct wl_resource* r, uint32_t id) {
    (void)r;
    wl_resource_set_implementation(wl_resource_create(c, &wl_surface_interface, 4, id), &surface_impl, NULL, NULL);
}
static const struct wl_compositor_interface compositor_impl = {.create_surface = create_surface};

static void ls_size(struct wl_client* c, struct wl_resource* r, uint32_t w, uint32_t h) { (void)c; (void)r; (void)w; (void)h; }
static void ls_uint(struct wl_client* c, struct wl_resource* r, uint32_t v) { (void)c; (void)r; (void)v; }
static void ls_zone(struct wl_client* c, struct wl_resource* r, int32_t v) { (void)c; (void)r; (void)v; }
static const struct zwlr_layer_surface_v1_interface layer_impl = {.set_size = ls_size, .set_anchor = ls_uint, .set_exclusive_zone = ls_zone, .set_margin = damage, .ack_configure = ls_uint, .destroy = destroy};

static void get_layer(struct wl_client* c, struct wl_resource* r, uint32_t id, struct wl_resource* s, struct wl_resource* o, uint32_t l, const char* ns) {
    (void)r; (void)s; (void)o; (void)l; (void)ns;
    layer = wl_resource_create(c, &zwlr_layer_surface_v1_interface, 4, id);
    wl_resource_set_implementation(layer, &layer_impl, NULL, NULL);
}
static const struct zwlr_layer_shell_v1_interface shell_impl = {.get_layer_surface = get_layer};

static const struct wp_viewport_interface viewport_impl = {.destroy = destroy, .set_destination = (void*)damage};
static void get_viewport(struct wl_client* c, struct wl_resource* r, uint32_t id, struct wl_resource* s) {
    (void)r; (void)s;
    wl_resource_set_implementation(wl_resource_create(c, &wp_viewport_interface, 1, id), &viewport_impl, NULL, NULL);
}
static const struct wp_viewporter_interface viewporter_impl = {.destroy = destroy, .get_viewport = get_viewport};

static const struct wp_fractional_scale_v1_interface fs_impl = {.destroy = destroy};
static void get_fs(struct wl_client* c, struct wl_resource* r, uint32_t id, struct wl_resource* s) {
    (void)r; (void)s;
    fractional = wl_resource_create(c, &wp_fractional_scale_v1_interface, 1, id);
    wl_resource_set_implementation(fractional, &fs_impl, NULL, NULL);
}
static const struct wp_fractional_scale_manager_v1_interface fsm_impl = {.destroy = destroy, .get_fractional_scale = get_fs};

struct global { const struct wl_interface* iface; const void* impl; int version; };
static void bind_global(struct wl_client* c, void* data, uint32_t v, uint32_t id) {
    const struct global* g = data;
    struct wl_resource*  r = wl_resource_create(c, g->iface, v, id);
    wl_resource_set_implementation(r, g->impl, NULL, NULL);
    if (g->iface == &wl_output_interface) {
        wl_output_send_scale(r, 1);
        wl_output_send_name(r, "HEADLESS-1");
        wl_output_send_done(r);
    }
}

int main(int argc, char** argv) {
    (void)argc;
    struct wl_display* d      = wl_display_create();
    const char*        socket = wl_display_add_socket_auto(d);
    wl_display_init_shm(d);
    static struct global globals[] = {
        {&wl_compositor_interface, &compositor_impl, 4}, {&wl_output_interface, NULL, 4},
        {&zwlr_layer_shell_v1_interface, &shell_impl, 4}, {&wp_viewporter_interface, &viewporter_impl, 1},
        {&wp_fractional_scale_manager_v1_interface, &fsm_impl, 1}};
    for (int i = 0; i < 5; i++)
        wl_global_create(d, globals[i].iface, globals[i].version, &globals[i], bind_global);
    const pid_t pid = fork();
    if (pid == 0) {
        setenv("WAYLAND_DISPLAY", socket, 1);
        execvp(argv[1], argv + 1);
        _exit(127);
    }
    for (int i = 0; i < 500; i++) {
        wl_display_flush_clients(d);
        wl_event_loop_dispatch(wl_display_get_event_loop(d), 10);
        usleep(1000);
    }
    printf("commits in ~5 seconds: %d\n", commits);
    kill(pid, SIGKILL);
    return commits > 0 && commits < 30 ? 0 : 1;
}
