#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skins.h"
#include "rmgui_showcase_skin_internal.h"
#include "rmgui_showcase_desktop_art.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SK_GLOBAL_SHEET_W 1024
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
    "stripes", "shadow", "radio-indicator", "arrow-up", "arrow-down",
    "arrow-left", "arrow-right", "toolbar", "status",
    "tab-segment-first", "tab-segment-last"};

int sk_px(int logical, int tier)
{
    return (logical * tier + 50) / 100;
}

int sk_clamp(int v, int lo, int hi)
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

void sk_put(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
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

const showcase_skin_descriptor_t SHOWCASE_SKINS[6] = {
    {"none", RMGUI_STYLE_SCHEME_COUNT},
    {"bevel-classic", RMGUI_STYLE_SCHEME_COUNT},
    {"flat-hairline", RMGUI_STYLE_SCHEME_COUNT},
    {"pixel-retro", RMGUI_STYLE_SCHEME_COUNT},
    {"experience", RMGUI_STYLE_SCHEME_AERO},
    {"lion", RMGUI_STYLE_SCHEME_AQUA}
};
_Static_assert(SK_GLOBAL_COUNT == sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0],
               "skin descriptor count");
static rmgui_fb_t global_sheets[SK_GLOBAL_COUNT - 1];
static rmgui_skin_cache_t *sprite_cache;
static size_t sprite_capacity;
static sk_art_context_t global_contexts[SK_GLOBAL_COUNT - 1];
static const sk_art_context_t *building_context;

const sk_art_context_t *sk_art_context_current(void)
{
    return building_context;
}

const sk_art_context_t *skins_art_context(int skin)
{
    return skin > 0 && skin < SK_GLOBAL_COUNT && global_sheets[skin - 1].pixels ?
        &global_contexts[skin - 1] : NULL;
}

int sk_material_palette(const rmgui_style_snapshot_t *style, sk_material_palette_t *out)
{
    sk_material_palette_t p;
    if (!style || !out) return -1;
    p.base = p.panel = style->colors.panel;
    p.surface = style->colors.raised;
    p.border = style->colors.border;
    p.shadow = style->colors.border_strong;
    p.background = style->colors.background;
    p.foreground = style->colors.text;
    p.muted = style->colors.text_muted;
    p.accent = style->colors.accent;
    p.focus = style->colors.focus;
    *out = p;
    return 0;
}

sk_art_policy_t sk_art_policy(int skin, const rmgui_skin_t *e)
{
    (void)skin;
    if (!e) return SK_ART_ROLE_ART;
    if (e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP)
        return SK_ART_CONTENT;
    if (e->part == RMGUI_SKIN_PART_SHADOW || sk_global_glyph(e->part) || sk_global_arrow(e->part))
        return SK_ART_ROLE_ART;
    return SK_ART_MATERIAL;
}

int skins_cache_prepare(int width, int height)
{
    const size_t floor = 16u * 1024u * 1024u, limit = 96u * 1024u * 1024u;
    size_t sheet = (size_t)width * (size_t)height * 4;
    size_t capacity = sheet > (limit - 4u * 1024u * 1024u) / 2 ?
        limit : sheet * 2 + 4u * 1024u * 1024u;
    rmgui_skin_cache_t *next;
    if (capacity < floor) capacity = floor;
    if (sprite_capacity >= capacity) return 0;
    next = SHOW(rmgui_skin_cache_create)(capacity);
    if (next == NULL) {
        note_diagnostic("the skin sprite cache could not be allocated");
        return -1;
    }
    SHOW(rmgui_skin_cache_destroy)(sprite_cache);
    sprite_cache = next;
    sprite_capacity = capacity;
    return 0;
}

static int sk_cache_create(void)
{
    return skins_cache_prepare(g.fb.width, g.fb.height);
}

