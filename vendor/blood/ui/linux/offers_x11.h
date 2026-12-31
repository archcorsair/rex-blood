// What other programs offer on X11: the types on the clipboard, pictures, lists of files and the primary
// selection. Included by x11_linux.c, whose clipboard code moves the text. The Wayland counterparts are in
// wayland_linux.c and primary_linux.h, and answer the same.
#pragma once
#include <signal.h>

static const char *const x11_offer_names[X11_OFFER_ATOMS] = {
    [X11_FILES] = "text/uri-list",
    [X11_IMAGES] = "image/gif", "image/webp", "image/jpeg", "image/png", // from worst to best
    [X11_ACTIVE] = "_NET_ACTIVE_WINDOW",
    [X11_TIME] = "BLOOD_UI_TIME",
};

// All in one round trip.
static void x11_intern_all(xcb_connection_t *c, const char *const *names, xcb_atom_t *out, uint32_t n) {
    xcb_intern_atom_cookie_t asked[16];
    for (uint32_t i = 0u; i < n && i < 16u; i++) asked[i] = xcb_intern_atom(c, 0, (uint16_t)strlen(names[i]), names[i]);
    for (uint32_t i = 0u; i < n && i < 16u; i++) {
        xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, asked[i], NULL);
        out[i] = r ? r->atom : XCB_ATOM_NONE;
        free(r);
    }
}

static xcb_atom_t x11_text_atom(const X11ClipState *cs, int rank) {
    switch (rank) {
        case 4: return cs->atom_utf8;
        case 3: return cs->atom_text_plain_utf8;
        case 2: return cs->atom_text_plain;
        case 1: return XCB_ATOM_STRING;
        default: return XCB_ATOM_NONE;
    }
}

static void x11_offer_add(const X11ClipState *cs, X11Offer *o, xcb_atom_t type) {
    if (type == XCB_ATOM_NONE) return;
    if (type == cs->atoms[X11_FILES]) o->files = true;
    if (type == cs->own_type) o->own = true;
    for (int i = X11_IMAGE_KINDS; i > o->image; i--) if (type == cs->atoms[X11_IMAGES + i - 1]) o->image = i;
    for (int i = 4; i > o->text; i--) if (type == x11_text_atom(cs, i)) o->text = i;
}

// Asks the owner of a selection for its data of one type and waits for it, a tenth of a second at most and
// half a second for data that keeps coming. It is in read_buf when read_ok, and without read_done the owner
// said nothing.
static void x11_fetch(LinuxShell *s, X11ClipState *cs, xcb_atom_t sel, xcb_atom_t type, xcb_timestamp_t when) {
    xcb_delete_property(s->xcb, s->xwin, cs->atom_prop);
    free(cs->read_buf);
    cs->read_buf = NULL;
    cs->read_len = 0u;
    cs->read_cap = 0u;
    cs->reading = true;
    cs->read_done = false;
    cs->read_ok = false;
    cs->read_incr = false;
    cs->read_sel = sel;
    cs->read_target = type;
    xcb_convert_selection(s->xcb, s->xwin, sel, type, cs->atom_prop, when);
    xcb_flush(s->xcb);
    uint64_t start_ns = mono_ns();
    uint64_t deadline = start_ns + X11_CLIP_TIMEOUT_NS;
    uint64_t hard_end = start_ns + X11_CLIP_HARD_TIMEOUT_NS;
    size_t last_len = 0u;
    bool last_incr = false;
    for (;;) {
        pump_x11(s);
        if (xcb_connection_has_error(s->xcb)) { shell_die(s); break; }
        if (cs->read_done) break;
        uint64_t now = mono_ns();
        if (cs->read_incr && (!last_incr || cs->read_len > last_len)) {
            last_incr = true;
            last_len = cs->read_len;
            uint64_t ext = now + X11_CLIP_TIMEOUT_NS;
            deadline = ext < hard_end ? ext : hard_end;
        }
        if (now >= deadline) break;
        int rem = (int)((deadline - now + 999999uLL) / 1000000uLL);
        if (rem > 50) rem = 50;
        struct pollfd pfd = { .fd = xcb_get_file_descriptor(s->xcb), .events = POLLIN };
        int pr = poll(&pfd, 1, rem);
        if (pr < 0 && errno == EINTR) continue;
        if (pr < 0 || (pfd.revents & (POLLHUP | POLLERR | POLLNVAL))) {
            if (pr > 0) shell_die(s);
            break;
        }
    }
    cs->reading = false;
}

