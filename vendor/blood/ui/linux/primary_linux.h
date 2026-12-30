// The primary selection: what is selected, for a middle click to paste. Included by wayland_linux.c,
// whose clipboard code moves the text. Requires zwp_primary_selection_device_manager_v1.
#pragma once

typedef struct PrimaryOffer {
    struct zwp_primary_selection_offer_v1 *id;
    char                                   mime[WL_CLIP_MIME_CAP];
    int                                    rank;
    uint64_t                               ours; // the PrimaryText it holds, when this process made it
} PrimaryOffer;

struct UiPrimary {
    struct zwp_primary_selection_device_manager_v1 *mgr;
    struct zwp_primary_selection_device_v1         *dev;
    struct zwp_primary_selection_source_v1         *src;
    uint64_t                                        src_text;
    PrimaryOffer                                    next; // being described, until `selection` takes it
    PrimaryOffer                                    sel;
    uint8_t                                        *pend; // what the last size query read
    size_t                                          pend_len;
};

// The text this process last selected. Every window has a connection of its own, and reading an offer
// that another window (or this one) has to fill from the same thread would wait for itself. So an offer
// of ours names its text in a type, and is read from here.
static struct { pthread_mutex_t mu; uint64_t id; uint8_t *buf; size_t len; } g_primary = { .mu = PTHREAD_MUTEX_INITIALIZER };
#define PRIMARY_OURS "application/x-ui-primary-"

static void primary_our_type(uint64_t id, char out[static 64]) {
    (void)snprintf(out, 64u, PRIMARY_OURS "%ld-%llx", (long)getpid(), (unsigned long long)id);
}

static void primary_drop(PrimaryOffer *o) {
    if (o->id) zwp_primary_selection_offer_v1_destroy(o->id);
    *o = (PrimaryOffer){ 0 };
}

static void primary_forget_pend(struct UiPrimary *p) {
    free(p->pend);
    p->pend = NULL;
    p->pend_len = 0u;
}

static void primary_offer_type(void *d, struct zwp_primary_selection_offer_v1 *id, const char *mime) {
    struct UiPrimary *p = d;
    PrimaryOffer *o = p->next.id == id ? &p->next : p->sel.id == id ? &p->sel : NULL;
    if (!o || !mime) return;
    wl_clip_record_mime(o->mime, sizeof(o->mime), &o->rank, mime);
    if (strncmp(mime, PRIMARY_OURS, sizeof(PRIMARY_OURS) - 1u) != 0) return;
    char ours[64];
    pthread_mutex_lock(&g_primary.mu);
    primary_our_type(g_primary.id, ours);
    if (g_primary.id != 0u && strcmp(ours, mime) == 0) o->ours = g_primary.id;
    pthread_mutex_unlock(&g_primary.mu);
}
static const struct zwp_primary_selection_offer_v1_listener primary_offer_l = { .offer = primary_offer_type };

static void primary_data_offer(void *d, struct zwp_primary_selection_device_v1 *dev, struct zwp_primary_selection_offer_v1 *id) {
    (void)dev;
    struct UiPrimary *p = d;
    primary_drop(&p->next);
    p->next.id = id;
    if (id) zwp_primary_selection_offer_v1_add_listener(id, &primary_offer_l, p);
}

static void primary_selection(void *d, struct zwp_primary_selection_device_v1 *dev, struct zwp_primary_selection_offer_v1 *id) {
    (void)dev;
    struct UiPrimary *p = d;
    primary_drop(&p->sel);
    primary_forget_pend(p);
    if (id && p->next.id == id) {
        p->sel = p->next;
        p->next = (PrimaryOffer){ 0 };
    }
}
static const struct zwp_primary_selection_device_v1_listener primary_device_l = {
    .data_offer = primary_data_offer, .selection = primary_selection,
};

static void primary_send(void *d, struct zwp_primary_selection_source_v1 *src, const char *mime, int32_t fd) {
    struct UiPrimary *p = d;
    uint8_t *text = NULL;
    size_t len = 0u;
    pthread_mutex_lock(&g_primary.mu);
    if (p->src == src && p->src_text == g_primary.id && wl_clip_mime_rank(mime) > 0 && (text = malloc(g_primary.len))) {
        len = g_primary.len;
        memcpy(text, g_primary.buf, len);
    }
    pthread_mutex_unlock(&g_primary.mu);
    wl_clip_write_fd(fd, text, len);
    free(text);
    if (fd >= 0) close(fd);
}

static void primary_drop_source(struct UiPrimary *p) {
    if (!p->src) return;
    zwp_primary_selection_source_v1_destroy(p->src);
    p->src = NULL;
    if (p->sel.ours == p->src_text) primary_drop(&p->sel);
    pthread_mutex_lock(&g_primary.mu);
    if (g_primary.id == p->src_text) {
        free(g_primary.buf);
        g_primary.buf = NULL;
        g_primary.len = 0u;
        g_primary.id = 0u;
    }
    pthread_mutex_unlock(&g_primary.mu);
}