rmgui_skin_cache_t *skins_cache_begin(void)
{
    return SHOW(rmgui_skin_cache_scope)(g.assets.set.count != 0 ? sprite_cache : NULL);
}

void skins_cache_clear(void)
{
    SHOW(rmgui_skin_cache_clear)(sprite_cache);
}

static const sk_global_style_t *const GLOBAL_STYLES[] = {
    &sk_style_bevel_classic, &sk_style_flat_hairline, &sk_style_pixel_retro,
    &sk_style_experience, &sk_style_lion
};

typedef struct {
    uint8_t target, part, states, inactive;
} sk_global_part_t;

#define G_PART(target, part, states, inactive) \
    {RMGUI_SKIN_TARGET_##target, RMGUI_SKIN_PART_##part, states, inactive}

/* The ordered global inventory is independent of exhibit SPECS and covers
 * all normalized interaction states, plus orthogonal inactive window states. */
static const sk_global_part_t GLOBAL_PARTS[] = {
    G_PART(BUTTON, FACE, G_ALL, 0),
    G_PART(DROPDOWN, FACE, G_ALL, 0),
    G_PART(SLIDER, TRACK, G_ALL, 0),
    G_PART(SLIDER, FILL, G_ALL, 0),
    G_PART(SLIDER, THUMB, G_ALL, 0),
    G_PART(CHOICE, INDICATOR, G_ALL, 0),
    G_PART(CHOICE, RADIO_INDICATOR, G_ALL, 0),
    G_PART(LIST_ROW, FACE, G_ALL, 0),
    G_PART(TEXT_FIELD, FACE, G_ALL, 0),
    G_PART(TAB, FACE, G_ALL, 0),
    G_PART(TAB, TRACK, G_ALL, 0),
    G_PART(TAB, FILL, G_ALL, 0),
    G_PART(TAB, TAB_SEGMENT_FIRST, G_ALL, 0),
    G_PART(TAB, TAB_SEGMENT_LAST, G_ALL, 0),
    G_PART(WINDOW, FACE, G_ALL, 1),
    G_PART(WINDOW, BODY, G_ALL, 1),
    G_PART(WINDOW, CARD, G_ALL, 1),
    G_PART(WINDOW, TITLE, G_ALL, 1),
    G_PART(WINDOW, CLOSE, G_ALL, 1),
    G_PART(WINDOW, MINIMIZE, G_ALL, 1),
    G_PART(WINDOW, MAXIMIZE, G_ALL, 1),
    G_PART(WINDOW, RESTORE, G_ALL, 1),
    G_PART(WINDOW, CLOSE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, MINIMIZE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, MAXIMIZE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, RESTORE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, SHADOW, G_ALL, 1),
    G_PART(WINDOW, TOOLBAR, G_ALL, 1),
    G_PART(WINDOW, STATUS, G_ALL, 1),
    G_PART(CONTEXT_MENU, FACE, G_ALL, 0),
    G_PART(PROGRESS, TRACK, G_ALL, 0),
    G_PART(PROGRESS, FILL, G_ALL, 0),
    G_PART(PROGRESS, STRIPES, G_ALL, 0),
    G_PART(SCROLLBAR, TRACK, GH | GP | GD, 0),
    G_PART(SCROLLBAR, THUMB, GH | GP | GD, 0),
    G_PART(SCROLLBAR, DECREMENT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, INCREMENT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_UP, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_DOWN, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_LEFT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_RIGHT, GH | GP | GD, 0),
    G_PART(PANEL, FACE, G_ALL, 0),
    G_PART(BACKDROP, FACE, G_ALL, 1)
};

int rmgui_showcase_skin_count(void)
{
    return (int)(sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0]);
}

const char *rmgui_showcase_skin_name(int index)
{
    return index >= 0 && index < rmgui_showcase_skin_count() ? SHOWCASE_SKINS[index].name : NULL;
}

int sk_global_glyph(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE_GLYPH &&
           part <= RMGUI_SKIN_PART_RESTORE_GLYPH;
}