static uint8_t *x11_take_read(X11ClipState *cs, size_t *len) {
    uint8_t *got = cs->read_ok && cs->read_len > 0u ? cs->read_buf : NULL;
    *len = got ? cs->read_len : 0u;
    if (!got) free(cs->read_buf);
    cs->read_buf = NULL;
    cs->read_len = 0u;
    cs->read_cap = 0u;
    return got;
}

// The types the owner of a selection has. An old program may not say, and then `known` is false.
static X11Offer x11_offer_of(LinuxShell *s, X11ClipState *cs, xcb_atom_t sel) {
    X11Offer o = {0};
    if (sel == XCB_ATOM_NONE || cs->atom_targets == XCB_ATOM_NONE || cs->atom_prop == XCB_ATOM_NONE) return o;
    x11_fetch(s, cs, sel, cs->atom_targets, XCB_CURRENT_TIME);
    o.silent = !cs->read_done;
    size_t len = 0u;
    uint8_t *got = x11_take_read(cs, &len);
    for (size_t at = 0u; got && at + sizeof(xcb_atom_t) <= len; at += sizeof(xcb_atom_t)) {
        xcb_atom_t type;
        memcpy(&type, got + at, sizeof(type));
        x11_offer_add(cs, &o, type);
        o.known = true;
    }
    free(got);
    return o;
}

// Reads a selection's text. One that lists its types is taken at its word: xclip, for one, answers a request
// for text with the bytes of the picture it holds.
static uint8_t *x11_read_text(LinuxShell *s, X11ClipState *cs, xcb_atom_t sel, size_t *len) {
    *len = 0u;
    X11Offer o = x11_offer_of(s, cs, sel);
    if (o.silent || (o.known && o.text == 0) || s->dead) return NULL;
    xcb_atom_t types[3] = { cs->atom_utf8, cs->atom_text_plain_utf8, XCB_ATOM_STRING };
    if (o.known) { types[0] = x11_text_atom(cs, o.text); types[1] = types[2] = XCB_ATOM_NONE; }
    for (uint32_t i = 0u; i < 3u && !s->dead; i++) {
        if (types[i] == XCB_ATOM_NONE) continue;
        x11_fetch(s, cs, sel, types[i], XCB_CURRENT_TIME);
        if (cs->read_ok || !cs->read_done) break; // no answer: don't wait again for another type
    }
    return x11_take_read(cs, len);
}

// Puts text on a selection. Answers whether it is ours now.
static bool x11_own(LinuxShell *s, xcb_atom_t sel) {
    xcb_set_selection_owner(s->xcb, s->xwin, sel, XCB_CURRENT_TIME);
    xcb_get_selection_owner_reply_t *own = xcb_get_selection_owner_reply(s->xcb, xcb_get_selection_owner(s->xcb, sel), NULL);
    bool ours = own && own->owner == s->xwin;
    free(own);
    return ours;
}

static X11ClipState *x11_offer_state(LinuxShell *s) {
    if (!s->xcb || !s->xwin) return NULL;
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || cs->reading) return NULL;
    pump_x11(s);
    if (xcb_connection_has_error(s->xcb)) { shell_die(s); return NULL; }
    return cs;
}

static void x11_forget_primary(X11ClipState *cs) {
    free(cs->primary);
    cs->primary = NULL;
    cs->primary_len = 0u;
}

UI_LINUX_INTERNAL uint64_t x11_primary_write(LinuxShell *s, const uint8_t *text, size_t len) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs || !text || len == 0u || len > X11_CLIP_MAX) return 0u;
    uint8_t *copy = malloc(len);
    if (!copy) return 0u;
    memcpy(copy, text, len);
    x11_forget_primary(cs);
    cs->primary = copy;
    cs->primary_len = len;
    if (x11_own(s, XCB_ATOM_PRIMARY)) return 1u;
    x11_forget_primary(cs);
    return 0u;
}