static void primary_cancelled(void *d, struct zwp_primary_selection_source_v1 *src) {
    struct UiPrimary *p = d;
    if (p->src == src) primary_drop_source(p);
    else zwp_primary_selection_source_v1_destroy(src);
}
static const struct zwp_primary_selection_source_v1_listener primary_source_l = { .send = primary_send, .cancelled = primary_cancelled };

static bool primary_bind(LinuxShell *s, struct wl_registry *reg, uint32_t name) {
    if (s->primary || !(s->primary = calloc(1, sizeof(*s->primary)))) return false;
    s->primary->mgr = wl_registry_bind(reg, name, &zwp_primary_selection_device_manager_v1_interface, 1);
    return s->primary->mgr != NULL;
}

// The manager and the seat come in either order.
static void primary_ensure_device(LinuxShell *s) {
    struct UiPrimary *p = s->primary;
    if (!p || p->dev || !p->mgr || !s->wl_seat) return;
    p->dev = zwp_primary_selection_device_manager_v1_get_device(p->mgr, s->wl_seat);
    if (p->dev) zwp_primary_selection_device_v1_add_listener(p->dev, &primary_device_l, p);
}

static void primary_release(LinuxShell *s) {
    struct UiPrimary *p = s->primary;
    if (!p) return;
    primary_drop_source(p);
    primary_drop(&p->next);
    primary_drop(&p->sel);
    primary_forget_pend(p);
    if (p->dev) zwp_primary_selection_device_v1_destroy(p->dev);
    if (p->mgr) zwp_primary_selection_device_manager_v1_destroy(p->mgr);
    free(p);
    s->primary = NULL;
}

UI_LINUX_INTERNAL uint64_t wayland_primary_write(LinuxShell *s, const uint8_t *text, size_t len) {
    struct UiPrimary *p = s->primary;
    const WlClipState *cs = wl_clip_find(s);
    if (!s->wl_dpy || !p || !p->dev || !cs || !cs->has_serial || !text || len == 0u || len > WL_CLIP_MAX) return 0u;
    uint8_t *copy = malloc(len);
    if (!copy) return 0u;
    struct zwp_primary_selection_source_v1 *src = zwp_primary_selection_device_manager_v1_create_source(p->mgr);
    if (!src) { free(copy); return 0u; }
    memcpy(copy, text, len);

    static _Atomic uint64_t ids;
    uint64_t id = atomic_fetch_add(&ids, 1u) + 1u;
    struct zwp_primary_selection_source_v1 *old = p->src;
    pthread_mutex_lock(&g_primary.mu);
    free(g_primary.buf);
    g_primary.buf = copy;
    g_primary.len = len;
    g_primary.id = id;
    pthread_mutex_unlock(&g_primary.mu);
    p->src = src;
    p->src_text = id;

    char ours[64];
    primary_our_type(id, ours);
    zwp_primary_selection_source_v1_add_listener(src, &primary_source_l, p);
    zwp_primary_selection_source_v1_offer(src, "text/plain;charset=utf-8");
    zwp_primary_selection_source_v1_offer(src, "UTF8_STRING");
    zwp_primary_selection_source_v1_offer(src, "text/plain");
    zwp_primary_selection_source_v1_offer(src, ours);
    zwp_primary_selection_device_v1_set_selection(p->dev, src, cs->last_serial);
    if (old) zwp_primary_selection_source_v1_destroy(old);
    // A read before the compositor offers it back finds it all the same.
    primary_drop(&p->sel);
    p->sel.ours = id;
    primary_forget_pend(p);
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0u; }
    return 1u;
}

// With no room in `out`, reads the selection and answers its length; a call with room then copies that.
UI_LINUX_INTERNAL uint64_t wayland_primary_read(LinuxShell *s, uint8_t *out, uint64_t cap) {
    struct UiPrimary *p = s->primary;
    if (!s->wl_dpy || !p) return 0u;
    if (out && cap > 0u) {
        uint64_t n = wl_clip_copy_out(p->pend, p->pend_len, out, cap);
        primary_forget_pend(p);
        return n;
    }
    if (!wayland_wait(s, 0, 0) || wl_display_dispatch_pending(s->wl_dpy) < 0) { shell_die(s); return 0u; }
    primary_forget_pend(p);
    if (p->sel.ours != 0u) {
        pthread_mutex_lock(&g_primary.mu);
        if (g_primary.id == p->sel.ours && (p->pend = malloc(g_primary.len))) {
            p->pend_len = g_primary.len;
            memcpy(p->pend, g_primary.buf, p->pend_len);
        }
        pthread_mutex_unlock(&g_primary.mu);
        return p->pend_len;
    }
    int fds[2];
    if (!p->sel.id || p->sel.rank == 0 || pipe(fds) != 0) return 0u;
    (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[0], F_SETFL, O_NONBLOCK);
    zwp_primary_selection_offer_v1_receive(p->sel.id, p->sel.mime, fds[1]);
    close(fds[1]);
    if (!wl_clip_flush_receive(s, fds[0])) return 0u;
    p->pend = wl_clip_read_fd(fds[0], &p->pend_len);
    close(fds[0]);
    return p->pend_len;
}
