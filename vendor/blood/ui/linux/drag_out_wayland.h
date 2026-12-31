// Files, or something for another window of the app, dragged out of the window on Wayland. Included by wayland_linux.c. The desktop has the pointer from the start of
// the drag on. The app hears of it as if it did not: over its own window it gets moves and the release, and elsewhere a
// move or release outside the window.
#pragma once

#define DRAG_SENDERS 16u // at once

typedef struct { int fd; bool files; DragData *data; } DragSend;
static atomic_uint wl_out_sending;

static void *wl_out_send_main(void *arg) {
    DragSend j = *(DragSend *)arg;
    free(arg);
    wl_clip_write_fd(j.fd, j.files ? j.data->bytes : j.data->bytes + j.data->files, j.files ? j.data->files : j.data->text);
    close(j.fd);
    drag_data_drop(j.data);
    atomic_fetch_sub(&wl_out_sending, 1u);
    return NULL;
}

// Each answer has a thread of its own: the other program may read slowly or not at all, and the window must not wait.
static void wl_out_send(void *d, struct wl_data_source *src, const char *mime, int32_t fd) {
    WlClipState *cs = d;
    bool own = cs->out.data && cs->out.data->own, files = strcmp(mime, own ? cs->own_type : WL_CLIP_FILES) == 0;
    DragSend *j = cs->out.src == src && cs->out.data && (files || (!own && wl_clip_mime_rank(mime) > 0)) ? malloc(sizeof(*j)) : NULL;
    if (j) {
        *j = (DragSend){ .fd = fd, .files = files, .data = cs->out.data };
        atomic_fetch_add(&cs->out.data->refs, 1u);
        pthread_t thread;
        bool room = atomic_fetch_add(&wl_out_sending, 1u) < DRAG_SENDERS;
        if (room && pthread_create(&thread, NULL, wl_out_send_main, j) == 0) { (void)pthread_detach(thread); return; }
        atomic_fetch_sub(&wl_out_sending, 1u);
        drag_data_drop(cs->out.data);
        free(j);
    }
    if (fd >= 0) close(fd);
}

