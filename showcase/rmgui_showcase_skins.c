#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skins.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SK_TIERS 3
#define SK_SHEET_W 512
#define SK_SHEET "look"
#define SK_DOC_CAP 32768

const sk_look_t LOOKS[SK_LOOKS] = {
    {.name = "Cool blue", .token = "cool-blue", .tint_name = {"azure", "coral"},
     .ink = {244, 248, 255, 255}, .muted = {176, 196, 228, 255},
     .dim = {206, 215, 232, 255}, .mark = {255, 255, 255, 255},
     .focus = {255, 214, 102, 255},
     .accent = {{40, 130, 220, 255}, {214, 86, 62, 255}},
     .top = {104, 158, 230, 255}, .mid = {62, 114, 200, 255},
     .bottom = {34, 72, 152, 255}, .edge = {12, 28, 70, 255},
     .lit = {176, 210, 255, 255}, .shade = {20, 44, 104, 255},
     .well_top = {12, 24, 50, 255}, .well_bottom = {28, 48, 88, 255},
     .row = {36, 58, 100, 255}, .stripe_a = {30, 42, 64, 255},
     .stripe_b = {40, 54, 80, 255}, .weave = {64, 90, 130, 255},
     .gloss = 72, .brush = 0, .hover_tone = 18, .select_tone = -26},
    {.name = "Warm metal", .token = "warm-metal", .tint_name = {"amber", "teal"},
     .ink = {44, 32, 20, 255}, .muted = {104, 88, 68, 255},
     .dim = {120, 108, 92, 255}, .mark = {44, 32, 20, 255},
     .focus = {30, 90, 200, 255},
     .accent = {{222, 150, 52, 255}, {58, 152, 162, 255}},
     .top = {244, 234, 216, 255}, .mid = {218, 204, 180, 255},
     .bottom = {188, 170, 142, 255}, .edge = {94, 76, 52, 255},
     .lit = {255, 251, 240, 255}, .shade = {140, 120, 92, 255},
     .well_top = {196, 184, 162, 255}, .well_bottom = {240, 232, 216, 255},
     .row = {238, 230, 214, 255}, .stripe_a = {234, 226, 210, 255},
     .stripe_b = {223, 214, 196, 255}, .weave = {180, 160, 130, 255},
     .gloss = 56, .brush = 9, .hover_tone = 14, .select_tone = 22},
};

/* ---------------------------------------------------------------- the art */

typedef enum {
    SK_NORMAL, SK_HOVER, SK_PRESSED, SK_DISABLED, SK_SELECTED, SK_DANGER
} sk_variant_t;

typedef enum {
    SK_ART_PLATE, SK_ART_WELL, SK_ART_FILL, SK_ART_ROW, SK_ART_FRAME,
    SK_ART_TITLE, SK_ART_BODY, SK_ART_CARD, SK_ART_CAPTION,
    SK_ART_GLYPH_CLOSE, SK_ART_GLYPH_MINIMIZE, SK_ART_GLYPH_MAXIMIZE,
    SK_ART_GLYPH_RESTORE, SK_ART_ARROW_UP, SK_ART_ARROW_DOWN, SK_ART_MENU,
    SK_ART_PANEL, SK_ART_STRIPES, SK_ART_BACKDROP
} sk_art_t;

#define SK_FLAG_TILE 1u
#define SK_FLAG_SKIP_CENTER 2u
#define SK_FLAG_TINT_ACCENT 4u
#define SK_FLAG_TINT_LITERAL 8u

/* One declared part: its art at tier 100 (w x h logical px) and the
 * nine-patch border (ix left and right, iy top and bottom). */
typedef struct {
    uint8_t target, part;
    const char *state;
    uint8_t art, variant, w, h, ix, iy, flags;
} sk_spec_t;

#define SK_SPEC(target, part, state, art, variant, w, h, ix, iy, flags)     \
    {RMGUI_SKIN_TARGET_##target, RMGUI_SKIN_PART_##part, state, art,        \
     variant, w, h, ix, iy, flags}

