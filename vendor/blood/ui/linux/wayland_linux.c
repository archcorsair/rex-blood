// Wayland backend for the Linux ui host (pkg/ui/linux/wayland_linux.c):
// registry binding, seat/keyboard/pointer listeners, wl_output geometry & buffer_scale,
// xdg-shell + xdg-decoration, wlr-layer-shell, and optional zwp_text_input_v3 IME.
#include "shell_linux.h"

#if UI_LINUX_HAS_SHELL
#ifndef UI_LINUX_SHELL_UNITY
UI_LINUX_DEP_LIB("wayland-client");
#endif

#include <signal.h>
#include "drag_out.h"

#include "protocols/wlr-layer-shell-unstable-v1-client-protocol.h"
// The host and its standalone smoke driver both build this backend via shell_linux.c.
#include "protocols/wlr-layer-shell-unstable-v1-protocol.c"
#undef WL_PRIVATE

// Matches ui.LayerRequest. Window.open_layer scopes this copy to one synchronous
// Window.open, clearing it even if the host never tries Wayland.
typedef struct {
    uint32_t layer, anchors;
    int32_t top, right, bottom, left, zone;
    uint32_t keyboard, output, share_w, share_h;
} LayerRequest;
static _Thread_local LayerRequest staged_layer;
static _Thread_local bool has_staged_layer;

void blood_linux_stage_layer(const LayerRequest *request, uint64_t count) {
    has_staged_layer = request && count == 1;
    if (has_staged_layer) staged_layer = *request;
}

// One registry per window. Keep the role and its remap state with that registry.
typedef struct {
    LinuxShell *shell;
    struct zwlr_layer_shell_v1 *manager;
    struct zwlr_layer_surface_v1 *surface;
    LayerRequest request;
    uint32_t requested_w, requested_h;
    bool closed;
    char app_id[256]; // from the opening title: later titles do not rename the app
} WaylandRegistry;

static WaylandRegistry *wayland_registry(const LinuxShell *s) {
    return s->wl_reg ? wl_registry_get_user_data(s->wl_reg) : NULL;
}

#ifdef UI_LINUX_SHELL_UNITY
uint64_t blood_linux_layer_active(uint64_t handle) {
    BORROW_SHELL(s, handle);
    if (!s || s->dead || s->kind != UI_SURFACE_WAYLAND) return 0;
    WaylandRegistry *reg = wayland_registry(s);
    // A hidden one has no layer surface; showing it makes a new one.
    return reg && reg->manager;
}
#endif

#define WL_CLIP_MAX                   (4u * 1024u * 1024u)
#define WL_CLIP_TIMEOUT_NS            100000000uLL
#define WL_CLIP_HARD_TIMEOUT_NS       500000000uLL
#define WL_CLIP_WRITE_TIMEOUT_NS      500000000uLL
#define WL_CLIP_WRITE_HARD_TIMEOUT_NS 2000000000uLL
#define WL_CLIP_POLL_SLICE_MS         50uLL
#define WL_CLIP_PEND_TTL_NS           1000000000uLL
#define WL_CLIP_MIME_CAP         128u
#define WL_CLIP_PENDING_CAP      8u
#define WL_CLIP_FILES            "text/uri-list"

typedef struct WlClipOffer {
    struct wl_data_offer *offer;
    char                  mime[WL_CLIP_MIME_CAP];
    int                   rank;
    int                   image; // the best kind of picture it offers, as in wl_clip_images, or 0
    bool                  files;
    bool                  own;   // it is from a window of this app, for another one
} WlClipOffer;

// See drag_out_wayland.h.
typedef struct WlCard {
    struct wl_surface  *surf;
    struct wp_viewport *vp;
    struct wl_buffer   *image;
    int32_t             w, h;
} WlCard;
typedef struct WlDragOut {
    struct wl_data_source *src;
    DragData              *data;
    WlCard                 card;
    bool                   held;   // the button is down, as far as the app knows
    bool                   over;   // it is over the app's own surface, which may have a shadow
    bool                   inside; // and inside its window
    int32_t                off_x, off_y; // where the card is from the pointer
} WlDragOut;

typedef struct WlClipState {
    LinuxShell                    *owner;
    struct wl_data_device_manager *mgr;
    uint32_t                       mgr_ver;
    struct wl_data_device         *dev;
    struct wl_data_source         *src;
    struct wl_data_offer          *sel_offer;
    char                           sel_mime[WL_CLIP_MIME_CAP];
    int                            sel_rank;
    int                            sel_image;
    bool                           sel_files;
    // What is dragged over the window, where, and whether the app takes it there.
    WlClipOffer                    drag;
    uint32_t                       drag_serial;
    double                         drag_x, drag_y;
    bool                           drag_ok;
    // What was dropped, until the app has read it.
    WlClipOffer                    drop;
    uint32_t                       drag_action;
    uint8_t                       *taken;
    size_t                         taken_len;
    // What is dragged out of the window.
    struct wl_shm                 *shm;
    WlDragOut                      out;
    char                           own_type[DRAG_OWN_CAP];
    bool                           tells_end; // see wayland_tells_end
    // A card at a place outside the window too, for a drag that stays the app's.
    WlCard                         chip;
    struct wl_subsurface          *chip_sub;
    bool                           chip_shown;
    WlClipOffer                    pending_offers[WL_CLIP_PENDING_CAP];
    uint32_t                       last_serial;
    bool                           has_serial;
    uint8_t                       *buf;
    size_t                         len;
    bool                           owns_sel;
    bool                           has_local;
    uint8_t                       *pend;
    size_t                         pend_len;
    uint64_t                       pend_ns;
} WlClipState;

static void wl_out_forget(WlClipState *cs);
static void wl_chip_drop(WlClipState *cs);
static void wl_out_enter(WlClipState *cs, const struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y);
static void wl_out_at(WlClipState *cs, wl_fixed_t x, wl_fixed_t y);
static void wl_out_leave(WlClipState *cs);
static void wl_out_drop(WlClipState *cs);

static pthread_mutex_t g_wl_clip_mu = PTHREAD_MUTEX_INITIALIZER;
static WlClipState     g_wl_clip[UI_MAX_WINDOWS];

UI_LINUX_INTERNAL uint64_t wayland_clipboard_read(LinuxShell *s, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL uint64_t wayland_clipboard_write(LinuxShell *s, const uint8_t *text, size_t len);

static WlClipState *wl_clip_find(const LinuxShell *s) {
    if (!s) return NULL;
    pthread_mutex_lock(&g_wl_clip_mu);
    WlClipState *found = NULL;
    for (uint32_t i = 0u; i < UI_MAX_WINDOWS; i++) {
        if (g_wl_clip[i].owner == s) { found = &g_wl_clip[i]; break; }
    }
    pthread_mutex_unlock(&g_wl_clip_mu);
    return found;
}

static void wl_clip_clear_pend(WlClipState *cs) {
    free(cs->pend);
    cs->pend = NULL;
    cs->pend_len = 0u;
    cs->pend_ns = 0uLL;
}

static void wl_clip_destroy_slot(WlClipState *cs) {
    if (cs->src) { wl_data_source_destroy(cs->src); cs->src = NULL; }
    if (cs->sel_offer) { wl_data_offer_destroy(cs->sel_offer); cs->sel_offer = NULL; }
    if (cs->drag.offer) { wl_data_offer_destroy(cs->drag.offer); cs->drag.offer = NULL; }
    if (cs->drop.offer) { wl_data_offer_destroy(cs->drop.offer); cs->drop.offer = NULL; }
    free(cs->taken);
    wl_out_forget(cs);
    wl_chip_drop(cs);
    if (cs->shm) { wl_shm_destroy(cs->shm); cs->shm = NULL; }
    for (uint32_t i = 0u; i < WL_CLIP_PENDING_CAP; i++) {
        if (cs->pending_offers[i].offer) {
            wl_data_offer_destroy(cs->pending_offers[i].offer);
            cs->pending_offers[i].offer = NULL;
        }
    }
    if (cs->dev) {
        if (cs->mgr_ver >= 2u) wl_data_device_release(cs->dev);
        else wl_data_device_destroy(cs->dev);
        cs->dev = NULL;
    }
    if (cs->mgr) { wl_data_device_manager_destroy(cs->mgr); cs->mgr = NULL; }
    free(cs->buf);
    free(cs->pend);
    memset(cs, 0, sizeof(*cs));
}

static WlClipState *wl_clip_acquire(LinuxShell *s) {
    if (!s) return NULL;
    pthread_mutex_lock(&g_wl_clip_mu);
    WlClipState *slot = NULL;
    for (uint32_t i = 0u; i < UI_MAX_WINDOWS; i++) {
        if (g_wl_clip[i].owner == s) { slot = &g_wl_clip[i]; break; }
        if (!slot && g_wl_clip[i].owner == NULL) slot = &g_wl_clip[i];
    }
    if (slot) {
        wl_clip_destroy_slot(slot);
        slot->owner = s;
    }
    pthread_mutex_unlock(&g_wl_clip_mu);
    return slot;
}

static void wl_clip_release(const LinuxShell *s) {
    if (!s) return;
    pthread_mutex_lock(&g_wl_clip_mu);
    for (uint32_t i = 0u; i < UI_MAX_WINDOWS; i++) {
        if (g_wl_clip[i].owner == s) {
            wl_clip_destroy_slot(&g_wl_clip[i]);
            break;
        }
    }
    pthread_mutex_unlock(&g_wl_clip_mu);
}

static void wl_clip_set_serial(const LinuxShell *s, uint32_t ser) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return;
    cs->last_serial = ser;
    cs->has_serial = true;
}

static int wl_clip_mime_rank(const char *mime) {
    if (!mime) return 0;
    if (strcmp(mime, "text/plain;charset=utf-8") == 0) return 3;
    if (strcmp(mime, "UTF8_STRING") == 0) return 2;
    if (strcmp(mime, "text/plain") == 0) return 1;
    return 0;
}

// Kinds of pictures from worst to best. A kind is its place here plus one.
static const char *const wl_clip_images[] = { "image/gif", "image/webp", "image/jpeg", "image/png" };

static void wl_clip_record_image(int *best, const char *mime) {
    for (int i = (int)(sizeof(wl_clip_images) / sizeof(wl_clip_images[0])); i > *best; i--) {
        if (strcmp(mime, wl_clip_images[i - 1]) == 0) { *best = i; return; }
    }
}

static uint64_t wl_clip_copy_out(const uint8_t *src, size_t slen, uint8_t *out, uint64_t cap) {
    if (!src || slen == 0u) return 0uLL;
    if (!out || cap == 0uLL) return (uint64_t)slen;
    if ((uint64_t)slen > cap) return 0uLL;
    memcpy(out, src, slen);
    if ((uint64_t)slen < cap) out[slen] = 0u;
    return (uint64_t)slen;
}

static void wl_clip_record_mime(char *dst, size_t dst_cap, int *rank_io, const char *mime) {
    int rk = wl_clip_mime_rank(mime);
    if (rk <= *rank_io) return;
    size_t ml = strlen(mime);
    if (ml == 0u || ml >= dst_cap) return;
    memcpy(dst, mime, ml + 1u);
    *rank_io = rk;
}

