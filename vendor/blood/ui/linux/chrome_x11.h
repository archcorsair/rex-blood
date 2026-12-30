// A title bar of the app's own on X11: hiding the window manager's, and asking it to move, resize and maximize the
// window. Included by x11_linux.c. The app asks as on Wayland (blood_linux_window_control).
#pragma once

static const char *const x11_chrome_names[X11_CHROME_ATOMS] = {
    [X11_HINTS] = "_MOTIF_WM_HINTS",
    [X11_SUPPORTED] = "_NET_SUPPORTED",
    [X11_MOVERESIZE] = "_NET_WM_MOVERESIZE",
    [X11_CHANGE_STATE] = "WM_CHANGE_STATE",
    [X11_MAX_VERT] = "_NET_WM_STATE_MAXIMIZED_VERT",
    [X11_MAX_HORZ] = "_NET_WM_STATE_MAXIMIZED_HORZ",
    [X11_WINDOW_MENU] = "_GTK_SHOW_WINDOW_MENU",
};

static bool x11_has_chrome(const LinuxShell *s) { return !s->is_panel && !s->is_overlay && !s->no_key; }

static void x11_decorate(LinuxShell *s, const X11Chrome *c) {
    if (c->atoms[X11_HINTS] == XCB_ATOM_NONE || !x11_has_chrome(s)) return;
    // Flags, of which 2 says that the third counts: whether to decorate the window.
    uint32_t hints[5] = { 2u, 0u, s->client_deco ? 0u : 1u, 0u, 0u };
    xcb_change_property(s->xcb, XCB_PROP_MODE_REPLACE, s->xwin, c->atoms[X11_HINTS], c->atoms[X11_HINTS], 32u, 5u, hints);
}

static void x11_chrome_open(LinuxShell *s, X11ClipState *cs) {
    x11_intern_all(s->xcb, x11_chrome_names, cs->chrome.atoms, X11_CHROME_ATOMS);
    if (s->client_deco) x11_decorate(s, &cs->chrome);
}

static xcb_get_property_reply_t *x11_atoms_of(LinuxShell *s, xcb_window_t w, xcb_atom_t prop, uint32_t *n) {
    xcb_get_property_reply_t *r = xcb_get_property_reply(s->xcb, xcb_get_property(s->xcb, 0, w, prop, XCB_ATOM_ATOM, 0u, 1024u), NULL);
    *n = r && r->format == 32u ? (uint32_t)xcb_get_property_value_length(r) / 4u : 0u;
    return r;
}

static bool x11_wm_knows(LinuxShell *s, const X11Chrome *c, uint32_t what) {
    if (c->atoms[what] == XCB_ATOM_NONE || c->atoms[X11_SUPPORTED] == XCB_ATOM_NONE) return false;
    uint32_t n = 0u;
    xcb_get_property_reply_t *r = x11_atoms_of(s, s->xroot, c->atoms[X11_SUPPORTED], &n);
    const xcb_atom_t *known = n > 0u ? xcb_get_property_value(r) : NULL;
    bool found = false;
    for (uint32_t i = 0u; i < n && !found; i++) found = known[i] == c->atoms[what];
    free(r);
    return found;
}

// Takes how the window manager shows the window from _NET_WM_STATE, which it keeps up to date.
static void x11_read_state(LinuxShell *s, const X11Chrome *c) {
    uint32_t n = 0u, state = 0u;
    xcb_get_property_reply_t *r = x11_atoms_of(s, s->xwin, s->net_state, &n);
    const xcb_atom_t *has = n > 0u ? xcb_get_property_value(r) : NULL;
    bool tall = false, wide = false;
    for (uint32_t i = 0u; i < n; i++) {
        if (has[i] == XCB_ATOM_NONE) continue;
        if (has[i] == s->net_full) state |= UI_DISPLAY_WINDOW_FULLSCREEN;
        tall = tall || has[i] == c->atoms[X11_MAX_VERT];
        wide = wide || has[i] == c->atoms[X11_MAX_HORZ];
    }
    free(r);
    if (tall && wide) state |= UI_DISPLAY_WINDOW_MAXIMIZED;
    if (state == s->state) return;
    s->state = state;
    s->fullscreen = (state & UI_DISPLAY_WINDOW_FULLSCREEN) != 0u;
    push_size(s);
    ui_linux_request_repaint(s);
}

static uint64_t x11_ask_wm(LinuxShell *s, xcb_atom_t what, const uint32_t data[5]) {
    xcb_client_message_event_t cm;
    memset(&cm, 0, sizeof(cm));
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32u;
    cm.window = s->xwin;
    cm.type = what;
    memcpy(cm.data.data32, data, 5u * sizeof(uint32_t));
    xcb_send_event(s->xcb, 0, s->xroot, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, (const char *)&cm);
    if (xcb_flush(s->xcb) <= 0) { shell_die(s); return 0u; }
    return 1u;
}

// The pointer is the window manager's from here on, with its release. The scene gets one outside the window, so that
// nothing stays pressed or is clicked.
static void x11_let_go(LinuxShell *s, X11Chrome *c) {
    push_point(s, EV_MOVE, 0u, -1.0, -1.0);
    for (uint32_t btn = 0u; btn < 3u; btn++) {
        if (c->held & (1u << btn)) push_point(s, EV_UP, btn << UI_BUTTON_SHIFT, -1.0, -1.0);
    }
    c->held = 0u;
}

