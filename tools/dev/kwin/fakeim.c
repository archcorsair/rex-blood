// A small input method for tests, speaking input-method-unstable-v1 to KWin as fcitx5 does.
// KWin starts it with no arguments. The same binary with arguments sends it one command:
//   fakeim preedit TEXT [CURSOR]   compose TEXT (cursor in bytes, default its end; "" clears)
//   fakeim commit TEXT             commit TEXT
//   fakeim delete INDEX LENGTH     delete_surrounding_text: INDEX bytes from the cursor
//   fakeim grab on|off             take the keyboard: a-z compose, Space commits 你好, Enter commits
//                                  what was typed, Backspace edits, every other key goes to the app
//   fakeim log                     print what KWin and the app told the input method
// While text is composed, a magenta 120x24 popup sits where KWin was told the cursor is.
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>
#include "input-method-unstable-v1-client-protocol.h"

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct zwp_input_method_v1 *im;
static struct zwp_input_panel_v1 *panel;
static struct zwp_input_method_context_v1 *ctx;
static struct wl_keyboard *kbd;
static struct wl_surface *popup;
static struct wl_buffer *pixels;
static uint32_t serial;
static bool grab, ctrl_or_alt;
static char typed[256];
static FILE *logf_;

static void path_of(char *out, size_t cap, const char *name) { snprintf(out, cap, "%s/%s", getenv("XDG_RUNTIME_DIR"), name); }

static void note(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(logf_, fmt, ap);
    va_end(ap);
    fputc('\n', logf_);
    fflush(logf_);
}

static void show_popup(bool on) {
    if (!popup || !pixels) return;
    wl_surface_attach(popup, on ? pixels : NULL, 0, 0);
    wl_surface_damage(popup, 0, 0, 120, 24);
    wl_surface_commit(popup);
}

static void preedit(const char *text, int32_t cursor) {
    if (!ctx) { note("preedit with no context"); return; }
    zwp_input_method_context_v1_preedit_cursor(ctx, cursor);
    if (text[0]) zwp_input_method_context_v1_preedit_styling(ctx, 0, (uint32_t)strlen(text), 4);
    zwp_input_method_context_v1_preedit_string(ctx, serial, text, text);
    show_popup(text[0] != 0);
}

static void commit(const char *text) {
    if (!ctx) { note("commit with no context"); return; }
    typed[0] = 0;
    zwp_input_method_context_v1_commit_string(ctx, serial, text);
    // Without this KWin still holds the composition and commits it too at the next reset.
    zwp_input_method_context_v1_preedit_string(ctx, serial, "", "");
    show_popup(false);
}

static void k_map(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t n) { close(fd); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f, struct wl_array *a) {}
static void k_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f) {}
static void k_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t st) {
    static const char row[] = "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
    static uint8_t eaten[256];
    size_t n = strlen(typed);
    char c = key < sizeof(row) ? row[key] : 0;
    bool mine = !ctrl_or_alt && (c || (n && (key == 57 || key == 28 || key == 14)));
    if (key < 256 && !st) mine = eaten[key];
    if (key < 256) eaten[key] = st && mine;
    if (!mine) { zwp_input_method_context_v1_key(ctx, ser, t, key, st); return; }
    if (!st) return;
    if (c && n + 1 < sizeof(typed)) { typed[n] = c; typed[n + 1] = 0; preedit(typed, (int32_t)n + 1); }
    else if (key == 57) commit("你好");
    else if (key == 28) { char b[256]; memcpy(b, typed, sizeof(b)); commit(b); }
    else if (key == 14) { typed[n - 1] = 0; preedit(typed, (int32_t)n - 1); }
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    ctrl_or_alt = (dep & 0x4c) != 0;
    if (ctx) zwp_input_method_context_v1_modifiers(ctx, s, dep, lat, lock, grp);
}
static void k_rep(void *d, struct wl_keyboard *k, int32_t r, int32_t del) {}
static const struct wl_keyboard_listener k_l = { k_map, k_enter, k_leave, k_key, k_mods, k_rep };

static void set_grab(void) {
    if (grab && ctx && !kbd) {
        kbd = zwp_input_method_context_v1_grab_keyboard(ctx);
        wl_keyboard_add_listener(kbd, &k_l, NULL);
    } else if (!grab && kbd) { wl_keyboard_destroy(kbd); kbd = NULL; }
}

static void c_surround(void *d, struct zwp_input_method_context_v1 *c, const char *t, uint32_t cur, uint32_t anc) { note("surrounding \"%s\" cursor=%u anchor=%u", t, cur, anc); }
static void c_reset(void *d, struct zwp_input_method_context_v1 *c) { note("reset"); typed[0] = 0; show_popup(false); }
static void c_content(void *d, struct zwp_input_method_context_v1 *c, uint32_t h, uint32_t p) { note("content hint=0x%x purpose=%u", h, p); }
static void c_action(void *d, struct zwp_input_method_context_v1 *c, uint32_t b, uint32_t i) {}
static void c_state(void *d, struct zwp_input_method_context_v1 *c, uint32_t s) { serial = s; }
static void c_lang(void *d, struct zwp_input_method_context_v1 *c, const char *l) {}
static const struct zwp_input_method_context_v1_listener c_l = { c_surround, c_reset, c_content, c_action, c_state, c_lang };

