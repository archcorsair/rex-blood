// Fonts for text_linux.c, which draws, and wgpu_linux.c, which measures: which file a face spec
// names, which font fills in for a character a face lacks, and how a run is shaped. Header-only, so
// that wgpu_linux.c need not link text_linux.c; both must agree to the pixel.
#ifndef BLOOD_UI_FONTS_LINUX_H
#define BLOOD_UI_FONTS_LINUX_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <hb.h>
#include "../ui_ime.h"

#define UI_FONT_PATH_CAP 1024u

// A font file and the face inside it. The high half of index is a variable font's named instance.
typedef struct {
    char     path[UI_FONT_PATH_CAP];
    uint64_t path_hash;
    int      face_ix;
    bool     set;
} UiFontFile;

static inline uint64_t ui_font_hash(const char *s) {
    uint64_t h = 14695981039346656037uLL;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211uLL;
    return h == 0uLL ? 1uLL : h;
}

static inline bool ui_font_set_file(UiFontFile *out, const char *path, int index) {
    int n = snprintf(out->path, sizeof(out->path), "%s", path);
    if (n <= 0 || (size_t)n >= sizeof(out->path)) { out->set = false; return false; }
    out->path_hash = ui_font_hash(out->path);
    // Fontconfig marks a whole variable font with instance 0x8000, which FreeType reads as a
    // negative index and refuses: that is the font at its default instance.
    out->face_ix = index < 0 ? (index & 0xFFFF) : index;
    out->set = true;
    return true;
}

static inline bool ui_font_same(const UiFontFile *a, const char *path, uint64_t path_hash, int face_ix) {
    return a->face_ix == face_ix && a->path_hash == path_hash && strcmp(a->path, path) == 0;
}

// Opens the face a spec with a slash names, which is a font file. "#3" after it is the face in the
// file, as Fontconfig counts them. It counts only when FreeType opens it.
static inline bool ui_font_open_file(FT_Library ft, const char *name, UiFontFile *out) {
    char path[UI_FONT_PATH_CAP];
    int n = snprintf(path, sizeof(path), "%s", name);
    if (n <= 0 || (size_t)n >= sizeof(path)) return false;
    FT_Face probe = NULL;
    int index = 0;
    char *mark = strrchr(path, '#');
    if (FT_New_Face(ft, path, 0, &probe) != 0) {
        if (!mark) return false;
        // Without sscanf or strtol, which need a newer glibc than the app does.
        for (const char *c = mark + 1; *c; c++) {
            if (*c < '0' || *c > '9' || index > 0x7FFFFFF) return false;
            index = index * 10 + (*c - '0');
        }
        *mark = 0;
        if (FT_New_Face(ft, path, index, &probe) != 0) return false;
    }
    FT_Done_Face(probe);
    return ui_font_set_file(out, path, index);
}

// ---- A face spec's file

static inline bool ui_fc_names(FcPattern *m, const char *object, const char *want) {
    FcChar8 *got = NULL;
    for (int i = 0; FcPatternGetString(m, object, i, &got) == FcResultMatch; i++) {
        if (got && strcasecmp((const char *)got, want) == 0) return true;
    }
    return false;
}

static inline bool ui_fc_is_generic(const char *name) {
    static const char *const k_generic[] = { "monospace", "sans-serif", "serif", "system-ui" };
    for (size_t i = 0; i < sizeof(k_generic) / sizeof(k_generic[0]); i++) {
        if (strcasecmp(name, k_generic[i]) == 0) return true;
    }
    return false;
}

// Whether Fontconfig answered an upright face, or one it means to slant itself, which this does not do.
static inline bool ui_fc_is_upright(FcPattern *m) {
    int slant = FC_SLANT_ROMAN;
    FcMatrix *mx = NULL;
    if (FcPatternGetInteger(m, FC_SLANT, 0, &slant) != FcResultMatch || slant == FC_SLANT_ROMAN) return true;
    return FcPatternGetMatrix(m, FC_MATRIX, 0, &mx) == FcResultMatch && mx && mx->xy != 0.0;
}

