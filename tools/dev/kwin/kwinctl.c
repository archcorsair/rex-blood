// Drives a headless KWin for tests: screenshots, pointer, wheel, keys, output scale. Built and run by ./run.
//   kwinctl shot out.png | frame out.png | move X Y | down BTN | up BTN | click [ctrl+shift+]BTN | wheel [ctrl+]DX DY
//           key [ctrl+shift+]NAME | hold MODS | release MODS | type TEXT | scale S | sleep MS      (several commands run in order)
// `shot` waits for a still screen, `frame` doesn't. Coordinates are logical compositor coordinates. BTN is left, middle, right, back or forward.
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-client.h>
#include "fake-input-client-protocol.h"
#include "kde-output-device-v2-client-protocol.h"
#include "kde-output-management-v2-client-protocol.h"

static struct wl_display *dpy;
static struct org_kde_kwin_fake_input *fake;
static struct kde_output_management_v2 *mgmt;
static struct kde_output_device_v2 *device;
static int applied;

static void die(const char *msg) { fprintf(stderr, "kwinctl: %s\n", msg); exit(1); }

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, org_kde_kwin_fake_input_interface.name))
        fake = wl_registry_bind(r, name, &org_kde_kwin_fake_input_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, kde_output_management_v2_interface.name))
        mgmt = wl_registry_bind(r, name, &kde_output_management_v2_interface, 1);
    else if (!strcmp(iface, kde_output_device_v2_interface.name) && !device)
        device = wl_registry_bind(r, name, &kde_output_device_v2_interface, 1);
}
static void gone(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { global, gone };

static void ok(void *d, struct kde_output_configuration_v2 *c) { (void)d; (void)c; applied = 1; }
static void bad(void *d, struct kde_output_configuration_v2 *c) { (void)d; (void)c; applied = -1; }
static const struct kde_output_configuration_v2_listener conf_l = { .applied = ok, .failed = bad };

static void connect_wayland(void) {
    if (dpy) return;
    dpy = wl_display_connect(NULL);
    if (!dpy) die("no Wayland display");
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!fake) die("KWin did not offer fake input (KWIN_WAYLAND_NO_PERMISSION_CHECKS=1 missing?)");
    org_kde_kwin_fake_input_authenticate(fake, "kwinctl", "tests");
    wl_display_roundtrip(dpy);
}

static uint32_t button(const char *n) {
    return !strcmp(n, "left") ? BTN_LEFT : !strcmp(n, "right") ? BTN_RIGHT : !strcmp(n, "middle") ? BTN_MIDDLE
         : !strcmp(n, "back") ? BTN_SIDE : !strcmp(n, "forward") ? BTN_EXTRA : (die("unknown button"), 0u);
}

