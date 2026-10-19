/*
 * rmgui_showcase_page_skins.c — the SKINS exhibit page: the same widgets
 * painted twice by the library's own painters, left with no skin set and
 * right through bound skins. Entering the page generates two bitmap looks
 * (cool blue, warm brushed metal) in memory, declares their parts once at
 * tiers 100, 150 and 200 with rmgui_style_decode_with_assets_kdl, and binds
 * the one declaration set to each look's sheet with rmgui_skin_bind. The
 * bindings are page-local: nothing here touches the host's declaration set
 * or its binding, so the chrome around the page is never skinned. The
 * Palette button swaps the accent role the tinted parts multiply, over the
 * same artwork. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SK_LOOKS 2
#define SK_TIERS 3
#define SK_SHEET_W 512
#define SK_SHEET "look"
#define SK_DOC_CAP 32768
#define SK_TITLE "Preview"
#define SK_COLUMN_MAX_W 420
#define SK_BOX_BASE 64u
#define SK_BUTTONS 4
#define SK_TABS 3
#define SK_CHOICES 4
#define SK_LIST_ROWS 5
#define SK_TIER_BUTTONS 3
#define SK_FRAME_FLAGS                                                     \
    (RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |              \
     RMGUI_WINDOW_FRAME_MAXIMIZABLE)

/* Page-local cell ids of the page's ROLE_EXHIBIT nodes. */
enum {
    SK_CELL_THEME,
    SK_CELL_PALETTE,
    SK_CELL_VIEWPORT,
    SK_CELL_PLAIN,
    SK_CELL_SKINNED,
    SK_CELL_ATLAS,
    SK_CELL_COUNT
};

/* ------------------------------------------------------------------ looks */

typedef struct {
    const char *name, *token, *tint_name[2];
    rmgui_color_t ink, muted, dim, mark, focus, accent[2];
    rmgui_color_t top, mid, bottom, edge, lit, shade;
    rmgui_color_t well_top, well_bottom, row;
    rmgui_color_t stripe_a, stripe_b, weave;
    int gloss, brush, hover_tone, select_tone;
} sk_look_t;

static const sk_look_t LOOKS[SK_LOOKS] = {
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

/* ------------------------------------------------------------------ state */

static struct {
    int live;
    rmgui_fb_t sheet[SK_LOOKS];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding[SK_LOOKS];
    rmgui_button_t buttons[2];
    size_t nodes[SK_CELL_COUNT];
    uint16_t scroll;
} skins;

/* The selected look and palette outlive the page's resources. */
static int sk_look, sk_palette;

static rmgui_skin_t sk_declarations[RMGUI_SKIN_MAX_ENTRIES];
static rmgui_skin_bound_t sk_bound[SK_LOOKS][RMGUI_SKIN_MAX_ENTRIES];
static rmgui_style_snapshot_t sk_decoded, sk_plain, sk_themed;

static void sk_release(void)
{
    int i;
    for (i = 0; i < SK_LOOKS; ++i)
        rmgui_fb_free(&skins.sheet[i]);
    memset(&skins, 0, sizeof skins);
}

static int enter(void)
{
    static char error[RMGUI_STYLE_ERROR_CAP];
    rmgui_skin_image_t image;
    size_t i;
    int look;

    if (skins.live)
        return 0;
    if (strlen(SK_SHEET) >= SHOW(RMGUI_SKIN_NAME_CAP))
        return -1;
    sk_pack();
    for (look = 0; look < SK_LOOKS; ++look) {
        if (rmgui_fb_alloc(&skins.sheet[look], SK_SHEET_W, sk_sheet_h) != 0) {
            sk_release();
            return -1;
        }
        sk_paint_sheet(&LOOKS[look], &skins.sheet[look]);
    }
    if (sk_emit() != 0) {
        note_diagnostic("the skin declaration outgrew its buffer");
        sk_release();
        return -1;
    }
    error[0] = '\0';
    if (SHOW(rmgui_style_decode_with_assets_kdl)(
            sk_document, strlen(sk_document), NULL, &sk_decoded, NULL,
            sk_declarations, SHOW(RMGUI_SKIN_MAX_ENTRIES), &skins.set, error,
            sizeof error) != 0) {
        note_diagnostic(error);
        sk_release();
        return -1;
    }
    for (look = 0; look < SK_LOOKS; ++look) {
        image.name = SK_SHEET;
        image.sheet = &skins.sheet[look];
        if (SHOW(rmgui_skin_bind)(&skins.set, &image, 1, sk_bound[look],
                                  SHOW(RMGUI_SKIN_MAX_ENTRIES),
                                  &skins.binding[look], error, sizeof error) != 0) {
            note_diagnostic(error);
            sk_release();
            return -1;
        }
    }
    for (i = 0; i < skins.set.count; ++i) {
        const rmgui_skin_t *e = &skins.set.entries[i];
        (void)named(SKIN_TARGET_NAMES, RMGUI_SKIN_TARGET_COUNT, e->target);
        (void)named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, e->part);
        (void)named(SKIN_MODE_NAMES, 2, e->mode);
        (void)named(SKIN_TINT_NAMES, 3, e->tint_kind);
    }
    skins.live = 1;
    return 0;
}