static const sk_spec_t SPECS[] = {
    SK_SPEC(BUTTON, FACE, "normal", SK_ART_PLATE, SK_NORMAL, 24, 28, 4, 4, 0),
    SK_SPEC(BUTTON, FACE, "hover", SK_ART_PLATE, SK_HOVER, 24, 28, 4, 4, 0),
    SK_SPEC(BUTTON, FACE, "pressed", SK_ART_PLATE, SK_PRESSED, 24, 28, 4, 4, 0),
    SK_SPEC(BUTTON, FACE, "disabled", SK_ART_PLATE, SK_DISABLED, 24, 28, 4, 4, 0),
    SK_SPEC(DROPDOWN, FACE, "normal", SK_ART_PLATE, SK_NORMAL, 24, 28, 4, 4, 0),
    SK_SPEC(DROPDOWN, FACE, "hover", SK_ART_PLATE, SK_HOVER, 24, 28, 4, 4, 0),
    SK_SPEC(TEXT_FIELD, FACE, "normal", SK_ART_WELL, SK_NORMAL, 24, 28, 3, 3, 0),
    SK_SPEC(TEXT_FIELD, FACE, "disabled", SK_ART_WELL, SK_DISABLED, 24, 28, 3, 3, 0),
    SK_SPEC(TAB, FACE, "normal", SK_ART_PLATE, SK_NORMAL, 24, 28, 4, 4, 0),
    SK_SPEC(TAB, FACE, "hover", SK_ART_PLATE, SK_HOVER, 24, 28, 4, 4, 0),
    SK_SPEC(TAB, FACE, "selected", SK_ART_PLATE, SK_SELECTED, 24, 28, 4, 4, 0),
    SK_SPEC(LIST_ROW, FACE, "normal", SK_ART_ROW, SK_NORMAL, 16, 20, 2, 2, 0),
    SK_SPEC(LIST_ROW, FACE, "hover", SK_ART_ROW, SK_HOVER, 16, 20, 2, 2, 0),
    SK_SPEC(LIST_ROW, FACE, "selected", SK_ART_ROW, SK_SELECTED, 16, 20, 2, 2,
            SK_FLAG_TINT_ACCENT),
    SK_SPEC(SLIDER, TRACK, "normal", SK_ART_WELL, SK_NORMAL, 16, 8, 3, 3, 0),
    SK_SPEC(SLIDER, FILL, "normal", SK_ART_FILL, SK_NORMAL, 16, 8, 3, 3,
            SK_FLAG_TINT_ACCENT),
    SK_SPEC(SLIDER, THUMB, "normal", SK_ART_PLATE, SK_NORMAL, 14, 20, 4, 4, 0),
    SK_SPEC(SLIDER, THUMB, "hover", SK_ART_PLATE, SK_HOVER, 14, 20, 4, 4, 0),
    SK_SPEC(CHOICE, INDICATOR, "normal", SK_ART_WELL, SK_NORMAL, 16, 16, 4, 4, 0),
    SK_SPEC(CHOICE, INDICATOR, "selected", SK_ART_FILL, SK_NORMAL, 16, 16, 4, 4,
            SK_FLAG_TINT_ACCENT),
    SK_SPEC(PROGRESS, TRACK, "normal", SK_ART_WELL, SK_NORMAL, 16, 14, 4, 4, 0),
    SK_SPEC(PROGRESS, FILL, "normal", SK_ART_FILL, SK_NORMAL, 16, 14, 4, 4,
            SK_FLAG_TINT_ACCENT),
    SK_SPEC(PROGRESS, STRIPES, "normal", SK_ART_STRIPES, SK_NORMAL, 8, 8, 0, 0,
            SK_FLAG_TILE),
    SK_SPEC(SCROLLBAR, TRACK, "normal", SK_ART_WELL, SK_NORMAL, 14, 14, 4, 4, 0),
    SK_SPEC(SCROLLBAR, THUMB, "normal", SK_ART_PLATE, SK_NORMAL, 14, 20, 4, 4, 0),
    SK_SPEC(SCROLLBAR, THUMB, "hover", SK_ART_PLATE, SK_HOVER, 14, 20, 4, 4, 0),
    SK_SPEC(SCROLLBAR, DECREMENT, "normal", SK_ART_ARROW_UP, SK_NORMAL, 14, 14, 4, 4, 0),
    SK_SPEC(SCROLLBAR, INCREMENT, "normal", SK_ART_ARROW_DOWN, SK_NORMAL, 14, 14, 4, 4, 0),
    SK_SPEC(WINDOW, FACE, "normal", SK_ART_FRAME, SK_NORMAL, 12, 12, 2, 2,
            SK_FLAG_SKIP_CENTER),
    SK_SPEC(WINDOW, TITLE, "normal", SK_ART_TITLE, SK_NORMAL, 12, 25, 2, 1, 0),
    SK_SPEC(WINDOW, BODY, "normal", SK_ART_BODY, SK_NORMAL, 4, 4, 0, 0, SK_FLAG_TILE),
    SK_SPEC(WINDOW, CARD, "normal", SK_ART_CARD, SK_NORMAL, 16, 16, 4, 4, 0),
    SK_SPEC(WINDOW, CLOSE, "normal", SK_ART_CAPTION, SK_NORMAL, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, CLOSE, "hover", SK_ART_CAPTION, SK_DANGER, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, CLOSE, "disabled", SK_ART_CAPTION, SK_DISABLED, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MINIMIZE, "normal", SK_ART_CAPTION, SK_NORMAL, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MINIMIZE, "hover", SK_ART_CAPTION, SK_HOVER, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MINIMIZE, "disabled", SK_ART_CAPTION, SK_DISABLED, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MAXIMIZE, "normal", SK_ART_CAPTION, SK_NORMAL, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MAXIMIZE, "hover", SK_ART_CAPTION, SK_HOVER, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, MAXIMIZE, "disabled", SK_ART_CAPTION, SK_DISABLED, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, RESTORE, "normal", SK_ART_CAPTION, SK_NORMAL, 15, 15, 3, 3, 0),
    SK_SPEC(WINDOW, CLOSE_GLYPH, "normal", SK_ART_GLYPH_CLOSE, SK_NORMAL, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, CLOSE_GLYPH, "hover", SK_ART_GLYPH_CLOSE, SK_DANGER, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, CLOSE_GLYPH, "disabled", SK_ART_GLYPH_CLOSE, SK_DISABLED, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MINIMIZE_GLYPH, "normal", SK_ART_GLYPH_MINIMIZE, SK_NORMAL, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MINIMIZE_GLYPH, "hover", SK_ART_GLYPH_MINIMIZE, SK_HOVER, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MINIMIZE_GLYPH, "disabled", SK_ART_GLYPH_MINIMIZE, SK_DISABLED, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MAXIMIZE_GLYPH, "normal", SK_ART_GLYPH_MAXIMIZE, SK_NORMAL, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MAXIMIZE_GLYPH, "hover", SK_ART_GLYPH_MAXIMIZE, SK_HOVER, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, MAXIMIZE_GLYPH, "disabled", SK_ART_GLYPH_MAXIMIZE, SK_DISABLED, 15, 15, 2, 2, 0),
    SK_SPEC(WINDOW, RESTORE_GLYPH, "normal", SK_ART_GLYPH_RESTORE, SK_NORMAL, 15, 15, 2, 2, 0),
    SK_SPEC(CONTEXT_MENU, FACE, "normal", SK_ART_MENU, SK_NORMAL, 12, 12, 3, 3, 0),
    SK_SPEC(PANEL, FACE, "normal", SK_ART_PANEL, SK_NORMAL, 16, 16, 3, 3, 0),
    SK_SPEC(BACKDROP, FACE, "normal", SK_ART_BACKDROP, SK_NORMAL, 16, 16, 0, 0,
            SK_FLAG_TILE | SK_FLAG_TINT_LITERAL),
};