static void wl_card_show(const WlCard *c, bool show) {
    if (!c->surf) return;
    wl_surface_attach(c->surf, show ? c->image : NULL, 0, 0);
    wl_surface_damage(c->surf, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(c->surf);
}

static void wl_card_drop(WlCard *c) {
    if (c->vp) wp_viewport_destroy(c->vp);
    if (c->surf) wl_surface_destroy(c->surf);
    if (c->image) wl_buffer_destroy(c->image);
    *c = (WlCard){0};
}

// Draws the card on a surface of its own, with room at its left and top.
static bool wl_card_make(const LinuxShell *s, const WlClipState *cs, const DragOffer *look, float left, float top, DragShape shape, WlCard *out) {
    DragCard card;
    float per = effective_scale(s) / ui_scale_of(s);
    if (!cs->shm || !s->vp_mgr || !drag_card_draw(s, look, left, top, shape, per, &card)) return false;
    uint32_t *px = NULL;
    out->image = shm_image(cs->shm, card.w, card.h, &px);
    if (out->image) {
        memcpy(px, card.px, (size_t)card.w * card.h * 4u);
        munmap(px, (size_t)card.w * card.h * 4u);
        out->surf = wl_compositor_create_surface(s->wl_comp);
        out->vp = wp_viewporter_get_viewport(s->vp_mgr, out->surf);
        out->w = (int32_t)lroundf((float)card.w / per);
        out->h = (int32_t)lroundf((float)card.h / per);
        wp_viewport_set_destination(out->vp, out->w, out->h);
    }
    free(card.px);
    return out->image != NULL;
}

static void wl_out_icon(const WlClipState *cs, bool show) {
    wl_card_show(&cs->out.card, show);
}

// Without its source, a drag that still goes on is over for the desktop too.
static void wl_out_forget(WlClipState *cs) {
    WlDragOut *o = &cs->out;
    if (o->src) wl_data_source_destroy(o->src);
    wl_card_drop(&o->card);
    drag_data_drop(o->data);
    *o = (WlDragOut){0};
}

// The app takes the place from the move.
static void wl_out_let_go(WlClipState *cs, double x, double y) {
    if (!cs->out.held) return;
    cs->out.held = false;
    cs->out.inside = false;
    wl_card_drop(&cs->out.card);
    push_point(cs->owner, EV_MOVE, 0u, x, y);
    push_point(cs->owner, EV_UP, UI_BUTTON_LEFT << UI_BUTTON_SHIFT, x, y);
}

static void wl_out_cancelled(void *d, struct wl_data_source *src) {
    WlClipState *cs = d;
    if (cs->out.src != src) return;
    wl_out_let_go(cs, -1.0, -1.0);
    wl_out_forget(cs);
}
static void wl_out_dropped(void *d, struct wl_data_source *src) {
    WlClipState *cs = d;
    // On the window itself, wl_out_drop tells where.
    if (cs->out.src == src && !cs->out.inside) wl_out_let_go(cs, -1.0, -1.0);
}
static void wl_out_finished(void *d, struct wl_data_source *src) {
    WlClipState *cs = d;
    if (cs->out.src != src) return;
    wl_out_let_go(cs, -1.0, -1.0);
    wl_out_forget(cs);
}
static const struct wl_data_source_listener wl_out_l = {
    .target = wl_clip_ds_target,
    .send = wl_out_send,
    .cancelled = wl_out_cancelled,
    .dnd_drop_performed = wl_out_dropped,
    .dnd_finished = wl_out_finished,
    .action = wl_clip_ds_action,
};

// The drag is over the app's own window, which shows its own card there.
static void wl_out_inside(WlClipState *cs, bool inside) {
    if (cs->out.inside == inside) return;
    cs->out.inside = inside;
    wl_out_icon(cs, !inside);
    uint32_t act = inside ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    wl_data_offer_accept(cs->drag.offer, cs->drag_serial, !inside ? NULL : cs->out.data && cs->out.data->own ? cs->own_type : WL_CLIP_FILES);
    wl_data_offer_set_actions(cs->drag.offer, act, act);
}

static void wl_out_enter(WlClipState *cs, const struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
    cs->out.over = sf == cs->owner->wl_surf;
    wl_out_at(cs, x, y);
}

static void wl_out_at(WlClipState *cs, wl_fixed_t x, wl_fixed_t y) {
    if (!cs->out.over) return;
    double us = (double)ui_scale_of(cs->owner);
    cs->drag_x = wl_fixed_to_double(x) / us;
    cs->drag_y = wl_fixed_to_double(y) / us;
    // KWin counts the shadow as the window.
    wl_out_inside(cs, cs->drag_x >= 0.0 && cs->drag_y >= 0.0 && cs->drag_x < (double)cs->owner->w_pt && cs->drag_y < (double)cs->owner->h_pt);
    push_point(cs->owner, EV_MOVE, 0u, cs->drag_x, cs->drag_y);
}

static void wl_out_leave(WlClipState *cs) {
    if (cs->out.inside) {
        cs->out.inside = false;
        wl_out_icon(cs, true);
        push_point(cs->owner, EV_MOVE, 0u, -1.0, -1.0);
    }
    wl_data_offer_destroy(cs->drag.offer);
    memset(&cs->drag, 0, sizeof(cs->drag));
}

static void wl_out_drop(WlClipState *cs) {
    if (!cs->out.inside) { wl_out_leave(cs); return; }
    // Without an action agreed on, finishing is an error.
    if (cs->drag_action != 0u) wl_data_offer_finish(cs->drag.offer);
    wl_data_offer_destroy(cs->drag.offer);
    memset(&cs->drag, 0, sizeof(cs->drag));
    wl_out_let_go(cs, cs->drag_x, cs->drag_y);
}

// A release that comes the usual way: the desktop did not start the drag.
static void wl_out_released(const LinuxShell *s) {
    WlClipState *cs = wl_clip_find(s);
    if (cs && cs->out.held) wl_out_forget(cs);
}

UI_LINUX_INTERNAL uint64_t wayland_drag_start(LinuxShell *s, const DragOffer *offer) {
    WlClipState *cs = wl_clip_find(s);
    // Before version 3 a drag has no actions, and could be taken for a move.
    if (!cs || !cs->dev || cs->mgr_ver < 3u || cs->out.held || !s->wl_surf || !s->wl_ptr || (offer->own && !cs->own_type[0])) return 0u;
    DragData *data = drag_data_make(offer);
    if (!data) return 0u;
    struct wl_data_source *src = wl_data_device_manager_create_data_source(cs->mgr);
    if (!src) { drag_data_drop(data); return 0u; }
    wl_out_forget(cs);
    cs->out = (WlDragOut){ .src = src, .data = data, .held = true };
    wl_data_source_add_listener(src, &wl_out_l, cs);
    wl_data_source_offer(src, offer->own ? cs->own_type : WL_CLIP_FILES);
    if (!offer->own) {
        wl_data_source_offer(src, "text/plain;charset=utf-8");
        wl_data_source_offer(src, "text/plain");
    }
    wl_data_source_set_actions(src, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    (void)wl_card_make(s, cs, offer, DRAG_CARD_X, DRAG_CARD_Y, drag_card, &cs->out.card);
    wl_data_device_start_drag(cs->dev, src, s->wl_surf, cs->out.card.surf, s->press_serial);
    wl_out_icon(cs, true);
    // The desktop keeps the release.
    s->ptr_buttons = 0u;
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) { shell_die(s); return 0u; }
    return 1u;
}

UI_LINUX_INTERNAL void wayland_drag_end(LinuxShell *s) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs || !cs->out.held) return;
    wl_out_forget(cs);
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
}

