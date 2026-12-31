// Something another program drags over the window on X11 (XDND, versions 3 to 5). Included by x11_linux.c. The app
// is told and answers as on Wayland (UI_EV_DRAG).
#pragma once

static const char *const x11_drag_names[X11_DRAG_ATOMS] = {
    [X11_AWARE] = "XdndAware",
    [X11_ENTER] = "XdndEnter",
    [X11_POSITION] = "XdndPosition",
    [X11_STATUS] = "XdndStatus",
    [X11_LEAVE] = "XdndLeave",
    [X11_DROP] = "XdndDrop",
    [X11_FINISHED] = "XdndFinished",
    [X11_DRAGGED] = "XdndSelection",
    [X11_TYPES] = "XdndTypeList",
    [X11_COPY] = "XdndActionCopy",
};

// Says that things can be dropped on the window.
static void x11_drag_open(LinuxShell *s, X11ClipState *cs) {
    x11_intern_all(s->xcb, x11_drag_names, cs->drag_atoms, X11_DRAG_ATOMS);
    char own[DRAG_OWN_CAP];
    cs->own_type = drag_own_type(s, own) ? intern(s->xcb, own) : XCB_ATOM_NONE;
    if (s->ignores_mouse || cs->drag_atoms[X11_AWARE] == XCB_ATOM_NONE) return;
    uint32_t version = 5u;
    xcb_change_property(s->xcb, XCB_PROP_MODE_REPLACE, s->xwin, cs->drag_atoms[X11_AWARE], XCB_ATOM_ATOM, 32u, 1u, &version);
}

static void x11_drag_say(LinuxShell *s, const X11Drag *d, xcb_atom_t what, const uint32_t rest[4]) {
    xcb_client_message_event_t cm;
    memset(&cm, 0, sizeof(cm));
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32u;
    cm.window = d->from;
    cm.type = what;
    cm.data.data32[0] = s->xwin;
    memcpy(&cm.data.data32[1], rest, 4u * sizeof(uint32_t));
    xcb_send_event(s->xcb, 0, d->from, XCB_EVENT_MASK_NO_EVENT, (const char *)&cm);
    xcb_flush(s->xcb);
}

// Whether it can be dropped where it is. Only ever a copy: after a move, the other program would delete its files.
static void x11_drag_status(LinuxShell *s, const X11ClipState *cs) {
    bool ok = cs->drag.ok;
    // The 2 asks to hear of every move.
    x11_drag_say(s, &cs->drag, cs->drag_atoms[X11_STATUS], (uint32_t[4]){ ok ? 3u : 2u, 0u, 0u, ok ? cs->drag_atoms[X11_COPY] : XCB_ATOM_NONE });
}

static void x11_drag_finish(LinuxShell *s, const X11ClipState *cs, X11Drag *d, bool taken) {
    if (d->from) x11_drag_say(s, d, cs->drag_atoms[X11_FINISHED], (uint32_t[4]){ taken ? 1u : 0u, taken ? cs->drag_atoms[X11_COPY] : XCB_ATOM_NONE, 0u, 0u });
    *d = (X11Drag){0};
}

// Tells the app where a drag is and what it holds. One that holds nothing we can read stays unknown to it.
static bool x11_drag_tell(LinuxShell *s, const X11Drag *d, uint32_t step) {
    uint32_t has = (d->has.files ? UI_DRAG_FILES : 0u) | (d->has.image != 0 ? UI_DRAG_IMAGE : 0u) | (d->has.text != 0 ? UI_DRAG_TEXT : 0u) | (d->has.own ? UI_DRAG_OWN : 0u);
    if (has != 0u) push_point(s, UI_EV_DRAG, step | has, d->x, d->y);
    return has != 0u;
}

static void x11_drag_enter(LinuxShell *s, X11ClipState *cs, const uint32_t data[5]) {
    cs->drag = (X11Drag){ .from = data[0] };
    if ((data[1] & 1u) == 0u) {
        for (int i = 2; i < 5; i++) x11_offer_add(cs, &cs->drag.has, data[i]);
        return;
    }
    // More than three types are in a list on the other window.
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        s->xcb, xcb_get_property(s->xcb, 0, data[0], cs->drag_atoms[X11_TYPES], XCB_ATOM_ATOM, 0u, 1024u), NULL);
    if (r && r->format == 32u) {
        const xcb_atom_t *types = xcb_get_property_value(r);
        for (uint32_t i = 0u; i < r->value_len; i++) x11_offer_add(cs, &cs->drag.has, types[i]);
    }
    free(r);
}

static void x11_drag_message(LinuxShell *s, X11ClipState *cs, const xcb_client_message_event_t *cm) {
    if (cm->format != 32u || cm->type == XCB_ATOM_NONE) return;
    const xcb_atom_t *is = cs->drag_atoms;
    const uint32_t *data = cm->data.data32;
    X11Drag *d = &cs->drag;
    if (cm->type == is[X11_ENTER]) { x11_drag_enter(s, cs, data); return; }
    if (d->from == XCB_WINDOW_NONE || data[0] != d->from) return;
    if (cm->type == is[X11_POSITION]) {
        xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(
            s->xcb, xcb_translate_coordinates(s->xcb, s->xroot, s->xwin, (int16_t)(data[2] >> 16), (int16_t)(data[2] & 0xFFFFu)), NULL);
        if (at) {
            d->x = at->dst_x / effective_scale(s);
            d->y = at->dst_y / effective_scale(s);
        }
        free(at);
        // The app's answer goes back when it comes: the other program waits for it.
        if (!x11_drag_tell(s, d, UI_DRAG_OVER)) x11_drag_status(s, cs);
    } else if (cm->type == is[X11_LEAVE]) {
        (void)x11_drag_tell(s, d, UI_DRAG_LEFT);
        *d = (X11Drag){0};
    } else if (cm->type == is[X11_DROP]) {
        if (!d->ok) {
            (void)x11_drag_tell(s, d, UI_DRAG_LEFT);
            x11_drag_finish(s, cs, d, false);
            return;
        }
        d->when = data[2];
        x11_drag_finish(s, cs, &cs->drop, false);
        cs->drop = *d;
        *d = (X11Drag){0};
        (void)x11_drag_tell(s, &cs->drop, UI_DRAG_DROPPED);
    }
}

UI_LINUX_INTERNAL void x11_drag_answer(LinuxShell *s, uint32_t answer) {
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || !s->xcb) return;
    if (answer == UI_DRAG_DONE) { x11_drag_finish(s, cs, &cs->drop, true); return; }
    if (cs->drag.from == XCB_WINDOW_NONE) return;
    cs->drag.ok = answer == UI_DRAG_TAKE;
    x11_drag_status(s, cs);
}