// The file for the pattern 'pat', which this consumes. Fontconfig always answers something, so with
// 'want' only a font that has that name in 'object' counts.
static inline bool ui_fc_match(FcPattern *pat, const char *object, const char *want, bool slanted, UiFontFile *out) {
    if (!pat) return false;
    FcDefaultSubstitute(pat);
    FcResult res = FcResultNoMatch;
    FcPattern *m = FcFontMatch(NULL, pat, &res);
    FcChar8 *file = NULL;
    int index = 0;
    bool ok = m != NULL && FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch && file != NULL &&
              (!want || ui_fc_names(m, object, want)) && !(slanted && ui_fc_is_upright(m));
    if (ok) {
        if (FcPatternGetInteger(m, FC_INDEX, 0, &index) != FcResultMatch) index = 0;
        ok = ui_font_set_file(out, (const char *)file, index);
    }
    if (m) FcPatternDestroy(m);
    FcPatternDestroy(pat);
    return ok;
}

// The font for a family at 'weight', or whatever Fontconfig puts in its place unless 'exact'.
static inline bool ui_fc_find_family(const char *name, int weight, bool exact, UiFontFile *out) {
    FcPattern *pat = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, (const FcChar8 *)name,
                                    FC_WEIGHT, FcTypeInteger, weight, (char *)NULL);
    if (pat) FcConfigSubstitute(NULL, pat, FcMatchPattern);
    return ui_fc_match(pat, FC_FAMILY, exact ? name : NULL, false, out);
}

// The font a face spec names: a generic family (whatever the desktop is set to), a family, a
// PostScript name, or with a ':' a Fontconfig pattern such as "JetBrains Mono:italic", whose family
// follows the same rules. A pattern that asks for a slant fails when there is no slanted face.
static inline bool ui_fc_find_spec(const char *spec, int weight, UiFontFile *out) {
    out->set = false;
    if (strchr(spec, ':') != NULL) {
        FcPattern *pat = FcNameParse((const FcChar8 *)spec);
        if (!pat) return false;
        FcChar8 *family = NULL;
        char name[UI_FONT_PATH_CAP];
        if (FcPatternGetString(pat, FC_FAMILY, 0, &family) != FcResultMatch || !family) family = (FcChar8 *)"sans-serif";
        int n = snprintf(name, sizeof(name), "%s", (const char *)family);
        if (n <= 0 || (size_t)n >= sizeof(name)) { FcPatternDestroy(pat); return false; }
        FcValue has;
        int slant = FC_SLANT_ROMAN;
        if (FcPatternGet(pat, FC_WEIGHT, 0, &has) != FcResultMatch) FcPatternAddInteger(pat, FC_WEIGHT, weight);
        bool slanted = FcPatternGetInteger(pat, FC_SLANT, 0, &slant) == FcResultMatch && slant != FC_SLANT_ROMAN;
        FcConfigSubstitute(NULL, pat, FcMatchPattern);
        return ui_fc_match(pat, FC_FAMILY, ui_fc_is_generic(name) ? NULL : name, slanted, out);
    }
    // A generic name first: some fonts carry "Monospace" as a PostScript name at one weight only.
    if (ui_fc_is_generic(spec)) return ui_fc_find_family(spec, weight, false, out);
    if (ui_fc_find_family(spec, weight, true, out)) return true;
    // Without the pattern rules, which add a default family that outranks the PostScript name.
    return ui_fc_match(FcPatternBuild(NULL, FC_POSTSCRIPT_NAME, FcTypeString, (const FcChar8 *)spec, (char *)NULL),
                       FC_POSTSCRIPT_NAME, spec, false, out);
}

// ---- A face at a size

// Sizes a face to px_q4 quarter pixels an em. A colour font holds bitmaps of a few sizes only: the
// smallest that is large enough is picked, and *zoom is what its pixels are then drawn at.
static inline bool ui_ft_set_size(FT_Face ft, uint32_t px_q4, float *zoom) {
    *zoom = 1.0f;
    if (FT_IS_SCALABLE(ft) && !(FT_HAS_COLOR(ft) && ft->num_fixed_sizes > 0)) {
        return FT_Set_Char_Size(ft, 0, (FT_F26Dot6)(px_q4 * 16u), 72, 72) == 0;
    }
    if (ft->num_fixed_sizes <= 0 || !ft->available_sizes) return false;
    float want = (float)px_q4 * 0.25f;
    int best = 0;
    for (int i = 1; i < ft->num_fixed_sizes; i++) {
        float b = (float)ft->available_sizes[best].y_ppem, c = (float)ft->available_sizes[i].y_ppem;
        if (FT_HAS_COLOR(ft) ? ((b < want * 64.0f && c > b) || (c >= want * 64.0f && c < b))
                             : fabsf(c - want * 64.0f) < fabsf(b - want * 64.0f)) best = i;
    }
    if (FT_Select_Size(ft, best) != 0) return false;
    float have = (float)ft->available_sizes[best].y_ppem / 64.0f;
    if (FT_HAS_COLOR(ft) && have > 0.0f) *zoom = want / have;
    return true;
}