static void leave(void)
{
    if (!skins.live)
        return;
    sk_release();
}

/* ----------------------------------------------------------------- styles */

/* The look's ink and accent over the host's own metrics; the skinned side
 * is this copy, the plain side the host's declaration unchanged. */
static void sk_prepare(void)
{
    const sk_look_t *l = &LOOKS[sk_look];
    const rmgui_style_field_t *fields;
    size_t count = 0, i;

    sk_plain = g.style;
    sk_plain.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    sk_themed = g.style;
    sk_themed.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    sk_themed.colors.text = l->ink;
    sk_themed.colors.text_muted = l->muted;
    sk_themed.colors.border = l->edge;
    sk_themed.colors.border_strong = l->dim;
    sk_themed.colors.accent = l->accent[sk_palette];
    sk_themed.colors.focus = l->focus;
    sk_themed.button.text = l->ink;
    sk_themed.dropdown.text = l->ink;
    sk_themed.list_row.text = l->ink;
    sk_themed.list_row.text_selected = l->mark;
    sk_themed.list_row.text_disabled = l->dim;
    sk_themed.tab.text = l->ink;
    sk_themed.choice.text = l->ink;
    sk_themed.choice.text_disabled = l->dim;
    fields = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_CHOICE, &count);
    for (i = 0; i < count; ++i)
        if (strcmp(rmgui_style_field_name(&fields[i]), "mark") == 0) {
            (void)rmgui_style_field_set_color(&sk_themed, &fields[i], l->mark);
            break;
        }
    sk_themed.text_field.text = l->ink;
    sk_themed.text_field.text_disabled = l->dim;
    sk_themed.text_field.text_placeholder = l->muted;
    sk_themed.window.text = l->ink;
    sk_themed.window.text_disabled = l->dim;
    sk_themed.progress.text = l->ink;
}

/* One side of the comparison: skinned resolves with this page's binding of
 * the selected look, plain resolves with no skin set at all. */
static int sk_resolve(int skinned, rmgui_style_class_t class_id, unsigned states,
                      int scale_percent, rmgui_style_resolved_t *out)
{
    if (skinned)
        return SHOW(rmgui_style_resolve_with_skins)(
            &sk_themed, &skins.binding[sk_look], class_id,
            (rmgui_style_states_t)states, SHEET_FONT_PX, scale_percent, out);
    return SHOW(rmgui_style_resolve)(&sk_plain, class_id,
                                     (rmgui_style_states_t)states, SHEET_FONT_PX,
                                     scale_percent, out);
}

/* --------------------------------------------------------------- geometry */

static const char *const SK_BUTTON_LABELS[SK_BUTTONS] = {"Normal", "Hover", "Pressed",
                                                         "Disabled"};
static const char *const SK_TAB_LABELS[SK_TABS] = {"Alpha", "Beta", "Gamma"};
static const char *const SK_ROW_LABELS[SK_LIST_ROWS] = {"Row one", "Row two",
                                                        "Row three", "Row four",
                                                        "Row five"};
static const char *const SK_CHOICE_LABELS[SK_CHOICES] = {"Checked", "Unchecked",
                                                         "Radio on", "Radio off"};
static const char *const SK_TIER_LABELS[SK_TIER_BUTTONS] = {"100%", "150%", "200%"};
static const int SK_TIER_SCALES[SK_TIER_BUTTONS] = {100, 150, 200};

typedef struct {
    int btn_w[SK_BUTTONS], btn_h, field_h, dd_w, dd_h;
    int tab_w[SK_TABS], tab_h, row_h, choice_w, choice_h, slider_h, bar_h;
} sk_metrics_t;

/* One column's rects, relative to its top-left, at the live scale. */
typedef struct {
    int w, h, row_h, title_w, tier_label_y, tier_slot_w;
    rmgui_rect_t stage, frame;
    rmgui_rect_t button[SK_BUTTONS], field, dropdown;
    rmgui_rect_t tab[SK_TABS], tabs, panel, list, choice[SK_CHOICES];
    rmgui_rect_t slider, bar[2], tier[SK_TIER_BUTTONS];
} sk_geo_t;

static sk_geo_t sk_geo;
static int sk_org_x, sk_org_y;

static rmgui_rect_t sk_at(rmgui_rect_t r)
{
    r.x += sk_org_x;
    r.y += sk_org_y;
    return r;
}

static int sk_text_w(const char *text)
{
    return rmgui_font_measure(&g.font, text, strlen(text), body_px());
}