static void wl_clip_offer_ev(void *d, struct wl_data_offer *offer, const char *mime) {
    WlClipState *cs = (WlClipState *)d;
    if (!cs || !offer || !mime) return;
    for (uint32_t i = 0u; i < WL_CLIP_PENDING_CAP; i++) {
        if (cs->pending_offers[i].offer == offer) {
            wl_clip_record_mime(cs->pending_offers[i].mime, WL_CLIP_MIME_CAP, &cs->pending_offers[i].rank, mime);
            wl_clip_record_image(&cs->pending_offers[i].image, mime);
            if (strcmp(mime, WL_CLIP_FILES) == 0) cs->pending_offers[i].files = true;
            if (cs->own_type[0] && strcmp(mime, cs->own_type) == 0) cs->pending_offers[i].own = true;
            return;
        }
    }
    if (cs->sel_offer == offer) {
        wl_clip_record_mime(cs->sel_mime, WL_CLIP_MIME_CAP, &cs->sel_rank, mime);
        wl_clip_record_image(&cs->sel_image, mime);
        if (strcmp(mime, WL_CLIP_FILES) == 0) cs->sel_files = true;
    }
}
// Other programs only ever get a copy: after a move, one could delete its files.
static uint32_t wl_drag_action(bool own) { return own ? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE : WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY; }
static void wl_clip_offer_src_actions(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static void wl_clip_offer_action(void *d, struct wl_data_offer *o, uint32_t a) {
    WlClipState *cs = (WlClipState *)d;
    if (cs && o && (o == cs->drag.offer || o == cs->drop.offer)) cs->drag_action = a;
}
static const struct wl_data_offer_listener wl_clip_offer_l = {
    .offer = wl_clip_offer_ev,
    .source_actions = wl_clip_offer_src_actions,
    .action = wl_clip_offer_action,
};

static WlClipOffer wl_clip_take_pending(WlClipState *cs, struct wl_data_offer *id) {
    WlClipOffer got = { .offer = id };
    for (uint32_t i = 0u; i < WL_CLIP_PENDING_CAP; i++) {
        if (cs->pending_offers[i].offer != id) continue;
        got = cs->pending_offers[i];
        memset(&cs->pending_offers[i], 0, sizeof(cs->pending_offers[i]));
        break;
    }
    return got;
}

static void wl_clip_dd_offer(void *d, struct wl_data_device *dev, struct wl_data_offer *id) {
    (void)dev;
    if (!id) return;
    WlClipState *cs = (WlClipState *)d;
    if (!cs) { wl_data_offer_destroy(id); return; }
    uint32_t slot = WL_CLIP_PENDING_CAP;
    for (uint32_t i = 0u; i < WL_CLIP_PENDING_CAP; i++) {
        if (!cs->pending_offers[i].offer) { slot = i; break; }
    }
    if (slot == WL_CLIP_PENDING_CAP) {
        if (cs->pending_offers[0].offer) wl_data_offer_destroy(cs->pending_offers[0].offer);
        memmove(&cs->pending_offers[0], &cs->pending_offers[1], (WL_CLIP_PENDING_CAP - 1u) * sizeof(WlClipOffer));
        slot = WL_CLIP_PENDING_CAP - 1u;
        memset(&cs->pending_offers[slot], 0, sizeof(WlClipOffer));
    }
    cs->pending_offers[slot].offer = id;
    wl_data_offer_add_listener(id, &wl_clip_offer_l, cs);
}

// Tells the app where a drag is and what it holds (see UI_EV_DRAG). A drag that holds nothing we can read
// stays unknown to it.
static void wl_clip_drag_tell(const WlClipState *cs, uint32_t step) {
    uint32_t has = (cs->drag.files ? UI_DRAG_FILES : 0u) | (cs->drag.image != 0 ? UI_DRAG_IMAGE : 0u) | (cs->drag.rank != 0 ? UI_DRAG_TEXT : 0u) | (cs->drag.own ? UI_DRAG_OWN : 0u);
    if (has != 0u) push_point(cs->owner, UI_EV_DRAG, step | has, cs->drag_x, cs->drag_y);
}

static void wl_clip_drag_at(WlClipState *cs, wl_fixed_t x, wl_fixed_t y) {
    double us = (double)ui_scale_of(cs->owner);
    cs->drag_x = wl_fixed_to_double(x) / us;
    cs->drag_y = wl_fixed_to_double(y) / us;
    wl_clip_drag_tell(cs, UI_DRAG_OVER);
}

static void wl_clip_dd_enter(void *d, struct wl_data_device *dev, uint32_t ser, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *id) {
    (void)dev;
    WlClipState *cs = (WlClipState *)d;
    if (!cs) { if (id) wl_data_offer_destroy(id); return; }
    if (cs->drag.offer && cs->drag.offer != id) wl_data_offer_destroy(cs->drag.offer);
    memset(&cs->drag, 0, sizeof(cs->drag));
    if (!id) return;
    cs->drag = wl_clip_take_pending(cs, id);
    cs->drag_serial = ser;
    cs->drag_ok = false;
    cs->drag_action = 0u;
    wl_data_offer_accept(id, ser, NULL);
    if (cs->out.held) { wl_out_enter(cs, sf, x, y); return; }
    // The shadow is no place to drop on.
    if (sf == cs->owner->wl_surf) wl_clip_drag_at(cs, x, y);
}

static void wl_clip_dd_leave(void *d, struct wl_data_device *dev) {
    (void)dev;
    WlClipState *cs = (WlClipState *)d;
    if (!cs || !cs->drag.offer) return;
    if (cs->out.held) { wl_out_leave(cs); return; }
    wl_clip_drag_tell(cs, UI_DRAG_LEFT);
    wl_data_offer_destroy(cs->drag.offer);
    memset(&cs->drag, 0, sizeof(cs->drag));
}
static void wl_clip_dd_motion(void *d, struct wl_data_device *dev, uint32_t tm, wl_fixed_t x, wl_fixed_t y) {
    (void)dev; (void)tm;
    WlClipState *cs = (WlClipState *)d;
    if (!cs || !cs->drag.offer) return;
    if (cs->out.held) wl_out_at(cs, x, y);
    else wl_clip_drag_at(cs, x, y);
}
static void wl_clip_dd_drop(void *d, struct wl_data_device *dev) {
    (void)dev;
    WlClipState *cs = (WlClipState *)d;
    if (!cs || !cs->drag.offer) return;
    if (cs->out.held) { wl_out_drop(cs); return; }
    if (!cs->drag_ok) { wl_clip_dd_leave(d, dev); return; }
    if (cs->drop.offer) wl_data_offer_destroy(cs->drop.offer);
    wl_clip_drag_tell(cs, UI_DRAG_DROPPED);
    cs->drop = cs->drag;
    memset(&cs->drag, 0, sizeof(cs->drag));
}

static void wl_clip_dd_selection(void *d, struct wl_data_device *dev, struct wl_data_offer *id) {
    (void)dev;
    WlClipState *cs = (WlClipState *)d;
    if (!cs) { if (id) wl_data_offer_destroy(id); return; }
    if (cs->sel_offer && cs->sel_offer != id) wl_data_offer_destroy(cs->sel_offer);
    cs->sel_offer = NULL;
    cs->sel_mime[0] = '\0';
    cs->sel_rank = 0;
    cs->sel_image = 0;
    cs->sel_files = false;
    wl_clip_clear_pend(cs);
    if (id) {
        WlClipOffer got = wl_clip_take_pending(cs, id);
        cs->sel_offer = id;
        memcpy(cs->sel_mime, got.mime, WL_CLIP_MIME_CAP);
        cs->sel_rank = got.rank;
        cs->sel_image = got.image;
        cs->sel_files = got.files;
    }
    if (!cs->owns_sel) {
        cs->has_local = false;
        free(cs->buf);
        cs->buf = NULL;
        cs->len = 0u;
    }
}

static const struct wl_data_device_listener wl_clip_dd_l = {
    .data_offer = wl_clip_dd_offer,
    .enter = wl_clip_dd_enter,
    .leave = wl_clip_dd_leave,
    .motion = wl_clip_dd_motion,
    .drop = wl_clip_dd_drop,
    .selection = wl_clip_dd_selection,
};

static inline uint64_t wl_clip_add_ns(uint64_t base, uint64_t delta) {
    return base <= UINT64_MAX - delta ? base + delta : UINT64_MAX;
}

// Waits for fd readiness in bounded slices until deadline (CLOCK_MONOTONIC ns).
// Returns 1 with *revents_out set when ready, 0 on deadline, or -1 on poll error.
static int wl_clip_poll_fd(int fd, short events, uint64_t deadline, short *revents_out) {
    if (revents_out) *revents_out = 0;
    for (;;) {
        uint64_t now = mono_ns();
        if (now >= deadline) return 0;
        uint64_t rem_ns = deadline - now;
        uint64_t rem_ms = rem_ns / 1000000uLL + ((rem_ns % 1000000uLL) != 0uLL ? 1uLL : 0uLL);
        int rem = rem_ms > WL_CLIP_POLL_SLICE_MS ? (int)WL_CLIP_POLL_SLICE_MS : (int)rem_ms;
        struct pollfd pfd = { .fd = fd, .events = events };
        int pr = poll(&pfd, 1, rem);
        if (pr < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (pr == 0 || pfd.revents == 0) continue;
        if (revents_out) *revents_out = pfd.revents;
        return 1;
    }
}

static void wl_clip_write_fd(int fd, const uint8_t *data, size_t nbytes) {
    if (fd < 0 || !data || nbytes == 0u) return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    sigset_t pset, old_set, pend_before;
    sigemptyset(&pset);
    sigaddset(&pset, SIGPIPE);
    sigemptyset(&old_set);
    sigemptyset(&pend_before);
    bool masked = pthread_sigmask(SIG_BLOCK, &pset, &old_set) == 0;
    bool had_pend = masked && sigpending(&pend_before) == 0 && sigismember(&pend_before, SIGPIPE) == 1;
    bool got_epipe = false;
    uint64_t start_ns = mono_ns();
    uint64_t deadline = wl_clip_add_ns(start_ns, WL_CLIP_WRITE_TIMEOUT_NS);
    uint64_t hard_end = wl_clip_add_ns(start_ns, WL_CLIP_WRITE_HARD_TIMEOUT_NS);
    bool progressed = false;
    size_t off = 0u;
    while (off < nbytes) {
        if (mono_ns() >= hard_end) break;
        ssize_t wr = write(fd, data + off, nbytes - off);
        if (wr > 0) {
            off += (size_t)wr;
            progressed = true;
            continue;
        }
        if (wr < 0 && errno == EINTR) continue;
        if (wr < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (progressed) {
                uint64_t ext = wl_clip_add_ns(mono_ns(), WL_CLIP_WRITE_TIMEOUT_NS);
                deadline = ext < hard_end ? ext : hard_end;
                progressed = false;
            }
            short revents = 0;
            if (wl_clip_poll_fd(fd, POLLOUT, deadline, &revents) <= 0
                || (revents & (POLLERR | POLLHUP | POLLNVAL))) {
                break;
            }
            continue;
        }
        if (wr < 0 && errno == EPIPE) got_epipe = true;
        break;
    }
    if (masked) {
        if (got_epipe && !had_pend) {
            struct timespec zero = { 0, 0 };
            while (sigtimedwait(&pset, NULL, &zero) < 0 && errno == EINTR) {}
        }
        (void)pthread_sigmask(SIG_SETMASK, &old_set, NULL);
    }
}

static uint8_t *wl_clip_read_fd(int fd, size_t *out_len) {
    if (out_len) *out_len = 0u;
    if (fd < 0 || !out_len) return NULL;
    uint8_t *tmp = NULL;
    size_t got_len = 0u, got_cap = 0u;
    bool eof = false, failed = false;
    uint64_t start_ns = mono_ns();
    uint64_t deadline = wl_clip_add_ns(start_ns, WL_CLIP_TIMEOUT_NS);
    uint64_t hard_end = wl_clip_add_ns(start_ns, WL_CLIP_HARD_TIMEOUT_NS);
    while (!eof && !failed) {
        short revents = 0;
        if (wl_clip_poll_fd(fd, POLLIN, deadline, &revents) <= 0) break;
        if (revents & (POLLERR | POLLNVAL)) { failed = true; break; }
        if (revents & (POLLIN | POLLHUP)) {
            bool grew = false;
            for (;;) {
                if (mono_ns() >= hard_end) break;
                if (got_len == WL_CLIP_MAX) {
                    uint8_t extra = 0u;
                    ssize_t er = read(fd, &extra, 1u);
                    if (er == 0) { eof = true; break; }
                    if (er > 0) { failed = true; break; }
                    if (errno == EINTR) continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    failed = true;
                    break;
                }
                if (got_cap < WL_CLIP_MAX && got_cap - got_len < 4096u) {
                    size_t ncap = got_cap > 0u ? got_cap * 2u : 4096u;
                    if (ncap > WL_CLIP_MAX) ncap = WL_CLIP_MAX;
                    uint8_t *nbuf = realloc(tmp, ncap);
                    if (!nbuf) { failed = true; break; }
                    tmp = nbuf;
                    got_cap = ncap;
                }
                ssize_t rd = read(fd, tmp + got_len, got_cap - got_len);
                if (rd > 0) {
                    got_len += (size_t)rd;
                    grew = true;
                    continue;
                }
                if (rd == 0) { eof = true; break; }
                if (errno == EINTR) continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                failed = true;
                break;
            }
            if (grew) {
                uint64_t ext = wl_clip_add_ns(mono_ns(), WL_CLIP_TIMEOUT_NS);
                deadline = ext < hard_end ? ext : hard_end;
            }
        }
    }
    if (failed || !eof || !tmp || got_len == 0u) {
        free(tmp);
        return NULL;
    }
    *out_len = got_len;
    return tmp;
}

static bool wl_clip_flush_receive(LinuxShell *s, int read_fd) {
    uint64_t flush_deadline = 0uLL;
    bool has_flush_deadline = false;
    while (wl_display_flush(s->wl_dpy) < 0) {
        if (errno != EAGAIN) {
            close(read_fd);
            shell_die(s);
            return false;
        }
        if (!has_flush_deadline) {
            flush_deadline = wl_clip_add_ns(mono_ns(), WL_CLIP_TIMEOUT_NS);
            has_flush_deadline = true;
        }
        short revents = 0;
        if (wl_clip_poll_fd(wl_display_get_fd(s->wl_dpy), POLLOUT, flush_deadline, &revents) <= 0
            || (revents & (POLLERR | POLLHUP | POLLNVAL))) {
            close(read_fd);
            if (revents & (POLLERR | POLLHUP | POLLNVAL)) shell_die(s);
            return false;
        }
    }
    return true;
}

static void wl_clip_ds_target(void *d, struct wl_data_source *src, const char *mime) { (void)d; (void)src; (void)mime; }
static void wl_clip_ds_send(void *d, struct wl_data_source *src, const char *mime, int32_t fd) {
    WlClipState *cs = (WlClipState *)d;
    if (cs && cs->src == src && cs->buf && cs->len > 0u && wl_clip_mime_rank(mime) > 0) {
        wl_clip_write_fd(fd, cs->buf, cs->len);
    }
    if (fd >= 0) close(fd);
}
static void wl_clip_ds_cancelled(void *d, struct wl_data_source *src) {
    WlClipState *cs = (WlClipState *)d;
    if (cs && cs->src == src) {
        cs->src = NULL;
        cs->owns_sel = false;
        cs->has_local = false;
        free(cs->buf);
        cs->buf = NULL;
        cs->len = 0u;
    }
    if (src) wl_data_source_destroy(src);
}
static void wl_clip_ds_dnd_drop(void *d, struct wl_data_source *src) { (void)d; (void)src; }
static void wl_clip_ds_dnd_fin(void *d, struct wl_data_source *src) { (void)d; (void)src; }
static void wl_clip_ds_action(void *d, struct wl_data_source *src, uint32_t a) { (void)d; (void)src; (void)a; }
static const struct wl_data_source_listener wl_clip_ds_l = {
    .target = wl_clip_ds_target,
    .send = wl_clip_ds_send,
    .cancelled = wl_clip_ds_cancelled,
    .dnd_drop_performed = wl_clip_ds_dnd_drop,
    .dnd_finished = wl_clip_ds_dnd_fin,
    .action = wl_clip_ds_action,
};

static void wl_clip_ensure_device(LinuxShell *s) {
    if (!s || !s->wl_seat) return;
    WlClipState *cs = wl_clip_find(s);
    if (!cs || cs->dev || !cs->mgr) return;
    cs->dev = wl_data_device_manager_get_data_device(cs->mgr, s->wl_seat);
    if (cs->dev) wl_data_device_add_listener(cs->dev, &wl_clip_dd_l, cs);
}

#include "primary_linux.h"

static void toplevel_min_size(LinuxShell *s) {
    float ui_sc = ui_scale_of(s);
    int32_t mw = s->min_w_pt > 0.0f ? (int32_t)lroundf(s->min_w_pt * ui_sc) : 0;
    int32_t mh = s->min_h_pt > 0.0f ? (int32_t)lroundf(s->min_h_pt * ui_sc) : 0;
    xdg_toplevel_set_min_size(s->xdg_top, mw, mh);
}

UI_LINUX_INTERNAL void sync_wayland_min_size(LinuxShell *s) {
    if (!s || s->kind != UI_SURFACE_WAYLAND || !s->xdg_top) return;
    toplevel_min_size(s);
    // The shown buffer may not divide by a pending scale, a fatal error to commit: the next frame commits both.
    if (s->wl_surf && !s->wl_scale_pending) wl_surface_commit(s->wl_surf);
    if (s->wl_dpy) (void)wl_display_flush(s->wl_dpy);
}

// A keymap is `size` bytes and its trailing NUL is optional: niri sends none. NULs that pad the end
// are dropped; one inside the text is refused.
static struct xkb_keymap *parse_keymap(struct xkb_context *ctx, const char *text, size_t size) {
    size_t len = strnlen(text, size);
    for (size_t i = len; i < size; i++) {
        if (text[i] != '\0') return NULL;
    }
    if (len == 0u) return NULL;
    return xkb_keymap_new_from_buffer(ctx, text, len, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
}

static void kbd_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t size) {
    (void)k;
    LinuxShell *s = d;
    if (fmt == WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP) {
        compose_reset(s);
        if (s->xkb_st) { xkb_state_unref(s->xkb_st); s->xkb_st = NULL; }
        if (s->xkb_map) { xkb_keymap_unref(s->xkb_map); s->xkb_map = NULL; }
        if (fd >= 0) close(fd);
        return;
    }
    if (fmt == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && fd >= 0 && size > 0u && s->xkb_ctx) {
        struct stat st;
        if (fstat(fd, &st) == 0 && st.st_size > 0 && (uint64_t)st.st_size >= (uint64_t)size) {
            char *str = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
            if (str != MAP_FAILED) {
                struct xkb_keymap *map = parse_keymap(s->xkb_ctx, str, (size_t)size);
                munmap(str, size);
                if (map) {
                    struct xkb_state *nst = xkb_state_new(map);
                    if (nst) {
                        compose_reset(s);
                        if (s->xkb_st) xkb_state_unref(s->xkb_st);
                        if (s->xkb_map) xkb_keymap_unref(s->xkb_map);
                        s->xkb_map = map;
                        s->xkb_st = nst;
                    } else {
                        xkb_keymap_unref(map);
                    }
                }
            }
        }
    }
    if (fd >= 0) close(fd);
}
static void kbd_enter(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf, struct wl_array *keys) {
    (void)k; (void)sf; (void)keys;
    LinuxShell *s = d;
    if (s->no_key) return;
    wl_clip_set_serial(s, ser);
    set_focus(s, true);
}
// The pointer may stay over the surface after the keyboard stops reporting modifiers.
static void reset_keyboard_state(LinuxShell *s) {
    s->rep_active = false;
    compose_reset(s);
    if (s->xkb_st) xkb_state_update_mask(s->xkb_st, 0, 0, 0, 0, 0, 0);
}
static void kbd_leave(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf) {
    (void)k; (void)ser; (void)sf;
    LinuxShell *s = d;
    reset_keyboard_state(s);
    set_focus(s, false);
}
// A key or a click can move the caret off the text an input method committed.
static void ti_caret_moved(LinuxShell *s) {
#if UI_LINUX_HAS_TEXT_INPUT
    s->ti_tail_len = 0u;
#else
    (void)s;
#endif
}
static void kbd_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t state) {
    (void)k; (void)t;
    LinuxShell *s = d;
    if (s->no_key) return;
    uint32_t kc = key + 8u;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        wl_clip_set_serial(s, ser);
        ti_caret_moved(s);
        key_down(s, kc);
        if (s->xkb_map && s->rep_rate > 0 && xkb_keymap_key_repeats(s->xkb_map, kc)) {
            s->rep_active = true;
            s->rep_key = kc;
            s->rep_next_ns = mono_ns() + (uint64_t)s->rep_delay_ms * 1000000uLL;
        }
    } else if (s->rep_active && s->rep_key == kc) {
        s->rep_active = false;
    }
}
static void kbd_mods(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)k; (void)ser;
    LinuxShell *s = d;
    if (s->no_key) return;
    if (s->xkb_st) {
        xkb_state_update_mask(s->xkb_st, dep, lat, lock, 0, 0, grp);
        ui_linux_push(s, (HostEvent){ .kind = EV_MODS, .mods = xkb_mods(s->xkb_st), .t_ns = mono_ns() });
    }
}
static void kbd_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    (void)k;
    LinuxShell *s = d;
    if (rate <= 0) {
        s->rep_rate = 0;
        s->rep_active = false;
    } else {
        s->rep_rate = rate > 1000 ? 1000 : rate;
    }
    s->rep_delay_ms = delay > 0 ? delay : 400;
}
static const struct wl_keyboard_listener kbd_l = {
    .keymap = kbd_keymap, .enter = kbd_enter, .leave = kbd_leave,
    .key = kbd_key, .modifiers = kbd_mods, .repeat_info = kbd_repeat,
};