static uint32_t ascii_key(char c, bool *shift) {
    static const char plain[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
    static const char upper[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
    *shift = false;
    for (uint32_t i = 1; i < sizeof(plain) - 1; i++) if (plain[i] == c && c) return i;
    *shift = true;
    for (uint32_t i = 1; i < sizeof(upper) - 1; i++) if (upper[i] == c && c) return i;
    return 0;
}

static uint32_t named_key(const char *n) {
    static const struct { const char *n; uint32_t k; } t[] = {
        { "enter", KEY_ENTER }, { "esc", KEY_ESC }, { "tab", KEY_TAB }, { "space", KEY_SPACE }, { "backspace", KEY_BACKSPACE },
        { "up", KEY_UP }, { "down", KEY_DOWN }, { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "home", KEY_HOME }, { "end", KEY_END },
        { "pageup", KEY_PAGEUP }, { "pagedown", KEY_PAGEDOWN }, { "insert", KEY_INSERT }, { "delete", KEY_DELETE },
        { "f1", KEY_F1 }, { "f2", KEY_F2 }, { "f3", KEY_F3 }, { "f4", KEY_F4 }, { "f5", KEY_F5 }, { "f6", KEY_F6 },
        { "f7", KEY_F7 }, { "f8", KEY_F8 }, { "f9", KEY_F9 }, { "f10", KEY_F10 }, { "f11", KEY_F11 }, { "f12", KEY_F12 },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) if (!strcmp(t[i].n, n)) return t[i].k;
    bool sh;
    return n[0] && !n[1] ? ascii_key(n[0], &sh) : 0;
}

static void press(uint32_t k, bool down) {
    org_kde_kwin_fake_input_keyboard_key(fake, k, down);
    wl_display_roundtrip(dpy);
}

// Takes the modifiers off the front of a spec like ctrl+shift+left, and says how many there were.
static int take_mods(char **spec, uint32_t mods[4]) {
    int n = 0;
    for (char *s = *spec, *plus; (plus = strchr(s, '+')) && plus[1] && n < 4; *spec = s = plus + 1) {
        *plus = 0;
        mods[n++] = !strcmp(s, "ctrl") ? KEY_LEFTCTRL : !strcmp(s, "shift") ? KEY_LEFTSHIFT
            : !strcmp(s, "alt") ? KEY_LEFTALT : !strcmp(s, "super") ? KEY_LEFTMETA : (die("unknown modifier"), 0u);
    }
    return n;
}

static void chord(char *spec) {
    uint32_t mods[4];
    int n = take_mods(&spec, mods);
    uint32_t k = named_key(spec);
    if (!k) die("unknown key");
    for (int i = 0; i < n; i++) press(mods[i], true);
    press(k, true);
    press(k, false);
    while (n > 0) press(mods[--n], false);
}

static void type_text(const char *s) {
    for (; *s; s++) {
        bool sh;
        uint32_t k = ascii_key(*s, &sh);
        if (!k) die("type: ASCII only");
        if (sh) press(KEY_LEFTSHIFT, true);
        press(k, true);
        press(k, false);
        if (sh) press(KEY_LEFTSHIFT, false);
        usleep(4000);
    }
}

static void set_scale(double s) {
    if (!mgmt || !device) die("no output management");
    struct kde_output_configuration_v2 *c = kde_output_management_v2_create_configuration(mgmt);
    kde_output_configuration_v2_add_listener(c, &conf_l, NULL);
    kde_output_configuration_v2_scale(c, device, wl_fixed_from_double(s));
    kde_output_configuration_v2_apply(c);
    applied = 0;
    while (!applied && wl_display_dispatch(dpy) >= 0) {}
    if (applied != 1) die("scale refused");
}

// Without a GPU KWin composites into shared memory, where its screenshot service does not work. The
// picture is read from that buffer instead: the memfd named "shm" of exactly one frame's size.
static int frames(int *fds, int cap, size_t size) {
    const char *pid = getenv("KWIN_PID");
    char dir[64], path[384], name[256];
    snprintf(dir, sizeof(dir), "/proc/%s/fd", pid ? pid : "");
    DIR *d = opendir(dir);
    if (!d) die("cannot read KWin's buffers");
    int n = 0;
    for (struct dirent *e; (e = readdir(d));) {
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        ssize_t l = readlink(path, name, sizeof(name) - 1);
        if (l <= 0) continue;
        name[l] = 0;
        if (strcmp(name, "/memfd:shm (deleted)") || stat(path, &st) || (size_t)st.st_size != size) continue;
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0 && n < cap) fds[n++] = fd;
    }
    closedir(d);
    return n;
}

// With `moving`, takes what is there now, which may be half of the next picture.
static void shot(const char *path, bool moving) {
    uint32_t w = 0, h = 0;
    const char *sz = getenv("KWIN_SIZE");
    if (!sz || sscanf(sz, "%ux%u", &w, &h) != 2) die("KWIN_SIZE is not set: run me from tools/dev/kwin/run");
    size_t size = (size_t)w * h * 4;
    int fds[8];
    int n = frames(fds, 8, size);
    if (!n) die("no output buffer yet");
    // With several buffers, only an idle screen has the same picture in all of them.
    uint8_t *a = malloc(size), *b = malloc(size);
    bool same = false;
    if (moving) same = pread(fds[0], a, size, 0) == (ssize_t)size;
    for (int t = 0; t < 40 && !same; t++) {
        same = pread(fds[0], a, size, 0) == (ssize_t)size;
        for (int i = 1; i < n && same; i++) same = pread(fds[i], b, size, 0) == (ssize_t)size && !memcmp(a, b, size);
        // KWin may be in the middle of painting this: a finished picture stays as it is for a while.
        bool all = same;
        for (int i = 0; i < 3 && same; i++) {
            usleep(20000);
            same = pread(fds[0], b, size, 0) == (ssize_t)size && !memcmp(a, b, size);
        }
        if (!same && !(all && n == 1)) {
            connect_wayland();
            org_kde_kwin_fake_input_pointer_motion(fake, wl_fixed_from_int(t % 2 ? 1 : -1), 0);
            wl_display_roundtrip(dpy);
            usleep(50000);
        }
    }
    if (!same) die("the screen never settled");
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "convert -size %ux%u -depth 8 bgra:- -alpha off '%s'", w, h, path);
    FILE *out = popen(cmd, "w");
    fwrite(a, 1, size, out);
    if (pclose(out)) die("convert failed");
    printf("%s %ux%u\n", path, w, h);
}