static int sk_measure(sk_metrics_t *m)
{
    static const char *const dropdown_labels[1] = {"Option"};
    rmgui_style_resolved_t rs = {0};
    rmgui_size_t size = {0};
    rmgui_paint_inset_t inset = {0};
    int i;

#define SK_METRIC(class_id)                                                    \
    rmgui_style_resolve(&g.style, class_id, 0, SHEET_FONT_PX, g.scale_percent, &rs)
    memset(m, 0, sizeof *m);
    if (SK_METRIC(RMGUI_STYLE_CLASS_BUTTON) != 0)
        return -1;
    m->btn_h = dpx(24);
    for (i = 0; i < SK_BUTTONS; ++i) {
        size = rmgui_button_measure(&g.font, &rs, SK_BUTTON_LABELS[i], 0);
        m->btn_w[i] = size.w;
        if (size.h > m->btn_h)
            m->btn_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_TEXT_FIELD) != 0)
        return -1;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &rs);
    m->field_h = rs.line_height + 2 * inset.y;
    if (SK_METRIC(RMGUI_STYLE_CLASS_DROPDOWN) != 0)
        return -1;
    size = rmgui_dropdown_measure(&g.font, &rs, dropdown_labels, 1);
    m->dd_w = size.w;
    m->dd_h = size.h;
    if (SK_METRIC(RMGUI_STYLE_CLASS_TAB) != 0)
        return -1;
    for (i = 0; i < SK_TABS; ++i) {
        size = rmgui_tab_measure(&g.font, &rs, SK_TAB_LABELS[i]);
        m->tab_w[i] = size.w;
        if (size.h > m->tab_h)
            m->tab_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_LIST_ROW) != 0)
        return -1;
    for (i = 0; i < SK_LIST_ROWS; ++i) {
        size = rmgui_list_row_measure(&g.font, &rs, SK_ROW_LABELS[i]);
        if (size.h > m->row_h)
            m->row_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_CHOICE) != 0)
        return -1;
    for (i = 0; i < SK_CHOICES; ++i) {
        size = rmgui_choice_measure(&g.font, &rs, g.scale_percent, SK_CHOICE_LABELS[i]);
        if (size.w > m->choice_w)
            m->choice_w = size.w;
        if (size.h > m->choice_h)
            m->choice_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_SLIDER) != 0)
        return -1;
    m->slider_h = rmgui_slider_measure(&rs).h;
    if (SK_METRIC(RMGUI_STYLE_CLASS_PROGRESS) != 0)
        return -1;
    {
        rmgui_size_t minimum = {0, 0}, preferred = {0, 0};
        if (rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &minimum,
                                   &preferred) != 0)
            return -1;
        m->bar_h = preferred.h;
    }
#undef SK_METRIC
    return 0;
}

/* Arranges one column `w` wide: caption, stage, a window holding every
 * widget, then the tier row. Pure function of the width, the font and the
 * scale, so the build, the paint and the hotspots agree. */