#include "frame_linux.h"
#include "drag_out_wayland.h"
#include "blur_linux.h"

// The compositor accepts only the latest enter serial, even for the default arrow.
static bool apply_cursor(LinuxShell *s, uint32_t kind) {
    static const uint32_t shapes[] = {
        [UI_CURSOR_DEFAULT]   = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT,
        [UI_CURSOR_POINTER]   = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER,
        [UI_CURSOR_TEXT]      = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT,
        [UI_CURSOR_RESIZE_EW] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
        [UI_CURSOR_RESIZE_NS] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
        [UI_CURSOR_GRABBING]  = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING,
        [UI_CURSOR_RESIZE_ALL] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_SCROLL,
    };
    if (!s->cur_mgr || !s->wl_ptr || (!s->ptr_inside && s->frame_edge == 0u)) return true;
    if (!s->cur_dev) {
        s->cur_dev = wp_cursor_shape_manager_v1_get_pointer(s->cur_mgr, s->wl_ptr);
        if (!s->cur_dev) return false;
    }
    if (kind == UI_CURSOR_HIDDEN && !s->frame_edge && !s->edge_cursor) {
        wl_pointer_set_cursor(s->wl_ptr, s->ptr_serial, NULL, 0, 0);
        if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return false; }
        return true;
    }
    uint32_t shape = kind == UI_CURSOR_HIDDEN ? shapes[UI_CURSOR_DEFAULT] : shapes[kind];
    switch (s->frame_edge ? s->frame_edge : s->edge_cursor) {
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_LEFT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_RIGHT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE; break;
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE; break;
        default: break;
    }
    wp_cursor_shape_device_v1_set_shape(s->cur_dev, s->ptr_serial, shape);
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return false; }
    return true;
}

UI_LINUX_INTERNAL uint64_t wayland_set_cursor(LinuxShell *s, uint32_t kind) {
    if (!s || !s->cur_mgr || !s->wl_dpy || !apply_cursor(s, kind)) return 0uLL;
    s->cur_kind = kind;
    return 1uLL;
}

// Over the shadow, whose surface `side` it is on, the pointer is outside the window: the app hears nothing unless it holds
// a button.
static void frame_pointed(LinuxShell *s, wl_fixed_t x, wl_fixed_t y, int side) {
    struct UiFrame *f = s->frame;
    if (side >= 0) f->under = side;
    FrameRect at, from;
    shadow_side(f->under, (int32_t)f->w, (int32_t)f->h, &at, &from);
    uint32_t edge = frame_edge(at.x + wl_fixed_to_double(x), at.y + wl_fixed_to_double(y), f->w, f->h);
    if (side < 0 && edge == s->frame_edge) return;
    s->frame_edge = edge;
    (void)apply_cursor(s, s->cur_kind);
}

// The pointer is at this point of the window, or of the shadow under it.
static void ptr_place(LinuxShell *s, wl_fixed_t x, wl_fixed_t y) {
    double us = (double)ui_scale_of(s);
    bool off = s->frame && s->frame->held;
    s->ptr_x = (wl_fixed_to_double(x) + (off ? s->frame->off_x : 0)) / us;
    s->ptr_y = (wl_fixed_to_double(y) + (off ? s->frame->off_y : 0)) / us;
    push_point(s, EV_MOVE, xkb_mods(s->xkb_st), s->ptr_x, s->ptr_y);
}

static void ptr_enter(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
    (void)p;
    LinuxShell *s = d;
    int side = 0;
    if (frame_owns(s, sf, &side)) {
        struct UiFrame *f = s->frame;
        f->held = s->left_buttons != 0u;
        if (!f->held) {
            s->ptr_serial = ser;
            frame_pointed(s, x, y, side);
            return;
        }
        FrameRect at, from;
        f->under = side;
        shadow_side(side, (int32_t)f->w, (int32_t)f->h, &at, &from);
        f->off_x = at.x;
        f->off_y = at.y;
    } else if (!sf || sf != s->wl_surf || !ui_shell_core_is_visible(&s->core)) return;
    s->frame_edge = 0u;
    s->ptr_serial = ser;
    s->ptr_inside = true;
    s->ptr_buttons |= s->left_buttons;
    s->left_buttons = 0u;
    (void)apply_cursor(s, s->cur_kind);
    // Report the entry point so hover and a wheel before motion hit what is under the pointer.
    ptr_place(s, x, y);
}
static void ptr_scroll(LinuxShell *s);
// Nothing is under a pointer that has left: the scene sees it move outside the window. As on macOS,
// not while the button is down, when the move would drag what it holds there.
static void pointer_left(LinuxShell *s) {
    bool dragging = s->ptr_buttons != 0u;
    s->ptr_inside = false;
    s->ptr_buttons = 0u;
    // Fingers still down scroll the next window from here on.
    s->axis.stopped = true;
    ptr_scroll(s);
    if (!dragging) push_point(s, EV_MOVE, xkb_mods(s->xkb_st), -1.0, -1.0);
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *sf) {
    (void)p; (void)ser;
    LinuxShell *s = d;
    if (s->frame_edge != 0u) { s->frame_edge = 0u; return; }
    bool held = s->frame && s->frame->held;
    if (sf && sf != s->wl_surf && !held) return;
    if (held) s->frame->held = false;
    // KWin goes from the window to its shadow and back in one event, also with a button down.
    uint8_t down = s->wl_seat_ver >= 5u ? s->ptr_buttons : 0u;
    pointer_left(s);
    s->left_buttons = down;
}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)t;
    LinuxShell *s = d;
    if (s->frame_edge != 0u) { frame_pointed(s, x, y, -1); return; }
    ptr_place(s, x, y);
}
static inline bool wayland_button_code(uint32_t button, uint32_t *out) {
    switch (button) {
        case 0x110u: *out = UI_BUTTON_LEFT; return true;
        case 0x111u: *out = UI_BUTTON_RIGHT; return true;
        case 0x112u: *out = UI_BUTTON_MIDDLE; return true;
        default: return false;
    }
}
// A press and a release carry the point they happened at, so the host can tell a click from a drag.
static void ptr_button(void *d, struct wl_pointer *p, uint32_t ser, uint32_t t, uint32_t button, uint32_t state) {
    (void)p; (void)t;
    LinuxShell *s = d;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        wl_clip_set_serial(s, ser);
        s->press_serial = ser;
        ti_caret_moved(s);
    }
    uint32_t btn = 0u;
    if (s->frame_edge != 0u) {
        if (state == WL_POINTER_BUTTON_STATE_PRESSED && button == 0x110u && s->xdg_top) xdg_toplevel_resize(s->xdg_top, s->wl_seat, ser, s->frame_edge);
        return;
    }
    if (wayland_button_code(button, &btn)) {
        bool pressed = state == WL_POINTER_BUTTON_STATE_PRESSED;
        uint8_t bit = (uint8_t)(1u << btn);
        if (pressed) s->ptr_buttons |= bit; else s->ptr_buttons &= (uint8_t)~bit;
        if (!pressed && btn == UI_BUTTON_LEFT) wl_out_released(s);
        push_point(s, pressed ? EV_DOWN : EV_UP, xkb_mods(s->xkb_st) | (btn << UI_BUTTON_SHIFT), s->ptr_x, s->ptr_y);
        struct UiFrame *f = s->frame;
        if (f && f->held && s->ptr_buttons == 0u) {
            // It is only the shadow again.
            f->held = false;
            double us = (double)ui_scale_of(s);
            wl_fixed_t x = wl_fixed_from_double(s->ptr_x * us - f->off_x), y = wl_fixed_from_double(s->ptr_y * us - f->off_y);
            pointer_left(s);
            frame_pointed(s, x, y, f->under);
        }
    } else if (state == WL_POINTER_BUTTON_STATE_PRESSED && button >= 0x113u && button <= 0x116u) {
        // BTN_SIDE and BTN_BACK, BTN_EXTRA and BTN_FORWARD: which pair a mouse sends is up to its maker.
        bool back = button == 0x113u || button == 0x116u;
        ui_linux_push(s, (HostEvent){ .kind = EV_KEY, .mods = xkb_mods(s->xkb_st), .a = back ? UI_KEY_BACK : UI_KEY_FORWARD, .t_ns = mono_ns() });
    }
}
// One EV_SCROLL a frame, both axes in it. Wayland scrolls down and right by positive amounts; the
// Mac's deltas, which these are, run the other way. A wheel notch is 40 points, three terminal lines,
// or a part of it on a high-resolution wheel. Fingers move the content as far as they move.
static void ptr_scroll(LinuxShell *s) {
    if (s->frame_edge != 0u) memset(&s->axis, 0, sizeof(s->axis));
    if (!s->axis.moved && !s->axis.stopped) return;
    uint32_t mods = xkb_mods(s->xkb_st);
    int32_t out[2] = { 0, 0 };
    double us = (double)ui_scale_of(s);
    for (uint32_t i = 0; i < 2u; i++) {
        double pt = s->axis.fine ? s->axis.by[i] / us
                  : (s->axis.notch[i] != 0 ? (double)s->axis.notch[i] / 3.0 : s->axis.by[i] * 2.4);
        double want = s->axis_rest[i] - pt * 16.0;
        double whole = round(want);
        out[i] = clamp_fp16(whole / 16.0);
        s->axis_rest[i] = want - whole;
    }
    if (s->axis.fine) mods |= UI_WHEEL_PRECISE;
    uint32_t phase = UI_WHEEL_PHASE_NONE;
    if (s->axis.fingers && s->axis.moved) {
        phase = s->axis_gesture ? UI_WHEEL_PHASE_CHANGED : UI_WHEEL_PHASE_BEGAN;
        s->axis_gesture = true;
    }
    if (phase != UI_WHEEL_PHASE_NONE || out[0] != 0 || out[1] != 0) {
        ui_linux_push(s, (HostEvent){ .kind = EV_SCROLL, .mods = mods | (phase << UI_WHEEL_PHASE_SHIFT), .a = out[1], .b = out[0], .t_ns = mono_ns() });
    }
    if (s->axis.stopped && s->axis_gesture) {
        s->axis_gesture = false;
        ui_linux_push(s, (HostEvent){ .kind = EV_SCROLL, .mods = mods | (UI_WHEEL_PHASE_ENDED << UI_WHEEL_PHASE_SHIFT), .t_ns = mono_ns() });
    }
    if (s->axis.stopped || !s->axis.fine) s->axis_rest[0] = s->axis_rest[1] = 0.0;
    memset(&s->axis, 0, sizeof(s->axis));
}
static void ptr_frame(void *d, struct wl_pointer *p) { (void)p; ((LinuxShell *)d)->left_buttons = 0u; ptr_scroll(d); }
// A seat older than version 5 sends no frames.
static void ptr_axis_done(LinuxShell *s) { if (s->wl_seat_ver < 5u) ptr_scroll(s); }
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t axis, wl_fixed_t v) {
    (void)p; (void)t;
    LinuxShell *s = d;
    if (axis > WL_POINTER_AXIS_HORIZONTAL_SCROLL) return;
    s->axis.by[axis] += wl_fixed_to_double(v);
    s->axis.moved = true;
    ptr_axis_done(s);
}
static void ptr_source(void *d, struct wl_pointer *p, uint32_t source) {
    (void)p;
    LinuxShell *s = d;
    s->axis.fingers = source == WL_POINTER_AXIS_SOURCE_FINGER;
    s->axis.fine = s->axis.fingers || source == WL_POINTER_AXIS_SOURCE_CONTINUOUS;
}
static void ptr_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t axis) {
    (void)p; (void)t; (void)axis;
    ((LinuxShell *)d)->axis.stopped = true;
}
static void ptr_notch(LinuxShell *s, uint32_t axis, int32_t v120) {
    if (axis <= WL_POINTER_AXIS_HORIZONTAL_SCROLL && v120 > -120000 && v120 < 120000) s->axis.notch[axis] = v120;
}
static void ptr_discrete(void *d, struct wl_pointer *p, uint32_t axis, int32_t v) {
    (void)p;
    if (v > -1000 && v < 1000) ptr_notch(d, axis, v * 120);
}
#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
#define UI_WL_SEAT_VERSION 8u
static void ptr_value120(void *d, struct wl_pointer *p, uint32_t axis, int32_t v) { (void)p; ptr_notch(d, axis, v); }
#else
#define UI_WL_SEAT_VERSION 5u
#endif
static const struct wl_pointer_listener ptr_l = {
    .enter = ptr_enter, .leave = ptr_leave, .motion = ptr_motion, .button = ptr_button, .axis = ptr_axis,
    .frame = ptr_frame, .axis_source = ptr_source, .axis_stop = ptr_stop, .axis_discrete = ptr_discrete,
#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
    .axis_value120 = ptr_value120,
#endif
};

