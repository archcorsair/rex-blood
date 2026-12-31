// What the app lets be dragged out of its window: the data for other programs, and the card with its name at the
// pointer. The backends do the rest in drag_out_wayland.h and drag_out_x11.h.
#pragma once

// Other programs may ask late, twice or during the next drag, so whoever sends the data keeps it.
typedef struct DragData {
    atomic_uint refs;
    size_t      files, text; // the lengths of the list of addresses and of the text after it
    bool        own;         // instead of a list, there is something only this app's windows take
    uint8_t     bytes[];
} DragData;

#define DRAG_DATA_MAX (4u * 1024u * 1024u)
#define DRAG_LABEL_MAX 256u
#define DRAG_NOTE_MAX 64u

static DragData *drag_data_make(const DragOffer *o) {
    if (!o->files || !o->text || o->files_len == 0u || (o->text_len == 0u) != o->own || o->files_len > DRAG_DATA_MAX || o->text_len > DRAG_DATA_MAX) return NULL;
    DragData *d = malloc(sizeof(*d) + (size_t)o->files_len + (size_t)o->text_len);
    if (!d) return NULL;
    atomic_init(&d->refs, 1u);
    d->files = (size_t)o->files_len;
    d->text = (size_t)o->text_len;
    d->own = o->own;
    memcpy(d->bytes, o->files, d->files);
    memcpy(d->bytes + d->files, o->text, d->text);
    return d;
}

static void drag_data_drop(DragData *d) {
    if (d && atomic_fetch_sub(&d->refs, 1u) == 1u) free(d);
}

// The type of what only windows of this app take. False when the app has no ID.
#define DRAG_OWN_CAP 300u
static bool drag_own_type(const LinuxShell *s, char out[DRAG_OWN_CAP]) {
    return s->app_id[0] && snprintf(out, DRAG_OWN_CAP, "application/x-%s.drag", s->app_id) > 0;
}

// Where the card is from the pointer, and the longest text on it, in points.
#define DRAG_CARD_X 12.0f
#define DRAG_CARD_Y 14.0f
#define DRAG_CARD_TEXT 260.0f

// A card's height and corners, and the room beside its text and between its two parts.
typedef struct { float h, radius, pad, gap; } DragShape;
static const DragShape drag_card = { 32.0f, 10.0f, 12.0f, 0.0f }, drag_square = { 32.0f, 0.0f, 12.0f, 6.0f }, drag_chip = { 34.0f, 17.0f, 14.0f, 6.0f };

typedef struct { uint32_t *px, w, h; } DragCard; // premultiplied ARGB

static float drag_mix(float under, uint32_t over, uint32_t shift, float a) {
    return under + ((float)((over >> shift) & 255u) - under) * a;
}

static float drag_text_end(float end, const GlyphInst *g, uint32_t n) {
    for (uint32_t i = 0u; i < n; i++) end = fmaxf(end, g[i].pos[0] + (float)g[i].size[0]);
    return end;
}

