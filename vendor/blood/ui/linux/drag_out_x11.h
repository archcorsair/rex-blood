// Files, or something for another window of the app, dragged out of the window on X11 (XDND, versions 3 to 5). Included by x11_linux.c. The button that is down keeps
// the pointer with the window, so the app gets its moves and the release as ever. Here the other program under the pointer
// is told, too.
#pragma once

static void x11_out_say(LinuxShell *s, const X11ClipState *cs, uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    x11_drag_say(s, &(X11Drag){ .from = cs->out.over }, cs->drag_atoms[what], (uint32_t[4]){ a, b, c, d });
}

// The window under the pointer that takes drags, if there is one.
static xcb_window_t x11_out_under(const LinuxShell *s, const X11ClipState *cs, uint32_t *version) {
    xcb_window_t at = s->xroot;
    for (int deep = 0; deep < 16; deep++) {
        xcb_translate_coordinates_reply_t *in = xcb_translate_coordinates_reply(
            s->xcb, xcb_translate_coordinates(s->xcb, s->xroot, at, cs->out.root_x, cs->out.root_y), NULL);
        at = in ? in->child : XCB_WINDOW_NONE;
        free(in);
        if (at == XCB_WINDOW_NONE) return at;
        xcb_get_property_reply_t *r = xcb_get_property_reply(
            s->xcb, xcb_get_property(s->xcb, 0, at, cs->drag_atoms[X11_AWARE], XCB_ATOM_ATOM, 0u, 1u), NULL);
        *version = r && r->format == 32u && r->value_len > 0u ? *(const uint32_t *)xcb_get_property_value(r) : 0u;
        free(r);
        if (*version >= 3u) return at;
    }
    return XCB_WINDOW_NONE;
}

static void x11_out_drop_card(LinuxShell *s, X11DragOut *o) {
    if (o->card) xcb_destroy_window(s->xcb, o->card);
    o->card = XCB_WINDOW_NONE;
}

static void x11_out_leave(LinuxShell *s, X11ClipState *cs) {
    if (cs->out.over) x11_out_say(s, cs, X11_LEAVE, 0u, 0u, 0u, 0u);
    cs->out.over = XCB_WINDOW_NONE;
    cs->out.ok = cs->out.waiting = cs->out.again = cs->out.released = false;
}

static void x11_out_place(LinuxShell *s, X11ClipState *cs) {
    X11DragOut *o = &cs->out;
    // It says when it is ready for the next place.
    if (o->waiting) { o->again = true; return; }
    o->waiting = true;
    x11_out_say(s, cs, X11_POSITION, 0u, ((uint32_t)(uint16_t)o->root_x << 16) | (uint16_t)o->root_y, o->when, cs->drag_atoms[X11_COPY]);
}

static void x11_out_moved(LinuxShell *s, X11ClipState *cs) {
    X11DragOut *o = &cs->out;
    o->moved = false;
    uint32_t version = 0u;
    xcb_window_t over = x11_out_under(s, cs, &version);
    bool home = over == s->xwin;
    if (o->card) {
        float k = effective_scale(s);
        // As in wl_out_icon.
        bool mid = o->data && o->data->own;
        int32_t at[2] = { o->root_x + (mid ? -o->card_w / 2 : (int32_t)lroundf(DRAG_CARD_X * k)), o->root_y + (mid ? -o->card_h / 2 : (int32_t)lroundf(DRAG_CARD_Y * k)) };
        xcb_configure_window(s->xcb, o->card, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, at);
        // The app shows its own over its window.
        if (home) xcb_unmap_window(s->xcb, o->card);
        else xcb_map_window(s->xcb, o->card);
        xcb_flush(s->xcb);
    }
    if (home) over = XCB_WINDOW_NONE;
    if (over != o->over) {
        x11_out_leave(s, cs);
        o->over = over;
        bool own = o->data && o->data->own;
        if (over) x11_out_say(s, cs, X11_ENTER, (version < 5u ? version : 5u) << 24 | (own ? 0u : 1u), own ? cs->own_type : cs->atoms[X11_FILES], own ? 0u : cs->atom_text_plain_utf8, own ? 0u : cs->atom_utf8);
    }
    if (over) x11_out_place(s, cs);
}

static void x11_out_finish(LinuxShell *s, X11ClipState *cs) {
    X11DragOut *o = &cs->out;
    if (!o->ok) { x11_out_leave(s, cs); return; }
    x11_out_say(s, cs, X11_DROP, 0u, o->when, 0u, 0u);
    o->over = XCB_WINDOW_NONE;
    o->ok = o->released = false;
}