static void release_wl_keyboard(LinuxShell *s) {
    if (!s->wl_kbd) return;
    if (s->wl_seat_ver >= 3u) wl_keyboard_release(s->wl_kbd);
    else wl_keyboard_destroy(s->wl_kbd);
    s->wl_kbd = NULL;
    reset_keyboard_state(s);
}

static void release_wl_pointer(LinuxShell *s) {
    // An unplugged mouse sends no leave.
    if (s->ptr_inside) pointer_left(s);
    s->frame_edge = 0u;
    if (s->frame) s->frame->held = false;
    if (s->cur_dev) { wp_cursor_shape_device_v1_destroy(s->cur_dev); s->cur_dev = NULL; }
    if (!s->wl_ptr) return;
    if (s->wl_seat_ver >= 3u) wl_pointer_release(s->wl_ptr);
    else wl_pointer_destroy(s->wl_ptr);
    s->wl_ptr = NULL;
}

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    LinuxShell *s = d;
    if (!s->no_key && (caps & WL_SEAT_CAPABILITY_KEYBOARD)) {
        if (!s->wl_kbd) {
            s->wl_kbd = wl_seat_get_keyboard(seat);
            if (s->wl_kbd) wl_keyboard_add_listener(s->wl_kbd, &kbd_l, s);
        }
    } else if (s->wl_kbd) {
        release_wl_keyboard(s);
    }
    if (!s->ignores_mouse && (caps & WL_SEAT_CAPABILITY_POINTER)) {
        if (!s->wl_ptr) {
            s->wl_ptr = wl_seat_get_pointer(seat);
            if (s->wl_ptr) wl_pointer_add_listener(s->wl_ptr, &ptr_l, s);
        }
    } else if (s->wl_ptr) {
        release_wl_pointer(s);
    }
}
static void seat_name(void *d, struct wl_seat *seat, const char *name) { (void)d; (void)seat; (void)name; }
static const struct wl_seat_listener seat_l = { .capabilities = seat_caps, .name = seat_name };

static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub, const char *make, const char *model, int32_t tr) {
    (void)pw; (void)ph; (void)sub; (void)make; (void)model;
    LinuxShell *s = d;
    for (uint32_t i = 0; i < s->out_n; i++) {
        if (s->wl_out[i] == o) {
            s->out_x[i] = x;
            s->out_y[i] = y;
            s->out_transform[i] = tr;
        }
    }
}
static void out_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    (void)refresh;
    LinuxShell *s = d;
    for (uint32_t i = 0; i < s->out_n; i++) {
        if (s->wl_out[i] == o && ((flags & WL_OUTPUT_MODE_CURRENT) != 0u || s->out_w_px[i] == 0)) {
            s->out_w_px[i] = w;
            s->out_h_px[i] = h;
        }
    }
}
// Sends the app an EV_RESIZE for a change other than the size.
static void window_news(LinuxShell *s) {
    s->told_live = true;
    ui_linux_request_repaint(s);
}
// As sharp as the sharpest output the window is on; on none, it keeps the scale it has.
static void follow_output_scale(LinuxShell *s) {
    if (s->wl_comp_ver < 3u || s->frac_120 != 0u) return;
    int32_t sc = 0;
    for (uint32_t i = 0; i < s->out_n; i++) if (s->out_shows[i] && s->out_scale[i] > sc) sc = s->out_scale[i];
    if (sc > 4) sc = 4;
    if (sc < 1 || (float)sc == s->scale) return;
    s->scale = (float)sc;
    if (!s->gpu) return;
    resize_gpu_for_shell(s);
    window_news(s);
}
// The compositor renders this window at scale/120: a buffer that size shows pixel for pixel, on a
// surface the viewport gives its size in surface units.
static void frac_scale(void *d, struct wp_fractional_scale_v1 *f, uint32_t scale) {
    (void)f;
    LinuxShell *s = d;
    if (scale < 30u || scale == s->frac_120) return;
    s->frac_120 = scale;
    s->scale = (float)scale / 120.0f;
    if (!s->gpu) return;
    resize_gpu_for_shell(s);
    window_news(s);
}
static const struct wp_fractional_scale_v1_listener frac_l = { .preferred_scale = frac_scale };

static uint32_t frac_px(uint32_t size, uint32_t scale, uint32_t max_dim) {
    uint64_t px = ((uint64_t)size * scale + 60u) / 120u; // to the nearest, halves up, as the protocol says
    return px < 1u ? 1u : (px > max_dim ? max_dim : (uint32_t)px);
}

// Sizes the buffer and the surface for a fractional scale. False leaves both to buffer_scale.
UI_LINUX_INTERNAL bool wayland_resize_exact(LinuxShell *s) {
    if (s->frac_120 == 0u || !s->vp) return false;
    float us = ui_scale_of(s);
    uint32_t w = s->surf_w ? s->surf_w : (uint32_t)fmaxf(roundf((float)s->w_pt * us), 1.0f);
    uint32_t h = s->surf_h ? s->surf_h : (uint32_t)fmaxf(roundf((float)s->h_pt * us), 1.0f);
    uint32_t max_dim = ui_gpu_max_dim(s->gpu);
    if (s->wl_comp_ver >= 3u && s->wl_buffer_scale != 1) {
        wl_surface_set_buffer_scale(s->wl_surf, 1);
        s->wl_buffer_scale = 1;
    }
    s->wl_scale_pending = false;
    wp_viewport_set_destination(s->vp, (int32_t)w, (int32_t)h);
    s->buf_w = frac_px(w, s->frac_120, max_dim);
    s->buf_h = frac_px(h, s->frac_120, max_dim);
    ui_gpu_resize_px(s->gpu, s->buf_w, s->buf_h, effective_scale(s));
    return true;
}

static void out_done(void *d, struct wl_output *o) { (void)o; follow_output_scale(d); }
static void out_scale(void *d, struct wl_output *o, int32_t factor) {
    LinuxShell *s = d;
    for (uint32_t i = 0; i < s->out_n; i++) {
        if (s->wl_out[i] == o) s->out_scale[i] = factor;
    }
}
static const struct wl_output_listener out_l = { .geometry = out_geometry, .mode = out_mode, .done = out_done, .scale = out_scale };

static void output_left(LinuxShell *s, uint32_t out) {
    s->out_shows[out] = false;
    if (s->has_active_out && s->active_out == out) {
        s->has_active_out = false;
        for (uint32_t i = 0; i < s->out_n && !s->has_active_out; i++) {
            if (s->out_shows[i]) { s->active_out = i; s->has_active_out = true; }
        }
    }
    follow_output_scale(s);
}
// libwayland passes NULL for an output already destroyed here, and a removed output's slot is NULL too.
static void wl_surf_enter(void *d, struct wl_surface *surf, struct wl_output *o) {
    (void)surf;
    LinuxShell *s = d;
    for (uint32_t i = 0; o && i < s->out_n; i++) {
        if (s->wl_out[i] == o) {
            s->out_shows[i] = true;
            s->active_out = i;
            s->has_active_out = true;
            follow_output_scale(s);
            break;
        }
    }
}
static void wl_surf_leave(void *d, struct wl_surface *surf, struct wl_output *o) {
    (void)surf;
    LinuxShell *s = d;
    for (uint32_t i = 0; o && i < s->out_n; i++) {
        if (s->wl_out[i] == o) { output_left(s, i); break; }
    }
}
static const struct wl_surface_listener wl_surf_l = { .enter = wl_surf_enter, .leave = wl_surf_leave };

static void wm_ping(void *d, struct xdg_wm_base *b, uint32_t ser) { (void)d; xdg_wm_base_pong(b, ser); }
static const struct xdg_wm_base_listener wm_l = { .ping = wm_ping };

// A configure names the size and states the compositor wants; they take effect when it is acked.
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) {
    (void)t;
    LinuxShell *s = d;
    s->pending_w = w;
    s->pending_h = h;
    s->pending_full = false;
    s->pending_state = 0u;
    const uint32_t *st;
    wl_array_for_each(st, states) {
        switch (*st) {
            case XDG_TOPLEVEL_STATE_FULLSCREEN: s->pending_full = true; s->pending_state |= UI_DISPLAY_WINDOW_FULLSCREEN; break;
            case XDG_TOPLEVEL_STATE_MAXIMIZED: s->pending_state |= UI_DISPLAY_WINDOW_MAXIMIZED; break;
            case XDG_TOPLEVEL_STATE_TILED_TOP: s->pending_state |= UI_DISPLAY_WINDOW_TILED_TOP; break;
            case XDG_TOPLEVEL_STATE_TILED_RIGHT: s->pending_state |= UI_DISPLAY_WINDOW_TILED_RIGHT; break;
            case XDG_TOPLEVEL_STATE_TILED_BOTTOM: s->pending_state |= UI_DISPLAY_WINDOW_TILED_BOTTOM; break;
            case XDG_TOPLEVEL_STATE_TILED_LEFT: s->pending_state |= UI_DISPLAY_WINDOW_TILED_LEFT; break;
            default: break;
        }
    }
}
static void top_close(void *d, struct xdg_toplevel *t) {
    (void)t;
    ui_linux_push((LinuxShell *)d, (HostEvent){ .kind = EV_QUIT, .t_ns = mono_ns() });
}
static const struct xdg_toplevel_listener top_l = { .configure = top_configure, .close = top_close };

static uint32_t wayland_points(const LinuxShell *s, uint32_t size) {
    long pt = lroundf((float)size / ui_scale_of(s));
    return pt < 1L ? 1u : (pt > 16384L ? 16384u : (uint32_t)pt);
}

// The surface becomes w by h units. Two sizes can come to the same points, yet not the same buffer.
static void wayland_set_surface(LinuxShell *s, uint32_t w, uint32_t h) {
    bool moved = w != s->surf_w || h != s->surf_h;
    uint32_t w_pt = wayland_points(s, w), h_pt = wayland_points(s, h);
    s->surf_w = w;
    s->surf_h = h;
    if (w_pt != s->w_pt || h_pt != s->h_pt) {
        set_size(s, w_pt, h_pt);
    } else if (moved && s->frac_120 != 0u && s->gpu) {
        uint32_t bw = s->buf_w, bh = s->buf_h;
        resize_gpu_for_shell(s);
        if (s->buf_w != bw || s->buf_h != bh) push_size(s);
    }
}

static void surf_configure(void *d, struct xdg_surface *xs, uint32_t ser) {
    LinuxShell *s = d;
    xdg_surface_ack_configure(xs, ser);
    // Only a change is news: a configure sent before a fullscreen request repeats the old state.
    if (s->acked_full != s->pending_full) s->fullscreen = s->acked_full = s->pending_full;
    s->configured = true;
    if (s->state != s->pending_state) {
        // The compositor knows no size to go back to for a window that was shown maximized, and leaves it up to us.
        if (s->state == 0u) {
            float us = ui_scale_of(s);
            s->own_w = s->surf_w ? s->surf_w : (uint32_t)fmaxf(roundf((float)s->w_pt * us), 1.0f);
            s->own_h = s->surf_h ? s->surf_h : (uint32_t)fmaxf(roundf((float)s->h_pt * us), 1.0f);
        } else if (s->pending_state == 0u && (s->pending_w <= 0 || s->pending_h <= 0)) {
            s->pending_w = (int32_t)s->own_w;
            s->pending_h = (int32_t)s->own_h;
        }
        s->state = s->pending_state;
        if (s->gpu) window_news(s);
    }
    if (s->pending_w > 0 && s->pending_h > 0) {
        wayland_set_surface(s, (uint32_t)s->pending_w, (uint32_t)s->pending_h);
    }
}
static const struct xdg_surface_listener surf_l = { .configure = surf_configure };

#if UI_LINUX_HAS_TEXT_INPUT
static void ti_copy_str(char *dst, size_t cap, uint32_t *len_out, const char *src) {
    size_t n = src ? ui_utf8_clamp((const uint8_t *)src, strlen(src), cap - 1u) : 0u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
    *len_out = (uint32_t)n;
}

static void ti_drop_pending(LinuxShell *s) {
    s->ti_pending_preedit = false;
    s->ti_preedit_pend_len = 0u;
    s->ti_pending_commit = false;
    s->ti_commit_pend_len = 0u;
    s->ti_del_before = 0u;
    s->ti_del_after = 0u;
}

// Caller holds s->mu.
static void ti_clear_preedit_locked(LinuxShell *s, uint64_t ts) {
    if (s->ime_preedit_len == 0u) return;
    s->ime_preedit_len = 0u;
    s->ime_preedit[0] = '\0';
    (void)ui_linux_push_locked(s, (HostEvent){ .kind = UI_EV_PREEDIT, .t_ns = ts });
}