static int sk_layout_column(int w)
{
    sk_metrics_t m = {0};
    rmgui_style_resolved_t rs = {0};
    rmgui_window_frame_window_t win;
    rmgui_size_t chrome = {0};
    int pad = dpx(MARGIN), gap = dpx(ROW_GAP);
    int lh = rmgui_font_line_height(body_px());
    int cx, cy, cw, x, y, i, row, dd, inner_h, list_w, right, bar_w, content_h;
    int slot = 0;

    memset(&sk_geo, 0, sizeof sk_geo);
    memset(&win, 0, sizeof win);
    if (sk_measure(&m) != 0 ||
        rmgui_style_resolve(&g.style, RMGUI_STYLE_CLASS_WINDOW, 0, SHEET_FONT_PX,
                            g.scale_percent, &rs) != 0)
        return -1;
    sk_geo.w = w;
    sk_geo.row_h = m.row_h;
    sk_geo.title_w = rmgui_font_measure(&g.font, SK_TITLE, strlen(SK_TITLE), rs.font_px);
    sk_geo.stage = (rmgui_rect_t){0, lh + gap, w, 0};
    sk_geo.frame = (rmgui_rect_t){pad, sk_geo.stage.y + pad, w - 2 * pad, dpx(400)};
    if (rmgui_window_frame_arrange(&rs, sk_geo.frame, sk_geo.title_w, SK_FRAME_FLAGS, 0,
                                   &win) != 0)
        return -1;
    cx = win.content.x + pad;
    cy = win.content.y + pad;
    cw = win.content.w - 2 * pad;
    if (cw < dpx(120))
        return -1;

    x = cx;
    y = cy;
    for (i = 0; i < SK_BUTTONS; ++i) {
        if (x > cx && x + m.btn_w[i] > cx + cw) {
            x = cx;
            y += m.btn_h + gap;
        }
        sk_geo.button[i] = (rmgui_rect_t){x, y, m.btn_w[i], m.btn_h};
        x += m.btn_w[i] + gap;
    }
    y += m.btn_h + gap;

    row = m.field_h > m.dd_h ? m.field_h : m.dd_h;
    dd = m.dd_w > cw * 2 / 5 ? m.dd_w : cw * 2 / 5;
    sk_geo.field = (rmgui_rect_t){cx, y + (row - m.field_h) / 2, cw - dd - gap, m.field_h};
    sk_geo.dropdown = (rmgui_rect_t){cx + cw - dd, y + (row - m.dd_h) / 2, dd, m.dd_h};
    y += row + gap;

    x = cx;
    for (i = 0; i < SK_TABS; ++i) {
        sk_geo.tab[i] = (rmgui_rect_t){x, y, m.tab_w[i], m.tab_h};
        x += m.tab_w[i];
    }
    sk_geo.tabs = (rmgui_rect_t){cx, y, cw, m.tab_h};
    y += m.tab_h;

    inner_h = 3 * m.row_h > SK_CHOICES * m.choice_h ? 3 * m.row_h : SK_CHOICES * m.choice_h;
    list_w = sk_clamp(cw - 3 * pad - m.choice_w, dpx(90), dpx(150));
    sk_geo.panel = (rmgui_rect_t){cx, y, cw, inner_h + 2 * pad};
    sk_geo.list = (rmgui_rect_t){cx + pad, y + pad, list_w, 3 * m.row_h};
    right = cx + pad + list_w + pad;
    for (i = 0; i < SK_CHOICES; ++i)
        sk_geo.choice[i] = (rmgui_rect_t){right, y + pad + i * m.choice_h,
                                          cx + cw - pad - right, m.choice_h};
    y += sk_geo.panel.h + gap;

    sk_geo.slider = (rmgui_rect_t){cx, y, cw, m.slider_h};
    y += m.slider_h + gap;
    bar_w = (cw - gap) / 2;
    sk_geo.bar[0] = (rmgui_rect_t){cx, y, bar_w, m.bar_h};
    sk_geo.bar[1] = (rmgui_rect_t){cx + bar_w + gap, y, cw - bar_w - gap, m.bar_h};
    y += m.bar_h;

    content_h = y + pad - win.content.y;
    chrome = rmgui_window_frame_measure(&rs, sk_geo.title_w, (rmgui_size_t){1, content_h},
                                        SK_FRAME_FLAGS);
    if (chrome.h <= 0)
        return -1;
    sk_geo.frame.h = chrome.h;
    sk_geo.stage.h = chrome.h + 2 * pad;

    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        int label_w = sk_text_w(SK_TIER_LABELS[i]) + dpx(4);
        if (label_w > slot)
            slot = label_w;
    }
    sk_geo.tier_slot_w = slot;
    y = sk_geo.stage.y + sk_geo.stage.h + gap;
    x = 0;
    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        int width = dpx(36) * SK_TIER_SCALES[i] / 100;
        int height = dpx(28) * SK_TIER_SCALES[i] / 100;
        int slot_w = width > slot ? width : slot;
        sk_geo.tier[i] = (rmgui_rect_t){x + (slot_w - width) / 2,
                                       y + dpx(56) - height, width, height};
        x += slot_w + gap;
    }
    sk_geo.tier_label_y = y + dpx(56) + dpx(2);
    sk_geo.h = sk_geo.tier_label_y + lh + gap;
    return 0;
}

/* The compact atlas of every declared part at tier 100. */
static int sk_atlas_per_row(int w)
{
    int per = (w + dpx(4)) / (dpx(26) + dpx(4));
    return per < 1 ? 1 : per;
}

static int sk_atlas_h(int w)
{
    int count = (int)(skins.set.count / SK_TIERS);
    int per = sk_atlas_per_row(w);
    int rows = (count + per - 1) / per;
    return rmgui_font_line_height(body_px()) + dpx(ROW_GAP) + rows * (dpx(22) + dpx(4));
}

/* ----------------------------------------------------------------- paint */

static void sk_label(rmgui_rect_t box, rmgui_rect_t clip, int x, const char *text)
{
    rmgui_paint_text(&g.fb, &g.font, box, clip, x, box.y, text, strlen(text), body_px(),
                     g.style.colors.text);
}

static void sk_paint_stage(int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t stage = sk_at(sk_geo.stage);

    if (sk_resolve(skinned, skinned ? RMGUI_STYLE_CLASS_WINDOW : RMGUI_STYLE_CLASS_TEXT_FIELD,
                   0, g.scale_percent, &rs) != 0)
        return;
    if (skinned)
        (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, RMGUI_SKIN_TARGET_BACKDROP,
                                     RMGUI_SKIN_PART_FACE, 0, stage, clip, stage.x,
                                     stage.y);
    else
        rmgui_paint_box_clipped(&g.fb, stage, clip, &rs);
}