// The advance every ASCII character of a fixed-width face shares, in pixels, else 0. Asked of the
// glyphs as well as the font's own flag, which some patched fonts lose.
static inline float ui_ft_cell(FT_Face ft) {
    if (!FT_IS_SCALABLE(ft)) return 0.0f;
    FT_Fixed first = 0;
    static const char k_probe[] = "Mi.1";
    for (const char *c = k_probe; *c; c++) {
        FT_UInt gid = FT_Get_Char_Index(ft, (FT_ULong)*c);
        if (gid == 0u || FT_Load_Glyph(ft, gid, FT_LOAD_NO_SCALE) != 0) return 0.0f;
        if (c == k_probe) first = ft->glyph->metrics.horiAdvance;
        else if (ft->glyph->metrics.horiAdvance != first) return 0.0f;
    }
    return (float)FT_MulFix((FT_Long)first, ft->size->metrics.x_scale) / 64.0f;
}

// ---- The installed fixed-width fonts

// Fonts that Fontconfig doesn't call fixed-width are looked into when their name says they are.
#define UI_FIXED_PROBES 64u

static inline bool ui_fc_says_fixed(const char *family) {
    static const char *const k_words[] = { "mono", "code", "term", "console", "courier" };
    for (size_t i = 0; i < sizeof(k_words) / sizeof(k_words[0]); i++) {
        for (const char *c = family; *c; c++) if (strncasecmp(c, k_words[i], strlen(k_words[i])) == 0) return true;
    }
    return false;
}

// Whether every ASCII character of the face is as wide as the next. CJK fonts with wide characters
// and fonts with added symbols are fixed-width in a terminal, and not for Fontconfig.
static inline bool ui_fc_probe_fixed(FT_Library ft, const char *file, int index) {
    FT_Face face = NULL;
    if (FT_New_Face(ft, file, index, &face) != 0) return false;
    bool fixed = FT_Set_Char_Size(face, 0, 12 * 64, 72, 72) == 0 && ui_ft_cell(face) > 0.0f;
    FT_Done_Face(face);
    return fixed;
}

// The name in 'object' in English, or the first one.
static inline const char *ui_fc_english(FcPattern *p, const char *object, const char *lang_object) {
    FcChar8 *name = NULL, *lang = NULL, *first = NULL;
    for (int i = 0; FcPatternGetString(p, object, i, &name) == FcResultMatch; i++) {
        if (i == 0) first = name;
        if (FcPatternGetString(p, lang_object, i, &lang) == FcResultMatch && strcmp((const char *)lang, "en") == 0) return (const char *)name;
    }
    return (const char *)first;
}

