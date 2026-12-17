#ifndef RMGUI_SKIN_ART_H
#define RMGUI_SKIN_ART_H

#include "skin.h"
#include "draw.h"
#include "scroll.h"
#include <stdio.h>
#include <string.h>

enum {
    SK_BEVEL = 1, SK_FLAT, SK_RETRO, SK_EXPERIENCE, SK_LION, SK_REMIX, SK_GLOBAL_COUNT
};
#define GH RMGUI_STYLE_STATE_HOVER
#define GP RMGUI_STYLE_STATE_PRESSED
#define GF RMGUI_STYLE_STATE_FOCUSED
#define GD RMGUI_STYLE_STATE_DISABLED
#define GS RMGUI_STYLE_STATE_SELECTED
#define GA RMGUI_STYLE_STATE_DEFAULT
#define GI RMGUI_STYLE_STATE_INACTIVE
#define G_ALL (GH | GP | GF | GD | GS | GA)

/* Material colours are derived only from scheme roles, never fixed RGB.
 * base/panel use PANEL, surface uses RAISED, shadow uses BORDER_STRONG;
 * foreground/muted use TEXT/TEXT_MUTED; decorative string/number hues use
 * the scheme's Base16 base0b/base09. Blends preserve these dependencies. */
typedef struct {
    rmgui_color_t base, surface, panel, border, shadow, background;
    rmgui_color_t foreground, muted, accent, focus;
    rmgui_color_t decorative_string, decorative_number;
} sk_material_palette_t;

static inline sk_material_palette_t sk_palette_roles(const rmgui_style_snapshot_t *style)
{
    sk_material_palette_t p = {0};
    p.base = p.panel = style->colors.panel;
    p.surface = style->colors.raised;
    p.border = style->colors.border;
    p.shadow = style->colors.border_strong;
    p.background = style->colors.background;
    p.foreground = style->colors.text;
    p.muted = style->colors.text_muted;
    p.accent = style->colors.accent;
    p.focus = style->colors.focus;
    return p;
}

typedef struct {
    uint8_t width, height, radius, border, thumb, caption, tile;
    void (*paint)(int skin, rmgui_fb_t *fb, const rmgui_skin_t *entry);
    void (*configure)(rmgui_skin_t *entry, int *width, int *height, int *ix, int *iy);
} sk_global_style_t;

typedef enum {
    SK_MATERIAL_METAL, SK_MATERIAL_GLASS, SK_MATERIAL_GEL,
    SK_MATERIAL_PINSTRIPE, SK_MATERIAL_AQUA_CAPSULE,
    SK_MATERIAL_COUNT
} sk_material_id_t;

#define SK_MATERIAL_CORNER_TL 0x01u
#define SK_MATERIAL_CORNER_TR 0x02u
#define SK_MATERIAL_CORNER_BL 0x04u
#define SK_MATERIAL_CORNER_BR 0x08u
#define SK_MATERIAL_CORNERS_ALL 0x0fu

/* Device-pixel geometry; scale_percent > 0, radius/border >= 0, pitch > 0.
 * phase is a common frame-local texture origin, shared by title/toolbar/status.
 * vertical selects the long axis of capsule/gel art. State selection affects
 * structure and role blends, never introduces an independent colour palette. */
typedef struct {
    int scale_percent, phase_x, phase_y;
    int radius_px, border_px, pitch_px;
    rmgui_style_states_t states;
    uint8_t rounded_corners, vertical;
    /* Aqua capsule: the highlight across the short axis fades to the body tone
     * instead of ending in a hard edge; for art stretched along its long axis,
     * where an edge would read as a line drawn along the whole length. */
    uint8_t smooth_gloss;
} sk_material_spec_t;

#define SK_GLOBAL_SHEET_W 1024
#define SK_TIERS 3
static const int SK_TIER_PERCENT[SK_TIERS] = {100, 150, 200};
/* Scales rmgui_skin_builtin_create_scaled generates a native tier for. */
#define SK_NATIVE_MIN_PERCENT 50
#define SK_NATIVE_MAX_PERCENT 400

static inline int sk_px(int logical, int tier)
{
    return (logical * tier + 50) / 100;
}

static inline int sk_clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static inline uint8_t sk_u8(int v)
{
    return (uint8_t)sk_clamp(v, 0, 255);
}

static inline unsigned sk_isqrt(unsigned n)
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