int sk_global_arrow(unsigned part)
{
    return part >= RMGUI_SKIN_PART_ARROW_UP && part <= RMGUI_SKIN_PART_ARROW_RIGHT;
}

int sk_global_caption(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE && part <= RMGUI_SKIN_PART_RESTORE;
}

static unsigned sk_global_role(const rmgui_skin_t *e)
{
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part))
        return e->states & GD ? RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT;
    if (e->part == RMGUI_SKIN_PART_SHADOW)
        return RMGUI_STYLE_ROLE_BORDER_STRONG;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && (e->states & GS))
        return RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_FILL ||
        (e->target == RMGUI_SKIN_TARGET_CHOICE && (e->states & GS)))
        return RMGUI_STYLE_ROLE_ACCENT;
    if (e->part == RMGUI_SKIN_PART_STRIPES)
        return RMGUI_STYLE_ROLE_TEXT;
    if (e->states & GD)
        return RMGUI_STYLE_ROLE_PANEL;
    if (e->states & GP)
        return RMGUI_STYLE_ROLE_PRESSED;
    if (e->states & GH)
        return RMGUI_STYLE_ROLE_HOVER;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE)
        return RMGUI_STYLE_ROLE_BORDER_STRONG;
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP)
        return RMGUI_STYLE_ROLE_BACKGROUND;
    if (e->part == RMGUI_SKIN_PART_TITLE)
        return e->states & GI ? RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_INDICATOR ||
        e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ||
        e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || (e->states & (GS | GI)))
        return RMGUI_STYLE_ROLE_PANEL;
    return RMGUI_STYLE_ROLE_RAISED;
}

static void sk_global_tint(int skin, rmgui_skin_t *e)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE;
    e->tint_role = (uint8_t)sk_global_role(e);
    if (skin < SK_EXPERIENCE && e->target == RMGUI_SKIN_TARGET_WINDOW &&
        e->part == RMGUI_SKIN_PART_CLOSE && (e->states & GH) && !(e->states & (GI | GD))) {
        e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
        e->tint_role = 0;
        e->tint = (rmgui_color_t){232, 74, 63, 255};
    }
    if (skin < SK_EXPERIENCE && e->target == RMGUI_SKIN_TARGET_WINDOW &&
        sk_global_caption(e->part) && (e->states & (GI | GD)))
        e->tint_role = RMGUI_STYLE_ROLE_TEXT_MUTED;
}

void sk_role_ramp(rmgui_skin_t *e, unsigned low_role, unsigned high_role)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_RAMP;
    e->tint_role = (uint8_t)high_role;
    e->tint = (rmgui_color_t){(uint8_t)low_role, 0, 0, 255};
}

void sk_role_bevel(rmgui_skin_t *e, unsigned edge_a, unsigned face, unsigned edge_b)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_BEVEL;
    e->tint_role = (uint8_t)face;
    e->tint = (rmgui_color_t){(uint8_t)edge_a, (uint8_t)edge_b, 0, 255};
}