// Writes the family that "monospace" stands for on a line, then one for each upright face of the
// fixed-width fonts with Latin letters: family, style, weight, width and file spec, with tabs between
// them. Answers the bytes written, whole lines only.
static inline uint64_t ui_fc_fixed_fonts(FT_Library ft, char *out, uint64_t cap) {
    FcPattern *pat = FcPatternBuild(NULL, FC_SCALABLE, FcTypeBool, FcTrue, (char *)NULL);
    FcObjectSet *want = FcObjectSetBuild(FC_FAMILY, FC_FAMILYLANG, FC_STYLE, FC_STYLELANG, FC_WEIGHT, FC_WIDTH, FC_SLANT,
                                         FC_SPACING, FC_VARIABLE, FC_CHARSET, FC_FILE, FC_INDEX, (char *)NULL);
    FcFontSet *set = pat && want ? FcFontList(NULL, pat, want) : NULL;
    uint64_t at = 0;
    uint32_t probes = 0;
    FcPattern *mono = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, (const FcChar8 *)"monospace", (char *)NULL), *found = NULL;
    if (mono) {
        FcResult res = FcResultNoMatch;
        FcConfigSubstitute(NULL, mono, FcMatchPattern);
        FcDefaultSubstitute(mono);
        found = FcFontMatch(NULL, mono, &res);
        FcPatternDestroy(mono);
    }
    const char *usual = found ? ui_fc_english(found, FC_FAMILY, FC_FAMILYLANG) : NULL;
    int first = snprintf(out, (size_t)cap, "%s\n", usual ? usual : "");
    if (first > 0 && (uint64_t)first < cap) at = (uint64_t)first;
    if (found) FcPatternDestroy(found);
    for (int i = 0; set && i < set->nfont; i++) {
        FcPattern *p = set->fonts[i];
        int spacing = FC_PROPORTIONAL, slant = FC_SLANT_ROMAN, weight = FC_WEIGHT_REGULAR, width = FC_WIDTH_NORMAL, index = 0;
        FcBool variable = FcFalse;
        FcCharSet *cs = NULL;
        FcChar8 *file = NULL;
        // A variable font is listed as a whole too, besides its styles.
        if (FcPatternGetBool(p, FC_VARIABLE, 0, &variable) == FcResultMatch && variable == FcTrue) continue;
        if (FcPatternGetInteger(p, FC_SLANT, 0, &slant) == FcResultMatch && slant != FC_SLANT_ROMAN) continue;
        if (FcPatternGetCharSet(p, FC_CHARSET, 0, &cs) != FcResultMatch || !FcCharSetHasChar(cs, 'M') || !FcCharSetHasChar(cs, 'i')) continue;
        if (FcPatternGetString(p, FC_FILE, 0, &file) != FcResultMatch) continue;
        const char *family = ui_fc_english(p, FC_FAMILY, FC_FAMILYLANG), *style = ui_fc_english(p, FC_STYLE, FC_STYLELANG);
        if (!family) continue;
        (void)FcPatternGetInteger(p, FC_SPACING, 0, &spacing);
        (void)FcPatternGetInteger(p, FC_WEIGHT, 0, &weight);
        (void)FcPatternGetInteger(p, FC_WIDTH, 0, &width);
        (void)FcPatternGetInteger(p, FC_INDEX, 0, &index);
        if (spacing < FC_DUAL && !(ui_fc_says_fixed(family) && probes++ < UI_FIXED_PROBES && ui_fc_probe_fixed(ft, (const char *)file, index))) continue;
        int n = snprintf(out + at, (size_t)(cap - at), "%s\t%s\t%d\t%d\t%s#%d\n", family, style ? style : "Regular", weight, width, (const char *)file, index);
        if (n < 0 || (uint64_t)n >= cap - at) break;
        at += (uint64_t)n;
    }
    if (set) FcFontSetDestroy(set);
    if (want) FcObjectSetDestroy(want);
    if (pat) FcPatternDestroy(pat);
    return at;
}

// ---- Fallback fonts

// Fonts beyond this many are not used; their slots must fit text_linux.c's glyph key.
#define UI_FALLBACK_FACES 128u
#define UI_FALLBACK_MEMO  4096u
_Static_assert((UI_FALLBACK_MEMO & (UI_FALLBACK_MEMO - 1u)) == 0u, "UI_FALLBACK_MEMO must be a power of two");
// The run's own face, where a fallback font's index is expected.
#define UI_FACE_OWN       0xFFFFu
// What to look like: bits 0..1 of a lookup's style, and an emoji set of its own.
#define UI_STYLE_MONO     1u
#define UI_STYLE_BOLD     2u
#define UI_STYLE_EMOJI    4u

typedef struct {
    UiFontFile file;
    bool       color;
    // Has colour in a form FreeType cannot draw (COLR version 1, SVG).
    bool       unusable;
} UiFallbackFace;

// Every font installed, in the order Fontconfig prefers them for each style, loaded when a character
// first needs it, and which of them each character came from.
typedef struct {
    FcFontSet     *sets[UI_STYLE_EMOJI + 1u];
    bool           sorted[UI_STYLE_EMOJI + 1u];
    UiFallbackFace faces[UI_FALLBACK_FACES];
    uint32_t       count;
    struct { uint32_t key; uint16_t face; } memo[UI_FALLBACK_MEMO];
} UiFallback;