static void sk_paint_window(int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_window_frame_window_t win;
    rmgui_window_frame_t self;
    rmgui_color_t fill = skinned ? LOOKS[sk_look].stripe_a : g.style.colors.panel;

    memset(&win, 0, sizeof win);
    memset(&self, 0, sizeof self);
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_WINDOW, 0, g.scale_percent, &rs) != 0 ||
        rmgui_window_frame_arrange(&rs, sk_at(sk_geo.frame), sk_geo.title_w, SK_FRAME_FLAGS,
                                   0, &win) != 0)
        return;
    fill.a = 255;
    rmgui_fb_fill_rect(&g.fb, rmgui_rect_intersect(win.frame, clip), fill);
    self.hover = RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE;
    self.group_hover = 1;
    SHOW(rmgui_window_frame_paint)(&g.fb, &g.font, &rs, &win, clip, SK_TITLE, &self);
    if (skinned)
        (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, RMGUI_SKIN_TARGET_WINDOW,
                                     RMGUI_SKIN_PART_BODY, 0, win.content, clip,
                                     win.content.x, win.content.y);
}

static void sk_paint_buttons(int skinned, rmgui_rect_t clip)
{
    static const unsigned states[SK_BUTTONS] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_DISABLED};
    rmgui_style_resolved_t rs = {0};
    int i;

    for (i = 0; i < SK_BUTTONS; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_BUTTON, states[i], g.scale_percent,
                       &rs) == 0)
            rmgui_button_paint(&g.fb, &g.font, &rs, sk_at(sk_geo.button[i]), clip,
                               SK_BUTTON_LABELS[i]);
}

static void sk_paint_form(int skinned, rmgui_rect_t clip)
{
    static rmgui_field_t field;
    static rmgui_field_layout_t layout;
    static char text[32];
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t box = sk_at(sk_geo.field);

    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_TEXT_FIELD, 0, g.scale_percent, &rs) == 0) {
        (void)snprintf(text, sizeof text, "%s", "Skin field");
        if (rmgui_field_bind(&field, text, sizeof text - 1) == 0) {
            rmgui_field_metrics_t metrics = {&g.font, rs.font_px, rs.line_height, 1,
                                             g.scale_percent, 1};
            if (rmgui_field_layout(&field, &metrics,
                                   rmgui_paint_content_box(
                                       box, rmgui_paint_face_inset(
                                                RMGUI_STYLE_CLASS_TEXT_FIELD, &rs)),
                                   &layout) == 0)
                rmgui_field_paint(&g.fb, &g.font, &rs, box, clip, &field, &layout,
                                  RMGUI_FIELD_CARET_HIDDEN);
        }
    }
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_DROPDOWN, 0, g.scale_percent, &rs) == 0)
        rmgui_dropdown_paint(&g.fb, &g.font, &rs, sk_at(sk_geo.dropdown), clip, "Option");
}

static void sk_paint_tabs(int skinned, rmgui_rect_t clip)
{
    static const unsigned states[SK_TABS] = {0, RMGUI_STYLE_STATE_SELECTED,
                                             RMGUI_STYLE_STATE_HOVER};
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t panel = sk_at(sk_geo.panel);
    int i;

    if (skinned) {
        if (sk_resolve(1, RMGUI_STYLE_CLASS_TAB, 0, g.scale_percent, &rs) == 0)
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, RMGUI_SKIN_TARGET_PANEL,
                                         RMGUI_SKIN_PART_FACE, 0, panel, clip, panel.x,
                                         panel.y);
    } else if (sk_resolve(0, RMGUI_STYLE_CLASS_TEXT_FIELD, 0, g.scale_percent, &rs) == 0) {
        rmgui_paint_box_clipped(&g.fb, panel, clip, &rs);
    }
    for (i = 0; i < SK_TABS; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_TAB, states[i], g.scale_percent, &rs) == 0)
            rmgui_tab_paint(&g.fb, &g.font, &rs, sk_at(sk_geo.tab[i]), clip,
                            SK_TAB_LABELS[i]);
    if (!skinned && sk_resolve(0, RMGUI_STYLE_CLASS_TAB, 0, g.scale_percent, &rs) == 0)
        rmgui_tab_paint_shelf(&g.fb, &rs, sk_at(sk_geo.tabs), clip, sk_at(sk_geo.tab[1]));
}

static void sk_paint_list(int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_scroll_t scroll;
    rmgui_rect_t outer = sk_at(sk_geo.list), view;
    int i;

    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    scroll.scale_percent = g.scale_percent;
    scroll.style = skinned ? &sk_themed : &sk_plain;
    rmgui_scroll_layout(&scroll, outer.w, SK_LIST_ROWS * sk_geo.row_h, outer);
    (void)rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_Y, sk_geo.row_h);
    scroll.vertical.hover = (uint8_t)RMGUI_SCROLL_PART_THUMB;
    view = rmgui_rect_intersect((rmgui_rect_t){outer.x, outer.y, scroll.viewport_w,
                                               scroll.viewport_h}, clip);
    for (i = 0; i < SK_LIST_ROWS; ++i) {
        unsigned state = i == 2 ? RMGUI_STYLE_STATE_HOVER
                                : i == 3 ? RMGUI_STYLE_STATE_SELECTED : 0u;
        rmgui_rect_t row = {outer.x, outer.y + i * sk_geo.row_h - scroll.offset_y,
                            scroll.viewport_w, sk_geo.row_h};
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_LIST_ROW, state, g.scale_percent, &rs) == 0)
            rmgui_list_row_paint(&g.fb, &g.font, &rs, row, view, SK_ROW_LABELS[i]);
    }
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_SCROLLBAR, 0, g.scale_percent, &rs) == 0)
        SHOW(rmgui_scroll_paint_styled)(&g.fb, &scroll, clip, &rs);
}