// The rectangle candidates sit beside, in surface-local units: what the app calls points, times
// ui_scale. The output's scale never enters into it.
static void ti_cursor_rect(const LinuxShell *s, int32_t out[4]) {
    float ui_sc = ui_scale_of(s);
    UiImeCursor c = s->ti_want;
    float x = isfinite(c.x) ? fminf(fmaxf(c.x * ui_sc, -1000000.0f), 1000000.0f) : 0.0f;
    float y = isfinite(c.y) ? fminf(fmaxf(c.y * ui_sc, -1000000.0f), 1000000.0f) : 0.0f;
    float w = (isfinite(c.w) && c.w > 0.0f) ? fminf(c.w * ui_sc, 1000000.0f) : 1.0f;
    float h = (isfinite(c.h) && c.h > 0.0f) ? fminf(c.h * ui_sc, 1000000.0f) : 16.0f;
    // Round the edges, not the size, so the bottom edge is the row's own.
    int32_t x0 = (int32_t)lroundf(x), y0 = (int32_t)lroundf(y);
    int32_t x1 = (int32_t)lroundf(x + w), y1 = (int32_t)lroundf(y + h);
    out[0] = x0;
    out[1] = y0;
    out[2] = x1 > x0 ? x1 - x0 : 1;
    out[3] = y1 > y0 ? y1 - y0 : 1;
}

// Brings the compositor's text input in line with ti_want. Enabling resets everything an input
// method knows, a composition included, so it happens once and later calls only move the cursor.
static void ti_sync(LinuxShell *s) {
    if (!s->ti || !s->ti_focus) return;
    if (s->ti_want.active != 0u) {
        int32_t r[4];
        ti_cursor_rect(s, r);
        if (s->ti_on && memcmp(r, s->ti_rect, sizeof(r)) == 0) return;
        if (!s->ti_on) {
            zwp_text_input_v3_enable(s->ti);
            zwp_text_input_v3_set_content_type(s->ti, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
                                               ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
        }
        zwp_text_input_v3_set_cursor_rectangle(s->ti, r[0], r[1], r[2], r[3]);
        zwp_text_input_v3_commit(s->ti);
        s->ti_commits++;
        if (!s->ti_on) s->ti_on_commit = s->ti_commits;
        s->ti_on = true;
        memcpy(s->ti_rect, r, sizeof(r));
    } else if (s->ti_on) {
        zwp_text_input_v3_disable(s->ti);
        zwp_text_input_v3_commit(s->ti);
        s->ti_commits++;
        s->ti_on = false;
        s->ti_tail_len = 0u;
        ti_drop_pending(s);
    }
}

static void ti_enter(void *d, struct zwp_text_input_v3 *ti, struct wl_surface *surf) {
    (void)ti; (void)surf;
    LinuxShell *s = d;
    s->ti_focus = true;
    s->ti_on = false;
    ti_sync(s);
}
static void ti_leave(void *d, struct zwp_text_input_v3 *ti, struct wl_surface *surf) {
    (void)surf;
    LinuxShell *s = d;
    if (s->ti_on) {
        zwp_text_input_v3_disable(ti);
        zwp_text_input_v3_commit(ti);
        s->ti_commits++;
    }
    s->ti_on = false;
    s->ti_focus = false;
    s->ti_tail_len = 0u;
    ti_drop_pending(s);
    pthread_mutex_lock(&s->mu);
    ti_clear_preedit_locked(s, mono_ns());
    pthread_mutex_unlock(&s->mu);
}
static void ti_preedit(void *d, struct zwp_text_input_v3 *ti, const char *text, int32_t cb, int32_t ce) {
    (void)ti;
    LinuxShell *s = d;
    ti_copy_str(s->ti_preedit_pend, sizeof(s->ti_preedit_pend), &s->ti_preedit_pend_len, text);
    // -1 asks for no caret. The wire has no such thing: put it after the text, where typing goes on.
    int32_t end = (int32_t)s->ti_preedit_pend_len;
    s->ti_preedit_pend_begin = cb < 0 ? end : cb;
    s->ti_preedit_pend_end = ce < 0 ? s->ti_preedit_pend_begin : ce;
    s->ti_pending_preedit = true;
}
static void ti_commit(void *d, struct zwp_text_input_v3 *ti, const char *text) {
    (void)ti;
    LinuxShell *s = d;
    ti_copy_str(s->ti_commit_pend, sizeof(s->ti_commit_pend), &s->ti_commit_pend_len, text);
    s->ti_pending_commit = true;
}
static void ti_delete_surrounding(void *d, struct zwp_text_input_v3 *ti, uint32_t before, uint32_t after) {
    (void)ti;
    LinuxShell *s = d;
    s->ti_del_before = before;
    s->ti_del_after = after;
}

// The shell does not know the text around the caret and never claims to, so an input method should
// not ask to delete it. What it committed a moment ago is the exception: that is still right before
// the caret, and taking it back is one Backspace a character. Anything else is refused.
static void ti_delete_locked(LinuxShell *s, uint32_t before, uint32_t after, uint64_t ts) {
    if (before == 0u || after != 0u || before > s->ti_tail_len) return;
    uint32_t at = s->ti_tail_len - before;
    if (((uint8_t)s->ti_tail[at] & 0xC0u) == 0x80u) return;
    for (uint32_t i = at; i < s->ti_tail_len; i++) {
        if (((uint8_t)s->ti_tail[i] & 0xC0u) == 0x80u) continue;
        (void)ui_linux_push_locked(s, (HostEvent){ .kind = EV_KEY, .a = 127, .t_ns = ts });
    }
    s->ti_tail_len = at;
}

static void ti_keep_tail(LinuxShell *s, const char *text, uint32_t len) {
    uint32_t room = (uint32_t)sizeof(s->ti_tail);
    if (len >= room) {
        text += len - room;
        len = room;
        while (len > 0u && ((uint8_t)*text & 0xC0u) == 0x80u) { text++; len--; }
        s->ti_tail_len = 0u;
    } else if (s->ti_tail_len > room - len) {
        s->ti_tail_len = 0u;
    }
    memcpy(s->ti_tail + s->ti_tail_len, text, len);
    s->ti_tail_len += len;
}

// `done` applies what came since the last one: the old composition goes, then the deletion, then
// the committed text, then the new composition, which is none unless one was sent.
static void ti_done(void *d, struct zwp_text_input_v3 *ti, uint32_t serial) {
    (void)ti;
    LinuxShell *s = d;
    uint64_t ts = mono_ns();
    // Text typed before the input was reset is still text; a composition from then is gone.
    bool stale = !s->ti_on || (int32_t)(serial - s->ti_on_commit) < 0;
    pthread_mutex_lock(&s->mu);
    if (s->ti_del_before > 0u || s->ti_del_after > 0u) {
        ti_clear_preedit_locked(s, ts);
        ti_delete_locked(s, s->ti_del_before, s->ti_del_after, ts);
    }
    if (s->ti_pending_commit && s->ti_commit_pend_len > 0u) {
        bool composed = s->ime_preedit_len > 0u;
        const uint8_t *text = (const uint8_t *)s->ti_commit_pend;
        for (uint32_t at = 0u; at < s->ti_commit_pend_len;) {
            uint32_t left = s->ti_commit_pend_len - at;
            uint32_t n = (uint32_t)ui_utf8_clamp(text + at, left, UI_IME_BUF_CAP - 1u);
            if (n == 0u) break;
            ui_linux_ime_queue_commit_locked(s, text + at, n, composed || left > n || at > 0u, ts);
            at += n;
        }
        ti_keep_tail(s, s->ti_commit_pend, s->ti_commit_pend_len);
    }
    if (s->ti_pending_preedit && s->ti_preedit_pend_len > 0u && !stale) {
        uint32_t plen = s->ti_preedit_pend_len;
        memcpy(s->ime_preedit, s->ti_preedit_pend, plen);
        s->ime_preedit[plen] = '\0';
        s->ime_preedit_len = plen;
        size_t raw_cb = s->ti_preedit_pend_begin > 0 ? (size_t)s->ti_preedit_pend_begin : 0u;
        size_t raw_ce = s->ti_preedit_pend_end > 0 ? (size_t)s->ti_preedit_pend_end : 0u;
        int32_t cb = (int32_t)ui_utf8_clamp((const uint8_t *)s->ime_preedit, plen, raw_cb);
        int32_t ce = (int32_t)ui_utf8_clamp((const uint8_t *)s->ime_preedit, plen, raw_ce);
        if (cb > ce) { int32_t tmp = cb; cb = ce; ce = tmp; }
        (void)ui_linux_push_locked(s, (HostEvent){ .kind = UI_EV_PREEDIT, .mods = plen, .a = cb, .b = ce, .t_ns = ts });
    } else {
        ti_clear_preedit_locked(s, ts);
    }
    pthread_mutex_unlock(&s->mu);
    ti_drop_pending(s);
}
static const struct zwp_text_input_v3_listener ti_l = {
    .enter = ti_enter,
    .leave = ti_leave,
    .preedit_string = ti_preedit,
    .commit_string = ti_commit,
    .delete_surrounding_text = ti_delete_surrounding,
    .done = ti_done,
};
#endif

static void deco_configure(void *d, struct zxdg_toplevel_decoration_v1 *deco, uint32_t mode) {
    (void)deco;
    LinuxShell *s = d;
    if (s->deco_mode == mode) return;
    s->deco_mode = mode;
    if (s->gpu) window_news(s);
}
static const struct zxdg_toplevel_decoration_v1_listener deco_l = { .configure = deco_configure };

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *surface,
                            uint32_t serial, uint32_t width, uint32_t height) {
    LinuxShell *s = data;
    zwlr_layer_surface_v1_ack_configure(surface, serial);
    s->configured = true;
    // Each zero dimension independently leaves the size up to the client.
    float us = ui_scale_of(s);
    wayland_set_surface(s, width ? width : (uint32_t)fmaxf(roundf((float)s->w_pt * us), 1.0f),
                           height ? height : (uint32_t)fmaxf(roundf((float)s->h_pt * us), 1.0f));
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
    (void)surface;
    LinuxShell *s = data;
    wayland_registry(s)->closed = true;
    if (s->gpu) shell_die(s);
}
static const struct zwlr_layer_surface_v1_listener layer_l = {
    .configure = layer_configure, .closed = layer_closed
};

static void layer_size(LinuxShell *s, WaylandRegistry *reg, bool initial) {
    uint32_t horizontal = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    uint32_t vertical = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
    uint32_t edges = reg->request.anchors;
    float scale = ui_scale_of(s);
    // Only opposite anchors permit a compositor-assigned dimension.
    uint32_t w = (edges & horizontal) == horizontal ? 0 : (uint32_t)lroundf(s->w_pt * scale);
    uint32_t h = (edges & vertical) == vertical ? 0 : (uint32_t)lroundf(s->h_pt * scale);
    if (!initial && w == reg->requested_w && h == reg->requested_h) return;
    zwlr_layer_surface_v1_set_size(reg->surface, w, h);
    reg->requested_w = w;
    reg->requested_h = h;
}

static void layer_apply(LinuxShell *s, WaylandRegistry *reg) {
    const LayerRequest *r = &reg->request;
    struct zwlr_layer_surface_v1 *surface = reg->surface;
    zwlr_layer_surface_v1_set_anchor(surface, r->anchors);
    layer_size(s, reg, true);
    zwlr_layer_surface_v1_set_margin(surface, r->top, r->right, r->bottom, r->left);
    zwlr_layer_surface_v1_set_exclusive_zone(surface, r->zone);
    uint32_t keyboard = r->keyboard;
    if (s->no_key || (keyboard == ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND &&
        zwlr_layer_surface_v1_get_version(surface) < ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND_SINCE_VERSION))
        keyboard = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    zwlr_layer_surface_v1_set_keyboard_interactivity(surface, keyboard);
}

// Gives the surface its place on a layer; the caller commits.
static bool create_layer(LinuxShell *s, WaylandRegistry *reg) {
    uint32_t index = reg->request.output;
    struct wl_output *output = index < s->out_n ? s->wl_out[index] : NULL;
    reg->surface = zwlr_layer_shell_v1_get_layer_surface(reg->manager, s->wl_surf,
        output, reg->request.layer, reg->app_id);
    if (!reg->surface || zwlr_layer_surface_v1_add_listener(reg->surface, &layer_l, s) < 0) return false;
    layer_apply(s, reg);
    return true;
}

static void destroy_layer(WaylandRegistry *reg) {
    if (reg && reg->surface) { zwlr_layer_surface_v1_destroy(reg->surface); reg->surface = NULL; }
}

// Commits, and waits for the compositor to answer with a size.
static bool wait_configured(LinuxShell *s) {
    s->configured = false;
    wl_surface_commit(s->wl_surf);
    for (int i = 0; i < 50 && !s->configured; i++) {
        if (wl_display_roundtrip(s->wl_dpy) < 0 || s->dead) { shell_die(s); return false; }
    }
    return s->configured;
}

// Shows a hidden layer surface afresh, on the output in use now. A share of the screen needs its size, which
// only a surface anchored to all four edges is told. Nothing is on screen until a buffer is there.
static bool show_layer(LinuxShell *s, WaylandRegistry *reg) {
    destroy_layer(reg); // one that opened hidden still has its first
    if (has_staged_layer) reg->request = staged_layer;
    LayerRequest want = reg->request;
    bool share = want.share_w > 0u && want.share_h > 0u;
    if (share) reg->request.anchors = 15u;
    bool ok = create_layer(s, reg);
    reg->request = want;
    if (!ok || !wait_configured(s)) return false;
    if (!share) return true;
    uint32_t w = s->surf_w * want.share_w / 100u, h = s->surf_h * want.share_h / 100u;
    zwlr_layer_surface_v1_set_anchor(reg->surface, want.anchors);
    reg->requested_w = w > 0u ? w : 1u;
    reg->requested_h = h > 0u ? h : 1u;
    zwlr_layer_surface_v1_set_size(reg->surface, reg->requested_w, reg->requested_h);
    s->configured = false;
    wl_surface_commit(s->wl_surf);
    for (int i = 0; i < 10 && !s->configured; i++) {
        if (wl_display_roundtrip(s->wl_dpy) < 0 || s->dead) { shell_die(s); return false; }
    }
    // Without an answer the first one stands, and the size is ours to choose.
    if (!s->configured) wayland_set_surface(s, reg->requested_w, reg->requested_h);
    return s->configured = true;
}