static inline void ui_fallback_clear(UiFallback *fb) {
    for (uint32_t i = 0; i <= UI_STYLE_EMOJI; i++) {
        if (fb->sets[i]) FcFontSetSortDestroy(fb->sets[i]);
    }
    memset(fb, 0, sizeof(*fb));
}

static inline FcFontSet *ui_fallback_set(UiFallback *fb, uint32_t style) {
    if (fb->sorted[style]) return fb->sets[style];
    fb->sorted[style] = true;
    const char *family = style == UI_STYLE_EMOJI ? "emoji" : ((style & UI_STYLE_MONO) ? "monospace" : "sans-serif");
    int weight = style != UI_STYLE_EMOJI && (style & UI_STYLE_BOLD) ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR;
    FcPattern *pat = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, (const FcChar8 *)family,
                                    FC_WEIGHT, FcTypeInteger, weight, (char *)NULL);
    if (!pat) return NULL;
    if (style == UI_STYLE_EMOJI) FcPatternAddBool(pat, FC_COLOR, FcTrue);
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    // The language the desktop runs in, which decides whose Han shapes come first.
    FcDefaultSubstitute(pat);
    FcResult res = FcResultNoMatch;
    fb->sets[style] = FcFontSort(NULL, pat, style == UI_STYLE_EMOJI ? FcFalse : FcTrue, NULL, &res);
    FcPatternDestroy(pat);
    return fb->sets[style];
}

static inline bool ui_ft_draws_color(FT_Face ft) {
    if (!FT_HAS_COLOR(ft)) return false;
    if (ft->num_fixed_sizes > 0) return true;
    // COLR: version, then how many glyphs have the version 0 layers FreeType draws itself.
    FT_Byte head[4] = { 0 };
    FT_ULong len = sizeof(head);
    return FT_Load_Sfnt_Table(ft, FT_MAKE_TAG('C', 'O', 'L', 'R'), 0, head, &len) == 0 && (head[2] | head[3]) != 0;
}

static inline uint16_t ui_fallback_add(UiFallback *fb, FT_Library ft, FcPattern *p, bool color) {
    FcChar8 *file = NULL;
    int index = 0;
    UiFontFile found = { .set = false };
    if (FcPatternGetString(p, FC_FILE, 0, &file) != FcResultMatch || !file) return UI_FACE_OWN;
    if (FcPatternGetInteger(p, FC_INDEX, 0, &index) != FcResultMatch) index = 0;
    if (!ui_font_set_file(&found, (const char *)file, index)) return UI_FACE_OWN;
    for (uint32_t i = 0; i < fb->count; i++) {
        if (ui_font_same(&fb->faces[i].file, found.path, found.path_hash, found.face_ix)) {
            return fb->faces[i].unusable ? UI_FACE_OWN : (uint16_t)i;
        }
    }
    if (fb->count >= UI_FALLBACK_FACES) return UI_FACE_OWN;
    FT_Face probe = NULL;
    bool ok = FT_New_Face(ft, found.path, found.face_ix, &probe) == 0 && (!color || ui_ft_draws_color(probe));
    if (probe) FT_Done_Face(probe);
    fb->faces[fb->count] = (UiFallbackFace){ .file = found, .color = color, .unusable = !ok };
    return ok ? (uint16_t)fb->count++ : (fb->count++, UI_FACE_OWN);
}

static inline uint16_t ui_fallback_scan(UiFallback *fb, FT_Library ft, uint32_t style, uint32_t base, uint32_t cp, bool color) {
    const FcFontSet *set = ui_fallback_set(fb, style);
    if (!set) return UI_FACE_OWN;
    for (int i = 0; i < set->nfont; i++) {
        FcPattern *p = set->fonts[i];
        FcCharSet *cs = NULL;
        FcBool is_color = FcFalse, scalable = FcTrue;
        if (FcPatternGetCharSet(p, FC_CHARSET, 0, &cs) != FcResultMatch || !cs || !FcCharSetHasChar(cs, cp)) continue;
        if (cp != base && !FcCharSetHasChar(cs, base)) continue;
        if (FcPatternGetBool(p, FC_COLOR, 0, &is_color) != FcResultMatch) is_color = FcFalse;
        if (FcPatternGetBool(p, FC_SCALABLE, 0, &scalable) != FcResultMatch) scalable = FcTrue;
        if ((is_color == FcTrue) != color || (!color && !scalable)) continue;
        uint16_t ix = ui_fallback_add(fb, ft, p, color);
        if (ix != UI_FACE_OWN) return ix;
    }
    return UI_FACE_OWN;
}