static void sk_global_geometry(int skin, rmgui_skin_t *e, int *w, int *h,
                               int *ix, int *iy)
{
    const sk_global_style_t *s = GLOBAL_STYLES[skin - 1];
    int radius = s->radius;
    *w = s->width;
    *h = s->height;
    *ix = *iy = radius > s->border ? radius : s->border;
    if (sk_global_arrow(e->part)) {
        *w = *h = 18;
        *ix = *iy = 0;
    } else if (sk_global_caption(e->part) || sk_global_glyph(e->part)) {
        *w = *h = s->caption;
        *ix = *iy = 0;
    } else if (e->part == RMGUI_SKIN_PART_THUMB) {
        *w = s->thumb;
        *h = skin == SK_LION ? s->thumb : s->height;
        *ix = *iy = skin == SK_LION ? s->thumb / 2 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_INDICATOR ||
               e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        *w = *h = skin == SK_LION ? 20 : 18;
        *ix = *iy = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? *h / 2 :
                    skin == SK_LION ? 6 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_DECREMENT ||
               e->part == RMGUI_SKIN_PART_INCREMENT) {
        *w = *h = 18;
        *ix = *iy = skin == SK_LION ? 8 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_TRACK ||
               e->part == RMGUI_SKIN_PART_FILL) {
        *h = e->target == RMGUI_SKIN_TARGET_SLIDER ? 8 : 16;
        *w = skin == SK_LION ? 24 : 16;
        *ix = *iy = skin == SK_LION ? *h / 2 : s->border;
        if (e->target == RMGUI_SKIN_TARGET_PROGRESS &&
            e->part == RMGUI_SKIN_PART_FILL &&
            (skin == SK_RETRO || skin == SK_EXPERIENCE || skin == SK_LION)) {
            *w = skin == SK_LION ? *h + s->tile : s->tile;
            e->tile_center = e->tile_edges = 1;
            *ix = skin == SK_LION ? *h / 2 : 0;
        }
    } else if (e->part == RMGUI_SKIN_PART_BODY ||
               e->target == RMGUI_SKIN_TARGET_BACKDROP ||
               e->part == RMGUI_SKIN_PART_STRIPES) {
        *w = *h = s->tile;
        *ix = *iy = 0;
        e->mode = RMGUI_SKIN_TILE;
    } else if (e->part == RMGUI_SKIN_PART_SHADOW) {
        *w = *h = 32;
        *ix = *iy = 12;
        e->skip_center = 1;
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
               (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE)) {
        *w = 32;
        *h = e->part == RMGUI_SKIN_PART_TITLE ? 28 : 32;
        *ix = *iy = skin >= SK_EXPERIENCE ? 10 : s->border;
        e->skip_center = e->part == RMGUI_SKIN_PART_FACE;
    } else if (e->target == RMGUI_SKIN_TARGET_PANEL ||
               e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
               e->part == RMGUI_SKIN_PART_CARD) {
        *w = *h = skin == SK_LION ? 24 : 20;
        *ix = *iy = skin == SK_LION ? 8 : s->border + 1;
    }
    if (*ix > (*w - 1) / 2)
        *ix = (*w - 1) / 2;
    if (*iy > (*h - 1) / 2)
        *iy = (*h - 1) / 2;
}


static int sk_global_set(int skin, rmgui_skin_t *scratch, rmgui_skin_set_t *set,
                         int *height)
{
    static const uint8_t states[] = {0, GH, GP, GF, GD, GS, GA};
    int x = 0, y = 0, row = 0;
    size_t p, count = 0;
    for (p = 0; p < sizeof GLOBAL_PARTS / sizeof GLOBAL_PARTS[0]; ++p) {
        const sk_global_part_t *part = &GLOBAL_PARTS[p];
        if ((part->part == RMGUI_SKIN_PART_TOOLBAR || part->part == RMGUI_SKIN_PART_STATUS) &&
            skin != SK_LION && skin != SK_EXPERIENCE)
            continue;
        if (part->target == RMGUI_SKIN_TARGET_TAB && part->part != RMGUI_SKIN_PART_FACE &&
            skin != SK_LION)
            continue;
        unsigned inactive;
        for (inactive = 0; inactive <= part->inactive; ++inactive) {
            size_t s;
            for (s = 0; s < sizeof states / sizeof states[0]; ++s) {
                int t;
                if (states[s] != 0 && !(part->states & states[s]))
                    continue;
                for (t = 0; t < SK_TIERS; ++t) {
                    rmgui_skin_t e = {0};
                    int w, h, ix, iy, tier = SK_TIER_PERCENT[t];
                    if (count == RMGUI_SKIN_MAX_ENTRIES) {
                        note_diagnostic("the built-in skin has too many declarations");
                        return -1;
                    }
                    e.target = part->target;
                    e.part = part->part;
                    e.states = states[s] | (inactive ? GI : 0);
                    e.tier_percent = (uint16_t)tier;
                    (void)snprintf(e.sheet, sizeof e.sheet, "%s", SHOWCASE_SKINS[skin].name);
                    sk_global_geometry(skin, &e, &w, &h, &ix, &iy);
                    sk_global_tint(skin, &e);
                    if (GLOBAL_STYLES[skin - 1]->configure != NULL)
                        GLOBAL_STYLES[skin - 1]->configure(&e, &w, &h, &ix, &iy);
                    (void)named(SKIN_TINT_NAMES, 5, e.tint_kind);
                    w = sk_px(w, tier);
                    h = sk_px(h, tier);
                    if (x + w > SK_GLOBAL_SHEET_W) {
                        x = 0;
                        y += row + 1;
                        row = 0;
                    }
                    e.source = (rmgui_rect_t){x, y, w, h};
                    x += w + 1;
                    if (h > row)
                        row = h;
                    e.left = e.right = (uint16_t)sk_px(ix, tier);
                    e.top = e.bottom = (uint16_t)sk_px(iy, tier);
                    scratch[count++] = e;
                }
            }
        }
    }
    *height = y + row;
    *set = (rmgui_skin_set_t){scratch, count};
    return 0;
}