static void reg_global(void *d, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
    WaylandRegistry *state = d;
    LinuxShell *s = state->shell;
    WlClipState *drags = strcmp(iface, wl_shm_interface.name) == 0 ? wl_clip_find(s) : NULL;
    if (drags && !drags->shm) drags->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    // Only KWin has it.
    WlClipState *kwin = strcmp(iface, "org_kde_plasma_shell") == 0 ? wl_clip_find(s) : NULL;
    if (kwin) kwin->tells_end = true;
    if (s->is_panel && !state->manager && strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        state->manager = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, ver < 4u ? ver : 4u);
    } else if (strcmp(iface, wl_compositor_interface.name) == 0 && !s->wl_comp) {
        uint32_t bind_ver = ver < 4u ? ver : 4u;
        s->wl_comp = wl_registry_bind(reg, name, &wl_compositor_interface, bind_ver);
        if (s->wl_comp) s->wl_comp_ver = bind_ver;
    } else if (strcmp(iface, xdg_wm_base_interface.name) == 0 && !s->xdg_base) {
        s->xdg_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, ver < 2u ? ver : 2u);
        if (s->xdg_base) xdg_wm_base_add_listener(s->xdg_base, &wm_l, s);
    } else if (strcmp(iface, zxdg_decoration_manager_v1_interface.name) == 0 && !s->deco_mgr) {
        s->deco_mgr = wl_registry_bind(reg, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (strcmp(iface, xdg_activation_v1_interface.name) == 0 && !s->act_mgr) {
        s->act_mgr = wl_registry_bind(reg, name, &xdg_activation_v1_interface, 1);
    } else if (strcmp(iface, wp_cursor_shape_manager_v1_interface.name) == 0 && !s->cur_mgr) {
        s->cur_mgr = wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0 && !s->vp_mgr) {
        s->vp_mgr = wl_registry_bind(reg, name, &wp_viewporter_interface, 1);
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0 && !s->frac_mgr) {
        s->frac_mgr = wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1);
#if UI_LINUX_HAS_TEXT_INPUT
    } else if (strcmp(iface, zwp_text_input_manager_v3_interface.name) == 0 && !s->ti_mgr) {
        s->ti_mgr = wl_registry_bind(reg, name, &zwp_text_input_manager_v3_interface, 1);
#endif
    } else if (strcmp(iface, wl_data_device_manager_interface.name) == 0) {
        WlClipState *cs = wl_clip_find(s);
        if (cs && !cs->mgr) {
            uint32_t bind_ver = ver < 3u ? ver : 3u;
            cs->mgr = wl_registry_bind(reg, name, &wl_data_device_manager_interface, bind_ver);
            if (cs->mgr) {
                cs->mgr_ver = bind_ver;
                wl_clip_ensure_device(s);
            }
        }
    } else if (s->has_shadow && frame_bind(s, reg, name, iface)) {
    } else if (blur_bind(s, reg, name, iface)) {
    } else if (strcmp(iface, zwp_primary_selection_device_manager_v1_interface.name) == 0) {
        if (primary_bind(s, reg, name)) primary_ensure_device(s);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !s->wl_seat) {
        uint32_t bind_ver = ver < UI_WL_SEAT_VERSION ? ver : UI_WL_SEAT_VERSION;
        s->wl_seat = wl_registry_bind(reg, name, &wl_seat_interface, bind_ver);
        if (s->wl_seat) {
            s->wl_seat_ver = bind_ver;
            wl_seat_add_listener(s->wl_seat, &seat_l, s);
            wl_clip_ensure_device(s);
            primary_ensure_device(s);
        }
    } else if (strcmp(iface, wl_output_interface.name) == 0 && ver >= 2u) {
        uint32_t i = 0;
        while (i < s->out_n && s->wl_out[i]) i++;
        struct wl_output *out = i < MAX_OUTPUTS ? wl_registry_bind(reg, name, &wl_output_interface, ver < 3u ? ver : 3u) : NULL;
        if (out) {
            if (i == s->out_n) s->out_n++;
            s->out_scale[i] = 1;
            s->out_transform[i] = (int32_t)WL_OUTPUT_TRANSFORM_NORMAL;
            s->out_name[i] = name;
            s->wl_out[i] = out;
            wl_output_add_listener(out, &out_l, s);
        }
    }
}
static void drop_output(LinuxShell *s, uint32_t i) {
    struct wl_output *out = s->wl_out[i];
    if (out && wl_output_get_version(out) >= WL_OUTPUT_RELEASE_SINCE_VERSION) wl_output_release(out);
    else if (out) wl_output_destroy(out);
    s->wl_out[i] = NULL;
    s->out_x[i] = 0;
    s->out_y[i] = 0;
    s->out_w_px[i] = 0;
    s->out_h_px[i] = 0;
    s->out_scale[i] = 0;
    s->out_transform[i] = (int32_t)WL_OUTPUT_TRANSFORM_NORMAL;
    s->out_name[i] = 0u;
    s->out_shows[i] = false;
}
// An unplugged output may be gone before the surface leaves it.
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) {
    (void)r;
    LinuxShell *s = ((WaylandRegistry *)d)->shell;
    blur_forget(s, name);
    for (uint32_t i = 0; i < s->out_n; i++) {
        if (s->wl_out[i] && s->out_name[i] == name) {
            output_left(s, i);
            drop_output(s, i);
            break;
        }
    }
}
static const struct wl_registry_listener reg_l = { .global = reg_global, .global_remove = reg_remove };

// The lowercase, dash-joined title as the window's app id.
static void app_id_of(const char *title, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; title[i] && o + 1 < cap; i++) {
        char c = title[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        out[o++] = (c == ' ') ? '-' : c;
    }
    out[o] = 0;
}

static void destroy_toplevel(LinuxShell *s) {
    if (s->deco) { zxdg_toplevel_decoration_v1_destroy(s->deco); s->deco = NULL; }
    if (s->xdg_top) { xdg_toplevel_destroy(s->xdg_top); s->xdg_top = NULL; }
    if (s->xdg_surf) { xdg_surface_destroy(s->xdg_surf); s->xdg_surf = NULL; }
    s->pending_w = 0;
    s->pending_h = 0;
    s->pending_full = false;
    s->acked_full = false;
    s->pending_state = 0u;
    s->state = 0u;
    s->deco_mode = 0u;
    s->dressed_w = s->dressed_h = 0u;
}

// Gives the surface its xdg-shell window; the caller commits. On false, destroy_toplevel cleans up.
static bool create_toplevel(LinuxShell *s, const char *app_id) {
    s->xdg_surf = xdg_wm_base_get_xdg_surface(s->xdg_base, s->wl_surf);
    if (!s->xdg_surf) return false;
    xdg_surface_add_listener(s->xdg_surf, &surf_l, s);
    s->xdg_top = xdg_surface_get_toplevel(s->xdg_surf);
    if (!s->xdg_top) return false;
    xdg_toplevel_add_listener(s->xdg_top, &top_l, s);
    xdg_toplevel_set_title(s->xdg_top, s->title);
    xdg_toplevel_set_app_id(s->xdg_top, app_id);
    toplevel_min_size(s);
    if (s->fullscreen) xdg_toplevel_set_fullscreen(s->xdg_top, NULL);
    if (s->deco_mgr) {
        s->deco = zxdg_decoration_manager_v1_get_toplevel_decoration(s->deco_mgr, s->xdg_top);
        if (s->deco) {
            zxdg_toplevel_decoration_v1_add_listener(s->deco, &deco_l, s);
            uint32_t mode = s->is_panel || s->client_deco
                ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
                : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
            zxdg_toplevel_decoration_v1_set_mode(s->deco, mode);
        }
    }
    return true;
}

UI_LINUX_INTERNAL void teardown_wayland(LinuxShell *s) {
    primary_release(s);
    frame_release(s);
    blur_release(s);
    wl_clip_release(s);
#if UI_LINUX_HAS_TEXT_INPUT
    if (s->ti) { zwp_text_input_v3_destroy(s->ti); s->ti = NULL; }
    s->ti_focus = false;
    s->ti_on = false;
    s->ti_commits = 0u;
    if (s->ti_mgr) { zwp_text_input_manager_v3_destroy(s->ti_mgr); s->ti_mgr = NULL; }
#endif
    WaylandRegistry *reg = wayland_registry(s);
    destroy_layer(reg);
    if (reg && reg->manager) {
        if (zwlr_layer_shell_v1_get_version(reg->manager) >= ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION)
            zwlr_layer_shell_v1_destroy(reg->manager);
        else
            wl_proxy_destroy((struct wl_proxy *)reg->manager);
    }
    destroy_toplevel(s);
    wayland_drop_frame(s);
    if (s->frac) { wp_fractional_scale_v1_destroy(s->frac); s->frac = NULL; }
    if (s->vp) { wp_viewport_destroy(s->vp); s->vp = NULL; }
    if (s->frac_mgr) { wp_fractional_scale_manager_v1_destroy(s->frac_mgr); s->frac_mgr = NULL; }
    if (s->vp_mgr) { wp_viewporter_destroy(s->vp_mgr); s->vp_mgr = NULL; }
    s->frac_120 = 0u;
    s->surf_w = s->surf_h = 0u;
    s->buf_w = s->buf_h = 0u;
    if (s->wl_surf) { wl_surface_destroy(s->wl_surf); s->wl_surf = NULL; }
    release_wl_keyboard(s);
    release_wl_pointer(s);
    if (s->cur_mgr) { wp_cursor_shape_manager_v1_destroy(s->cur_mgr); s->cur_mgr = NULL; }
    s->cur_kind = UI_CURSOR_DEFAULT;
    s->ptr_serial = 0u;
    if (s->wl_seat) {
        if (s->wl_seat_ver >= 5u) wl_seat_release(s->wl_seat);
        else wl_seat_destroy(s->wl_seat);
        s->wl_seat = NULL;
    }
    s->wl_seat_ver = 0u;
    for (uint32_t i = 0; i < s->out_n; i++) drop_output(s, i);
    s->out_n = 0;
    s->active_out = 0;
    s->has_active_out = false;
    if (s->deco_mgr) { zxdg_decoration_manager_v1_destroy(s->deco_mgr); s->deco_mgr = NULL; }
    if (s->act_mgr) { xdg_activation_v1_destroy(s->act_mgr); s->act_mgr = NULL; }
    if (s->xdg_base) { xdg_wm_base_destroy(s->xdg_base); s->xdg_base = NULL; }
    if (s->wl_comp) { wl_compositor_destroy(s->wl_comp); s->wl_comp = NULL; }
    s->wl_comp_ver = 0u;
    s->wl_buffer_scale = 0;
    s->wl_scale_pending = false;
    if (s->wl_reg) { wl_registry_destroy(s->wl_reg); s->wl_reg = NULL; }
    free(reg);
    if (s->wl_dpy) { wl_display_disconnect(s->wl_dpy); s->wl_dpy = NULL; }
    if (s->xkb_st) { xkb_state_unref(s->xkb_st); s->xkb_st = NULL; }
    if (s->xkb_map) { xkb_keymap_unref(s->xkb_map); s->xkb_map = NULL; }
    s->configured = false;
    s->rep_active = false;
}

UI_LINUX_INTERNAL bool open_wayland(LinuxShell *s) {
    uint32_t init_w = s->w_pt, init_h = s->h_pt;
    int32_t init_rate = s->rep_rate, init_delay = s->rep_delay_ms;
    s->wl_dpy = wl_display_connect(NULL);
    if (!s->wl_dpy) return false;
    WlClipState *clip = wl_clip_acquire(s);
    if (clip && !drag_own_type(s, clip->own_type)) clip->own_type[0] = 0;
    s->wl_reg = wl_display_get_registry(s->wl_dpy);
    if (!s->wl_reg) goto fail;
    WaylandRegistry *reg = calloc(1, sizeof(*reg));
    if (!reg) goto fail;
    reg->shell = s;
    if (wl_registry_add_listener(s->wl_reg, &reg_l, reg) < 0) { free(reg); goto fail; }
    if (wl_display_roundtrip(s->wl_dpy) < 0 || wl_display_roundtrip(s->wl_dpy) < 0) goto fail;
    if (!s->wl_comp || (!reg->manager && !s->xdg_base)) goto fail;
    int32_t sc = 1;
    if (s->wl_comp_ver >= 3u) {
        for (uint32_t i = 0; i < s->out_n; i++) if (s->out_scale[i] > sc) sc = s->out_scale[i];
        if (sc > 4) sc = 4;
    }
    s->scale = (float)sc;
    s->wl_buffer_scale = 1;

    s->wl_surf = wl_compositor_create_surface(s->wl_comp);
    if (!s->wl_surf) goto fail;
    wl_surface_add_listener(s->wl_surf, &wl_surf_l, s);
    if (s->wl_comp_ver >= 3u) {
        wl_surface_set_buffer_scale(s->wl_surf, sc);
        s->wl_buffer_scale = sc;
    }
    // One without the other is no use: outputs' integer scales serve instead.
    if (s->vp_mgr && s->frac_mgr) {
        s->vp = wp_viewporter_get_viewport(s->vp_mgr, s->wl_surf);
        s->frac = wp_fractional_scale_manager_v1_get_fractional_scale(s->frac_mgr, s->wl_surf);
        if (s->frac) wp_fractional_scale_v1_add_listener(s->frac, &frac_l, s);
    }
    if (s->app_id[0]) memcpy(reg->app_id, s->app_id, sizeof(reg->app_id));
    else app_id_of(s->title, reg->app_id, sizeof(reg->app_id));
    if (reg->manager) {
        reg->request = has_staged_layer ? staged_layer : (LayerRequest){
            .layer = s->is_overlay ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_TOP,
            .keyboard = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND,
            .output = UINT32_MAX,
        };
        if (!create_layer(s, reg)) goto fail;
    } else if (!create_toplevel(s, reg->app_id)) {
        goto fail;
    }
#if UI_LINUX_HAS_TEXT_INPUT
    if (!s->no_key && s->ti_mgr && s->wl_seat) {
        s->ti = zwp_text_input_manager_v3_get_text_input(s->ti_mgr, s->wl_seat);
        if (s->ti) zwp_text_input_v3_add_listener(s->ti, &ti_l, s);
    }
#endif
    if (s->ignores_mouse) {
        struct wl_region *empty = wl_compositor_create_region(s->wl_comp);
        if (empty) {
            wl_surface_set_input_region(s->wl_surf, empty);
            wl_region_destroy(empty);
        }
    }
    wl_surface_commit(s->wl_surf);
    for (int i = 0; i < 50 && !s->configured; i++) {
        if (wl_display_roundtrip(s->wl_dpy) < 0 || reg->closed) goto fail;
    }
    if (!s->configured) goto fail;
    float es = effective_scale(s);
    uint32_t gw = s->w_pt, gh = s->h_pt;
    if (s->frac_120 == 0u) ui_linux_wayland_gpu_dims(s, es, &gw, &gh, &es);
    UiSurface sd = { .kind = UI_SURFACE_WAYLAND, .display = s->wl_dpy, .wl_surface = s->wl_surf };
    s->gpu = ui_gpu_create(&sd, gw, gh, es);
    if (!s->gpu) goto fail;
    s->kind = UI_SURFACE_WAYLAND;
    // The size above assumed the largest limit; a smaller one can break its fit to buffer_scale.
    // Re-check without eagerly configuring the swapchain when (gw, gh, es) did not change.
    if (wayland_resize_exact(s)) push_size(s);
    else if (ui_gpu_max_dim(s->gpu) < UI_MAX_IMAGE_DIM) {
        float es2 = effective_scale(s);
        uint32_t gw2 = s->w_pt, gh2 = s->h_pt;
        ui_linux_wayland_gpu_dims(s, es2, &gw2, &gh2, &es2);
        if (gw2 != gw || gh2 != gh || es2 != es) ui_gpu_resize(s->gpu, gw2, gh2, es2);
    }
    return true;
fail:
    teardown_wayland(s);
    s->w_pt = init_w;
    s->h_pt = init_h;
    s->fullscreen = false;
    s->focused = false;
    s->rep_rate = init_rate;
    s->rep_delay_ms = init_delay;
    pthread_mutex_lock(&s->mu);
    s->head = 0u;
    s->tail = 0u;
    pthread_mutex_unlock(&s->mu);
    return false;
}