// The next event. Only the last of several moves is worth asking what is under it.
static xcb_generic_event_t *x11_out_next(LinuxShell *s, X11ClipState *cs) {
    xcb_generic_event_t *ev = xcb_poll_for_event(s->xcb);
    if (ev || !cs || !cs->out.moved) return ev;
    x11_out_moved(s, cs);
    return xcb_poll_for_event(s->xcb);
}

static void x11_out_at(X11ClipState *cs, int16_t root_x, int16_t root_y, xcb_timestamp_t when) {
    if (!cs || !cs->out.held) return;
    cs->out.root_x = root_x;
    cs->out.root_y = root_y;
    cs->out.when = when;
    cs->out.moved = true;
}

static void x11_out_released(LinuxShell *s, X11ClipState *cs, const xcb_button_release_event_t *br) {
    if (!cs || !cs->out.held) return;
    x11_out_at(cs, br->root_x, br->root_y, br->time);
    x11_out_moved(s, cs);
    cs->out.held = false;
    x11_out_drop_card(s, &cs->out);
    // Whether it takes them here it says in a moment.
    cs->out.released = cs->out.over != XCB_WINDOW_NONE;
    xcb_flush(s->xcb);
}

static bool x11_out_message(LinuxShell *s, X11ClipState *cs, const xcb_client_message_event_t *cm) {
    X11DragOut *o = &cs->out;
    if (cm->type != cs->drag_atoms[X11_STATUS] || cm->data.data32[0] != o->over || !o->over) return false;
    o->ok = (cm->data.data32[1] & 1u) != 0u;
    o->waiting = false;
    if (o->again) { o->again = false; x11_out_place(s, cs); }
    else if (o->released) x11_out_finish(s, cs);
    return true;
}

// Lets the pointer through a window, so that x11_out_under finds what is beneath the card.
static void x11_see_past(LinuxShell *s, xcb_window_t win) {
    static xcb_extension_t shape = { "SHAPE", 0 };
    const xcb_query_extension_reply_t *q = xcb_get_extension_data(s->xcb, &shape);
    if (!q || !q->present) return;
    // ShapeRectangles: Set, of the input kind, to no rectangles.
    struct { uint8_t major, minor; uint16_t len; uint8_t op, kind, order, pad; uint32_t win; int16_t x, y; } req = { q->major_opcode, 1u, 4u, 0u, 2u, 0u, 0u, win, 0, 0 };
    _Static_assert(sizeof(req) == 16u, "ShapeRectangles size");
    const xcb_protocol_request_t what = { .count = 1u, .ext = &shape, .opcode = 1u, .isvoid = 1u };
    struct iovec part[3] = { { 0 }, { 0 }, { &req, sizeof(req) } };
    xcb_discard_reply(s->xcb, xcb_send_request(s->xcb, XCB_REQUEST_CHECKED, &part[2], &what));
}

// The card in a window of its own, which isn't shown yet. Square, as not every desktop lets a window be see-through.
static xcb_window_t x11_card_make(LinuxShell *s, const DragOffer *look, uint16_t *w, uint16_t *h) {
    const xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(s->xcb)).data;
    DragCard card;
    if (!scr || (scr->root_depth != 24u && scr->root_depth != 32u) || !drag_card_draw(s, look, 0.0f, 0.0f, drag_square, 1.0f, &card)) return XCB_WINDOW_NONE;
    *w = (uint16_t)card.w;
    *h = (uint16_t)card.h;
    xcb_pixmap_t pix = xcb_generate_id(s->xcb);
    xcb_gcontext_t gc = xcb_generate_id(s->xcb);
    xcb_create_pixmap(s->xcb, scr->root_depth, pix, s->xroot, *w, *h);
    xcb_create_gc(s->xcb, gc, pix, 0u, NULL);
    for (uint32_t y = 0u; y < card.h; y++) {
        xcb_put_image(s->xcb, XCB_IMAGE_FORMAT_Z_PIXMAP, pix, gc, *w, 1u, 0, (int16_t)y, 0u, scr->root_depth, card.w * 4u, (const uint8_t *)&card.px[y * card.w]);
    }
    xcb_window_t win = xcb_generate_id(s->xcb);
    xcb_create_window(s->xcb, XCB_COPY_FROM_PARENT, win, s->xroot, 0, 0, *w, *h, 0u,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, scr->root_visual, XCB_CW_BACK_PIXMAP | XCB_CW_OVERRIDE_REDIRECT, (uint32_t[2]){ pix, 1u });
    x11_see_past(s, win);
    xcb_free_gc(s->xcb, gc);
    xcb_free_pixmap(s->xcb, pix);
    free(card.px);
    return win;
}

