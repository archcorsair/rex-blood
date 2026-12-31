// Blur behind a see-through window, by ext-background-effect-v1 or, where there is only that, KDE's own protocol. Included by
// wayland_linux.c.
#pragma once

struct UiBlur {
    struct ext_background_effect_manager_v1 *mgr;
    struct ext_background_effect_surface_v1 *ext;
    bool             ext_can; // the desktop's blur may be off
    struct wl_proxy *kde_mgr, *kde; // org_kde_kwin_blur_manager and org_kde_kwin_blur
    uint32_t         kde_name;
};

// The two interfaces of KDE's protocol, version 1. Requests of the manager: create(new blur, surface), unset(surface). Of a blur:
// commit, set_region(region or nothing), release.
static const struct wl_interface kde_blur_interface;
static const struct wl_interface *kde_blur_types[] = { &kde_blur_interface, &wl_surface_interface, &wl_region_interface };
static const struct wl_message kde_blur_mgr_requests[] = { { "create", "no", kde_blur_types }, { "unset", "o", kde_blur_types + 1 } };
static const struct wl_interface kde_blur_mgr_interface = { "org_kde_kwin_blur_manager", 1, 2, kde_blur_mgr_requests, 0, NULL };
static const struct wl_message kde_blur_requests[] = { { "commit", "", kde_blur_types }, { "set_region", "?o", kde_blur_types + 2 }, { "release", "", kde_blur_types } };
static const struct wl_interface kde_blur_interface = { "org_kde_kwin_blur", 1, 3, kde_blur_requests, 0, NULL };

static void blur_capabilities(void *d, struct ext_background_effect_manager_v1 *m, uint32_t flags) {
    (void)m;
    ((LinuxShell *)d)->blur->ext_can = (flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0u;
}
static const struct ext_background_effect_manager_v1_listener blur_l = { .capabilities = blur_capabilities };

static bool blur_bind(LinuxShell *s, struct wl_registry *reg, uint32_t name, const char *iface) {
    bool ext = strcmp(iface, ext_background_effect_manager_v1_interface.name) == 0;
    if (!ext && strcmp(iface, kde_blur_mgr_interface.name) != 0) return false;
    if (!s->blur && !(s->blur = calloc(1, sizeof(*s->blur)))) return true;
    if (ext && !s->blur->mgr) {
        s->blur->mgr = wl_registry_bind(reg, name, &ext_background_effect_manager_v1_interface, 1);
        if (s->blur->mgr) ext_background_effect_manager_v1_add_listener(s->blur->mgr, &blur_l, s);
    } else if (!ext && !s->blur->kde_mgr) {
        s->blur->kde_mgr = wl_registry_bind(reg, name, &kde_blur_mgr_interface, 1);
        s->blur->kde_name = name;
    }
    // KWin's comes and goes with its blur. The next frame asks for it again.
    s->dressed_w = 0u;
    return true;
}

static void blur_drop_kde(struct UiBlur *b) {
    if (b->kde) (void)wl_proxy_marshal_flags(b->kde, 2u, NULL, 1u, WL_MARSHAL_FLAG_DESTROY);
    b->kde = NULL;
}

static void blur_forget(LinuxShell *s, uint32_t name) {
    struct UiBlur *b = s->blur;
    if (!b || !b->kde_mgr || b->kde_name != name) return;
    blur_drop_kde(b);
    wl_proxy_destroy(b->kde_mgr);
    b->kde_mgr = NULL;
}

static void blur_release(LinuxShell *s) {
    struct UiBlur *b = s->blur;
    if (!b) return;
    blur_forget(s, b->kde_name);
    if (b->ext) ext_background_effect_surface_v1_destroy(b->ext);
    if (b->mgr) ext_background_effect_manager_v1_destroy(b->mgr);
    free(b);
    s->blur = NULL;
}

static bool blur_can(const LinuxShell *s) { return s->blur && (s->blur->mgr ? s->blur->ext_can : s->blur->kde_mgr != NULL); }

// What the window covers, its round corners left out row by row.
static struct wl_region *blur_region(const LinuxShell *s, int32_t w, int32_t h, bool cut) {
    struct wl_region *out = wl_compositor_create_region(s->wl_comp);
    if (!out) return NULL;
    float us = ui_scale_of(s), r = (cut ? s->corner_pt : s->shape.radius) * us;
    int32_t x = (int32_t)lroundf((float)s->shape.x * us), y = (int32_t)lroundf((float)s->shape.y * us);
    uint32_t round = cut ? 15u : s->shape.round;
    wl_region_add(out, x, y, w, h);
    for (int32_t i = 0; round != 0u && (float)i < r; i++) {
        float up = r - (float)i - 0.5f;
        int32_t in = (int32_t)ceilf(r - sqrtf(r * r - up * up));
        if (in <= 0) continue;
        if (round & 1u) wl_region_subtract(out, x, y + i, in, 1);
        if (round & 2u) wl_region_subtract(out, x + w - in, y + i, in, 1);
        if (round & 4u) wl_region_subtract(out, x + w - in, y + h - 1 - i, in, 1);
        if (round & 8u) wl_region_subtract(out, x, y + h - 1 - i, in, 1);
    }
    return out;
}

// Blurs what is behind a window of w by h, or no longer. The window's next commit shows it.
static void blur_place(LinuxShell *s, uint32_t w, uint32_t h, bool cut) {
    struct UiBlur *b = s->blur;
    if (!b) return;
    bool on = s->wants_blur && s->see_through > 0.0f;
    struct wl_region *shape = on ? blur_region(s, (int32_t)w, (int32_t)h, cut) : NULL;
    if (on && !shape) return;
    if (b->mgr) {
        if (on && !b->ext) b->ext = ext_background_effect_manager_v1_get_background_effect(b->mgr, s->wl_surf);
        if (b->ext) ext_background_effect_surface_v1_set_blur_region(b->ext, shape);
    } else if (b->kde_mgr) {
        // A blur is used up once it is committed: a new shape takes a new one.
        if (!on && b->kde) (void)wl_proxy_marshal_flags(b->kde_mgr, 1u, NULL, 1u, 0u, s->wl_surf);
        blur_drop_kde(b);
        if (on) b->kde = wl_proxy_marshal_flags(b->kde_mgr, 0u, &kde_blur_interface, 1u, 0u, NULL, s->wl_surf);
        if (b->kde) {
            (void)wl_proxy_marshal_flags(b->kde, 1u, NULL, 1u, 0u, shape);
            (void)wl_proxy_marshal_flags(b->kde, 0u, NULL, 1u, 0u);
        }
    }
    if (shape) wl_region_destroy(shape);
}