#define SK_SPEC_COUNT (sizeof SPECS / sizeof SPECS[0])

static const int SK_TIER_PERCENT[SK_TIERS] = {100, 150, 200};

static const char *const SK_TARGET_KDL[RMGUI_SKIN_TARGET_COUNT] = {
    "button", "dropdown", "slider", "choice", "list-row", "text-field", "tab",
    "window", "context-menu", "progress", "scrollbar", "panel", "backdrop"};
static const char *const SK_PART_KDL[RMGUI_SKIN_PART_COUNT] = {
    "face", "body", "card", "title", "track", "fill", "thumb", "indicator",
    "decrement", "increment", "close", "minimize", "maximize", "restore",
    "close-glyph", "minimize-glyph", "maximize-glyph", "restore-glyph",
    "stripes"};

static int sk_px(int logical, int tier)
{
    return (logical * tier + 50) / 100;
}

static int sk_clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static uint8_t sk_u8(int v)
{
    return (uint8_t)sk_clamp(v, 0, 255);
}

static rmgui_color_t sk_tone(rmgui_color_t c, int d)
{
    return (rmgui_color_t){sk_u8(c.r + d), sk_u8(c.g + d), sk_u8(c.b + d), c.a};
}

/* `a` moved `t`/256 of the way to `b`. */
static rmgui_color_t sk_mix(rmgui_color_t a, rmgui_color_t b, int t)
{
    return (rmgui_color_t){sk_u8((a.r * (256 - t) + b.r * t) / 256),
                           sk_u8((a.g * (256 - t) + b.g * t) / 256),
                           sk_u8((a.b * (256 - t) + b.b * t) / 256), a.a};
}

static unsigned sk_hash(unsigned a, unsigned b)
{
    unsigned h = (a * 2654435761u) ^ ((b + 0x9e3779b9u) * 2246822519u);
    h ^= h >> 15;
    h *= 2654435761u;
    h ^= h >> 13;
    return h;
}