// As wayland_card_show and wayland_card_place.
UI_LINUX_INTERNAL uint64_t x11_card_show(LinuxShell *s, const DragOffer *look) {
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || !s->xcb) return 0u;
    if (cs->out.held && cs->out.data && cs->out.data->own) {
        xcb_window_t was = cs->out.card, next = look->label_len > 0u ? x11_card_make(s, look, &cs->out.card_w, &cs->out.card_h) : XCB_WINDOW_NONE;
        if (!next) return 0u;
        cs->out.card = next;
        x11_out_moved(s, cs);
        if (was) xcb_destroy_window(s->xcb, was);
        xcb_flush(s->xcb);
        return 1u;
    }
    if (cs->chip.win) xcb_destroy_window(s->xcb, cs->chip.win);
    cs->chip = (X11Chip){0};
    if (look->label_len > 0u) cs->chip.win = x11_card_make(s, look, &cs->chip.w, &cs->chip.h);
    xcb_flush(s->xcb);
    return cs->chip.win != XCB_WINDOW_NONE;
}

UI_LINUX_INTERNAL void x11_card_place(LinuxShell *s, float x, float y) {
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || !s->xcb || !cs->chip.win) return;
    float k = effective_scale(s);
    xcb_translate_coordinates_reply_t *r = xcb_translate_coordinates_reply(
        s->xcb, xcb_translate_coordinates(s->xcb, s->xwin, s->xroot, (int16_t)lroundf(x * k), (int16_t)lroundf(y * k)), NULL);
    if (!r) return;
    int32_t at[2] = { r->dst_x - cs->chip.w / 2, r->dst_y - cs->chip.h / 2 };
    free(r);
    xcb_configure_window(s->xcb, cs->chip.win, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, at);
    if (!cs->chip.shown) xcb_map_window(s->xcb, cs->chip.win);
    cs->chip.shown = true;
    xcb_flush(s->xcb);
}

UI_LINUX_INTERNAL uint64_t x11_drag_start(LinuxShell *s, const DragOffer *offer) {
    X11ClipState *cs = x11_offer_state(s);
    if (!cs || cs->out.held || cs->drag_atoms[X11_DRAGGED] == XCB_ATOM_NONE || (offer->own ? cs->own_type : cs->atoms[X11_FILES]) == XCB_ATOM_NONE) return 0u;
    DragData *data = drag_data_make(offer);
    if (!data) return 0u;
    x11_out_leave(s, cs);
    drag_data_drop(cs->out.data);
    cs->out = (X11DragOut){ .data = data, .held = true, .when = XCB_CURRENT_TIME };
    if (!x11_own(s, cs->drag_atoms[X11_DRAGGED])) {
        drag_data_drop(data);
        cs->out = (X11DragOut){0};
        return 0u;
    }
    xcb_atom_t types[4] = { offer->own ? cs->own_type : cs->atoms[X11_FILES], cs->atom_text_plain_utf8, cs->atom_utf8, cs->atom_text_plain };
    xcb_change_property(s->xcb, XCB_PROP_MODE_REPLACE, s->xwin, cs->drag_atoms[X11_TYPES], XCB_ATOM_ATOM, 32u, offer->own ? 1u : 4u, types);
    cs->out.card = x11_card_make(s, offer, &cs->out.card_w, &cs->out.card_h);
    xcb_query_pointer_reply_t *at = xcb_query_pointer_reply(s->xcb, xcb_query_pointer(s->xcb, s->xroot), NULL);
    if (at) x11_out_at(cs, at->root_x, at->root_y, XCB_CURRENT_TIME);
    free(at);
    x11_out_moved(s, cs);
    return 1u;
}

UI_LINUX_INTERNAL void x11_drag_end(LinuxShell *s) {
    X11ClipState *cs = x11_clip_find(s);
    if (!cs || !s->xcb || !cs->out.held) return;
    cs->out.held = cs->out.moved = false;
    x11_out_leave(s, cs);
    x11_out_drop_card(s, &cs->out);
    xcb_flush(s->xcb);
}