// The fallback font with both 'cp' and the character 'base' it belongs to, or UI_FACE_OWN: a colour
// one first for an emoji, and last for anything else.
static inline uint16_t ui_fallback_find(UiFallback *fb, FT_Library ft, uint32_t style, uint32_t base, uint32_t cp) {
    uint32_t key = cp | (style << 21) | 0x80000000u;
    uint32_t at = (cp * 2654435761u ^ style) >> 20;
    at &= UI_FALLBACK_MEMO - 1u;
    if (base == cp && fb->memo[at].key == key) return fb->memo[at].face;
    bool emoji = (style & UI_STYLE_EMOJI) != 0u;
    uint32_t text = style & (UI_STYLE_MONO | UI_STYLE_BOLD);
    uint16_t ix = emoji ? ui_fallback_scan(fb, ft, UI_STYLE_EMOJI, base, cp, true) : UI_FACE_OWN;
    if (ix == UI_FACE_OWN && !emoji) {
        ix = ui_fallback_scan(fb, ft, text, base, cp, false);
        if (ix == UI_FACE_OWN) ix = ui_fallback_scan(fb, ft, UI_STYLE_EMOJI, base, cp, true);
    }
    if (base == cp) { fb->memo[at].key = key; fb->memo[at].face = ix; }
    return ix;
}

// ---- Runs of one font

// Unicode's Emoji_Presentation: characters shown in colour unless a selector asks for text.
static inline bool ui_is_emoji(uint32_t cp) {
    static const uint32_t k_emoji[][2] = {
        {0x231A,0x231B}, {0x23E9,0x23EC}, {0x23F0,0x23F0}, {0x23F3,0x23F3}, {0x25FD,0x25FE}, {0x2614,0x2615},
        {0x2648,0x2653}, {0x267F,0x267F}, {0x2693,0x2693}, {0x26A1,0x26A1}, {0x26AA,0x26AB}, {0x26BD,0x26BE},
        {0x26C4,0x26C5}, {0x26CE,0x26CE}, {0x26D4,0x26D4}, {0x26EA,0x26EA}, {0x26F2,0x26F3}, {0x26F5,0x26F5},
        {0x26FA,0x26FA}, {0x26FD,0x26FD}, {0x2705,0x2705}, {0x270A,0x270B}, {0x2728,0x2728}, {0x274C,0x274C},
        {0x274E,0x274E}, {0x2753,0x2755}, {0x2757,0x2757}, {0x2795,0x2797}, {0x27B0,0x27B0}, {0x27BF,0x27BF},
        {0x2B1B,0x2B1C}, {0x2B50,0x2B50}, {0x2B55,0x2B55}, {0x1F004,0x1F004}, {0x1F0CF,0x1F0CF},
        {0x1F18E,0x1F18E}, {0x1F191,0x1F19A}, {0x1F1E6,0x1F1FF}, {0x1F201,0x1F201}, {0x1F21A,0x1F21A},
        {0x1F22F,0x1F22F}, {0x1F232,0x1F236}, {0x1F238,0x1F23A}, {0x1F250,0x1F251}, {0x1F300,0x1F320},
        {0x1F32D,0x1F335}, {0x1F337,0x1F37C}, {0x1F37E,0x1F393}, {0x1F3A0,0x1F3CA}, {0x1F3CF,0x1F3D3},
        {0x1F3E0,0x1F3F0}, {0x1F3F4,0x1F3F4}, {0x1F3F8,0x1F43E}, {0x1F440,0x1F440}, {0x1F442,0x1F4FC},
        {0x1F4FF,0x1F53D}, {0x1F54B,0x1F54E}, {0x1F550,0x1F567}, {0x1F57A,0x1F57A}, {0x1F595,0x1F596},
        {0x1F5A4,0x1F5A4}, {0x1F5FB,0x1F64F}, {0x1F680,0x1F6C5}, {0x1F6CC,0x1F6CC}, {0x1F6D0,0x1F6D2},
        {0x1F6D5,0x1F6D7}, {0x1F6DC,0x1F6DF}, {0x1F6EB,0x1F6EC}, {0x1F6F4,0x1F6FC}, {0x1F7E0,0x1F7EB},
        {0x1F7F0,0x1F7F0}, {0x1F90C,0x1F93A}, {0x1F93C,0x1F945}, {0x1F947,0x1F9FF}, {0x1FA70,0x1FA7C},
        {0x1FA80,0x1FA88}, {0x1FA90,0x1FABD}, {0x1FABF,0x1FAC5}, {0x1FACE,0x1FADB}, {0x1FAE0,0x1FAE8},
        {0x1FAF0,0x1FAF8},
    };
    uint32_t lo = 0, hi = sizeof(k_emoji) / sizeof(k_emoji[0]);
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (cp > k_emoji[mid][1]) lo = mid + 1u;
        else if (cp < k_emoji[mid][0]) hi = mid;
        else return true;
    }
    return false;
}