static void i_on(void *d, struct zwp_input_method_v1 *m, struct zwp_input_method_context_v1 *c) {
    note("activate");
    ctx = c;
    typed[0] = 0;
    zwp_input_method_context_v1_add_listener(c, &c_l, NULL);
    set_grab();
}
static void i_off(void *d, struct zwp_input_method_v1 *m, struct zwp_input_method_context_v1 *c) {
    note("deactivate");
    if (kbd) { wl_keyboard_destroy(kbd); kbd = NULL; }
    zwp_input_method_context_v1_destroy(c);
    if (ctx == c) ctx = NULL;
    show_popup(false);
}
static const struct zwp_input_method_v1_listener i_l = { i_on, i_off };

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 1);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, zwp_input_method_v1_interface.name)) im = wl_registry_bind(r, name, &zwp_input_method_v1_interface, 1);
    else if (!strcmp(iface, zwp_input_panel_v1_interface.name)) panel = wl_registry_bind(r, name, &zwp_input_panel_v1_interface, 1);
}
static void gone(void *d, struct wl_registry *r, uint32_t n) {}
static const struct wl_registry_listener reg_l = { global, gone };

static void make_popup(void) {
    if (!comp || !shm || !panel) return;
    size_t size = 120 * 24 * 4;
    int fd = memfd_create("popup", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)size)) return;
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (size_t i = 0; i < size / 4; i++) px[i] = 0xffff00ff;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
    pixels = wl_shm_pool_create_buffer(pool, 0, 120, 24, 480, WL_SHM_FORMAT_ARGB8888);
    popup = wl_compositor_create_surface(comp);
    zwp_input_panel_surface_v1_set_overlay_panel(zwp_input_panel_v1_get_input_panel_surface(panel, popup));
    close(fd);
}

static struct sockaddr_un addr(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    path_of(a.sun_path, sizeof(a.sun_path), "fakeim.sock");
    return a;
}

static int client(int argc, char **argv) {
    char msg[4096], p[256];
    if (!strcmp(argv[1], "log")) {
        path_of(p, sizeof(p), "fakeim.log");
        FILE *f = fopen(p, "r");
        for (int c; f && (c = fgetc(f)) != EOF;) putchar(c);
        return !f;
    }
    size_t n = 0;
    for (int i = 1; i < argc; i++) n += (size_t)snprintf(msg + n, sizeof(msg) - n, "%s%c", argv[i], 0);
    struct sockaddr_un a = addr();
    int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) || send(fd, msg, n, 0) < 0) { perror("fakeim"); return 1; }
    return recv(fd, p, 1, 0) == 1 ? 0 : 1; // answered once KWin has it
}

static void command(char *m, size_t n) {
    char *a[3] = { m, "", "" };
    size_t off = 0;
    for (int i = 0; i < 3 && off < n; i++) { a[i] = m + off; off += strlen(m + off) + 1; }
    if (!strcmp(a[0], "preedit")) { snprintf(typed, sizeof(typed), "%s", a[1]); preedit(a[1], a[2][0] ? atoi(a[2]) : (int32_t)strlen(a[1])); }
    else if (!strcmp(a[0], "commit")) commit(a[1]);
    else if (!strcmp(a[0], "delete") && ctx) {
        zwp_input_method_context_v1_delete_surrounding_text(ctx, atoi(a[1]), (uint32_t)atoi(a[2]));
        zwp_input_method_context_v1_commit_string(ctx, serial, "");
    } else if (!strcmp(a[0], "grab")) { grab = !strcmp(a[1], "on"); set_grab(); }
    wl_display_roundtrip(dpy);
}

int main(int argc, char **argv) {
    if (argc > 1) return client(argc, argv);
    char p[256];
    path_of(p, sizeof(p), "fakeim.log");
    logf_ = fopen(p, "a");
    dpy = wl_display_connect(NULL);
    if (!dpy || !logf_) return 1;
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!im) { note("KWin offers no input method v1"); return 1; }
    zwp_input_method_v1_add_listener(im, &i_l, NULL);
    make_popup();
    struct sockaddr_un a = addr();
    int ls = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    unlink(a.sun_path);
    if (bind(ls, (struct sockaddr *)&a, sizeof(a)) || listen(ls, 4)) return 1;
    note("ready");
    for (;;) {
        wl_display_flush(dpy);
        struct pollfd f[2] = { { .fd = wl_display_get_fd(dpy), .events = POLLIN }, { .fd = ls, .events = POLLIN } };
        if (poll(f, 2, -1) < 0 && errno != EINTR) return 1;
        if (f[0].revents && wl_display_dispatch(dpy) < 0) return 0;
        if (f[1].revents & POLLIN) {
            int c = accept(ls, NULL, NULL);
            char m[4096];
            ssize_t n = recv(c, m, sizeof(m) - 1, 0);
            if (n > 0) { m[n] = 0; command(m, (size_t)n); send(c, "k", 1, MSG_NOSIGNAL); }
            close(c);
        }
    }
}