// A window manager could miss the release of a button that is let go of at once, and drag the window on without it. So
// it gets the pointer only when that moves. True for an event that belongs to such a press.
static bool x11_chrome_moved(LinuxShell *s, X11ClipState *cs, const xcb_motion_notify_event_t *mn) {
    X11Chrome *c = cs ? &cs->chrome : NULL;
    if (!c || c->wants == 0u) return false;
    if (abs(mn->root_x - c->root_x) < 3 && abs(mn->root_y - c->root_y) < 3) return true;
    uint32_t how = c->wants - 1u;
    c->wants = 0u;
    xcb_ungrab_pointer(s->xcb, XCB_CURRENT_TIME);
    (void)x11_ask_wm(s, c->atoms[X11_MOVERESIZE], (uint32_t[5]){ (uint32_t)(int32_t)c->root_x, (uint32_t)(int32_t)c->root_y, how, c->button, 1u });
    return true;
}

static bool x11_chrome_pressed(X11ClipState *cs, const xcb_button_press_event_t *bp, uint32_t btn, bool down) {
    X11Chrome *c = cs ? &cs->chrome : NULL;
    if (!c) return false;
    if (down) {
        c->held |= 1u << btn;
        c->button = bp->detail;
        c->root_x = bp->root_x;
        c->root_y = bp->root_y;
        return false;
    }
    bool ours = c->wants != 0u;
    c->held &= ~(1u << btn);
    c->wants = 0u;
    return ours;
}

// The sides as xdg_toplevel.resize_edge numbers them: how _NET_WM_MOVERESIZE does, and the glyph in the cursor font.
static const struct { uint8_t how, glyph; } x11_edges[11] = {
    [1] = { 1u, 138u }, [2] = { 5u, 16u }, [4] = { 7u, 70u }, [5] = { 0u, 134u },
    [6] = { 6u, 12u }, [8] = { 3u, 96u }, [9] = { 2u, 136u }, [10] = { 4u, 14u },
};
#define X11_MOVE 8u

static uint64_t x11_edge_cursor(LinuxShell *s, X11Chrome *c, uint32_t edge) {
    if (s->edge_cursor == edge) return 1u;
    s->edge_cursor = edge;
    if (edge == 0u) {
        // Back to the view's own, which was not shown meanwhile.
        uint32_t kind = s->cur_kind;
        s->cur_kind = UINT32_MAX;
        return x11_set_cursor(s, kind);
    }
    if (c->cursors[edge] == XCB_CURSOR_NONE) {
        xcb_font_t font = xcb_generate_id(s->xcb);
        xcb_open_font(s->xcb, font, 6u, "cursor");
        c->cursors[edge] = xcb_generate_id(s->xcb);
        uint16_t glyph = x11_edges[edge].glyph;
        xcb_create_glyph_cursor(s->xcb, c->cursors[edge], font, font, glyph, (uint16_t)(glyph + 1u), 0u, 0u, 0u, 0xFFFFu, 0xFFFFu, 0xFFFFu);
        xcb_close_font(s->xcb, font);
    }
    xcb_change_window_attributes(s->xcb, s->xwin, XCB_CW_CURSOR, &c->cursors[edge]);
    if (xcb_flush(s->xcb) <= 0) { shell_die(s); return 0u; }
    return 1u;
}

UI_LINUX_INTERNAL uint64_t x11_window_control(LinuxShell *s, uint32_t op, int32_t a, int32_t b) {
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || !s->xwin || !x11_has_chrome(s)) return 0u;
    X11Chrome *c = &cs->chrome;
    bool side = a >= 1 && a <= 10 && a != 3 && a != 7;
    switch (op) {
        case 1u:
        case 2u:
            if (c->held == 0u || (op == 2u && !side) || !x11_wm_knows(s, c, X11_MOVERESIZE)) return 0u;
            c->wants = 1u + (op == 1u ? X11_MOVE : x11_edges[a].how);
            x11_let_go(s, c);
            return 1u;
        case 3u: return x11_ask_wm(s, c->atoms[X11_CHANGE_STATE], (uint32_t[5]){ 3u }); // IconicState
        case 4u: return x11_ask_wm(s, s->net_state, (uint32_t[5]){ a ? 1u : 0u, c->atoms[X11_MAX_VERT], c->atoms[X11_MAX_HORZ], 1u });
        case 5u: {
            if (!x11_wm_knows(s, c, X11_WINDOW_MENU)) return 0u;
            float px = effective_scale(s) / 16.0f;
            xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(
                s->xcb, xcb_translate_coordinates(s->xcb, s->xwin, s->xroot, (int16_t)lroundf((float)a * px), (int16_t)lroundf((float)b * px)), NULL);
            if (!at) return 0u;
            int32_t x = at->dst_x, y = at->dst_y;
            free(at);
            x11_let_go(s, c);
            xcb_ungrab_pointer(s->xcb, XCB_CURRENT_TIME);
            // The first is the pointer it is for: 2 is the only one most computers have.
            return x11_ask_wm(s, c->atoms[X11_WINDOW_MENU], (uint32_t[5]){ 2u, (uint32_t)x, (uint32_t)y });
        }
        case 6u:
            s->client_deco = a != 0;
            x11_decorate(s, c);
            if (xcb_flush(s->xcb) <= 0) { shell_die(s); return 0u; }
            return 1u;
        case 7u: return a == 0 || side ? x11_edge_cursor(s, c, (uint32_t)a) : 0u;
        default: return 0u;
    }
}