static unsigned sk_isqrt(unsigned n)
{
    unsigned root = 0, bit = 1u << 30;
    while (bit > n)
        bit >>= 2;
    while (bit != 0) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

static void sk_put(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
{
    uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

/* A raised or recessed slab: a three-stop vertical gradient, an optional
 * white gloss over its top half and brushed streaks, an outline, a bevel
 * and rounded corners. Lengths are logical px at tier 100. */
typedef struct {
    rmgui_color_t c[3], edge, lit, shade;
    int gloss, brush, radius, recessed, bevel;
} sk_slab_t;

/* Horizontal streaks: a per-row level plus a small per-run variation. */
static void sk_streak(rmgui_fb_t *fb, rmgui_rect_t r, int amplitude, unsigned seed)
{
    int x, y;
    for (y = 0; y < r.h; ++y) {
        int level = (int)(sk_hash(seed + (unsigned)y, 0u) % (unsigned)(2 * amplitude + 1)) -
                    amplitude;
        for (x = 0; x < r.w; ++x) {
            int run = (int)(sk_hash(seed + (unsigned)y, 1u + (unsigned)(x / 6)) % 5u) - 2;
            uint8_t *p = fb->pixels +
                         ((size_t)(r.y + y) * (size_t)fb->width + (size_t)(r.x + x)) * 4u;
            if (p[3] == 0)
                continue;
            p[0] = sk_u8(p[0] + level + run);
            p[1] = sk_u8(p[1] + level + run);
            p[2] = sk_u8(p[2] + level + run);
        }
    }
}

/* Cuts the four corners of `r` to radius `rad` with a one-sample soft edge
 * and blends the outline colour into the arc. */
static void sk_round_corners(rmgui_fb_t *fb, rmgui_rect_t r, int rad, int bw,
                             rmgui_color_t edge)
{
    int x, y;
    for (y = 0; y < r.h; ++y) {
        int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
        if (ey >= rad)
            continue;
        for (x = 0; x < r.w; ++x) {
            int ex = x < r.w - 1 - x ? x : r.w - 1 - x;
            int dx, dy, d, cover, ring;
            uint8_t *p;
            if (ex >= rad)
                continue;
            dx = 16 * rad - (16 * ex + 8);
            dy = 16 * rad - (16 * ey + 8);
            d = (int)sk_isqrt((unsigned)(dx * dx + dy * dy));
            cover = sk_clamp(16 * rad - d + 8, 0, 16);
            ring = sk_clamp(d - 16 * (rad - bw) + 8, 0, 16);
            p = fb->pixels +
                ((size_t)(r.y + y) * (size_t)fb->width + (size_t)(r.x + x)) * 4u;
            p[0] = (uint8_t)((p[0] * (16 - ring) + edge.r * ring) / 16);
            p[1] = (uint8_t)((p[1] * (16 - ring) + edge.g * ring) / 16);
            p[2] = (uint8_t)((p[2] * (16 - ring) + edge.b * ring) / 16);
            p[3] = (uint8_t)(p[3] * cover / 16);
        }
    }
}

static void sk_draw_slab(rmgui_fb_t *fb, rmgui_rect_t r, int tier,
                         const sk_slab_t *s, unsigned seed)
{
    rmgui_gradient_stop_t body[3];
    rmgui_gradient_stop_t gloss[2];
    rmgui_draw_point_t from, to;
    rmgui_rect_t ring;
    int bw = sk_px(1, tier);
    int rad = sk_px(s->radius, tier);
    int i;

    body[0].pos = 0;
    body[0].color = s->c[0];
    body[1].pos = 32768;
    body[1].color = s->c[1];
    body[2].pos = 65535;
    body[2].color = s->c[2];
    from.x_q16 = r.x * 65536;
    from.y_q16 = r.y * 65536;
    to.x_q16 = r.x * 65536;
    to.y_q16 = (r.y + r.h) * 65536;
    (void)rmgui_gradient_linear(fb, r, r, from, to, body, 3, RMGUI_DRAW_MODE_OVER);
    if (s->gloss > 0 && r.h >= 2) {
        gloss[0].pos = 0;
        gloss[0].color = (rmgui_color_t){255, 255, 255, sk_u8(s->gloss)};
        gloss[1].pos = 65535;
        gloss[1].color = (rmgui_color_t){255, 255, 255, 0};
        to.y_q16 = (r.y + r.h / 2) * 65536;
        (void)rmgui_gradient_linear(fb, r, r, from, to, gloss, 2, RMGUI_DRAW_MODE_OVER);
    }
    if (s->brush > 0)
        sk_streak(fb, r, s->brush, seed);
    for (i = 0; i < bw; ++i) {
        ring = (rmgui_rect_t){r.x + i, r.y + i, r.w - 2 * i, r.h - 2 * i};
        if (ring.w > 0 && ring.h > 0)
            rmgui_draw_rect(fb, ring, s->edge);
    }
    for (i = 0; s->bevel && i < bw; ++i) {
        ring = (rmgui_rect_t){r.x + bw + i, r.y + bw + i, r.w - 2 * (bw + i),
                              r.h - 2 * (bw + i)};
        if (ring.w < 2 || ring.h < 2)
            continue;
        if (s->recessed)
            rmgui_draw_bevel_recessed(fb, ring, s->lit, s->shade);
        else
            rmgui_draw_bevel_raised(fb, ring, s->lit, s->shade);
    }
    if (s->gloss > 0 && !s->recessed && r.w > 2 * (rad + bw + 1))
        rmgui_draw_hline(fb, r.x + rad + bw, r.y + 2 * bw, r.w - 2 * (rad + bw),
                         (rmgui_color_t){255, 255, 255, sk_u8(s->gloss / 2 + 24)});
    if (rad > 0)
        sk_round_corners(fb, r, rad, bw, s->edge);
}

static sk_slab_t sk_plate(const sk_look_t *l, int variant, int radius)
{
    sk_slab_t s;
    rmgui_color_t grey = {128, 128, 128, 255};
    int i;

    memset(&s, 0, sizeof s);
    s.c[0] = l->top;
    s.c[1] = l->mid;
    s.c[2] = l->bottom;
    s.edge = l->edge;
    s.lit = l->lit;
    s.shade = l->shade;
    s.gloss = l->gloss;
    s.brush = l->brush;
    s.radius = radius;
    s.bevel = 1;
    switch (variant) {
    case SK_HOVER:
        for (i = 0; i < 3; ++i)
            s.c[i] = sk_tone(s.c[i], l->hover_tone);
        break;
    case SK_SELECTED:
        for (i = 0; i < 3; ++i)
            s.c[i] = sk_tone(s.c[i], l->select_tone);
        break;
    case SK_PRESSED:
        for (i = 0; i < 3; ++i)
            s.c[i] = sk_tone(s.c[i], -26);
        s.recessed = 1;
        s.gloss = 0;
        break;
    case SK_DISABLED:
        for (i = 0; i < 3; ++i)
            s.c[i] = sk_mix(s.c[i], grey, 150);
        s.edge = sk_mix(s.edge, grey, 120);
        s.lit = sk_mix(s.lit, grey, 150);
        s.shade = sk_mix(s.shade, grey, 150);
        s.gloss /= 3;
        s.brush /= 2;
        break;
    case SK_DANGER:
        s.c[0] = (rmgui_color_t){238, 118, 102, 255};
        s.c[1] = (rmgui_color_t){206, 68, 56, 255};
        s.c[2] = (rmgui_color_t){152, 38, 34, 255};
        s.edge = (rmgui_color_t){92, 20, 20, 255};
        s.lit = (rmgui_color_t){255, 176, 164, 255};
        s.shade = (rmgui_color_t){112, 26, 24, 255};
        s.brush = 0;
        break;
    default:
        break;
    }
    return s;
}

static sk_slab_t sk_well(const sk_look_t *l, int variant)
{
    sk_slab_t s;
    rmgui_color_t grey = {128, 128, 128, 255};
    int i;

    memset(&s, 0, sizeof s);
    s.c[0] = l->well_top;
    s.c[1] = sk_mix(l->well_top, l->well_bottom, 128);
    s.c[2] = l->well_bottom;
    s.edge = l->edge;
    s.lit = sk_tone(l->well_bottom, 36);
    s.shade = sk_tone(l->well_top, -14);
    s.brush = l->brush / 3;
    s.radius = 2;
    s.recessed = 1;
    s.bevel = 1;
    if (variant == SK_DISABLED) {
        for (i = 0; i < 3; ++i)
            s.c[i] = sk_mix(s.c[i], grey, 110);
        s.edge = sk_mix(s.edge, grey, 110);
    }
    return s;
}

/* Near-white art: the accent role multiplies it into the palette's colour. */
static sk_slab_t sk_fill(const sk_look_t *l)
{
    sk_slab_t s;

    memset(&s, 0, sizeof s);
    s.c[0] = (rmgui_color_t){255, 255, 255, 255};
    s.c[1] = (rmgui_color_t){238, 238, 238, 255};
    s.c[2] = (rmgui_color_t){206, 206, 206, 255};
    s.edge = (rmgui_color_t){110, 110, 110, 255};
    s.lit = (rmgui_color_t){255, 255, 255, 255};
    s.shade = (rmgui_color_t){170, 170, 170, 255};
    s.gloss = 110;
    s.brush = l->brush;
    s.radius = 2;
    s.bevel = 1;
    return s;
}

static sk_slab_t sk_row(const sk_look_t *l, int variant)
{
    sk_slab_t s;
    rmgui_color_t base = l->row;

    memset(&s, 0, sizeof s);
    if (variant == SK_SELECTED) {
        s.c[0] = (rmgui_color_t){252, 252, 252, 255};
        s.c[1] = (rmgui_color_t){236, 236, 236, 255};
        s.c[2] = (rmgui_color_t){218, 218, 218, 255};
        s.edge = (rmgui_color_t){150, 150, 150, 255};
        s.lit = (rmgui_color_t){255, 255, 255, 255};
        s.shade = (rmgui_color_t){190, 190, 190, 255};
        s.gloss = 60;
        s.bevel = 1;
        return s;
    }
    if (variant == SK_HOVER)
        base = sk_tone(base, 16);
    s.c[0] = sk_tone(base, 4);
    s.c[1] = base;
    s.c[2] = sk_tone(base, -4);
    s.edge = sk_tone(base, -18);
    return s;
}

/* A flat raised card on the window body's own colours. */
static sk_slab_t sk_card(const sk_look_t *l, int menu)
{
    sk_slab_t s;

    memset(&s, 0, sizeof s);
    s.c[0] = sk_tone(l->stripe_a, 12);
    s.c[1] = sk_tone(l->stripe_a, 4);
    s.c[2] = sk_tone(l->stripe_a, -6);
    s.edge = l->edge;
    s.lit = sk_tone(l->stripe_a, 34);
    s.shade = sk_tone(l->stripe_a, -30);
    s.radius = menu ? 2 : 3;
    s.bevel = 1;
    return s;
}

static sk_slab_t sk_panel(const sk_look_t *l)
{
    sk_slab_t s;

    memset(&s, 0, sizeof s);
    s.c[0] = sk_tone(l->stripe_a, -10);
    s.c[1] = l->stripe_a;
    s.c[2] = sk_tone(l->stripe_a, 4);
    s.edge = l->edge;
    s.lit = sk_tone(l->stripe_a, 24);
    s.shade = sk_tone(l->stripe_a, -26);
    s.radius = 2;
    s.recessed = 1;
    s.bevel = 1;
    return s;
}

static sk_slab_t sk_frame(const sk_look_t *l)
{
    sk_slab_t s;

    memset(&s, 0, sizeof s);
    s.c[0] = l->mid;
    s.c[1] = l->mid;
    s.c[2] = l->bottom;
    s.edge = l->edge;
    s.lit = l->lit;
    s.shade = l->shade;
    s.brush = l->brush;
    s.bevel = 1;
    return s;
}

static sk_slab_t sk_title(const sk_look_t *l)
{
    sk_slab_t s;

    memset(&s, 0, sizeof s);
    s.c[0] = sk_tone(l->top, 8);
    s.c[1] = l->mid;
    s.c[2] = l->bottom;
    s.edge = l->edge;
    s.lit = l->lit;
    s.shade = l->shade;
    s.gloss = l->gloss;
    s.brush = l->brush;
    s.bevel = 1;
    return s;
}

static rmgui_draw_point_t sk_point(rmgui_rect_t r, int fx, int fy)
{
    rmgui_draw_point_t p;
    p.x_q16 = (r.x * 64 + r.w * fx) * 1024;
    p.y_q16 = (r.y * 64 + r.h * fy) * 1024;
    return p;
}

static void sk_draw_glyph(rmgui_fb_t *fb, rmgui_rect_t r, int art,
                          rmgui_color_t ink, int tier)
{
    int32_t width = (int32_t)tier * 1114;
    int th = tier < 150 ? 1 : 2;
    int x0 = r.x + r.w * 17 / 64, x1 = r.x + r.w * 47 / 64;
    int y0 = r.y + r.h * 17 / 64, y1 = r.y + r.h * 47 / 64;
    int i;

    switch (art) {
    case SK_ART_GLYPH_CLOSE:
        rmgui_draw_aa_line(fb, r, sk_point(r, 19, 19), sk_point(r, 45, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_line(fb, r, sk_point(r, 45, 19), sk_point(r, 19, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case SK_ART_GLYPH_MINIMIZE:
        rmgui_draw_aa_line(fb, r, sk_point(r, 17, 44), sk_point(r, 47, 44), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case SK_ART_GLYPH_MAXIMIZE:
        for (i = 0; i < th; ++i)
            rmgui_draw_rect(fb, (rmgui_rect_t){x0 + i, y0 + i, x1 - x0 - 2 * i,
                                               y1 - y0 - 2 * i}, ink);
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x0, y0, x1 - x0, th + 1}, ink);
        break;
    default:
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x0 + th + 2, y0 - th - 1,
                                                x1 - x0 - th - 2, th}, ink);
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x1 - th, y0 - th - 1, th,
                                                y1 - y0 - th - 2}, ink);
        for (i = 0; i < th; ++i)
            rmgui_draw_rect(fb, (rmgui_rect_t){x0 + i, y0 + th + 1 + i,
                                               x1 - x0 - th - 2 - 2 * i,
                                               y1 - y0 - th - 1 - 2 * i}, ink);
        break;
    }
}

static void sk_draw_arrow(rmgui_fb_t *fb, rmgui_rect_t r, int up, rmgui_color_t ink)
{
    rmgui_draw_point_t pts[3];

    if (up) {
        pts[0] = sk_point(r, 32, 22);
        pts[1] = sk_point(r, 45, 42);
        pts[2] = sk_point(r, 19, 42);
    } else {
        pts[0] = sk_point(r, 19, 22);
        pts[1] = sk_point(r, 45, 22);
        pts[2] = sk_point(r, 32, 42);
    }
    rmgui_draw_aa_polygon(fb, r, pts, 3, ink, RMGUI_DRAW_MODE_OVER);
}

/* A pinstripe: one stripe column in four, whatever the tier. */
static void sk_draw_body(rmgui_fb_t *fb, rmgui_rect_t r, const sk_look_t *l)
{
    int x, y;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x)
            sk_put(fb, r.x + x, r.y + y, x * 4 / r.w == 0 ? l->stripe_b : l->stripe_a);
}

static void sk_draw_backdrop(rmgui_fb_t *fb, rmgui_rect_t r, const sk_look_t *l)
{
    int x, y;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 16 / r.w, ly = y * 16 / r.h;
            int d = ((lx + ly) & 7) == 0 ? 10 : ((lx - ly + 16) & 7) == 0 ? -8 : 0;
            sk_put(fb, r.x + x, r.y + y, sk_tone(l->weave, d));
        }
}

