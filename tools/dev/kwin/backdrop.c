// A maximized window of one color, to look at another window over. Built by ./run; stop it with a signal.
//   backdrop RRGGBB [TYPE DATA]...
// Prints "backdrop press X Y" for every press that reaches it. With data of a MIME type, or @FILE with it, a press
// starts a drag that offers it, and what becomes of the drag is printed too.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *wm;
static struct wl_surface *surf;
static uint32_t color;
static int32_t want_w, want_h;
static double px, py;
static struct wl_data_device_manager *drags;
static struct wl_data_device *drag_dev;
static char **offers;
static int offer_n;

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { .ping = ping };

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    if (!strcmp(iface, wl_data_device_manager_interface.name)) drags = wl_registry_bind(r, name, &wl_data_device_manager_interface, 3);
    if (!strcmp(iface, xdg_wm_base_interface.name)) {
        wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(wm, &wm_l, NULL);
    }
}
static void gone(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_l = { global, gone };

static void paint(void) {
    int32_t w = want_w > 0 ? want_w : 640, h = want_h > 0 ? want_h : 480;
    size_t size = (size_t)w * h * 4;
    int fd = memfd_create("backdrop", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)size) != 0) { perror("backdrop"); exit(1); }
    uint32_t *px32 = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px32 == MAP_FAILED) { perror("backdrop"); exit(1); }
    for (size_t i = 0; i < size / 4; i++) px32[i] = color;
    munmap(px32, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
    wl_surface_attach(surf, wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888), 0, 0);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_damage(surf, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(surf);
}

static void configure(void *d, struct xdg_surface *x, uint32_t serial) { xdg_surface_ack_configure(x, serial); paint(); }
static const struct xdg_surface_listener xs_l = { .configure = configure };
static void sized(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { want_w = w; want_h = h; }
static void closed(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_l = { .configure = sized, .close = closed };

static void drag_target(void *d, struct wl_data_source *s, const char *mime) { printf("backdrop target %s\n", mime ? mime : "none"); }
static void drag_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd) {
    printf("backdrop send %s\n", mime);
    for (int i = 0; i < offer_n; i += 2) {
        if (strcmp(offers[i], mime)) continue;
        const char *data = offers[i + 1];
        int from = data[0] == '@' ? open(data + 1, O_RDONLY | O_CLOEXEC) : -1;
        char buf[65536];
        ssize_t n;
        if (from < 0) { if (write(fd, data, strlen(data)) < 0) perror("backdrop"); break; }
        while ((n = read(from, buf, sizeof buf)) > 0) if (write(fd, buf, (size_t)n) != n) { perror("backdrop"); break; }
        close(from);
        break;
    }
    close(fd);
}
static void drag_cancelled(void *d, struct wl_data_source *s) { printf("backdrop cancelled\n"); wl_data_source_destroy(s); }
static void drag_dropped(void *d, struct wl_data_source *s) { printf("backdrop dropped\n"); }
static void drag_finished(void *d, struct wl_data_source *s) { printf("backdrop finished\n"); wl_data_source_destroy(s); }
static void drag_action(void *d, struct wl_data_source *s, uint32_t a) { printf("backdrop action %u\n", a); }
static const struct wl_data_source_listener source_l = { .target = drag_target, .send = drag_send, .cancelled = drag_cancelled, .dnd_drop_performed = drag_dropped, .dnd_finished = drag_finished, .action = drag_action };
static void start_drag(uint32_t serial) {
    if (!drags || !seat || offer_n < 2) return;
    if (!drag_dev) drag_dev = wl_data_device_manager_get_data_device(drags, seat);
    struct wl_data_source *s = wl_data_device_manager_create_data_source(drags);
    wl_data_source_add_listener(s, &source_l, NULL);
    for (int i = 0; i < offer_n; i += 2) wl_data_source_offer(s, offers[i]);
    wl_data_source_set_actions(s, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    wl_data_device_start_drag(drag_dev, s, surf, NULL, serial);
}

static void enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f, wl_fixed_t x, wl_fixed_t y) {
    px = wl_fixed_to_double(x); py = wl_fixed_to_double(y);
}
static void leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f) {}
static void motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { enter(d, p, 0, NULL, x, y); }
static void button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t b, uint32_t down) {
    if (!down) return;
    printf("backdrop press %g %g\n", px, py);
    start_drag(s);
}
static void axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {}
static const struct wl_pointer_listener ptr_l = { .enter = enter, .leave = leave, .motion = motion, .button = button, .axis = axis };
static void caps(void *d, struct wl_seat *s, uint32_t has) {
    static struct wl_pointer *p;
    if ((has & WL_SEAT_CAPABILITY_POINTER) && !p) {
        p = wl_seat_get_pointer(s);
        wl_pointer_add_listener(p, &ptr_l, NULL);
    } else if (!(has & WL_SEAT_CAPABILITY_POINTER) && p) {
        wl_pointer_destroy(p);
        p = NULL;
    }
}
static const struct wl_seat_listener seat_l = { .capabilities = caps };

int main(int argc, char **argv) {
    if (argc < 2 || argc % 2 != 0 || strlen(argv[1]) != 6) { fprintf(stderr, "usage: backdrop RRGGBB [TYPE DATA]...\n"); return 2; }
    offers = argv + 2;
    offer_n = argc - 2;
    color = (uint32_t)strtoul(argv[1], NULL, 16);
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "backdrop: no display\n"); return 1; }
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wm) { fprintf(stderr, "backdrop: no shell\n"); return 1; }
    if (seat) wl_seat_add_listener(seat, &seat_l, NULL);
    surf = wl_compositor_create_surface(comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "backdrop");
    xdg_toplevel_set_maximized(top);
    wl_surface_commit(surf);
    while (wl_display_dispatch(dpy) >= 0) {}
    return 0;
}