static inline void sk_put(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
{
    uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

static inline rmgui_draw_point_t sk_point(rmgui_rect_t r, int fx, int fy)
{
    rmgui_draw_point_t p;
    p.x_q16 = (r.x * 64 + r.w * fx) * 1024;
    p.y_q16 = (r.y * 64 + r.h * fy) * 1024;
    return p;
}

/* Two rounded strokes meeting at the same vertex, on transparent artwork. */
static inline void sk_rounded_angle(rmgui_fb_t *fb, rmgui_rect_t r,
    rmgui_draw_point_t start, rmgui_draw_point_t elbow, rmgui_draw_point_t end,
    int32_t width, rmgui_color_t ink)
{
    rmgui_draw_aa_line(fb, r, start, elbow, width, RMGUI_DRAW_CAP_ROUND, ink, RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_line(fb, r, elbow, end, width, RMGUI_DRAW_CAP_ROUND, ink, RMGUI_DRAW_MODE_OVER);
}

static inline int sk_global_choice_mark(unsigned part)
{
    return part == RMGUI_SKIN_PART_CHECK_MARK || part == RMGUI_SKIN_PART_RADIO_MARK;
}

static inline void sk_draw_glyph(rmgui_fb_t *fb, rmgui_rect_t r, int art,
                          rmgui_color_t ink, int tier)
{
    int32_t width = (int32_t)tier * 1114;
    int th = tier < 150 ? 1 : 2;
    int x0 = r.x + r.w * 17 / 64, x1 = r.x + r.w * 47 / 64;
    int y0 = r.y + r.h * 17 / 64, y1 = r.y + r.h * 47 / 64;
    int i;

    switch (art) {
    case RMGUI_SKIN_PART_CLOSE_GLYPH:
        rmgui_draw_aa_line(fb, r, sk_point(r, 19, 19), sk_point(r, 45, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_line(fb, r, sk_point(r, 45, 19), sk_point(r, 19, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
        rmgui_draw_aa_line(fb, r, sk_point(r, 17, 44), sk_point(r, 47, 44), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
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

typedef struct {
    uint8_t target, part, states, inactive;
} sk_global_part_t;

#define G_PART(target, part, states, inactive) \
    {RMGUI_SKIN_TARGET_##target, RMGUI_SKIN_PART_##part, states, inactive}

/* Every normalized interaction state, plus orthogonal inactive window states. */
static const sk_global_part_t GLOBAL_PARTS[] = {
    G_PART(BUTTON, FACE, G_ALL, 0),
    G_PART(DROPDOWN, FACE, G_ALL, 0),
    G_PART(SLIDER, TRACK, G_ALL, 0),
    G_PART(SLIDER, FILL, G_ALL, 0),
    G_PART(SLIDER, THUMB, G_ALL, 0),
    G_PART(CHOICE, INDICATOR, G_ALL, 0),
    G_PART(CHOICE, RADIO_INDICATOR, G_ALL, 0),
    /* Selected marks have no perimeter: hover and press resolve to their own mark. */
    G_PART(CHOICE, CHECK_MARK, GS | GH | GP | GD, 0),
    G_PART(CHOICE, RADIO_MARK, GS | GH | GP | GD, 0),
    G_PART(LIST_ROW, FACE, G_ALL, 0),
    G_PART(LIST_ROW, MENU_ITEM, G_ALL, 0),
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
    G_PART(SCROLLBAR, THUMB_HORIZONTAL, GH | GP | GD, 0),
    G_PART(SCROLLBAR, TRACK_HORIZONTAL, GH | GP | GD, 0),
    G_PART(PANEL, FACE, G_ALL, 0),
    G_PART(BACKDROP, FACE, G_ALL, 1)
};

static inline int sk_global_glyph(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE_GLYPH &&
           part <= RMGUI_SKIN_PART_RESTORE_GLYPH;
}

static inline int sk_global_arrow(unsigned part)
{
    return part >= RMGUI_SKIN_PART_ARROW_UP && part <= RMGUI_SKIN_PART_ARROW_RIGHT;
}

static inline int sk_global_caption(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE && part <= RMGUI_SKIN_PART_RESTORE;
}

static inline unsigned sk_global_role(const rmgui_skin_t *e)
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

static inline void sk_global_tint(int skin, rmgui_skin_t *e)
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

static inline void sk_role_ramp(rmgui_skin_t *e, unsigned low_role, unsigned high_role)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_RAMP;
    e->tint_role = (uint8_t)high_role;
    e->tint = (rmgui_color_t){(uint8_t)low_role, 0, 0, 255};
}

static inline void sk_role_bevel(rmgui_skin_t *e, unsigned edge_a, unsigned face, unsigned edge_b)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_BEVEL;
    e->tint_role = (uint8_t)face;
    e->tint = (rmgui_color_t){(uint8_t)edge_a, (uint8_t)edge_b, 0, 255};
}

static inline void sk_global_geometry(const sk_global_style_t *s, int skin, rmgui_skin_t *e, int *w, int *h,
                               int *ix, int *iy)
{
    int radius = s->radius;
    *w = s->width;
    *h = s->height;
    *ix = *iy = radius > s->border ? radius : s->border;
    if (sk_global_arrow(e->part)) {
        *w = *h = skin >= SK_EXPERIENCE ? RMGUI_SCROLL_BAR_WIDTH : 18;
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

static inline int sk_global_part_enabled(const sk_global_part_t *part, int skin)
{
    /* Only Lion's menus differ from its list rows; elsewhere MENU_ITEM falls back to FACE. */
    if (part->part == RMGUI_SKIN_PART_MENU_ITEM) return skin == SK_LION;
    if ((part->part == RMGUI_SKIN_PART_TOOLBAR || part->part == RMGUI_SKIN_PART_STATUS ||
         part->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL ||
         part->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL ||
         sk_global_choice_mark(part->part)) &&
        skin != SK_LION && skin != SK_EXPERIENCE) return 0;
    return part->target != RMGUI_SKIN_TARGET_TAB ||
        part->part == RMGUI_SKIN_PART_FACE || skin == SK_LION;
}

/* Exact declaration storage needed for this authored inventory. */
static inline size_t sk_global_count(int skin)
{
    size_t count = 0, p;
    for (p = 0; p < sizeof GLOBAL_PARTS / sizeof GLOBAL_PARTS[0]; ++p) {
        const sk_global_part_t *part = &GLOBAL_PARTS[p];
        unsigned bits = part->states, states = 1;
        if (!sk_global_part_enabled(part, skin)) continue;
        while (bits) { states += bits & 1u; bits >>= 1; }
        count += states * (part->inactive + 1u) * SK_TIERS;
    }
    return count;
}

/* tiers are strictly increasing percentages, one per sheet slot. */
static inline int sk_global_set(const sk_global_style_t *style, const char *name, int skin,
                         const int tiers[SK_TIERS], rmgui_skin_t *scratch,
                         size_t capacity, rmgui_skin_set_t *set, int *height)
{
    static const uint8_t states[] = {0, GH, GP, GF, GD, GS, GA};
    int x = 0, y = 0, row = 0;
    size_t p, count = 0;
    if (!name || !scratch || !set || !height || capacity < sk_global_count(skin))
        return -1;
    for (p = 0; p < sizeof GLOBAL_PARTS / sizeof GLOBAL_PARTS[0]; ++p) {
        const sk_global_part_t *part = &GLOBAL_PARTS[p];
        if (!sk_global_part_enabled(part, skin)) continue;
        unsigned inactive;
        for (inactive = 0; inactive <= part->inactive; ++inactive) {
            size_t s;
            for (s = 0; s < sizeof states / sizeof states[0]; ++s) {
                int t;
                if (states[s] != 0 && !(part->states & states[s]))
                    continue;
                for (t = 0; t < SK_TIERS; ++t) {
                    rmgui_skin_t e = {0};
                    int w, h, ix, iy, tier = tiers[t];
                    e.target = part->target;
                    e.part = part->part;
                    e.states = states[s] | (inactive ? GI : 0);
                    e.tier_percent = (uint16_t)tier;
                    e.sheet = name;
                    sk_global_geometry(style, skin, &e, &w, &h, &ix, &iy);
                    sk_global_tint(skin, &e);
                    if (style->configure != NULL)
                        style->configure(&e, &w, &h, &ix, &iy);
                    w = sk_px(w, tier);
                    h = sk_px(h, tier);
                    /* A nine-patch needs a centre to stretch: where rounding leaves none, a
                     * destination wider than the source still has a column or row there, and
                     * it would stay unpainted. */
                    if (e.mode != RMGUI_SKIN_TILE && !e.skip_center) {
                        if (w - 2 * sk_px(ix, tier) < 1) w = 2 * sk_px(ix, tier) + 1;
                        if (h - 2 * sk_px(iy, tier) < 1) h = 2 * sk_px(iy, tier) + 1;
                    }
                    if (x + w > SK_GLOBAL_SHEET_W) {
                        x = 0;
                        y += row + 1;
                        row = 0;
                    }
                    e.source = (rmgui_rect_t){x, y, w, h};
                    x += w + 1;
                    if (h > row)
                        row = h;
                    /* A tiled patch needs a centre to tile. */
                    e.left = e.right = (uint16_t)sk_clamp(sk_px(ix, tier), 0,
                        e.tile_edges || e.tile_center ? (w - 1) / 2 : w / 2);
                    e.top = e.bottom = (uint16_t)sk_clamp(sk_px(iy, tier), 0,
                        e.tile_edges || e.tile_center ? (h - 1) / 2 : h / 2);
                    scratch[count++] = e;
                }
            }
        }
    }
    *height = y + row;
    *set = (rmgui_skin_set_t){scratch, count};
    return 0;
}

static inline rmgui_color_t sk_grey(int value, int alpha)
{
    uint8_t v = sk_u8(value);
    return (rmgui_color_t){v, v, v, sk_u8(alpha)};
}

/* A hard stair mask for retro, a subpixel circular mask for sk_art_rounded styles. */
static inline int sk_global_cover(int skin, int x, int y, int w, int h, int radius,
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

static inline void sk_global_caption_ring(rmgui_fb_t *fb, rmgui_rect_t r, int tier)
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

static inline void sk_global_draw_glyph(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, tier = e->tier_percent;
    int art = e->part;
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

/* Mirror or transpose an upright arrow about the exact centre of its tile. */
static inline rmgui_draw_point_t sk_arrow_point(rmgui_rect_t r, unsigned part, int x, int y)
{
    if (part == RMGUI_SKIN_PART_ARROW_DOWN) return sk_point(r, x, 64 - y);
    if (part == RMGUI_SKIN_PART_ARROW_LEFT) return sk_point(r, y, x);
    if (part == RMGUI_SKIN_PART_ARROW_RIGHT) return sk_point(r, 64 - y, x);
    return sk_point(r, x, y);
}

static inline void sk_smooth_scroll_arrow(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e,
    rmgui_color_t ink)
{
    rmgui_rect_t r = e->source;
    unsigned part = e->part;
    if (skin == SK_EXPERIENCE) {
        rmgui_draw_point_t points[] = {sk_arrow_point(r, part, 32, 21),
            sk_arrow_point(r, part, 16, 43), sk_arrow_point(r, part, 48, 43)};
        rmgui_draw_aa_polygon(fb, r, points, 3, ink, RMGUI_DRAW_MODE_OVER);
    } else {
        int32_t width = r.w * (skin == SK_LION ? 5376 : 6400);
        sk_rounded_angle(fb, r, sk_arrow_point(r, part, 17, 39),
            sk_arrow_point(r, part, 32, 25), sk_arrow_point(r, part, 47, 39), width, ink);
    }
}

static inline void sk_global_draw_arrow(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y;
    if (skin >= SK_EXPERIENCE) {
        sk_smooth_scroll_arrow(skin, fb, e, sk_grey(255, 255));
        return;
    }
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
            default:
                on = 0;
                break;
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, 255));
        }
}

static inline rmgui_color_t sk_art_blend(rmgui_color_t a, rmgui_color_t b, int t)
{
    rmgui_color_t c;
    t = t < 0 ? 0 : t > 256 ? 256 : t;
    c.r = (uint8_t)((a.r * (256 - t) + b.r * t + 128) / 256);
    c.g = (uint8_t)((a.g * (256 - t) + b.g * t + 128) / 256);
    c.b = (uint8_t)((a.b * (256 - t) + b.b * t + 128) / 256);
    c.a = (uint8_t)((a.a * (256 - t) + b.a * t + 128) / 256);
    return c;
}

static inline int sk_art_luminance(rmgui_color_t c)
{
    return (c.r * 54 + c.g * 183 + c.b * 19) / 256;
}

static inline rmgui_color_t sk_art_light(const sk_material_palette_t *p)
{
    return sk_art_luminance(p->background) > sk_art_luminance(p->foreground) ? p->background : p->foreground;
}

static inline rmgui_color_t sk_art_grain_shift(rmgui_color_t c, rmgui_color_t endpoint, int amplitude)
{
    int dr = (int)c.r - endpoint.r, dg = (int)c.g - endpoint.g, db = (int)c.b - endpoint.b;
    int distance = dr < 0 ? -dr : dr;
    if (dg < 0) dg = -dg;
    if (db < 0) db = -db;
    if (dg > distance) distance = dg;
    if (db > distance) distance = db;
    return distance ? sk_art_blend(c, endpoint, amplitude * 256 / distance) : c;
}

static inline void sk_art_pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
{
    uint8_t *out = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    out[0] = c.r; out[1] = c.g; out[2] = c.b; out[3] = c.a;
}

static inline int sk_art_rounded(int x, int y, int w, int h, int radius, unsigned corners)
{
    int right = x >= w / 2, bottom = y >= h / 2;
    int bit = bottom ? (right ? 8 : 4) : (right ? 2 : 1);
    int dx = right ? w - 1 - x : x, dy = bottom ? h - 1 - y : y;
    int hit = 0, sx, sy;
    if (!(corners & (unsigned)bit) || dx >= radius || dy >= radius) return 255;
    {
        int64_t a = radius - dx, b = radius - dy, rr = (int64_t)radius * radius;
        if (a * a + b * b <= rr) return 255;
        if ((a - 1) * (a - 1) + (b - 1) * (b - 1) >= rr) return 0;
    }
    for (sy = 0; sy < 8; ++sy)
        for (sx = 0; sx < 8; ++sx) {
            int64_t a = 16 * (int64_t)(radius - dx) - 1 - 2 * sx;
            int64_t b = 16 * (int64_t)(radius - dy) - 1 - 2 * sy;
            hit += a * a + b * b <= 256 * (int64_t)radius * radius;
        }
    return (hit * 255 + 32) / 64;
}

/* Coverage at (x, y) of sk_art_material's face inside its `inset` px border, a
 * rect of corner radius inner_radius; joined_left carries it out of the left
 * edge, where a capsule segment joins its neighbour. */
static inline int sk_art_inner(int x, int y, int w, int h, int inset, int inner_radius,
                               unsigned corners, int joined_left)
{
    if (inset > w / 2 || inset > h / 2 || y < inset || y >= h - inset || x >= w - inset)
        return 0;
    if (x < inset)
        return joined_left ? 255 : 0;
    return sk_art_rounded(x - inset, y - inset, w - 2 * inset, h - 2 * inset,
                          inner_radius, corners);
}

static inline int sk_art_material(rmgui_fb_t *fb, rmgui_rect_t r, const sk_material_palette_t *p,
                    const sk_material_spec_t *s, sk_material_id_t id)
{
    int x, y, radius, gloss_scale;
    rmgui_color_t hi, base;
    if (!fb || !fb->pixels || !p || !s || r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        r.x > fb->width - r.w || r.y > fb->height - r.h || s->scale_percent <= 0 ||
        s->scale_percent > 400 || s->radius_px < 0 || s->border_px < 0 || s->pitch_px <= 0)
        return -1;
    radius = s->radius_px;
    if (radius > r.w / 2) radius = r.w / 2;
    if (radius > r.h / 2) radius = r.h / 2;
    hi = sk_art_light(p);
    gloss_scale = id == SK_MATERIAL_AQUA_CAPSULE &&
        sk_art_luminance(p->background) < sk_art_luminance(p->foreground) ? 192 : 256;
    base = p->base;
    if ((s->states & (GS | GA)) && !(s->states & (GD | GI))) base = p->accent;
    if (s->states & GD) base = sk_art_blend(p->panel, p->surface, 128);
    if (s->states & GI) base = sk_art_blend(base, p->panel, 205);
    if (!(s->states & GD)) {
        if (s->states & GP) base = sk_art_blend(base, p->shadow, 31);
        else if (s->states & GH) base = sk_art_blend(base, hi, 20);
    }
    for (y = 0; y < r.h; ++y) {
        for (x = 0; x < r.w; ++x) {
            int alpha = sk_art_rounded(x, y, r.w, r.h, radius, s->rounded_corners);
            int axis = s->vertical ? x : y, span = s->vertical ? r.w : r.h;
            int t = span > 1 ? axis * 256 / (span - 1) : 128;
            int joined_left = id == SK_MATERIAL_AQUA_CAPSULE &&
                !(s->rounded_corners & (SK_MATERIAL_CORNER_TL | SK_MATERIAL_CORNER_BL));
            int inset = s->border_px, inner_radius = radius > inset ? radius - inset : 0;
            int inner = sk_art_inner(x, y, r.w, r.h, inset, inner_radius,
                s->rounded_corners, joined_left);
            /* The lit edge: the face less itself moved one px right and down,
             * so the highlight runs on around the corner arcs rather than
             * stopping where they begin. Along straight edges it is the face's
             * first row and column. */
            int lit = inner - sk_art_inner(x - 1, y - 1, r.w, r.h, inset, inner_radius,
                s->rounded_corners, joined_left);
            rmgui_color_t c = base;
            if (id == SK_MATERIAL_METAL) {
                uint32_t row = (uint32_t)(((int64_t)y + s->phase_y) * 100 / s->scale_percent);
                uint32_t col = (uint32_t)(((int64_t)x + s->phase_x) * 100 / s->scale_percent / 24);
                uint32_t hash = (row * 747796405u + col * 2891336453u + 277803737u);
                int grain = (int)((hash ^ (hash >> 16)) % 7u) - 3;
                c = sk_art_blend(base, hi, 28 - t / 16);
                c = grain < 0 ? sk_art_grain_shift(c, p->shadow, -grain) : sk_art_grain_shift(c, hi, grain);
            } else if (id == SK_MATERIAL_PINSTRIPE) {
                int phase = (int)(((int64_t)y + s->phase_y) % s->pitch_px);
                c = sk_art_blend(base, phase < s->pitch_px / 2 ? hi : p->shadow, 12);
            } else if (id == SK_MATERIAL_GLASS) {
                int streak = (x * 256 / r.w + y * 128 / r.h) % 384;
                c = sk_art_blend(sk_art_blend(base, p->accent, s->states & (GD | GI) ? 0 : 40), p->shadow, t / 5);
                if (t < 112) c = sk_art_blend(c, hi, (65 - t / 3) / (s->states & GI ? 2 : 1));
                if (streak > 104 && streak < 151) c = sk_art_blend(c, hi, s->states & GI ? 17 : 35);
            } else {
                c = sk_art_blend(base, p->shadow, t / 6);
                if (id == SK_MATERIAL_AQUA_CAPSULE) {
                    int selected = (s->states & (GS | GA)) != 0;
                    int sphere = r.w == r.h && radius == r.h / 2;
                    int segmented = s->rounded_corners != SK_MATERIAL_CORNERS_ALL;
                    int band = s->smooth_gloss ?
                        (t < 144 ? 190 * (144 - t) / 144 : t > 176 ? (t - 176) * 3 / 2 : 0) :
                        (radius * 2 == span ? axis * 2 < span : t < 112) ? 190 - t * 3 / 4 :
                        t > 176 ? (t - 176) * 3 / 2 : 0;
                    c = sk_art_blend(base, p->shadow, t / (selected ? 8 : 3));
                    if (segmented) {
                        band = selected ? (t < 112 ? 100 - t / 3 : 0) :
                            (t < 112 ? 60 - t / 2 : 0);
                        c = selected ? sk_art_blend(base, p->focus, t / 3) :
                            sk_art_blend(sk_art_blend(hi, base, 16 + t / 2), p->shadow, t / 4);
                    }
                    if (sphere) {
                        int u = (2 * x + 1 - r.w) * 256 / r.w;
                        int v = (2 * y + 1 - r.h) * 256 / r.h;
                        int glow = 256 - (u * u + (v - 128) * (v - 128) * 4) / 256;
                        band = 256 - (u * u * 3 + (v + 128) * (v + 128) * 12) / 256;
                        band = band > 0 ? band * 7 / 8 : 0;
                        c = sk_art_blend(base, hi, 32);
                        if (glow > 0) c = sk_art_blend(c, hi, glow / 2);
                    }
                    if (s->states & GD) band /= 4;
                    c = sk_art_blend(c, hi, band * gloss_scale / 256);
                } else if (t < 120) {
                    c = sk_art_blend(c, hi, 110 - t / 2);
                } else if (t > 208) c = sk_art_blend(c, hi, (t - 208) / 2);
            }
            if (lit > 0) c = sk_art_blend(c, hi, 100 * lit / 255);
            if (alpha && inner < alpha) c = sk_art_blend(p->border, c, inner * 256 / alpha);
            c.a = (uint8_t)(c.a * alpha / 255);
            sk_art_pixel(fb, r.x + x, r.y + y, c);
        }
    }
    return 0;
}

#endif