/* Translucent diagonal bands: the tile period is the tile itself. */
static void sk_draw_stripes(rmgui_fb_t *fb, rmgui_rect_t r)
{
    int x, y;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 8 / r.w, ly = y * 8 / r.h;
            sk_put(fb, r.x + x, r.y + y,
                   ((lx + ly) & 7) < 4 ? (rmgui_color_t){255, 255, 255, 72}
                                       : (rmgui_color_t){0, 0, 0, 0});
        }
}

static void sk_paint_cell(const sk_look_t *l, const sk_spec_t *spec, int tier,
                          rmgui_fb_t *fb, rmgui_rect_t r)
{
    sk_slab_t slab;
    unsigned seed = (unsigned)(r.x * 31 + r.y * 17 + spec->part);
    rmgui_color_t ink = l->ink;

    switch (spec->art) {
    case SK_ART_PLATE:
        slab = sk_plate(l, spec->variant, 3);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_CAPTION:
        slab = sk_plate(l, spec->variant, 2);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_WELL:
        slab = sk_well(l, spec->variant);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_FILL:
        slab = sk_fill(l);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_ROW:
        slab = sk_row(l, spec->variant);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_FRAME:
        slab = sk_frame(l);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_TITLE:
        slab = sk_title(l);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_CARD:
    case SK_ART_MENU:
        slab = sk_card(l, spec->art == SK_ART_MENU);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_PANEL:
        slab = sk_panel(l);
        sk_draw_slab(fb, r, tier, &slab, seed);
        break;
    case SK_ART_ARROW_UP:
    case SK_ART_ARROW_DOWN:
        slab = sk_plate(l, spec->variant, 2);
        sk_draw_slab(fb, r, tier, &slab, seed);
        sk_draw_arrow(fb, r, spec->art == SK_ART_ARROW_UP, ink);
        break;
    case SK_ART_GLYPH_CLOSE:
    case SK_ART_GLYPH_MINIMIZE:
    case SK_ART_GLYPH_MAXIMIZE:
    case SK_ART_GLYPH_RESTORE:
        if (spec->variant == SK_DISABLED)
            ink = l->dim;
        else if (spec->variant == SK_DANGER)
            ink = (rmgui_color_t){255, 255, 255, 255};
        rmgui_fb_fill_rect(fb, r, (rmgui_color_t){ink.r, ink.g, ink.b, 0});
        sk_draw_glyph(fb, r, spec->art, ink, tier);
        break;
    case SK_ART_BODY:
        sk_draw_body(fb, r, l);
        break;
    case SK_ART_BACKDROP:
        sk_draw_backdrop(fb, r, l);
        break;
    case SK_ART_STRIPES:
        sk_draw_stripes(fb, r);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------ the sheets */

static int sk_cell_x[SK_SPEC_COUNT][SK_TIERS];
static int sk_cell_y[SK_SPEC_COUNT][SK_TIERS];
static int sk_sheet_h;

static rmgui_rect_t sk_cell(size_t s, int t)
{
    int tier = SK_TIER_PERCENT[t];
    return (rmgui_rect_t){sk_cell_x[s][t], sk_cell_y[s][t],
                          sk_px(SPECS[s].w, tier), sk_px(SPECS[s].h, tier)};
}

/* Shelf-packs every part at every tier; the layout is the same for every
 * look, so one declaration set binds to each look's sheet. */
static void sk_pack(void)
{
    int x = 0, y = 0, row = 0, t;
    size_t s;

    for (t = 0; t < SK_TIERS; ++t)
        for (s = 0; s < SK_SPEC_COUNT; ++s) {
            int w = sk_px(SPECS[s].w, SK_TIER_PERCENT[t]);
            int h = sk_px(SPECS[s].h, SK_TIER_PERCENT[t]);
            if (x + w > SK_SHEET_W) {
                x = 0;
                y += row + 1;
                row = 0;
            }
            sk_cell_x[s][t] = x;
            sk_cell_y[s][t] = y;
            x += w + 1;
            if (h > row)
                row = h;
        }
    sk_sheet_h = y + row;
}

static void sk_paint_sheet(const sk_look_t *l, rmgui_fb_t *fb)
{
    int t;
    size_t s;
    for (t = 0; t < SK_TIERS; ++t)
        for (s = 0; s < SK_SPEC_COUNT; ++s)
            sk_paint_cell(l, &SPECS[s], SK_TIER_PERCENT[t], fb, sk_cell(s, t));
}

/* ----------------------------------------------------------- declaration */

static char sk_document[SK_DOC_CAP];

static int sk_append(size_t *used, const char *fmt, ...)
{
    va_list args;
    int n;

    va_start(args, fmt);
    n = vsnprintf(sk_document + *used, sizeof sk_document - *used, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof sk_document - *used)
        return -1;
    *used += (size_t)n;
    return 0;
}

static int sk_emit(void)
{
    size_t used = 0, s;
    int t;

    if (sk_append(&used, "schema 3\nskins {\n") != 0)
        return -1;
    for (t = 0; t < SK_TIERS; ++t)
        for (s = 0; s < SK_SPEC_COUNT; ++s) {
            const sk_spec_t *spec = &SPECS[s];
            int tier = SK_TIER_PERCENT[t];
            int ix = sk_px(spec->ix, tier), iy = sk_px(spec->iy, tier);
            rmgui_rect_t r = sk_cell(s, t);

            if (sk_append(&used,
                          "skin %s %s %s sheet=\"%s\" tier=%d {\nsource %d %d %d %d\n",
                          SK_TARGET_KDL[spec->target], SK_PART_KDL[spec->part],
                          spec->state, SK_SHEET, tier, r.x, r.y, r.w, r.h) != 0)
                return -1;
            if ((spec->flags & SK_FLAG_TILE) != 0u) {
                if (sk_append(&used, "mode tile\n") != 0)
                    return -1;
            } else if (sk_append(&used, "insets %d %d %d %d\nmode nine-patch\n%s",
                                 ix, iy, ix, iy,
                                 (spec->flags & SK_FLAG_SKIP_CENTER) != 0u
                                     ? "skip-center 1\n" : "") != 0) {
                return -1;
            }
            if ((spec->flags & SK_FLAG_TINT_ACCENT) != 0u &&
                sk_append(&used, "tint accent\n") != 0)
                return -1;
            if ((spec->flags & SK_FLAG_TINT_LITERAL) != 0u &&
                sk_append(&used, "tint 232 238 248 255\n") != 0)
                return -1;
            if (sk_append(&used, "}\n") != 0)
                return -1;
        }
    return sk_append(&used, "}\n");
}

static rmgui_style_snapshot_t sk_decoded;

int skins_exhibit_create(rmgui_fb_t sheets[SK_LOOKS], rmgui_skin_t *scratch,
                          rmgui_skin_set_t *set)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    int look;

    sk_pack();
    for (look = 0; look < SK_LOOKS; ++look) {
        if (rmgui_fb_alloc(&sheets[look], SK_SHEET_W, sk_sheet_h) != 0)
            goto fail;
        sk_paint_sheet(&LOOKS[look], &sheets[look]);
    }
    if (sk_emit() != 0) {
        note_diagnostic("the skin declaration outgrew its buffer");
        goto fail;
    }
    if (SHOW(rmgui_style_decode_with_assets_kdl)(
            sk_document, strlen(sk_document), NULL, &sk_decoded, NULL,
            scratch, SHOW(RMGUI_SKIN_MAX_ENTRIES), set, error, sizeof error) == 0)
        return 0;
    note_diagnostic(error);
fail:
    for (look = 0; look < SK_LOOKS; ++look)
        rmgui_fb_free(&sheets[look]);
    return -1;
}

static const char *const SK_NAMES[] = {"none", "cool-blue", "warm-metal", "minimal"};
#define SK_GLOBAL_LOOKS 3

/* Each tight RGBA atlas is 512 * sk_sheet_h * 4 bytes. Selected atlases are
 * borrowed by g.assets and retained through page switches until shutdown. */
static rmgui_fb_t global_sheets[SK_GLOBAL_LOOKS];

int rmgui_showcase_skin_count(void)
{
    return (int)(sizeof SK_NAMES / sizeof SK_NAMES[0]);
}

const char *rmgui_showcase_skin_name(int index)
{
    return index >= 0 && index < rmgui_showcase_skin_count() ? SK_NAMES[index] : NULL;
}

/* White-centred luminance modulation preserves the scheme's light/dark
 * surfaces. No global artwork or declaration owns a hue or text colour. */
static sk_look_t sk_neutral(int skin)
{
    sk_look_t l = LOOKS[skin == 2 ? 1 : 0];
    l.ink = l.dim = l.top = l.lit = l.well_bottom = l.row =
        l.stripe_a = l.weave = (rmgui_color_t){255, 255, 255, 255};
    l.mid = l.well_top = (rmgui_color_t){248, 248, 248, 255};
    l.bottom = (rmgui_color_t){238, 238, 238, 255};
    l.edge = (rmgui_color_t){170, 170, 170, 255};
    l.shade = (rmgui_color_t){215, 215, 215, 255};
    l.stripe_b = (rmgui_color_t){250, 250, 250, 255};
    l.hover_tone = l.select_tone = 0;
    return l;
}

static void sk_paint_global(int skin, rmgui_fb_t *sheet)
{
    sk_look_t l = sk_neutral(skin);
    int t;
    size_t s;

    for (t = 0; t < SK_TIERS; ++t)
        for (s = 0; s < SK_SPEC_COUNT; ++s) {
            sk_spec_t spec = SPECS[s];
            rmgui_rect_t r = sk_cell(s, t);
            if (spec.variant == SK_DANGER)
                spec.variant = SK_HOVER;
            if (skin == 3 && spec.art < SK_ART_GLYPH_CLOSE) {
                sk_slab_t slab;
                memset(&slab, 0, sizeof slab);
                slab.c[0] = slab.c[1] = slab.c[2] =
                    (rmgui_color_t){255, 255, 255, 255};
                slab.edge = (rmgui_color_t){180, 180, 180, 255};
                sk_draw_slab(sheet, r, SK_TIER_PERCENT[t], &slab, 0);
            } else if (skin == 2 &&
                       (spec.art == SK_ART_PLATE || spec.art == SK_ART_CAPTION ||
                        spec.art == SK_ART_TITLE || spec.art == SK_ART_FILL)) {
                sk_slab_t slab = spec.art == SK_ART_FILL ? sk_fill(&l)
                                   : spec.art == SK_ART_TITLE ? sk_title(&l)
                                   : sk_plate(&l, spec.variant, 1);
                slab.radius = 1;
                slab.gloss = 0;
                slab.brush = 12;
                sk_draw_slab(sheet, r, SK_TIER_PERCENT[t], &slab,
                             (unsigned)(r.x * 31 + r.y * 17 + spec.part));
            } else {
                sk_paint_cell(&l, &spec, SK_TIER_PERCENT[t], sheet, r);
            }
        }
}

static int sk_register(int skin)
{
    rmgui_fb_t *sheet = &global_sheets[skin - 1];
    int bound = g.assets.bound;

    if (sheet->pixels == NULL) {
        sk_pack();
        if (rmgui_fb_alloc(sheet, SK_SHEET_W, sk_sheet_h) != 0) {
            note_diagnostic("the skin sheet could not be allocated");
            return -1;
        }
        sk_paint_global(skin, sheet);
    }
    if (assets_image_add(SK_NAMES[skin], sheet) != 0) {
        note_diagnostic("the skin sheet registry is full");
        return -1;
    }
    /* Adding an immutable, uniquely named sheet cannot outdate the current
     * binding; the caller publishes a replacement only after it binds. */
    g.assets.bound = bound;
    return 0;
}

static unsigned sk_role(const rmgui_skin_t *e)
{
    if (e->part >= RMGUI_SKIN_PART_CLOSE_GLYPH &&
        e->part <= RMGUI_SKIN_PART_RESTORE_GLYPH)
        return (e->states & RMGUI_STYLE_STATE_DISABLED) != 0
                   ? RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT;
    if (e->part == RMGUI_SKIN_PART_FILL ||
        (e->target == RMGUI_SKIN_TARGET_CHOICE &&
         (e->states & RMGUI_STYLE_STATE_SELECTED) != 0) ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
         (e->states & RMGUI_STYLE_STATE_SELECTED) != 0))
        return RMGUI_STYLE_ROLE_ACCENT;
    if (e->part == RMGUI_SKIN_PART_STRIPES)
        return RMGUI_STYLE_ROLE_TEXT;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE)
        return RMGUI_STYLE_ROLE_BORDER_STRONG;
    if ((e->states & RMGUI_STYLE_STATE_HOVER) != 0)
        return RMGUI_STYLE_ROLE_HOVER;
    if ((e->states & RMGUI_STYLE_STATE_PRESSED) != 0)
        return RMGUI_STYLE_ROLE_PRESSED;
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP)
        return RMGUI_STYLE_ROLE_BACKGROUND;
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_INDICATOR ||
        e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        (e->states & (RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_DISABLED)) != 0)
        return RMGUI_STYLE_ROLE_PANEL;
    return RMGUI_STYLE_ROLE_RAISED;
}