// With no room in `out`, reads what is asked for and answers its length; a call with room then copies that.
static uint64_t x11_taken(X11ClipState *cs, uint8_t *out, uint64_t cap) {
    uint64_t n = x11_clip_copy_out(cs->taken, cs->taken_len, out, cap);
    if (out && cap > 0u) {
        free(cs->taken);
        cs->taken = NULL;
        cs->taken_len = 0u;
    }
    return n;
}

static void x11_take(X11ClipState *cs, uint8_t *got, size_t len) {
    free(cs->taken);
    cs->taken = got;
    cs->taken_len = len;
}

UI_LINUX_INTERNAL uint64_t x11_primary_read(LinuxShell *s, uint8_t *out, uint64_t cap) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs) return 0u;
    if (cs->primary) return x11_clip_copy_out(cs->primary, cs->primary_len, out, cap);
    if (out && cap > 0u) return x11_taken(cs, out, cap);
    size_t len = 0u;
    uint8_t *got = x11_read_text(s, cs, XCB_ATOM_PRIMARY, &len);
    x11_take(cs, got, len);
    return x11_taken(cs, NULL, 0u);
}

// The list of files on the clipboard or dropped, or the dropped text.
UI_LINUX_INTERNAL uint64_t x11_offered_text(LinuxShell *s, uint32_t what, uint8_t *out, uint64_t cap) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs) return 0u;
    if (out && cap > 0u) return x11_taken(cs, out, cap);
    x11_take(cs, NULL, 0u);
    bool dropped = what != UI_TAKE_CLIPBOARD_FILES;
    X11Offer o = dropped ? cs->drop.has : cs->owns_sel ? (X11Offer){0} : x11_offer_of(s, cs, cs->atom_clipboard);
    xcb_atom_t type = what == UI_TAKE_DROPPED_OWN ? (o.own ? cs->own_type : XCB_ATOM_NONE) : what == UI_TAKE_DROPPED_TEXT ? x11_text_atom(cs, o.text) : o.files ? cs->atoms[X11_FILES] : XCB_ATOM_NONE;
    if (type == XCB_ATOM_NONE || s->dead) return 0u;
    x11_fetch(s, cs, dropped ? cs->drag_atoms[X11_DRAGGED] : cs->atom_clipboard, type, dropped ? cs->drop.when : XCB_CURRENT_TIME);
    size_t len = 0u;
    uint8_t *got = x11_take_read(cs, &len);
    x11_take(cs, got, len);
    return x11_taken(cs, NULL, 0u);
}

// A picture can take the other program seconds to make and is too large to wait for, so a thread with a
// connection of its own brings it and writes it to a pipe.
typedef struct X11Picture {
    int             to;
    xcb_window_t    root;
    xcb_atom_t      sel, type, prop, incr;
    xcb_timestamp_t when;
} X11Picture;

#define X11_PICTURE_WAIT_NS 10000000000uLL
#define X11_PICTURE_MAX     (256u * 1024u * 1024u)

static bool x11_picture_write(int to, const uint8_t *data, size_t len) {
    while (len > 0u) {
        ssize_t n = write(to, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n;
        len -= (size_t)n;
    }
    return true;
}

// Moves on what has arrived. Answers whether more will follow.
static bool x11_picture_part(xcb_connection_t *c, xcb_window_t win, const X11Picture *p, bool *incr) {
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        c, xcb_get_property(c, 1, win, p->prop, XCB_GET_PROPERTY_TYPE_ANY, 0u, X11_PICTURE_MAX / 4u), NULL);
    if (!r) return false;
    bool more = false;
    int len = xcb_get_property_value_length(r);
    if (!*incr && r->type == p->incr) {
        *incr = true;
        more = true;
    } else if (r->format == 8u && len > 0) {
        more = x11_picture_write(p->to, xcb_get_property_value(r), (size_t)len) && *incr;
    }
    free(r);
    xcb_flush(c);
    return more;
}