static void wl_chip_drop(WlClipState *cs) {
    if (cs->chip_sub) wl_subsurface_destroy(cs->chip_sub);
    cs->chip_sub = NULL;
    cs->chip_shown = false;
    wl_card_drop(&cs->chip);
}

// While a button is down the window hears of the pointer everywhere, and a subsurface may lie outside its window. So a drag
// that no other program is told of needs nothing more from the desktop than this card.
UI_LINUX_INTERNAL uint64_t wayland_card_show(LinuxShell *s, const DragOffer *look) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs) return 0u;
    wl_chip_drop(cs);
    if (look->label_len == 0u || !s->wl_surf || !s->frame || !s->frame->sub || !wl_card_make(s, cs, look, 0.0f, 0.0f, drag_chip, &cs->chip)) return 0u;
    cs->chip_sub = wl_subcompositor_get_subsurface(s->frame->sub, cs->chip.surf, s->wl_surf);
    struct wl_region *none = wl_compositor_create_region(s->wl_comp);
    if (none) {
        wl_surface_set_input_region(cs->chip.surf, none);
        wl_region_destroy(none);
    }
    return 1u;
}

// Puts its middle there. It moves with the window's next commit.
UI_LINUX_INTERNAL void wayland_card_place(LinuxShell *s, float x, float y) {
    WlClipState *cs = wl_clip_find(s);
    if (!cs || !cs->chip_sub) return;
    float us = ui_scale_of(s);
    wl_subsurface_set_position(cs->chip_sub, (int32_t)lroundf(x * us) - cs->chip.w / 2, (int32_t)lroundf(y * us) - cs->chip.h / 2);
    if (!cs->chip_shown) wl_card_show(&cs->chip, true);
    cs->chip_shown = true;
    // As in sync_wayland_min_size.
    if (!s->wl_scale_pending) wl_surface_commit(s->wl_surf);
    if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) shell_die(s);
}
