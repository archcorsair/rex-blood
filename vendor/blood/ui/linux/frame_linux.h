// What a window without a title bar from the desktop has around it: a shadow, which also carries the
// border to resize the window by, and the bookkeeping for round corners. Included by wayland_linux.c.
//
// The shadow is eight subsurfaces below the window, corners and sides of one image that is drawn once.
// The window's own surface keeps its size and its coordinates, and a resize only moves and stretches
// the eight. They are synchronized, so they change with the frame that has the new size.
#pragma once

enum {
    SHADOW_OUT = 56,  // how far it reaches past the window, in surface units like all of these
    SHADOW_IN = 48,   // from here inward along a side it no longer changes
    SHADOW_TILE = SHADOW_OUT + SHADOW_IN,
    SHADOW_UNDER = 2, // of a side lies below the window, so that rounding leaves no gap
    SHADOW_RES = 2,   // pixels a unit
    SHADOW_PX = (2 * SHADOW_TILE + 1) * SHADOW_RES,
    FRAME_GRIP = 10,   // how far outside the window its edges can be grabbed
    FRAME_CORNER = 20, // and how far along a side the corner goes
};

struct UiFrame {
    struct wl_subcompositor *sub;
    struct wl_shm           *shm;
    struct wl_buffer        *image, *old; // the one before stays until the desktop has the new one for sure
    float    radius;
    bool     hollow; // the image has nothing under the window
    struct { struct wl_surface *surf; struct wl_subsurface *sub; struct wp_viewport *vp; } side[8];
    bool     shown, failed;
    uint32_t w, h;
    int      under; // which of the eight the pointer is on
    // A button was pressed in the window and is still down, so the window hears of the pointer there too.
    bool     held;
    int32_t  off_x, off_y; // where that one's corner is
};

// How dark the shadow is at a point outside a window whose top left corner is the origin, `r` its corner
// radius: a wide one below the window and a thin one that draws its edge.
static float shadow_at(float x, float y, float w, float h, float r) {
    static const struct { float down, sigma, dark; } parts[2] = { { 8.0f, 14.0f, 0.42f }, { 1.0f, 1.5f, 0.28f } };
    float clear = 1.0f;
    for (int i = 0; i < 2; i++) {
        // Blur wears a corner off; past SHADOW_IN there must be nothing left of one.
        float round = fminf(r + 1.6f * parts[i].sigma, (float)SHADOW_IN - parts[i].down);
        float qx = fabsf(x - w * 0.5f) - w * 0.5f + round, qy = fabsf(y - parts[i].down - h * 0.5f) - h * 0.5f + round;
        float cx = fmaxf(qx, 0.0f), cy = fmaxf(qy, 0.0f);
        float d = sqrtf(cx * cx + cy * cy) + fminf(fmaxf(qx, qy), 0.0f) - round; // hypotf needs glibc 2.35
        clear *= 1.0f - parts[i].dark * 0.5f * erfcf(d / (parts[i].sigma * 1.41421356f));
    }
    // It ends in nothing at the image's edge.
    float out = fmaxf(fmaxf(-x, x - w), fmaxf(-y, y - h));
    return (1.0f - clear) * fminf(fmaxf(((float)SHADOW_OUT - out) / 12.0f, 0.0f), 1.0f);
}