static inline bool ui_is_regional(uint32_t cp) { return cp >= 0x1F1E6u && cp <= 0x1F1FFu; }
static inline bool ui_is_control(uint32_t cp) { return cp < 0x20u || (cp >= 0x7Fu && cp < 0xA0u); }

// Joiners, selectors and tags: never drawn, so no font need have them.
static inline bool ui_is_unseen(uint32_t cp) {
    return (cp >= 0x200Bu && cp <= 0x200Fu) || (cp >= 0x202Au && cp <= 0x202Eu) || (cp >= 0x2060u && cp <= 0x206Fu) ||
           cp == 0x00ADu || cp == 0xFEFFu || (cp >= 0xFE00u && cp <= 0xFE0Fu) || (cp >= 0xE0000u && cp <= 0xE0FFFu);
}

// What stays in the font of the character before it.
static inline bool ui_is_extender(uint32_t cp) {
    if (cp < 0x300u) return false;
    if (cp == 0x200Du || cp == 0x200Cu || (cp >= 0xFE00u && cp <= 0xFE0Fu) || (cp >= 0x1F3FBu && cp <= 0x1F3FFu) ||
        (cp >= 0xE0020u && cp <= 0xE007Fu)) return true;
    hb_unicode_general_category_t gc = hb_unicode_general_category(hb_unicode_funcs_get_default(), cp);
    return gc == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK || gc == HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK ||
           gc == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK;
}

static inline uint32_t ui_utf8_step(const uint8_t *s, uint32_t len, uint32_t at) {
    size_t n = ui_utf8_clamp(s + at, len - at, 4u);
    if (n == 0u) return 1u;
    uint8_t b = s[at];
    return b < 0x80u ? 1u : (b < 0xE0u ? 2u : (b < 0xF0u ? 3u : 4u));
}

// The character at 'at' with everything that belongs to it, and the font to draw it in.
static inline uint32_t ui_cluster(
    UiFallback *fb, FT_Library ft, FT_Face own, uint32_t style, const uint8_t *s, uint32_t len, uint32_t at, uint16_t *face
) {
    uint32_t base = ui_utf8_scalar_at(s, len, at);
    uint32_t end = at + ui_utf8_step(s, len, at);
    *face = UI_FACE_OWN;
    bool emoji = ui_is_emoji(base), as_text = false;
    // The first character here that the run's own face lacks.
    uint32_t lacks = ui_is_control(base) || ui_is_unseen(base) || FT_Get_Char_Index(own, base) != 0u ? 0u : base;
    if (ui_is_regional(base) && end < len && ui_is_regional(ui_utf8_scalar_at(s, len, end))) end += ui_utf8_step(s, len, end);
    uint32_t prev = base;
    while (end < len) {
        uint32_t cp = ui_utf8_scalar_at(s, len, end);
        // A joiner takes the next character with it only between emoji.
        bool joined = prev == 0x200Du && (emoji || ui_is_emoji(cp)) && !ui_is_control(cp);
        if (!joined && !ui_is_extender(cp)) break;
        // A digit is a keycap only with the cap on it.
        if (cp == (base < 0x80u ? 0x20E3u : 0xFE0Fu) && cp != base) emoji = true;
        if (cp == 0xFE0Eu) as_text = true;
        else if (cp >= 0x1F3FBu && cp <= 0x1F3FFu) emoji = true;
        else if (!ui_is_unseen(cp) && lacks == 0u && FT_Get_Char_Index(own, cp) == 0u) lacks = cp;
        prev = cp;
        end += ui_utf8_step(s, len, end);
    }
    if (emoji && !as_text) {
        *face = ui_fallback_find(fb, ft, style | UI_STYLE_EMOJI, base, base);
        if (*face != UI_FACE_OWN) return end;
    }
    if (lacks != 0u) *face = ui_fallback_find(fb, ft, style, base, lacks);
    return end;
}