rmgui_color_t sk_grey(int value, int alpha)
{
    uint8_t v = sk_u8(value);
    return (rmgui_color_t){v, v, v, sk_u8(alpha)};
}

int sk_global_radius(int skin, const rmgui_skin_t *e, int w, int h)
{
    int radius = GLOBAL_STYLES[skin - 1]->radius;
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR)
        return (w < h ? w : h) / 2;
    if (skin == SK_BEVEL || skin == SK_FLAT)
        return 0;
    if (sk_global_caption(e->part))
        return skin == SK_LION ? h / 2 : skin == SK_RETRO ? 4 : 3;
    if (e->part == RMGUI_SKIN_PART_THUMB)
        return skin == SK_LION ? (w < h ? w : h) / 2 : skin == SK_RETRO ? 4 : 2;
    if (e->part == RMGUI_SKIN_PART_INDICATOR)
        return skin == SK_LION ? 6 : skin == SK_RETRO ? 4 : 2;
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_FILL)
        return skin == SK_LION ? h / 2 : skin == SK_RETRO ? 2 : 3;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
        (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE))
        return skin >= SK_EXPERIENCE ? 8 : 0;
    if (e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->part == RMGUI_SKIN_PART_CARD)
        return skin == SK_LION ? 8 : radius;
    return radius;
}

/* A hard stair mask for retro, a subpixel circular mask for rounded styles. */
int sk_global_cover(int skin, int x, int y, int w, int h, int radius,
                           int top_only)
{
    int ex = x < w - 1 - x ? x : w - 1 - x;
    int ey = top_only ? y : y < h - 1 - y ? y : h - 1 - y;
    int dx, dy, distance;
    if (radius <= 0 || ex >= radius || ey >= radius)
        return 255;
    if (skin == SK_RETRO)
        return ex + ey < radius ? 0 : 255;
    dx = 16 * radius - (16 * ex + 8);
    dy = 16 * radius - (16 * ey + 8);
    distance = (int)sk_isqrt((unsigned)(dx * dx + dy * dy));
    return sk_clamp((16 * radius - distance + 8) * 255 / 16, 0, 255);
}