// A picture for the desktop, and its pixels to fill and unmap.
static struct wl_buffer *shm_image(struct wl_shm *shm, uint32_t w, uint32_t h, uint32_t **px) {
    size_t size = (size_t)w * h * 4u;
    char name[64];
    (void)snprintf(name, sizeof(name), "/ui-shadow-%ld-%llx", (long)getpid(), (unsigned long long)mono_ns());
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return NULL;
    (void)shm_unlink(name);
    struct wl_buffer *out = NULL;
    *px = ftruncate(fd, (off_t)size) == 0 ? mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (*px != MAP_FAILED) {
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
        if (pool) {
            out = wl_shm_pool_create_buffer(pool, 0, (int32_t)w, (int32_t)h, (int32_t)w * 4, WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
        }
        if (!out) munmap(*px, size);
    }
    close(fd);
    return out;
}

// How much of a point a window at the origin covers, by the distance to its edge.
static float window_at(float x, float y, float w, float h, float r) {
    float qx = fabsf(x - w * 0.5f) - w * 0.5f + r, qy = fabsf(y - h * 0.5f) - h * 0.5f + r;
    float cx = fmaxf(qx, 0.0f), cy = fmaxf(qy, 0.0f);
    return fminf(fmaxf(0.5f - (sqrtf(cx * cx + cy * cy) + fminf(fmaxf(qx, qy), 0.0f) - r) * SHADOW_RES, 0.0f), 1.0f);
}

// `hollow` leaves out what lies under the window, which would show through one that is see-through.
static struct wl_buffer *shadow_draw(struct wl_shm *shm, float radius, bool hollow) {
    uint32_t *px = NULL;
    struct wl_buffer *out = shm_image(shm, SHADOW_PX, SHADOW_PX, &px);
    if (!out) return NULL;
    const float win = 2.0f * SHADOW_IN + 1.0f;
    for (int y = 0; y < SHADOW_PX; y++) {
        for (int x = 0; x < SHADOW_PX; x++) {
            float at_x = ((float)x + 0.5f) / SHADOW_RES - SHADOW_OUT, at_y = ((float)y + 0.5f) / SHADOW_RES - SHADOW_OUT;
            float a = shadow_at(at_x, at_y, win, win, radius);
            if (hollow) a *= 1.0f - window_at(at_x, at_y, win, win, radius);
            px[y * SHADOW_PX + x] = (uint32_t)lroundf(a * 255.0f) << 24;
        }
    }
    munmap(px, (size_t)SHADOW_PX * SHADOW_PX * 4u);
    return out;
}

typedef struct { int32_t x, y, w, h; } FrameRect;
static FrameRect frame_meet(FrameRect a, FrameRect b) {
    int32_t x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int32_t r = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, e = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return (FrameRect){ x, y, r > x ? r - x : 0, e > y ? e - y : 0 };
}

// Where one of the eight goes around a window of w by h, and which part of the image it shows.
static void shadow_side(int i, int32_t w, int32_t h, FrameRect *at, FrameRect *from) {
    static const int8_t sides[8][2] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 0, 1 }, { 2, 1 }, { 0, 2 }, { 1, 2 }, { 2, 2 } };
    int32_t *pos[2] = { &at->x, &at->y }, *len[2] = { &at->w, &at->h };
    int32_t *src[2] = { &from->x, &from->y }, *got[2] = { &from->w, &from->h };
    const int32_t full[2] = { w, h };
    for (int k = 0; k < 2; k++) {
        int32_t deep = sides[i][1 - k] == 1 ? SHADOW_OUT + SHADOW_UNDER : SHADOW_TILE;
        switch (sides[i][k]) {
            case 0: *pos[k] = -SHADOW_OUT; *len[k] = *got[k] = deep; *src[k] = 0; break;
            case 1: *pos[k] = SHADOW_IN; *len[k] = full[k] - 2 * SHADOW_IN; *src[k] = SHADOW_TILE; *got[k] = 1; break;
            default: *pos[k] = full[k] + SHADOW_OUT - deep; *len[k] = *got[k] = deep; *src[k] = 2 * SHADOW_TILE + 1 - deep; break;
        }
    }
}

static bool frame_bind(LinuxShell *s, struct wl_registry *reg, uint32_t name, const char *iface) {
    bool sub = strcmp(iface, wl_subcompositor_interface.name) == 0;
    if (!sub && strcmp(iface, wl_shm_interface.name) != 0) return false;
    if (!s->frame && !(s->frame = calloc(1, sizeof(*s->frame)))) return true;
    if (sub && !s->frame->sub) s->frame->sub = wl_registry_bind(reg, name, &wl_subcompositor_interface, 1);
    else if (!sub && !s->frame->shm) s->frame->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    return true;
}

static bool frame_make(LinuxShell *s, struct UiFrame *f) {
    if (f->failed) return false;
    float radius = s->corner_pt * ui_scale_of(s);
    bool hollow = s->see_through > 0.0f;
    if (f->image && f->radius == radius && f->hollow == hollow) return true;
    if (f->image) {
        struct wl_buffer *next = shadow_draw(f->shm, radius, hollow);
        f->radius = radius;
        f->hollow = hollow;
        if (!next) return true;
        if (f->old) wl_buffer_destroy(f->old);
        f->old = f->image;
        f->image = next;
        f->shown = false; // so that the eight get it
        return true;
    }
    f->failed = true;
    f->radius = radius;
    f->hollow = hollow;
    if (!f->sub || !f->shm || !s->vp_mgr || !(f->image = shadow_draw(f->shm, radius, hollow))) return false;
    for (int i = 0; i < 8; i++) {
        if (!(f->side[i].surf = wl_compositor_create_surface(s->wl_comp))) return false;
        f->side[i].vp = wp_viewporter_get_viewport(s->vp_mgr, f->side[i].surf);
        f->side[i].sub = wl_subcompositor_get_subsurface(f->sub, f->side[i].surf, s->wl_surf);
        if (!f->side[i].vp || !f->side[i].sub) return false;
        wl_subsurface_place_below(f->side[i].sub, s->wl_surf);
    }
    f->failed = false;
    return true;
}