// The bytes from 'at' that one font draws; answers where they end.
static inline uint32_t ui_font_run(
    UiFallback *fb, FT_Library ft, FT_Face own, uint32_t style, const uint8_t *s, uint32_t len, uint32_t at, uint16_t *face
) {
    uint32_t end = at;
    *face = UI_FACE_OWN;
    while (end < len) {
        // ASCII is the run's own unless something follows it that would change that.
        if (s[end] < 0x80u && (end + 1u >= len || s[end + 1u] < 0x80u)) {
            if (*face != UI_FACE_OWN) break;
            end++;
            continue;
        }
        uint16_t next = UI_FACE_OWN;
        uint32_t to = ui_cluster(fb, ft, own, style, s, len, end, &next);
        if (end > at && next != *face) break;
        *face = next;
        end = to;
    }
    return end;
}

// The OpenType features an app asks of a face.
#define UI_FEATURES_CAP 16u
typedef struct {
    hb_feature_t list[UI_FEATURES_CAP];
    uint32_t     count;
} UiFeatures;

// Reads a list with commas, such as "-calt,ss01=1"; an empty one asks for nothing. False, with 'out' as
// it was, when HarfBuzz can't read an entry or there are too many.
static inline bool ui_features_parse(const uint8_t *s, uint64_t len, UiFeatures *out) {
    UiFeatures got = { .count = 0u };
    for (uint64_t at = 0; at < len;) {
        uint64_t end = at;
        while (end < len && s[end] != ',') end++;
        if (got.count == UI_FEATURES_CAP || end - at > 64u) return false;
        if (!hb_feature_from_string((const char *)s + at, (int)(end - at), &got.list[got.count])) return false;
        got.count++;
        at = end + 1u;
    }
    *out = got;
    return true;
}

// Shapes s[at..end] into 'buf', with the text around it for context; clusters are offsets into s.
// 'asked' are the features of the run's own face, NULL for a fallback font.
static inline void ui_shape_run(
    hb_font_t *hb, bool fixed, const UiFeatures *asked, hb_buffer_t *buf, const uint8_t *s, uint32_t len, uint32_t at, uint32_t end
) {
    // Fixed-width fonts such as Nimbus Mono PS fold "fi" into one cell. Programming ligatures are
    // calt, and stay unless the app turns them off.
    hb_feature_t use[2u + UI_FEATURES_CAP] = {
        { HB_TAG('l', 'i', 'g', 'a'), 0u, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
        { HB_TAG('c', 'l', 'i', 'g'), 0u, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
    };
    uint32_t n = fixed ? 2u : 0u;
    if (asked && asked->count > 0u) {
        memcpy(use + n, asked->list, asked->count * sizeof(hb_feature_t));
        n += asked->count;
    }
    hb_buffer_clear_contents(buf);
    hb_buffer_add_utf8(buf, (const char *)s, len > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)len, at, (int)(end - at));
    hb_buffer_guess_segment_properties(buf);
    hb_shape(hb, buf, n > 0u ? use : NULL, n);
}

// A glyph's advance. A fixed-width face's are whole pixels, as terminal cells are, so a run lies on
// the same grid as the cells around it at every scale.
static inline float ui_advance_px(hb_position_t adv, bool fixed, float zoom) {
    float px = (float)adv / 64.0f * zoom;
    return fixed ? roundf(px) : px;
}

// The size a fallback font is drawn at beside a face with cells 'cell' pixels wide: an emoji is made
// to fit two of them.
static inline uint32_t ui_fallback_size(const FT_Face emoji, uint32_t px_q4, float cell, float zoom) {
    if (!(cell > 0.0f) || !emoji->size) return px_q4;
    float adv = (float)emoji->size->metrics.max_advance / 64.0f * zoom;
    float room = 2.0f * roundf(cell);
    return adv > room && room > 0.0f ? (uint32_t)floorf((float)px_q4 * room / adv) : px_q4;
}

#endif