static int sk_global_set(int skin, rmgui_skin_t *scratch, rmgui_skin_set_t *set)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    size_t i, n = 0;

    sk_pack();
    if (sk_emit() != 0 ||
        rmgui_style_decode_with_assets_kdl(
            sk_document, strlen(sk_document), NULL, &sk_decoded, NULL,
            scratch, RMGUI_SKIN_MAX_ENTRIES, set, error, sizeof error) != 0) {
        note_diagnostic("the built-in skin declaration was rejected");
        return -1;
    }
    for (i = 0; i < set->count; ++i) {
        rmgui_skin_t e = scratch[i];
        /* Arrow parts combine face and ink in one image/tint; leave these to
         * the library so their contrast follows the scheme's text role. */
        if (e.part == RMGUI_SKIN_PART_DECREMENT || e.part == RMGUI_SKIN_PART_INCREMENT)
            continue;
        (void)snprintf(e.sheet, sizeof e.sheet, "%s", SK_NAMES[skin]);
        e.tint_kind = RMGUI_SKIN_TINT_ROLE;
        e.tint_role = (uint8_t)sk_role(&e);
        e.tint = (rmgui_color_t){0, 0, 0, 0};
        scratch[n++] = e;
    }
    set->count = n;
    return 0;
}

int install_skin(int skin)
{
    unsigned stage = g.assets.declaration_half ^ 1u;
    rmgui_skin_set_t set = {0}, previous = g.assets.set;
    int bound = g.assets.bound;

    if (skin < 0 || skin >= rmgui_showcase_skin_count()) {
        note_diagnostic("no such skin");
        return -1;
    }
    if (skin != 0 &&
        (sk_register(skin) != 0 ||
         sk_global_set(skin, g.assets.declarations[stage], &set) != 0))
        return -1;
    g.assets.set = set;
    if (assets_bind() != 0) {
        g.assets.set = previous;
        g.assets.bound = bound;
        return -1;
    }
    g.assets.declaration_half = stage;
    g.skin = skin;
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SKIN);
    return 0;
}

int rmgui_showcase_select_skin(const char *name)
{
    int skin;

    if (!g.ready || name == NULL)
        return -1;
    for (skin = 0; skin < rmgui_showcase_skin_count(); ++skin)
        if (strcmp(name, SK_NAMES[skin]) == 0)
            break;
    if (install_skin(skin) != 0)
        return -1;
    return rmgui_showcase_frame();
}

int skins_import_selection(void)
{
    int selected = 0;
    size_t i;

    for (i = 0; i < g.assets.set.count; ++i) {
        int skin;
        for (skin = 1; skin < rmgui_showcase_skin_count(); ++skin)
            if (strcmp(g.assets.set.entries[i].sheet, SK_NAMES[skin]) == 0)
                break;
        if (skin == rmgui_showcase_skin_count() || sk_register(skin) != 0)
            return 0;
        if (i == 0)
            selected = skin;
        else if (selected != skin)
            selected = 0;
    }
    return selected;
}

void skins_shutdown(void)
{
    int i;

    assets_unbind();
    for (i = 0; i < SK_GLOBAL_LOOKS; ++i)
        rmgui_fb_free(&global_sheets[i]);
}