static void sk_global_caption_ring(rmgui_fb_t *fb, rmgui_rect_t r, int tier)
{
    int x, y, bw = sk_px(1, tier);
    for (y = bw; y < r.h - bw; ++y)
        for (x = bw; x < r.w - bw; ++x) {
            int outer = sk_global_cover(SK_EXPERIENCE, x - bw, y - bw,
                r.w - 2 * bw, r.h - 2 * bw, sk_px(2, tier), 0);
            int inner = 0;
            int alpha;
            if (x >= 2 * bw && y >= 2 * bw &&
                x < r.w - 2 * bw && y < r.h - 2 * bw)
                inner = sk_global_cover(SK_EXPERIENCE, x - 2 * bw, y - 2 * bw,
                    r.w - 4 * bw, r.h - 4 * bw, bw, 0);
            alpha = outer * (255 - inner) / 255;
            if (alpha != 0)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, alpha));
        }
}

void sk_global_draw_glyph(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, tier = e->tier_percent;
    int art = SK_ART_GLYPH_CLOSE + e->part - RMGUI_SKIN_PART_CLOSE_GLYPH;
    if (skin == SK_LION && !(e->states & (GH | GP)))
        return;
    if (skin != SK_RETRO) {
        sk_draw_glyph(fb, r, art, sk_grey(255, 255), tier);
        if (skin == SK_EXPERIENCE)
            sk_global_caption_ring(fb, r, tier);
        return;
    }
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 18 / r.w, ly = y * 18 / r.h;
            int on = 0;
            switch (e->part) {
            case RMGUI_SKIN_PART_CLOSE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 5 && ly <= 12 &&
                     (lx == ly || lx + ly == 17);
                break;
            case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 11 && ly <= 12;
                break;
            case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 5 && ly <= 12 &&
                     (lx == 5 || lx == 12 || ly <= 6 || ly == 12);
                break;
            default:
                on = (lx >= 4 && lx <= 10 && ly >= 7 && ly <= 13 &&
                      (lx == 4 || lx == 10 || ly == 7 || ly == 13)) ||
                     (lx >= 7 && lx <= 13 && ly >= 4 && ly <= 10 &&
                      (ly == 4 || lx == 13));
                break;
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, 255));
        }
}

void sk_global_draw_arrow(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 18 / r.w, ly = y * 18 / r.h;
            int dx, on;
            if (e->part == RMGUI_SKIN_PART_ARROW_DOWN)
                ly = 17 - ly;
            else if (e->part == RMGUI_SKIN_PART_ARROW_LEFT) {
                int swap = lx;
                lx = ly;
                ly = swap;
            } else if (e->part == RMGUI_SKIN_PART_ARROW_RIGHT) {
                int swap = lx;
                lx = ly;
                ly = 17 - swap;
            }
            dx = lx > 9 ? lx - 9 : 9 - lx;
            switch (skin) {
            case SK_BEVEL:
                on = ly >= 6 && ly <= 11 && dx <= ly - 6;
                break;
            case SK_FLAT:
                on = dx <= 4 && ly == 6 + dx;
                break;
            case SK_RETRO:
                on = (ly >= 4 && ly <= 9 && dx <= (ly - 4) / 2 * 2 + 1) ||
                     (ly >= 9 && ly <= 13 && dx <= 1);
                break;
            case SK_EXPERIENCE:
                on = dx <= 4 && ly >= 5 + dx && ly <= 6 + dx;
                break;
            default:
                on = dx + (ly > 6 ? ly - 6 : 6 - ly) <= 1 ||
                     (lx >= 5 && lx <= 7 && ly >= 8 && ly <= 10 &&
                      (lx == 6 || ly == 9)) ||
                     (lx >= 11 && lx <= 13 && ly >= 8 && ly <= 10 &&
                      (lx == 12 || ly == 9));
                break;
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, 255));
        }
}


static int sk_global_referenced(const rmgui_skin_set_t *set, int skin)
{
    size_t i;
    for (i = 0; i < set->count; ++i)
        if (strcmp(set->entries[i].sheet, SHOWCASE_SKINS[skin].name) == 0)
            return 1;
    return 0;
}

static int sk_global_index(const char *name)
{
    int skin;
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin)
        if (strcmp(name, SHOWCASE_SKINS[skin].name) == 0)
            return skin;
    return 0;
}