static void sk_paint_choices(int skinned, rmgui_rect_t clip)
{
    static const unsigned states[SK_CHOICES] = {RMGUI_STYLE_STATE_SELECTED, 0,
                                                RMGUI_STYLE_STATE_SELECTED, 0};
    rmgui_style_resolved_t rs = {0};
    int i;

    for (i = 0; i < SK_CHOICES; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_CHOICE, states[i], g.scale_percent,
                       &rs) == 0)
            rmgui_choice_paint(&g.fb, &g.font, &rs, g.scale_percent,
                               sk_at(sk_geo.choice[i]), clip,
                               i < 2 ? RMGUI_CHOICE_KIND_CHECK : RMGUI_CHOICE_KIND_RADIO,
                               SK_CHOICE_LABELS[i]);
}

static void sk_paint_meters(int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_slider_t slider;
    rmgui_progress_t bar;
    int i;

    memset(&slider, 0, sizeof slider);
    memset(&bar, 0, sizeof bar);
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_SLIDER, 0, g.scale_percent, &rs) == 0 &&
        rmgui_slider_init(&slider, 0, 100, 60) == 0)
        rmgui_slider_paint(&g.fb, &rs, sk_at(sk_geo.slider), clip, &slider, NULL, 0);
    for (i = 0; i < 2; ++i) {
        rmgui_rect_t rect = sk_at(sk_geo.bar[i]);
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_PROGRESS, 0, g.scale_percent, &rs) != 0 ||
            rmgui_progress_init(&bar, 100, i == 0 ? 62u : 38u, RMGUI_PROGRESS_DETERMINATE,
                                RMGUI_PROGRESS_HORIZONTAL, NULL) != 0)
            continue;
        rs.fill_mode = i == 0 ? RMGUI_PROGRESS_FILL_SMOOTH : RMGUI_PROGRESS_FILL_BARBERSHOP;
        rs.skin_origin_x = rect.x;
        rs.skin_origin_y = rect.y;
        bar.reduced_motion = 1;
        SHOW(rmgui_progress_paint)(&g.fb, &g.font, &rs, rect, clip, &bar, NULL);
    }
}

static void sk_paint_tiers(int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    int i;

    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        rmgui_rect_t box = sk_at(sk_geo.tier[i]);
        rmgui_rect_t slot = {box.x + box.w / 2 - sk_geo.tier_slot_w / 2,
                             sk_org_y + sk_geo.tier_label_y, sk_geo.tier_slot_w,
                             rmgui_font_line_height(body_px())};
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_BUTTON, 0,
                       SK_TIER_SCALES[i] * g.scale_percent / 100, &rs) == 0)
            rmgui_button_paint(&g.fb, &g.font, &rs, box, clip, "Go");
        sk_label(slot, clip, slot.x + (slot.w - sk_text_w(SK_TIER_LABELS[i])) / 2,
                 SK_TIER_LABELS[i]);
    }
}

static void sk_paint_column(const rmgui_layout_snapshot_node_t *node, int skinned)
{
    rmgui_rect_t clip = node->clip, caption;
    char text[64];

    if (!node->visible || sk_layout_column(node->rect.w) != 0)
        return;
    sk_prepare();
    sk_org_x = node->rect.x;
    sk_org_y = node->rect.y;
    caption = sk_at((rmgui_rect_t){0, 0, sk_geo.w, rmgui_font_line_height(body_px())});
    if (skinned)
        (void)snprintf(text, sizeof text, "Skinned: %s, %s tint", LOOKS[sk_look].name,
                       LOOKS[sk_look].tint_name[sk_palette]);
    else
        (void)snprintf(text, sizeof text, "%s", "Procedural: no skins");
    sk_label(caption, clip, caption.x, text);
    sk_paint_stage(skinned, clip);
    sk_paint_window(skinned, clip);
    sk_paint_buttons(skinned, clip);
    sk_paint_form(skinned, clip);
    sk_paint_tabs(skinned, clip);
    sk_paint_list(skinned, clip);
    sk_paint_choices(skinned, clip);
    sk_paint_meters(skinned, clip);
    sk_paint_tiers(skinned, clip);
}