// Puts the shadow around a window of w by h, or takes it away. The window's next commit shows it.
static void frame_place(LinuxShell *s, bool show, uint32_t w, uint32_t h) {
    struct UiFrame *f = s->frame;
    show = show && w >= 2u * SHADOW_IN && h >= 2u * SHADOW_IN && frame_make(s, f);
    if (show == f->shown && (!show || (w == f->w && h == f->h))) return;
    for (int i = 0; i < 8; i++) {
        struct wl_surface *surf = f->side[i].surf;
        if (!surf) continue;
        if (show) {
            FrameRect at, from;
            shadow_side(i, (int32_t)w, (int32_t)h, &at, &from);
            // A side of no length, on a window as small as this gets, still needs a size.
            wl_subsurface_set_position(f->side[i].sub, at.x, at.y);
            wp_viewport_set_destination(f->side[i].vp, at.w > 0 ? at.w : 1, at.h > 0 ? at.h : 1);
            FrameRect grip = frame_meet(at, (FrameRect){ -FRAME_GRIP, -FRAME_GRIP, (int32_t)w + 2 * FRAME_GRIP, (int32_t)h + 2 * FRAME_GRIP });
            struct wl_region *input = wl_compositor_create_region(s->wl_comp);
            if (input) {
                wl_region_add(input, grip.x - at.x, grip.y - at.y, grip.w, grip.h);
                wl_surface_set_input_region(surf, input);
                wl_region_destroy(input);
            }
            if (!f->shown) {
                wp_viewport_set_source(f->side[i].vp, wl_fixed_from_int(from.x * SHADOW_RES), wl_fixed_from_int(from.y * SHADOW_RES),
                                       wl_fixed_from_int(from.w * SHADOW_RES), wl_fixed_from_int(from.h * SHADOW_RES));
                wl_surface_attach(surf, f->image, 0, 0);
                wl_surface_damage(surf, 0, 0, INT32_MAX, INT32_MAX);
            }
        } else {
            wl_surface_attach(surf, NULL, 0, 0);
        }
        wl_surface_commit(surf);
    }
    f->shown = show;
    f->w = w;
    f->h = h;
}

static bool frame_owns(const LinuxShell *s, const struct wl_surface *surf, int *out) {
    for (int i = 0; s->frame && surf && i < 8; i++) {
        if (s->frame->side[i].surf == surf) { *out = i; return true; }
    }
    return false;
}

// The xdg_toplevel resize edge to pull at a point outside the window.
static uint32_t frame_edge(double x, double y, double w, double h) {
    bool top = y < 0.0, bottom = y >= h, left = x < 0.0, right = x >= w;
    if (top || bottom) {
        left = x < FRAME_CORNER;
        right = !left && x >= w - FRAME_CORNER;
    } else if (left || right) {
        top = y < FRAME_CORNER;
        bottom = !top && y >= h - FRAME_CORNER;
    }
    uint32_t edge = (top ? 1u : bottom ? 2u : 0u) | (left ? 4u : right ? 8u : 0u);
    return edge ? edge : 8u; // a compositor that rounds: over the shadow there is always an edge
}

static void frame_release(LinuxShell *s) {
    struct UiFrame *f = s->frame;
    if (!f) return;
    for (int i = 0; i < 8; i++) {
        if (f->side[i].vp) wp_viewport_destroy(f->side[i].vp);
        if (f->side[i].sub) wl_subsurface_destroy(f->side[i].sub);
        if (f->side[i].surf) wl_surface_destroy(f->side[i].surf);
    }
    if (f->image) wl_buffer_destroy(f->image);
    if (f->old) wl_buffer_destroy(f->old);
    if (f->sub) wl_subcompositor_destroy(f->sub);
    if (f->shm) wl_shm_destroy(f->shm);
    free(f);
    s->frame = NULL;
    s->frame_edge = 0u;
}