// Waits for compositor input; false when the connection is gone and will never answer again.
UI_LINUX_INTERNAL bool wayland_wait(LinuxShell *s, uint64_t host, int timeout) {
    // Read through prepare_read so no other reader of this display can lose an event.
    int spins = 0;
    while (wl_display_prepare_read(s->wl_dpy) != 0) {
        if (wl_display_dispatch_pending(s->wl_dpy) < 0) return false;
        if (++spins > 32) return true;
    }
    short wl_events = POLLIN;
    if (wl_display_flush(s->wl_dpy) < 0) {
        if (errno != EAGAIN) {
            wl_display_cancel_read(s->wl_dpy);
            return false;
        }
        wl_events |= POLLOUT;
    }
    struct pollfd display = { .fd = wl_display_get_fd(s->wl_dpy), .events = wl_events };
    int n = ui_linux_poll_fds(s, host, &display, timeout);
    if (n < 0) {
        wl_display_cancel_read(s->wl_dpy);
        return errno == EINTR;
    }
    if (n > 0 && (display.revents & POLLIN)) return wl_display_read_events(s->wl_dpy) >= 0;
    wl_display_cancel_read(s->wl_dpy);
    // A hung-up display reports readable forever: the caller quits instead of polling it again.
    return n == 0 || !(display.revents & (POLLHUP | POLLERR | POLLNVAL));
}

UI_LINUX_INTERNAL void wayland_dispatch_pending(LinuxShell *s) {
    if (wl_display_dispatch_pending(s->wl_dpy) < 0 || wl_display_get_error(s->wl_dpy) != 0) shell_die(s);
    else if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
}

static void frame_done(void *d, struct wl_callback *cb, uint32_t t) {
    (void)t;
    LinuxShell *s = d;
    wl_callback_destroy(cb);
    if (s->frame_cb == cb) s->frame_cb = NULL;
    if (!s->frame_skipped) return;
    s->frame_skipped = false;
    // The host counts a skipped frame as shown; only a resize makes it paint again.
    ui_linux_request_repaint(s);
}
static const struct wl_callback_listener frame_l = { .done = frame_done };

// Asks to be told when the compositor has shown the next commit.
UI_LINUX_INTERNAL void wayland_request_frame(LinuxShell *s) {
    if (s->is_panel && !s->xdg_top) {
        WaylandRegistry *reg = wayland_registry(s);
        if (reg && reg->surface) layer_size(s, reg, false);
    }
    s->frame_cb = wl_surface_frame(s->wl_surf);
    if (s->frame_cb) wl_callback_add_listener(s->frame_cb, &frame_l, s);
}

UI_LINUX_INTERNAL void wayland_drop_frame(LinuxShell *s) {
    if (s->frame_cb) wl_callback_destroy(s->frame_cb);
    s->frame_cb = NULL;
    s->frame_skipped = false;
}

// True once the compositor has shown the last frame. A visible window waits here for its next
// refresh. A hidden one is never shown, and acquiring a buffer for it would block without
// answering pings, so its frames are skipped until frame_done.
UI_LINUX_INTERNAL bool wayland_frame_ready(LinuxShell *s) {
    if (atomic_load_explicit(&s->dead, memory_order_acquire) || ui_shell_core_is_closing(&s->core)) return false;
    uint64_t deadline = mono_ns() + WL_FRAME_WAIT_NS;
    while (s->frame_cb && !s->frame_skipped) {
        uint64_t now = mono_ns();
        if (now >= deadline) {
            s->frame_skipped = true;
        } else if (!wayland_wait(s, 0, (int)((deadline - now) / 1000000uLL) + 1)) {
            shell_die(s);
            return false;
        } else if (atomic_load_explicit(&s->dead, memory_order_acquire) || ui_shell_core_is_closing(&s->core)) {
            return false;
        } else {
            wayland_dispatch_pending(s);
            if (atomic_load_explicit(&s->dead, memory_order_acquire) || ui_shell_core_is_closing(&s->core)) return false;
        }
    }
    return !s->frame_cb && !atomic_load_explicit(&s->dead, memory_order_acquire) && !ui_shell_core_is_closing(&s->core);
}

UI_LINUX_INTERNAL uint64_t wayland_set_visible(LinuxShell *s) {
    WaylandRegistry *reg = wayland_registry(s);
    if (!ui_shell_core_is_visible(&s->core)) {
        // Let the last presentation finish before unmapping. Otherwise the
        // Vulkan FIFO can wait forever for its frame callback on remap.
        // A window no output shows gets no callback: its swapchain cannot be used again.
        if (!wayland_frame_ready(s)) ui_gpu_retire_swapchain(s->gpu);
        if (s->dead) return 0;
        wayland_drop_frame(s);
        if (s->ptr_inside) pointer_left(s);
        // Unmapping resets the toplevel and voids any configure still on its way: acking one would
        // be a fatal error, so drop the object it is addressed to. Showing makes a new one.
        destroy_toplevel(s);
        destroy_layer(reg);
        wl_surface_attach(s->wl_surf, NULL, 0, 0);
        wl_surface_commit(s->wl_surf);
        if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0; }
        s->configured = false;
    } else if (!s->configured || (reg && reg->manager && has_staged_layer)) {
        // Hiding destroyed the layer surface or the toplevel. Recreate it before the empty remap commit.
        if (!reg) goto fail;
        if (reg->manager) { if (!show_layer(s, reg)) goto fail; }
        else if (!create_toplevel(s, reg->app_id) || !wait_configured(s)) goto fail;
    }
    return 1;
fail:
    ui_shell_core_set_visible(&s->core, false);
    destroy_toplevel(s);
    destroy_layer(reg);
    if (!s->dead && s->wl_dpy && wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
    return 0;
}

UI_LINUX_INTERNAL void wayland_set_title(LinuxShell *s) {
    if (!s || !s->xdg_top) return;
    xdg_toplevel_set_title(s->xdg_top, s->title);
    if (s->wl_dpy && wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
}

UI_LINUX_INTERNAL uint64_t wayland_toggle_fullscreen(LinuxShell *s) {
    if (s->dead || !s->xdg_base) return 0;
    // A shown window leaves the state it is in, so a refused request can be made again. A hidden one
    // has no toplevel: showing it asks for the state kept here.
    s->fullscreen = s->xdg_top ? !s->acked_full : !s->fullscreen;
    if (!s->xdg_top) return 1;
    if (s->fullscreen) xdg_toplevel_set_fullscreen(s->xdg_top, NULL);
    else xdg_toplevel_unset_fullscreen(s->xdg_top);
    wl_display_flush(s->wl_dpy);
    return 1;
}

// The compositor has the pointer now and keeps its release. The scene gets one outside the window, so
// that nothing stays pressed or is clicked.
static void ptr_handed_over(LinuxShell *s) {
    uint32_t mods = xkb_mods(s->xkb_st);
    uint32_t held = s->ptr_buttons;
    s->ptr_buttons = 0u;
    push_point(s, EV_MOVE, mods, -1.0, -1.0);
    for (uint32_t btn = 0; btn < 3u; btn++) {
        if (held & (1u << btn)) push_point(s, EV_UP, mods | (btn << UI_BUTTON_SHIFT), -1.0, -1.0);
    }
}

// The window keeps its size on the screen, and comes to more or fewer points. Only one that would go below the app's
// smallest size, which is in points, grows, if nothing but the app decides its size.
UI_LINUX_INTERNAL uint64_t wayland_zoom(LinuxShell *s, float next) {
    float was = ui_scale_of(s);
    uint32_t w = s->surf_w ? s->surf_w : (uint32_t)fmaxf(roundf((float)s->w_pt * was), 1.0f);
    uint32_t h = s->surf_h ? s->surf_h : (uint32_t)fmaxf(roundf((float)s->h_pt * was), 1.0f);
    s->ui_scale = next;
    if (s->state == 0u) {
        w = (uint32_t)fmaxf((float)w, roundf(s->min_w_pt * next));
        h = (uint32_t)fmaxf((float)h, roundf(s->min_h_pt * next));
    }
    // This commits, so it goes before anything that belongs to the next frame.
    sync_wayland_min_size(s);
    s->surf_w = w;
    s->surf_h = h;
    s->w_pt = wayland_points(s, w);
    s->h_pt = wayland_points(s, h);
    resize_gpu_for_shell(s);
    push_size(s);
    ui_linux_request_repaint(s);
    // A press says where the pointer last moved to, and it is over something else now.
    s->ptr_x *= (double)was / (double)next;
    s->ptr_y *= (double)was / (double)next;
    if (s->ptr_inside && s->frame_edge == 0u) push_point(s, EV_MOVE, xkb_mods(s->xkb_st), s->ptr_x, s->ptr_y);
#if UI_LINUX_HAS_TEXT_INPUT
    ti_sync(s);
#endif
    return 1u;
}

UI_LINUX_INTERNAL uint64_t wayland_window_control(LinuxShell *s, uint32_t op, int32_t a, int32_t b) {
    if (op == 7u) {
        if (a < 0 || a > 10 || a == 3 || a == 7) return 0u;
        if (s->edge_cursor == (uint32_t)a) return 1u;
        s->edge_cursor = (uint32_t)a;
        return s->cur_mgr && apply_cursor(s, s->cur_kind) ? 1u : 0u;
    }
    if (op == 6u && !s->is_panel) s->client_deco = a != 0;
    // A hidden window has no toplevel; showing it asks for its decorations again, and starts it afresh.
    if (!s->xdg_top) return op == 6u ? 1u : 0u;
    bool held = s->wl_seat && s->ptr_buttons != 0u;
    switch (op) {
        case 1u:
            if (!held) return 0u;
            xdg_toplevel_move(s->xdg_top, s->wl_seat, s->press_serial);
            ptr_handed_over(s);
            break;
        case 2u:
            if (!held || a < 1 || a > 10 || a == 3 || a == 7) return 0u;
            xdg_toplevel_resize(s->xdg_top, s->wl_seat, s->press_serial, (uint32_t)a);
            ptr_handed_over(s);
            break;
        case 3u: xdg_toplevel_set_minimized(s->xdg_top); break;
        case 4u:
            if (a) xdg_toplevel_set_maximized(s->xdg_top);
            else xdg_toplevel_unset_maximized(s->xdg_top);
            break;
        case 5u: {
            WlClipState *cs = wl_clip_find(s);
            if (!s->wl_seat || !cs || !cs->has_serial) return 0u;
            float us = ui_scale_of(s) / 16.0f;
            xdg_toplevel_show_window_menu(s->xdg_top, s->wl_seat, cs->last_serial, (int32_t)lroundf((float)a * us), (int32_t)lroundf((float)b * us));
            break;
        }
        case 6u:
            if (!s->deco || s->is_panel) return 0u;
            zxdg_toplevel_decoration_v1_set_mode(s->deco, s->client_deco ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
            break;
        default: return 0u;
    }
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0u; }
    return 1u;
}

// A token is short. One that doesn't fit a Wayland message would end the connection.
UI_LINUX_INTERNAL uint64_t wayland_activate(LinuxShell *s, const uint8_t *token, size_t len) {
    char text[512];
    WaylandRegistry *reg = wayland_registry(s);
    if (!s->act_mgr || !(s->xdg_top || (reg && reg->surface)) || !token || len == 0u || len >= sizeof(text) || memchr(token, 0, len)) return 0u;
    memcpy(text, token, len);
    text[len] = 0;
    xdg_activation_v1_activate(s->act_mgr, text, s->wl_surf);
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0u; }
    return 1u;
}

struct TokenAnswer { uint8_t *out; uint64_t cap, len; };
static void token_done(void *d, struct xdg_activation_token_v1 *t, const char *text) {
    (void)t;
    struct TokenAnswer *a = d;
    size_t n = text ? strlen(text) : 0u;
    if (n > a->cap) return;
    memcpy(a->out, text, n);
    a->len = n;
}
static const struct xdg_activation_token_v1_listener k_token_l = { .done = token_done };

// The compositor answers at once. The answer comes in a queue of its own, so no other event is handled meanwhile.
UI_LINUX_INTERNAL uint64_t wayland_activation_token(LinuxShell *s, uint8_t *out, uint64_t cap) {
    WlClipState *cs = wl_clip_find(s);
    if (!s->act_mgr || !s->wl_seat || !s->wl_surf || !cs || !cs->has_serial || !out || cap == 0u) return 0u;
    struct wl_event_queue *queue = wl_display_create_queue(s->wl_dpy);
    struct xdg_activation_v1 *mgr = queue ? wl_proxy_create_wrapper(s->act_mgr) : NULL;
    if (!mgr) { if (queue) wl_event_queue_destroy(queue); return 0u; }
    wl_proxy_set_queue((struct wl_proxy *)mgr, queue);
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(mgr);
    wl_proxy_wrapper_destroy(mgr);
    struct TokenAnswer a = { .out = out, .cap = cap, .len = 0u };
    bool ok = false;
    if (t) {
        xdg_activation_token_v1_add_listener(t, &k_token_l, &a);
        xdg_activation_token_v1_set_serial(t, cs->last_serial, s->wl_seat);
        xdg_activation_token_v1_set_surface(t, s->wl_surf);
        xdg_activation_token_v1_commit(t);
        ok = wl_display_roundtrip_queue(s->wl_dpy, queue) >= 0;
        xdg_activation_token_v1_destroy(t);
    }
    wl_event_queue_destroy(queue);
    if (t && !ok) { shell_die(s); return 0u; }
    return a.len;
}