int main(int argc, char **argv) {
    #define ARG() (++i < argc ? argv[i] : (die("missing argument"), ""))
    for (int i = 1; i < argc; i++) {
        const char *c = argv[i];
        if (!strcmp(c, "shot") || !strcmp(c, "frame")) { bool moving = c[0] == 'f'; shot(ARG(), moving); continue; }
        if (!strcmp(c, "sleep")) { usleep((useconds_t)atoi(ARG()) * 1000u); continue; }
        connect_wayland();
        if (!strcmp(c, "move")) {
            double x = atof(ARG()), y = atof(ARG());
            org_kde_kwin_fake_input_pointer_motion_absolute(fake, wl_fixed_from_double(x), wl_fixed_from_double(y));
        } else if (!strcmp(c, "down")) org_kde_kwin_fake_input_button(fake, button(ARG()), 1);
        else if (!strcmp(c, "up")) org_kde_kwin_fake_input_button(fake, button(ARG()), 0);
        else if (!strcmp(c, "click")) {
            char spec[64], *name = spec;
            uint32_t mods[4];
            snprintf(spec, sizeof(spec), "%s", ARG());
            int n = take_mods(&name, mods);
            uint32_t b = button(name);
            for (int m = 0; m < n; m++) press(mods[m], true);
            org_kde_kwin_fake_input_button(fake, b, 1);
            wl_display_roundtrip(dpy);
            org_kde_kwin_fake_input_button(fake, b, 0);
            wl_display_roundtrip(dpy);
            while (n > 0) press(mods[--n], false);
        } else if (!strcmp(c, "wheel")) {
            char spec[64], *dx = spec;
            uint32_t mods[4];
            snprintf(spec, sizeof(spec), "%s", ARG());
            int n = take_mods(&dx, mods);
            double x = atof(dx), y = atof(ARG());
            for (int m = 0; m < n; m++) press(mods[m], true);
            if (x != 0.0) org_kde_kwin_fake_input_axis(fake, 1, wl_fixed_from_double(x));
            if (y != 0.0) org_kde_kwin_fake_input_axis(fake, 0, wl_fixed_from_double(y));
            wl_display_roundtrip(dpy);
            while (n > 0) press(mods[--n], false);
        } else if (!strcmp(c, "key")) { char b[64]; snprintf(b, sizeof(b), "%s", ARG()); chord(b); }
        else if (!strcmp(c, "hold") || !strcmp(c, "release")) {
            char spec[64], *rest = spec;
            uint32_t mods[4];
            // Something has to follow the last modifier.
            snprintf(spec, sizeof(spec), "%s+.", ARG());
            int n = take_mods(&rest, mods);
            for (int m = 0; m < n; m++) press(mods[m], c[0] == 'h');
        }
        else if (!strcmp(c, "type")) type_text(ARG());
        else if (!strcmp(c, "scale")) set_scale(atof(ARG()));
        else die("unknown command");
        wl_display_roundtrip(dpy);
    }
    return 0;
}