// Draws the card, its corner `left` and `top` points into the picture. The picture is a whole number of units large,
// with `per` pixels each. The caller frees it.
static bool drag_card_draw(const LinuxShell *s, const DragOffer *o, float left, float top, DragShape shape, float per, DragCard *out) {
    UiText *t = ui_gpu_text(s->gpu);
    float k = effective_scale(s);
    if (!t || !o->label || o->label_len == 0u || o->label_len > DRAG_LABEL_MAX || o->note_len > DRAG_NOTE_MAX || !(k > 0.0f) || !(per > 0.0f)) return false;
    TextRun run = {
        .rect = { left + shape.pad, top, DRAG_CARD_TEXT, shape.h }, .byte_len = (uint32_t)o->label_len,
        .size_milli = 13u * 16u, .face = (uint8_t)o->face, .align = UI_RUN_TRIM_CAP, .rgba = { 255u, 255u, 255u, 255u },
    };
    static _Thread_local GlyphInst glyphs[DRAG_LABEL_MAX + DRAG_NOTE_MAX + 8u];
    ClipRect clips[2];
    uint32_t clip_n = 0u;
    uint32_t n = ui_text_shape(t, &run, 1u, o->label, o->label_len, false, glyphs, 0u, DRAG_LABEL_MAX + 8u, clips, &clip_n, 2u, 0u);
    float end = drag_text_end((left + shape.pad) * k, glyphs, n);
    uint32_t named = n;
    if (o->note && o->note_len > 0u) {
        run.rect[0] = end / k + shape.gap;
        run.byte_len = (uint32_t)o->note_len;
        run.face = 0u;
        n += ui_text_shape(t, &run, 1u, o->note, o->note_len, false, glyphs + named, 0u, DRAG_NOTE_MAX, clips, &clip_n, 2u, 0u);
        end = drag_text_end(end, glyphs + named, n - named);
    }
    const uint8_t *atlas = ui_text_atlas(t);
    float w = end / k - left + shape.pad;
    out->w = (uint32_t)lroundf(ceilf((left + w) * k / per) * per);
    out->h = (uint32_t)lroundf(ceilf((top + shape.h) * k / per) * per);
    if (out->w == 0u || out->h == 0u || out->w > 4096u || out->h > 4096u) return false;
    out->px = malloc((size_t)out->w * out->h * 4u);
    if (!out->px) return false;
    for (uint32_t y = 0u; y < out->h; y++) {
        for (uint32_t x = 0u; x < out->w; x++) {
            float qx = fabsf(((float)x + 0.5f) / k - left - w * 0.5f) - w * 0.5f + shape.radius;
            float qy = fabsf(((float)y + 0.5f) / k - top - shape.h * 0.5f) - shape.h * 0.5f + shape.radius;
            float cx = fmaxf(qx, 0.0f), cy = fmaxf(qy, 0.0f);
            float d = (sqrtf(cx * cx + cy * cy) + fminf(fmaxf(qx, qy), 0.0f) - shape.radius) * k;
            float cover = fminf(fmaxf(0.5f - d, 0.0f), 1.0f), inside = fminf(fmaxf(0.5f - d - k, 0.0f), 1.0f), ink = 0.0f, faint = 0.0f;
            for (uint32_t i = 0u; atlas && inside > 0.0f && i < n; i++) {
                const GlyphInst *g = &glyphs[i];
                int32_t gx = (int32_t)x - (int32_t)lroundf(g->pos[0]), gy = (int32_t)y - (int32_t)lroundf(g->pos[1]);
                if ((g->clip_ix & UI_GLYPH_COLOR) == UI_GLYPH_COLOR || gx < 0 || gy < 0 || gx >= (int32_t)g->size[0] || gy >= (int32_t)g->size[1]) continue;
                uint32_t ax = (uint32_t)lroundf((float)g->uv_pos[0] * UI_ATLAS_DIM) + (uint32_t)gx, ay = (uint32_t)lroundf((float)g->uv_pos[1] * UI_ATLAS_DIM) + (uint32_t)gy;
                if (ax < UI_ATLAS_DIM && ay < UI_ATLAS_DIM) *(i < named ? &ink : &faint) = fmaxf(i < named ? ink : faint, (float)atlas[ay * UI_ATLAS_DIM + ax] / 255.0f);
            }
            uint32_t argb = (uint32_t)lroundf(cover * 255.0f) << 24;
            for (uint32_t shift = 0u; shift < 24u; shift += 8u) {
                float c = drag_mix(drag_mix(drag_mix((float)((o->edge >> shift) & 255u), o->paper, shift, inside), o->ink, shift, ink), o->faint, shift, faint);
                argb |= (uint32_t)lroundf(c * cover) << shift;
            }
            out->px[y * out->w + x] = argb;
        }
    }
    return true;
}