static bool wayland_transform_swaps_axes(int32_t tr) {
    switch (tr) {
        case WL_OUTPUT_TRANSFORM_90:
        case WL_OUTPUT_TRANSFORM_270:
        case WL_OUTPUT_TRANSFORM_FLIPPED_90:
        case WL_OUTPUT_TRANSFORM_FLIPPED_270:
            return true;
        default:
            return false;
    }
}

// A compositor that never says who draws the title bar leaves it to the app.
// KWin answers "server" for any fullscreen window, and draws none either.
static bool client_decorated(const LinuxShell *s) {
    return s->xdg_top && (s->deco_mode != ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE ||
                          (s->client_deco && (s->state & UI_DISPLAY_WINDOW_FULLSCREEN)));
}

UI_LINUX_INTERNAL uint64_t wayland_see_through(const LinuxShell *s) {
    return UI_SEE_THROUGH_WINDOW | (blur_can(s) ? UI_SEE_THROUGH_BLUR : 0u);
}

// Before each frame: the corners, the shadow and what they mean to the compositor, in its commit.
UI_LINUX_INTERNAL void wayland_dress(LinuxShell *s) {
    if (((!(s->corner_pt > 0.0f) && !s->frame) || !s->xdg_surf) && !s->blur) return;
    // Alone on the screen: `state` has a bit for each thing that a corner may meet.
    bool alone = client_decorated(s) && s->state == 0u;
    float us = ui_scale_of(s);
    uint32_t w = s->surf_w ? s->surf_w : (uint32_t)fmaxf(roundf((float)s->w_pt * us), 1.0f);
    uint32_t h = s->surf_h ? s->surf_h : (uint32_t)fmaxf(roundf((float)s->h_pt * us), 1.0f);
    int32_t cut = ui_gpu_set_corners(s->gpu, alone ? s->corner_pt : 0.0f) ? (int32_t)ceilf(s->corner_pt * us) : 0;
    if (w != s->dressed_w || h != s->dressed_h || cut != s->dressed_cut) {
        // A panel never says that it is solid: what it draws may leave some of it empty.
        struct wl_region *solid = s->is_panel || s->see_through > 0.0f ? NULL : wl_compositor_create_region(s->wl_comp);
        if (solid) {
            wl_region_add(solid, cut, 0, (int32_t)w - 2 * cut, (int32_t)h);
            wl_region_add(solid, 0, cut, (int32_t)w, (int32_t)h - 2 * cut);
            wl_surface_set_opaque_region(s->wl_surf, solid);
            wl_region_destroy(solid);
        } else if (s->see_through > 0.0f) wl_surface_set_opaque_region(s->wl_surf, NULL);
        blur_place(s, w, h, cut > 0);
        // The shadow is no part of the window to the desktop.
        if (s->xdg_surf) xdg_surface_set_window_geometry(s->xdg_surf, 0, 0, (int32_t)w, (int32_t)h);
        s->dressed_w = w;
        s->dressed_h = h;
        s->dressed_cut = cut;
    }
    if (s->frame) frame_place(s, alone, w, h);
}

UI_LINUX_INTERNAL uint64_t fill_wayland_display(const LinuxShell *s, UiDisplayMetrics *out) {
    if (s->out_n == 0) return 0u;
    uint32_t idx = (s->has_active_out && s->active_out < s->out_n) ? s->active_out : 0u;
    if (s->out_w_px[idx] <= 0 || s->out_h_px[idx] <= 0) {
        bool found = false;
        for (uint32_t i = 0; i < s->out_n; i++) {
            if (s->out_w_px[i] > 0 && s->out_h_px[i] > 0) { idx = i; found = true; break; }
        }
        if (!found) return 0u;
    }
    int32_t w_px = s->out_w_px[idx];
    int32_t h_px = s->out_h_px[idx];
    if (wayland_transform_swaps_axes(s->out_transform[idx])) {
        int32_t tmp = w_px;
        w_px = h_px;
        h_px = tmp;
    }
    // What the window is drawn at, where it says so: its output only knows whole scales.
    float sc = s->frac_120 != 0u ? s->scale : (s->out_scale[idx] > 0 ? (float)s->out_scale[idx] : 1.0f);
    float w_pt = (float)w_px / sc;
    float h_pt = (float)h_px / sc;
    memset(out, 0, sizeof(*out));
    blood_f32x4 fr = { (float)s->out_x[idx], (float)s->out_y[idx], w_pt, h_pt };
    out->frame = fr;
    out->visible = fr;
    out->safe_insets = (blood_f32x4){ 0.0f, 0.0f, 0.0f, 0.0f };
    out->scale = sc;
    out->flags = UI_DISPLAY_TOP_LEFT_ORIGIN | (idx == 0u ? UI_DISPLAY_IS_PRIMARY : 0u) | s->state;
    if (client_decorated(s)) out->flags |= UI_DISPLAY_WINDOW_CLIENT_DECO;
    return 1u;
}

#if UI_LINUX_HAS_TEXT_INPUT
UI_LINUX_INTERNAL uint64_t wayland_sync_ime_cursor(LinuxShell *s, UiImeCursor next) {
    if (!s->ti) return 0u;
    s->ti_want = next;
    ti_sync(s);
    if (s->wl_dpy && wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0u; }
    return 1u;
}
#endif

UI_LINUX_INTERNAL uint64_t wayland_clipboard_write(LinuxShell *s, const uint8_t *text, size_t nbytes) {
    if (!s || !s->wl_dpy || (nbytes > 0u && !text) || nbytes > WL_CLIP_MAX) return 0uLL;
    if (wl_display_get_error(s->wl_dpy) != 0) { shell_die(s); return 0uLL; }
    WlClipState *cs = wl_clip_find(s);
    if (!cs) cs = wl_clip_acquire(s);
    if (!cs) return 0uLL;
    if (nbytes == 0u) {
        ui_linux_scrub(cs->buf, cs->len);
        free(cs->buf);
        cs->buf = NULL;
        cs->len = 0u;
        cs->owns_sel = false;
        cs->has_local = false;
        wl_clip_clear_pend(cs);
        bool submitted = false;
        if (cs->dev && cs->has_serial) {
            wl_data_device_set_selection(cs->dev, NULL, cs->last_serial);
            submitted = true;
        }
        if (cs->src) {
            wl_data_source_destroy(cs->src);
            cs->src = NULL;
            submitted = true;
        }
        if (!submitted) return 0uLL;
        if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) {
            shell_die(s);
            return 0uLL;
        }
        cs->has_local = true;
        return 1uLL;
    }
    uint8_t *dup = malloc(nbytes);
    if (!dup) return 0uLL;
    memcpy(dup, text, nbytes);
    free(cs->buf);
    cs->buf = dup;
    cs->len = nbytes;
    cs->has_local = true;
    wl_clip_clear_pend(cs);
    if (cs->mgr && cs->dev && cs->has_serial) {
        struct wl_data_source *nsrc = wl_data_device_manager_create_data_source(cs->mgr);
        if (nsrc) {
            wl_data_source_add_listener(nsrc, &wl_clip_ds_l, cs);
            wl_data_source_offer(nsrc, "text/plain;charset=utf-8");
            wl_data_source_offer(nsrc, "UTF8_STRING");
            wl_data_source_offer(nsrc, "text/plain");
            struct wl_data_source *old = cs->src;
            cs->src = nsrc;
            cs->owns_sel = true;
            wl_data_device_set_selection(cs->dev, nsrc, cs->last_serial);
            if (old) wl_data_source_destroy(old);
            if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
        }
    }
    return 1uLL;
}

UI_LINUX_INTERNAL uint64_t wayland_clipboard_read(LinuxShell *s, uint8_t *out, uint64_t cap) {
    if (!s || !s->wl_dpy) return 0uLL;
    if (wl_display_get_error(s->wl_dpy) != 0) { shell_die(s); return 0uLL; }
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return 0uLL;
    if (wl_display_dispatch_pending(s->wl_dpy) < 0 || !wayland_wait(s, 0, 0) || wl_display_dispatch_pending(s->wl_dpy) < 0) {
        shell_die(s);
        return 0uLL;
    }
    if (cs->owns_sel || cs->has_local) return wl_clip_copy_out(cs->buf, cs->len, out, cap);
    if (out && cap > 0uLL && cs->pend && cs->pend_len > 0u) {
        bool fresh = (mono_ns() - cs->pend_ns) <= WL_CLIP_PEND_TTL_NS;
        uint64_t ret = fresh ? wl_clip_copy_out(cs->pend, cs->pend_len, out, cap) : 0uLL;
        wl_clip_clear_pend(cs);
        if (fresh) return ret;
    } else if (cs->pend) {
        wl_clip_clear_pend(cs);
    }
    if (!cs->sel_offer || cs->sel_mime[0] == '\0') return 0uLL;
    int fds[2];
    if (pipe(fds) != 0) return 0uLL;
    int rfl = fcntl(fds[0], F_GETFL, 0);
    if (rfl >= 0) (void)fcntl(fds[0], F_SETFL, rfl | O_NONBLOCK);
    for (int i = 0; i < 2; i++) {
        int fdfl = fcntl(fds[i], F_GETFD, 0);
        if (fdfl >= 0) (void)fcntl(fds[i], F_SETFD, fdfl | FD_CLOEXEC);
    }
    wl_data_offer_receive(cs->sel_offer, cs->sel_mime, fds[1]);
    close(fds[1]);
    if (!wl_clip_flush_receive(s, fds[0])) return 0uLL;
    size_t got_len = 0u;
    uint8_t *tmp = wl_clip_read_fd(fds[0], &got_len);
    close(fds[0]);
    if (!tmp || got_len == 0u) {
        free(tmp);
        return 0uLL;
    }
    if (!out || cap == 0uLL) {
        cs->pend = tmp;
        cs->pend_len = got_len;
        cs->pend_ns = mono_ns();
        return (uint64_t)got_len;
    }
    uint64_t ret = wl_clip_copy_out(tmp, got_len, out, cap);
    free(tmp);
    return ret;
}

// Asks another program for its data of one type. Answers the end of the pipe it comes through, which never
// waits, or -1.
static int wl_clip_ask(LinuxShell *s, struct wl_data_offer *offer, const char *mime) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[0], F_SETFL, O_NONBLOCK);
    wl_data_offer_receive(offer, mime, fds[1]);
    close(fds[1]);
    return wl_clip_flush_receive(s, fds[0]) ? fds[0] : -1;
}

// What is on the clipboard, or what was dropped. Without an offer there is nothing, or it is our own.
static WlClipOffer wl_clip_offered(LinuxShell *s, bool dropped) {
    WlClipOffer none = {0};
    if (!s->wl_dpy) return none;
    if (!wayland_wait(s, 0, 0) || wl_display_dispatch_pending(s->wl_dpy) < 0) { shell_die(s); return none; }
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return none;
    if (dropped) return cs->drop;
    if (cs->owns_sel || cs->has_local) return none;
    return (WlClipOffer){ .offer = cs->sel_offer, .image = cs->sel_image, .files = cs->sel_files };
}

// Asks for a picture and answers its kind (see wl_clip_images), or 0 when there is none. The picture comes
// through the pipe whose reading end goes to `fd`, as fast as the other program sends it.
UI_LINUX_INTERNAL uint64_t wayland_offered_image(LinuxShell *s, bool dropped, int32_t *fd) {
    if (!fd) return 0u;
    WlClipOffer o = wl_clip_offered(s, dropped);
    if (!o.offer || o.image == 0) return 0u;
    int from = wl_clip_ask(s, o.offer, wl_clip_images[o.image - 1]);
    if (from < 0) return 0u;
    *fd = from;
    return (uint64_t)o.image;
}

// The list of files on the clipboard or dropped, or the dropped text. As for the clipboard's text, a call
// without room asks for it and answers its length, and the next one gets it.
UI_LINUX_INTERNAL uint64_t wayland_offered_text(LinuxShell *s, uint32_t what, uint8_t *out, uint64_t cap) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return 0u;
    if (cap == 0u) {
        free(cs->taken);
        cs->taken = NULL;
        cs->taken_len = 0u;
        WlClipOffer o = wl_clip_offered(s, what != UI_TAKE_CLIPBOARD_FILES);
        const char *mime = what == UI_TAKE_DROPPED_OWN ? (o.own ? cs->own_type : NULL) : what == UI_TAKE_DROPPED_TEXT ? (o.rank != 0 ? o.mime : NULL) : o.files ? WL_CLIP_FILES : NULL;
        int from = o.offer && mime ? wl_clip_ask(s, o.offer, mime) : -1;
        if (from < 0) return 0u;
        cs->taken = wl_clip_read_fd(from, &cs->taken_len);
        close(from);
        return cs->taken ? (uint64_t)cs->taken_len : 0u;
    }
    uint64_t n = wl_clip_copy_out(cs->taken, cs->taken_len, out, cap);
    free(cs->taken);
    cs->taken = NULL;
    cs->taken_len = 0u;
    return n;
}

// Whether the app takes what is dragged where it is now, or that it has read what was dropped.
UI_LINUX_INTERNAL void wayland_drag_answer(LinuxShell *s, uint32_t answer) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return;
    if (answer == UI_DRAG_DONE) {
        if (!cs->drop.offer) return;
        // Without an action agreed on, finishing is an error.
        if (cs->mgr_ver >= 3u && cs->drag_action != 0u) wl_data_offer_finish(cs->drop.offer);
        wl_data_offer_destroy(cs->drop.offer);
        memset(&cs->drop, 0, sizeof(cs->drop));
        return;
    }
    bool yes = answer == UI_DRAG_TAKE;
    if (!cs->drag.offer || yes == cs->drag_ok) return;
    cs->drag_ok = yes;
    const char *mime = cs->drag.own ? cs->own_type : cs->drag.files ? WL_CLIP_FILES : cs->drag.image != 0 ? wl_clip_images[cs->drag.image - 1] : cs->drag.mime;
    wl_data_offer_accept(cs->drag.offer, cs->drag_serial, yes ? mime : NULL);
    uint32_t act = yes ? wl_drag_action(cs->drag.own) : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    if (cs->mgr_ver >= 3u) wl_data_offer_set_actions(cs->drag.offer, act, act);
}

#else
typedef int ui_linux_wayland_stub_t;
#endif