/* Bind a fully built replacement before retiring any published surface. */
static int sk_prepare_set(const rmgui_skin_set_t *set,
                          const rmgui_style_snapshot_t *candidate, int shell_skin,
                          char *error, size_t error_cap)
{
    rmgui_fb_t pending[SK_GLOBAL_COUNT - 1] = {{0}};
    sk_art_context_t contexts[SK_GLOBAL_COUNT - 1];
    sk_material_palette_t palette;
    rmgui_skin_image_t images[SHOWCASE_MAX_IMAGES];
    rmgui_skin_binding_t binding = {0};
    static rmgui_skin_t scratch[RMGUI_SKIN_MAX_ENTRIES];
    unsigned half = g.assets.bound_half ^ 1u;
    size_t count = 0, i;
    int skin, changed = 0, reuse;
    if (sk_material_palette(candidate, &palette) != 0) goto fail;
    for (i = 0; i < g.assets.image_count; ++i)
        if (!sk_global_index(g.assets.images[i].name)) {
            if (count == SHOWCASE_MAX_IMAGES) goto fail;
            images[count++] = g.assets.images[i];
        }
    memcpy(contexts, global_contexts, sizeof contexts);
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1, height;
        rmgui_skin_set_t built;
        if (!sk_global_referenced(set, skin)) continue;
        if (count == SHOWCASE_MAX_IMAGES) goto fail;
        if (!global_sheets[index].pixels ||
            ((skin == SK_LION || skin == SK_EXPERIENCE) &&
             memcmp(&contexts[index].palette, &palette, sizeof palette))) {
            if (sk_global_set(skin, scratch, &built, &height) != 0 ||
                rmgui_fb_alloc(&pending[index], SK_GLOBAL_SHEET_W, height) != 0)
                goto fail;
            memset(pending[index].pixels, 0, (size_t)SK_GLOBAL_SHEET_W * (size_t)height * 4);
            contexts[index].skin = skin;
            contexts[index].palette = palette;
            ++contexts[index].generation;
            building_context = &contexts[index];
            for (i = 0; i < built.count; ++i)
                GLOBAL_STYLES[index]->paint(skin, &pending[index], &built.entries[i]);
            building_context = NULL;
            changed = 1;
        }
        images[count++] = (rmgui_skin_image_t){SHOWCASE_SKINS[skin].name,
            pending[index].pixels ? &pending[index] : &global_sheets[index]};
    }
    reuse = !changed && set == &g.assets.set && g.assets.bound &&
        g.assets.binding.count == set->count && set->count &&
        g.assets.binding.entries[0].declaration == set->entries;
    if (!reuse && set->count && SHOW(rmgui_skin_bind)(set, images, count,
        g.assets.bound_entries[half], RMGUI_SKIN_MAX_ENTRIES, &binding, error, error_cap) != 0)
        goto fail;
    if (shell_skin == SK_LION || shell_skin == SK_EXPERIENCE) {
        const desktop_art_t *art = desktop_art_current();
        if (art && desktop_art_prepare(shell_skin, &palette, art->scale_percent,
            art->wallpaper->width, art->wallpaper->height, error, error_cap) != 0)
            goto fail;
    }
    if (reuse) return 0;
    assets_unbind();
    if (shell_skin != SK_LION && shell_skin != SK_EXPERIENCE) desktop_art_shutdown();
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1;
        if (pending[index].pixels) {
            rmgui_fb_free(&global_sheets[index]);
            global_sheets[index] = pending[index];
            global_contexts[index] = contexts[index];
        }
        if (!sk_global_referenced(set, skin)) {
            rmgui_fb_free(&global_sheets[index]);
        }
    }
    for (i = 0; i < count; ++i) {
        skin = sk_global_index(images[i].name);
        if (skin) images[i].sheet = &global_sheets[skin - 1];
    }
    for (i = 0; i < binding.count; ++i) {
        skin = sk_global_index(g.assets.bound_entries[half][i].declaration->sheet);
        if (skin) g.assets.bound_entries[half][i].sheet = &global_sheets[skin - 1];
    }
    memcpy(g.assets.images, images, count * sizeof images[0]);
    g.assets.image_count = count;
    g.assets.binding = binding;
    g.assets.bound_half = half;
    g.assets.bound = set->count != 0;
    return 0;