static void sk_paint_atlas(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t clip = node->clip, caption = node->rect;
    int lh = rmgui_font_line_height(body_px());
    int sw = dpx(26), sh = dpx(22), gap = dpx(4);
    int per = sk_atlas_per_row(node->rect.w);
    rmgui_color_t chip = g.style.colors.panel;
    char text[96];
    int n = 0;
    size_t i;

    if (!node->visible)
        return;
    sk_prepare();
    caption.h = lh;
    (void)snprintf(text, sizeof text, "%u declared parts at tier 100, painted at %d%%",
                   (unsigned)(skins.set.count / SK_TIERS), g.scale_percent);
    sk_label(caption, clip, caption.x, text);
    chip.a = 255;
    if (sk_resolve(1, RMGUI_STYLE_CLASS_BUTTON, 0, g.scale_percent, &rs) != 0)
        return;
    for (i = 0; i < skins.set.count; ++i) {
        const rmgui_skin_t *e = &skins.set.entries[i];
        rmgui_rect_t swatch;
        if (e->tier_percent != 100)
            continue;
        swatch = (rmgui_rect_t){node->rect.x + (n % per) * (sw + gap),
                                node->rect.y + lh + dpx(ROW_GAP) + (n / per) * (sh + gap),
                                sw, sh};
        rmgui_fb_fill_rect(&g.fb, rmgui_rect_intersect(swatch, clip), chip);
        (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, (rmgui_skin_target_t)e->target,
                                     (rmgui_skin_part_t)e->part, e->states, swatch, clip,
                                     swatch.x, swatch.y);
        ++n;
    }
}

static void sk_toggle_label(int cell, char *out, size_t cap)
{
    if (cell == SK_CELL_THEME)
        (void)snprintf(out, cap, "Look: %s", LOOKS[sk_look].name);
    else
        (void)snprintf(out, cap, "Palette: %s", LOOKS[sk_look].tint_name[sk_palette]);
}

static void sk_paint_toggle(const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs = {0};
    char label[64];

    sk_toggle_label(cell, label, sizeof label);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)skins.buttons[cell].states,
                &rs) == 0)
        rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip, label);
}

static void paint(size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!skins.live)
        return;
    switch (cell) {
    case SK_CELL_THEME:
    case SK_CELL_PALETTE:
        sk_paint_toggle(node, cell);
        break;
    case SK_CELL_VIEWPORT:
        paint_scroll_default(rmgui_layout_scroll_state(&g.kernel, skins.scroll), node->clip,
                             &g.style);
        break;
    case SK_CELL_PLAIN:
        sk_paint_column(node, 0);
        break;
    case SK_CELL_SKINNED:
        sk_paint_column(node, 1);
        break;
    case SK_CELL_ATLAS:
        sk_paint_atlas(node);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ build */

/* The widest label either toggle can show, whatever the look or palette. */
static int sk_toggle_w(void)
{
    rmgui_style_resolved_t rs = {0};
    char label[64];
    int w = dpx(TOGGLE_W), i, j;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &rs) != 0)
        return w;
    for (i = 0; i < SK_LOOKS; ++i) {
        (void)snprintf(label, sizeof label, "Look: %s", LOOKS[i].name);
        if (rmgui_button_measure(&g.font, &rs, label, 0).w > w)
            w = rmgui_button_measure(&g.font, &rs, label, 0).w;
        for (j = 0; j < 2; ++j) {
            (void)snprintf(label, sizeof label, "Palette: %s", LOOKS[i].tint_name[j]);
            if (rmgui_button_measure(&g.font, &rs, label, 0).w > w)
                w = rmgui_button_measure(&g.font, &rs, label, 0).w;
        }
    }
    return w;
}

static int sk_add_box(int parent, unsigned serial, rmgui_layout_node_kind_t kind,
                      rmgui_layout_align_t align, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, SK_BOX_BASE + serial), kind);
    node.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(ROW_GAP);
    node.min_w = 0;
    node.align = align;
    return node_append(&node, parent, out_index);
}

static int sk_add_cell(int parent, int cell, int w, int h)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = w;
    node.preferred_h = h;
    return exhibit_node(&node, parent, cell, &skins.nodes[cell]);
}

static int sk_add_toggle(int parent, int cell, int w)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node.preferred_w = w;
    node.preferred_h = dpx(TOGGLE_H);
    node.focusable = 1;
    return exhibit_node(&node, parent, cell, &skins.nodes[cell]);
}

static int sk_add_viewport(int parent, size_t *out_index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, SK_CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_scroll_t scroll;

    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll, &skins.scroll) != 0)
        return -1;
    node.scroll = skins.scroll;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return exhibit_node(&node, parent, SK_CELL_VIEWPORT, out_index);
}