static void *x11_picture_main(void *arg) {
    X11Picture p = *(X11Picture *)arg;
    free(arg);
    // The app may stop reading.
    sigset_t pipe_sig;
    sigemptyset(&pipe_sig);
    sigaddset(&pipe_sig, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &pipe_sig, NULL);

    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (c && !xcb_connection_has_error(c)) {
        xcb_window_t win = xcb_generate_id(c);
        uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_create_window(c, 0u, win, p.root, -1, -1, 1u, 1u, 0u, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
        xcb_convert_selection(c, win, p.sel, p.type, p.prop, p.when);
        xcb_flush(c);
        bool incr = false, more = true;
        uint64_t until = mono_ns() + X11_PICTURE_WAIT_NS;
        while (more && !xcb_connection_has_error(c)) {
            xcb_generic_event_t *ev = xcb_poll_for_event(c);
            if (!ev) {
                uint64_t now = mono_ns();
                if (now >= until) break;
                struct pollfd pfd = { .fd = xcb_get_file_descriptor(c), .events = POLLIN };
                if (poll(&pfd, 1, (int)((until - now) / 1000000uLL) + 1) < 0 && errno != EINTR) break;
                continue;
            }
            uint8_t type = ev->response_type & 0x7Fu;
            const xcb_property_notify_event_t *pn = (const xcb_property_notify_event_t *)ev;
            bool part = type == XCB_PROPERTY_NOTIFY && incr && pn->atom == p.prop && pn->state == XCB_PROPERTY_NEW_VALUE;
            if (type == XCB_SELECTION_NOTIFY) {
                part = ((const xcb_selection_notify_event_t *)ev)->property != XCB_ATOM_NONE;
                more = part;
            }
            if (part) {
                more = x11_picture_part(c, win, &p, &incr);
                until = mono_ns() + X11_PICTURE_WAIT_NS;
            }
            free(ev);
        }
    }
    if (c) xcb_disconnect(c);
    close(p.to);
    return NULL;
}

static int x11_ask_picture(LinuxShell *s, const X11ClipState *cs, xcb_atom_t sel, xcb_atom_t type, xcb_timestamp_t when) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[0], F_SETFL, O_NONBLOCK);
    X11Picture *p = malloc(sizeof(*p));
    pthread_t thread;
    if (p) *p = (X11Picture){ .to = fds[1], .root = s->xroot, .sel = sel, .type = type, .prop = cs->atom_prop, .incr = cs->atom_incr, .when = when };
    if (!p || pthread_create(&thread, NULL, x11_picture_main, p) != 0) {
        free(p);
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    (void)pthread_detach(thread);
    return fds[0];
}

// As wayland_offered_image: answers the picture's kind, its place in x11_offer_names from X11_IMAGES plus one.
UI_LINUX_INTERNAL uint64_t x11_offered_image(LinuxShell *s, bool dropped, int32_t *fd) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs || !fd || (!dropped && cs->owns_sel)) return 0u;
    int kind = dropped ? cs->drop.has.image : x11_offer_of(s, cs, cs->atom_clipboard).image;
    if (kind == 0 || s->dead) return 0u;
    int from = x11_ask_picture(s, cs, dropped ? cs->drag_atoms[X11_DRAGGED] : cs->atom_clipboard, cs->atoms[X11_IMAGES + kind - 1],
                               dropped ? cs->drop.when : XCB_CURRENT_TIME);
    if (from < 0) return 0u;
    *fd = from;
    return (uint64_t)kind;
}

// Window managers refuse the focus to a request older than the last key or click elsewhere. This one follows a
// click on something of ours, such as a notification, so its time is now: that of a change made for it.
UI_LINUX_INTERNAL uint64_t x11_activate(LinuxShell *s) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs || cs->atoms[X11_ACTIVE] == XCB_ATOM_NONE || cs->atoms[X11_TIME] == XCB_ATOM_NONE) return 0u;
    xcb_change_property(s->xcb, XCB_PROP_MODE_APPEND, s->xwin, cs->atoms[X11_TIME], XCB_ATOM_INTEGER, 32u, 0u, NULL);
    free(xcb_get_input_focus_reply(s->xcb, xcb_get_input_focus(s->xcb), NULL));
    pump_x11(s);
    xcb_client_message_event_t cm;
    memset(&cm, 0, sizeof(cm));
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32u;
    cm.window = s->xwin;
    cm.type = cs->atoms[X11_ACTIVE];
    cm.data.data32[0] = 1u; // from an application
    cm.data.data32[1] = cs->time;
    xcb_send_event(s->xcb, 0, s->xroot, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, (const char *)&cm);
    if (xcb_flush(s->xcb) <= 0) { shell_die(s); return 0u; }
    return 1u;
}