fail:
    building_context = NULL;
    for (skin = 0; skin < SK_GLOBAL_COUNT - 1; ++skin) rmgui_fb_free(&pending[skin]);
    if (error && error_cap && !error[0])
        (void)snprintf(error, error_cap, "skin art preparation failed");
    return -1;
}

int skins_prepare_candidate(const rmgui_style_snapshot_t *candidate, char *error, size_t error_cap)
{
    if (error && error_cap) error[0] = '\0';
    return sk_prepare_set(&g.assets.set, candidate, g.skin, error, error_cap);
}


int skins_select_candidate(int skin, const rmgui_style_snapshot_t *candidate)
{
    unsigned stage = g.assets.declaration_half ^ 1u;
    rmgui_skin_set_t set = {0};
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int height;
    if (skin < 0 || skin >= rmgui_showcase_skin_count() || !candidate ||
        SHOW(rmgui_style_validate)(candidate, error, sizeof error) != 0) {
        note_diagnostic(error[0] ? error : "no such skin");
        return -1;
    }
    if (skin != 0 && (sk_cache_create() != 0 ||
        sk_global_set(skin, g.assets.declarations[stage], &set, &height) != 0))
        return -1;
    if (sk_prepare_set(&set, candidate, skin, error, sizeof error) != 0) {
        note_diagnostic(error);
        return -1;
    }
    g.assets.set = set;
    g.assets.declaration_half = stage;
    g.skin = skin;
    if (memcmp(&g.style, candidate, sizeof g.style) != 0)
        ++g.style_generation;
    g.style = *candidate;
    g.structure_dirty = 1;
    if (!skin) {
        SHOW(rmgui_skin_cache_destroy)(sprite_cache);
        sprite_cache = NULL;
        sprite_capacity = 0;
    }
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SKIN);
    return 0;
}

int install_skin(int skin)
{
    return skins_select_candidate(skin, &g.style);
}

int rmgui_showcase_select_skin(const char *name)
{
    int skin;
    if (!g.ready || name == NULL)
        return -1;
    for (skin = 0; skin < rmgui_showcase_skin_count(); ++skin)
        if (strcmp(name, SHOWCASE_SKINS[skin].name) == 0)
            break;
    if (settings_select_skin(skin) != 0)
        return -1;
    return rmgui_showcase_frame();
}

int skins_import_selection(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int selected = 0, mixed = 0;
    size_t i;
    if (g.assets.set.count != 0 && sk_cache_create() != 0)
        return 0;
    for (i = 0; i < g.assets.set.count; ++i) {
        int current = sk_global_index(g.assets.set.entries[i].sheet);
        if (i == 0)
            selected = current;
        else if (current != selected)
            mixed = 1;
    }
    if (sk_prepare_set(&g.assets.set, &g.style, mixed ? 0 : selected, error, sizeof error) != 0) {
        note_diagnostic(error);
        return 0;
    }
    return mixed ? 0 : selected;
}

void skins_shutdown(void)
{
    int i;
    assets_unbind();
    SHOW(rmgui_skin_cache_destroy)(sprite_cache);
    sprite_cache = NULL;
    sprite_capacity = 0;
    for (i = 0; i < SK_GLOBAL_COUNT - 1; ++i)
        rmgui_fb_free(&global_sheets[i]);
    memset(global_contexts, 0, sizeof global_contexts);
    desktop_art_shutdown();
}