static int build(int parent)
{
    rmgui_layout_node_t row_node;
    size_t toolbar = 0, viewport = 0, content = 0, row = 0;
    int avail, column_w, cell;

    if (enter() != 0)
        return -1;
    memset(skins.nodes, 0, sizeof skins.nodes);
    avail = g.fb.width - 2 * dpx(MARGIN) - dpx(RMGUI_SCROLL_BAR_WIDTH);
    column_w = (avail - dpx(MARGIN)) / 2;
    if (column_w > dpx(SK_COLUMN_MAX_W))
        column_w = dpx(SK_COLUMN_MAX_W);
    if (sk_layout_column(column_w) != 0)
        return -1;
    if (add_paragraph(parent,
                      "The same widgets, painted without skins (left) and through bound "
                      "skins (right). The art is generated on entry; Palette swaps the "
                      "accent role over the same artwork.",
                      -1, 1, 0, 0) != 0 ||
        sk_add_box(parent, 1, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_START,
                   &toolbar) != 0)
        return -1;
    for (cell = SK_CELL_THEME; cell <= SK_CELL_PALETTE; ++cell)
        if (sk_add_toggle((int)toolbar, cell, sk_toggle_w()) != 0)
            return -1;
    if (sk_add_viewport(parent, &viewport) != 0 ||
        sk_add_box((int)viewport, 2, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_ALIGN_STRETCH,
                   &content) != 0)
        return -1;
    row_node = node_new(node_id(TAG_EXHIBIT, SK_BOX_BASE + 3u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row_node.gap = dpx(MARGIN);
    row_node.min_w = 0;
    row_node.align = RMGUI_LAYOUT_ALIGN_START;
    row_node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row_node, (int)content, &row) != 0 ||
        sk_add_cell((int)row, SK_CELL_PLAIN, column_w, sk_geo.h) != 0 ||
        sk_add_cell((int)row, SK_CELL_SKINNED, column_w, sk_geo.h) != 0 ||
        sk_add_cell((int)content, SK_CELL_ATLAS, 0, sk_atlas_h(avail)) != 0)
        return -1;
    return 0;
}

/* ------------------------------------------------------------------ input */

static int event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;

    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == SK_CELL_VIEWPORT) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, skins.scroll), in);
        note_result("skins-scroll", result);
        return result.consumed;
    }
    if (!skins.live || (cell != SK_CELL_THEME && cell != SK_CELL_PALETTE))
        return 0;
    result = rmgui_button_input(&skins.buttons[cell], node_rect(index), in);
    note_result(cell == SK_CELL_THEME ? "skins-theme" : "skins-palette", result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        if (cell == SK_CELL_THEME)
            sk_look ^= 1;
        else
            sk_palette ^= 1;
    }
    return result.consumed;
}

/* -------------------------------------------------------------- hotspots */

#define SK_SAMPLES 4

/* A 3 px target on a point of one side's button face or progress fill: the
 * pixels a gate compares across looks and palettes. Only published while
 * the point is inside the scroll viewport. */
static int sk_push_sample(int side, int part, rmgui_rect_t at, char *label, size_t cap)
{
    static const char *const sides[2] = {"plain", "skinned"};
    static const char *const parts[2] = {"button", "fill"};
    int size = dpx(3);
    int x = at.x + (part == 0 ? dpx(5) : at.w * 3 / 10);
    int y = at.y + at.h / 2;
    rmgui_rect_t viewport = node_rect(skins.nodes[SK_CELL_VIEWPORT]);

    if (!rect_contains(viewport, x, y))
        return 0;
    (void)snprintf(label, cap, "side=%s part=%s", sides[side], parts[part]);
    return push_hotspot("skins-sample", label, g.page,
                        (rmgui_rect_t){x - size / 2, y - size / 2, size, size});
}

static int sk_push_samples(void)
{
    static char labels[SK_SAMPLES][48];
    int side;

    for (side = 0; side < 2; ++side) {
        rmgui_rect_t column = node_rect(skins.nodes[side == 0 ? SK_CELL_PLAIN : SK_CELL_SKINNED]);
        if (column.w <= 0 || sk_layout_column(column.w) != 0)
            continue;
        sk_org_x = column.x;
        sk_org_y = column.y;
        if (sk_push_sample(side, 0, sk_at(sk_geo.button[0]), labels[side * 2], sizeof labels[0]) != 0 ||
            sk_push_sample(side, 1, sk_at(sk_geo.bar[0]), labels[side * 2 + 1], sizeof labels[0]) != 0)
            return -1;
    }
    return 0;
}

static int hotspots(void)
{
    static char theme_label[96], palette_label[96];

    if (!skins.live || skins.nodes[SK_CELL_THEME] == 0)
        return 0;
    (void)snprintf(theme_label, sizeof theme_label, "theme=%d look=%s bound=%d entries=%lu",
                   sk_look, LOOKS[sk_look].token, skins.binding[sk_look].count != 0,
                   (unsigned long)skins.set.count);
    (void)snprintf(palette_label, sizeof palette_label,
                   "palette=%d bound=%d entries=%lu", sk_palette,
                   skins.binding[sk_look].count != 0, (unsigned long)skins.set.count);
    if (push_hotspot("skins-theme", theme_label, g.page, node_rect(skins.nodes[SK_CELL_THEME])) != 0 ||
        push_hotspot("skins-palette", palette_label, g.page,
                     node_rect(skins.nodes[SK_CELL_PALETTE])) != 0)
        return -1;
    return sk_push_samples();
}

const page_hooks_t SKINS_PAGE = {build, paint, event, hotspots, leave, NULL, NULL, NULL};
