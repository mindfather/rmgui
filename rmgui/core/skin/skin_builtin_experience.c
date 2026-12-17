#include "skin_source.h"

#include <stdlib.h>

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_provider_t SK_ARTWORK(experience) = {
    SK_SHEETS("experience"), SK_EXPERIENCE,
    {40, 24, 3, 1, 17, 18, 8, NULL, configure}, paint
};

static rmgui_color_t mix(rmgui_color_t a, rmgui_color_t b, int t)
{
    rmgui_color_t c;
    c.r = (uint8_t)((a.r * (256 - t) + b.r * t + 128) / 256);
    c.g = (uint8_t)((a.g * (256 - t) + b.g * t + 128) / 256);
    c.b = (uint8_t)((a.b * (256 - t) + b.b * t + 128) / 256);
    c.a = 255;
    return c;
}

/* Semantic hue preserves scheme saturation/lightness rather than fixed RGB. */
static rmgui_color_t semantic(const sk_material_palette_t *p, int hue_degrees)
{
    int max = p->accent.r, min = max, pmax = p->panel.r, pmin = pmax;
    int sum, delta, light, sat, den, chroma, x, m, h, r = 0, g = 0, b = 0;
    max = p->accent.g > max ? p->accent.g : max; max = p->accent.b > max ? p->accent.b : max;
    min = p->accent.g < min ? p->accent.g : min; min = p->accent.b < min ? p->accent.b : min;
    pmax = p->panel.g > pmax ? p->panel.g : pmax; pmax = p->panel.b > pmax ? p->panel.b : pmax;
    pmin = p->panel.g < pmin ? p->panel.g : pmin; pmin = p->panel.b < pmin ? p->panel.b : pmin;
    sum = max + min; delta = max - min;
    den = sum <= 255 ? sum : 510 - sum;
    sat = sk_clamp(den ? delta * 255 / den : 0, 64, 208);
    light = sk_clamp((sum + (pmax + pmin) / 2) / 3, 48, 208);
    den = 2 * light - 255; if (den < 0) den = -den;
    chroma = (255 - den) * sat / 255;
    h = (hue_degrees % 360 + 360) % 360;
    den = h % 120 - 60; if (den < 0) den = -den;
    x = chroma * (60 - den) / 60; m = light - chroma / 2;
    switch (h / 60) {
    case 0: r = chroma; g = x; break; case 1: r = x; g = chroma; break;
    case 2: g = chroma; b = x; break; case 3: g = x; b = chroma; break;
    case 4: r = x; b = chroma; break; default: r = chroma; b = x; break;
    }
    return (rmgui_color_t){(uint8_t)(r + m), (uint8_t)(g + m), (uint8_t)(b + m), p->accent.a};
}

static int content(const rmgui_skin_t *e)
{
    return e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP;
}

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    e->mode = RMGUI_SKIN_NINE_PATCH;
    e->tile_center = e->tile_edges = 0;
    *ix = *iy = 3;
    if (content(e)) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        *w = *h = 12; *ix = *iy = 3;
        if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->part == RMGUI_SKIN_PART_BODY)
            *ix = *iy = 1;
        if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD && !(e->states & GD) &&
            (e->states & (GF | GH)))
            sk_role_ramp(e, RMGUI_STYLE_ROLE_FOCUS, RMGUI_STYLE_ROLE_BACKGROUND);
        if (e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU) {
            *w = 64; *ix = 25;
            e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
            e->tint_role = 0; e->tint = sk_grey(255, 255);
        }
        if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
            *ix = *iy = 0; e->mode = RMGUI_SKIN_TILE;
        }
        return;
    }
    e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
    e->tint_role = 0;
    e->tint = sk_grey(255, 255);
    if (sk_global_arrow(e->part)) { *ix = *iy = 0; return; }
    if (e->target == RMGUI_SKIN_TARGET_WINDOW) {
        if (sk_global_caption(e->part) || sk_global_glyph(e->part)) {
            *w = e->part == RMGUI_SKIN_PART_CLOSE ||
                e->part == RMGUI_SKIN_PART_CLOSE_GLYPH ? 42 : 24;
            *h = 18; *ix = *iy = 0;
            if (sk_global_caption(e->part)) *ix = *iy = 3;
        } else if (e->part != RMGUI_SKIN_PART_SHADOW) {
            *w = e->part == RMGUI_SKIN_PART_FACE ? 96 : 84;
            *h = e->part == RMGUI_SKIN_PART_FACE ? 72 : 24;
            *ix = e->part == RMGUI_SKIN_PART_FACE ? 8 : 2;
            *iy = e->part == RMGUI_SKIN_PART_FACE ? 30 : 0;
        }
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        *w = 32; *h = 24; *ix = *iy = 3;
    } else if (e->target == RMGUI_SKIN_TARGET_CHOICE) {
        *w = *h = 13;
        *ix = *iy = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? 6 : 2;
        if (sk_global_choice_mark(e->part)) { *w = *h = 16; *ix = *iy = 0; }
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR) {
        int horizontal = e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL ||
            e->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL;
        int thumb = e->part == RMGUI_SKIN_PART_THUMB ||
            e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL;
        *w = horizontal && thumb ? 64 : 17;
        *h = !horizontal && thumb ? 64 : 17;
        *ix = *iy = 2;
    } else if (e->target == RMGUI_SKIN_TARGET_SLIDER) {
        *w = e->part == RMGUI_SKIN_PART_THUMB ? 12 : 16;
        *h = e->part == RMGUI_SKIN_PART_THUMB ? 20 : 4;
        *ix = *iy = 2;
    } else if (e->target == RMGUI_SKIN_TARGET_PROGRESS) {
        *w = 32; *h = 14; *ix = *iy = 2;
        if (e->part == RMGUI_SKIN_PART_STRIPES) {
            *w = 32; *ix = *iy = 0; e->mode = RMGUI_SKIN_TILE;
        }
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        *w = 32; *h = 24; *ix = *iy = 2;
    }
}

static rmgui_color_t highlight(const sk_material_palette_t *p)
{
    int bg = p->background.r * 54 + p->background.g * 183 + p->background.b * 19;
    int fg = p->foreground.r * 54 + p->foreground.g * 183 + p->foreground.b * 19;
    return bg > fg ? p->background : p->foreground;
}

static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e, const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    rmgui_color_t ink = e->states & (GI | GD) ? p->muted : highlight(p);
    int x, y, unit = sk_px(1, e->tier_percent);
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int dx = (x - r.w / 2) * 100 / e->tier_percent;
        int dy = (y - r.h / 2) * 100 / e->tier_percent;
        int on = 0;
        if (e->states & GP) { --dx; --dy; }
        if (e->part == RMGUI_SKIN_PART_CLOSE_GLYPH)
            on = abs(dx) <= 4 && abs(dy) <= 4 &&
                (abs(dx - dy) <= 1 || abs(dx + dy) <= 1);
        else if (e->part == RMGUI_SKIN_PART_MINIMIZE_GLYPH)
            on = dx >= -4 && dx <= 4 && dy >= 3 && dy <= 4;
        else if (e->part == RMGUI_SKIN_PART_MAXIMIZE_GLYPH)
            on = abs(dx) <= 4 && abs(dy) <= 4 &&
                (abs(dx) == 4 || dy <= -3 || dy == 4);
        else if (e->part == RMGUI_SKIN_PART_RESTORE_GLYPH)
            on = (dx >= -4 && dx <= 2 && dy >= -1 && dy <= 4 &&
                (dx == -4 || dx == 2 || dy == -1 || dy == 4)) ||
                (dx >= -1 && dx <= 4 && dy >= -4 && dy <= 1 &&
                (dy == -4 || dx == 4));
        if (on) {
            if (x + unit < r.w && y + unit < r.h)
                sk_put(fb, r.x + x + unit, r.y + y + unit, p->shadow);
            sk_put(fb, r.x + x, r.y + y, ink);
        }
    }
}

static void choice_mark(rmgui_fb_t *fb, const rmgui_skin_t *e,
                        const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    rmgui_color_t ink = p->muted;
    if (!(e->states & GD)) ink = mix(ink, semantic(p, 220), 140);
    if (e->part == RMGUI_SKIN_PART_CHECK_MARK) {
        sk_rounded_angle(fb, r, sk_point(r, 18, 33), sk_point(r, 28, 46),
            sk_point(r, 46, 18), r.w * 10240, ink);
    } else {
        rmgui_draw_point_t center = sk_point(r, 32, 32);
        rmgui_draw_aa_line(fb, r, center, center, r.w * 28672,
            RMGUI_DRAW_CAP_ROUND, ink, RMGUI_DRAW_MODE_OVER);
    }
}

static int chrome(const rmgui__skin_build_t *context, rmgui_fb_t *fb, const rmgui_skin_t *e,
                   const sk_material_palette_t *palette)
{
    uint8_t *pixels = context->scratch;
    int width = sk_px(96, e->tier_percent), height = sk_px(72, e->tier_percent);
    rmgui_fb_t tile = {0};
    rmgui_rect_t full = {0, 0, width, height}, r = e->source;
    sk_material_palette_t p = *palette;
    sk_material_spec_t s = {0};
    int x, y, offset = 0, inset = 0, border = sk_px(6, e->tier_percent);
    int dark = !(e->states & GD) &&
        p.foreground.r * 54 + p.foreground.g * 183 + p.foreground.b * 19 >
        p.background.r * 54 + p.background.g * 183 + p.background.b * 19;
    p.base = mix(p.panel, p.accent, 208);
    if ((e->states & GI) && !(e->states & GD)) p.panel = p.base;
    s.scale_percent = e->tier_percent; s.radius_px = sk_px(8, e->tier_percent);
    s.border_px = sk_px(1, e->tier_percent); s.pitch_px = 1;
    s.states = e->states & (GI | GD); s.rounded_corners = SK_MATERIAL_CORNERS_ALL;
    tile.width = width; tile.height = height; tile.pixels = pixels;
    if (rmgui__skin_glass(&tile, full, &p, &s) != 0) return -1;
    if (e->part != RMGUI_SKIN_PART_FACE) inset = border;
    if (e->part == RMGUI_SKIN_PART_TITLE) offset = border;
    else if (e->part == RMGUI_SKIN_PART_TOOLBAR) offset = sk_px(30, e->tier_percent);
    else if (e->part == RMGUI_SKIN_PART_STATUS) offset = sk_px(42, e->tier_percent);
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        const uint8_t *src = pixels + ((size_t)(y + offset) * (size_t)width +
            (size_t)(x + inset)) * 4;
        rmgui_color_t c = {src[0], src[1], src[2], src[3]};
        if (dark) {
            uint8_t alpha = c.a;
            c = mix(c, p.background, 80);
            c.a = alpha;
        }
        if (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE) {
            /* The face's rim is the glass outline less the glass inside it,
             * a rect concentric with the outline, so the rim keeps its width
             * around the corners instead of thinning out along the arcs. */
            int rim = sk_px(2, e->tier_percent);
            unsigned inner = e->part == RMGUI_SKIN_PART_FACE ?
                (unsigned)sk_art_inner(x, y, r.w, r.h, rim,
                    s.radius_px > rim ? s.radius_px - rim : 0, SK_MATERIAL_CORNERS_ALL, 0) : 255u;
            c.a = (uint8_t)((unsigned)c.a * (208u * (255u - inner) + 88u * inner) / (255u * 255u));
        }
        if (e->part == RMGUI_SKIN_PART_FACE) {
            /* The face is open inside its glass ring. The opening is
             * concentric with the outline, so the ring keeps its width around
             * the corners and translucent title glass shows no square edge. */
            unsigned hole = (unsigned)sk_art_inner(x, y, r.w, r.h, border,
                s.radius_px > border ? s.radius_px - border : 0, SK_MATERIAL_CORNERS_ALL, 0);
            c.a = (uint8_t)((unsigned)c.a * (255u - hole) / 255u);
        }
        if ((e->part == RMGUI_SKIN_PART_TOOLBAR || e->part == RMGUI_SKIN_PART_STATUS) &&
            y == r.h - 1) c = p.border;
        sk_put(fb, r.x + x, r.y + y, c);
    }
    return 0;
}

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    sk_material_palette_t p;
    sk_material_spec_t s = {0};
    int x, y, unit = sk_px(1, e->tier_percent), result;
    int disabled = (e->states & GD) != 0;
    int tab = e->target == RMGUI_SKIN_TARGET_TAB;
    (void)skin;
    
    p = context->palette;
    if (sk_global_choice_mark(e->part)) { choice_mark(fb, e, &p); return 0; }
    if (sk_global_glyph(e->part)) { glyph(fb, e, &p); return 0; }
    if (sk_global_arrow(e->part)) {
        sk_smooth_scroll_arrow(SK_EXPERIENCE, fb, e, disabled ? p.muted : p.foreground);
        return 0;
    }
    if (e->part == RMGUI_SKIN_PART_SHADOW) {
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
            int ex = x < r.w - 1 - x ? x : r.w - 1 - x;
            int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
            rmgui_color_t c = p.shadow;
            c.a = (uint8_t)sk_clamp((ex < ey ? ex : ey) * 9 / unit, 0, 56);
            sk_put(fb, r.x + x, r.y + y, c);
        }
        return 0;
    }
    if (content(e)) {
        int radius = e->target == RMGUI_SKIN_TARGET_PANEL ||
            e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->part == RMGUI_SKIN_PART_CARD ?
                sk_px(3, e->tier_percent) : 0;
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
            int edge = x < unit || y < unit || x >= r.w - unit || y >= r.h - unit;
            int alpha = sk_global_cover(SK_EXPERIENCE, x, y, r.w, r.h, radius, 0);
            int value = e->target == RMGUI_SKIN_TARGET_BACKDROP || !edge ? 255 : 0;
            rmgui_color_t c = sk_grey(value, alpha);
            if (e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU) {
                c = edge ? p.border : x < sk_px(24, e->tier_percent) ?
                    mix(p.background, p.panel, 128) : p.background;
                c.a = (uint8_t)alpha;
            }
            sk_put(fb, r.x + x, r.y + y, c);
        }
        return 0;
    }
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && !sk_global_caption(e->part)) {
        return chrome(context, fb, e, &p);
    }
    s.scale_percent = e->tier_percent; s.radius_px = sk_px(3, e->tier_percent);
    s.border_px = unit; s.pitch_px = sk_px(4, e->tier_percent);
    s.rounded_corners = SK_MATERIAL_CORNERS_ALL; s.states = e->states;
    p.base = mix(p.panel, p.background, 180);
    if (!disabled && e->states & (GH | GF | GA)) p.border = p.focus;
    if (sk_global_caption(e->part)) {
        s.rounded_corners = e->part == RMGUI_SKIN_PART_CLOSE ? SK_MATERIAL_CORNER_BR :
            e->part == RMGUI_SKIN_PART_MINIMIZE ? SK_MATERIAL_CORNER_BL : 0;
        p.base = mix(p.panel, p.accent, 140);
        if (e->part == RMGUI_SKIN_PART_CLOSE && !(e->states & (GI | GD))) {
            p.base = p.accent = semantic(&p, 4);
            p.border = mix(p.base, p.shadow, 128);
        }
        s.states &= ~(GS | GA);
    } else if (tab) {
        s.rounded_corners = SK_MATERIAL_CORNER_TL | SK_MATERIAL_CORNER_TR;
        s.states &= ~(GS | GA);
        if (e->states & GS) p.base = p.background;
    } else if (e->target == RMGUI_SKIN_TARGET_CHOICE) {
        p.base = p.background;
        s.states &= ~(GS | GA);
        if (e->states & GS && !disabled) p.border = p.accent;
        s.radius_px = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? r.h / 2 : unit;
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        p.base = p.background;
        s.states &= ~(GS | GA);
        s.radius_px = sk_px(2, e->tier_percent);
        if (!disabled && e->states & (GS | GP | GH)) {
            p.base = mix(p.background, p.accent, e->states & (GS | GP) ? 45 : 20);
            p.border = mix(p.background, p.accent, 100);
        } else p.border = p.background;
    } else if (e->target == RMGUI_SKIN_TARGET_PROGRESS && e->part == RMGUI_SKIN_PART_FILL) {
        p.base = p.accent = semantic(&p, 125);
        p.border = mix(p.base, p.shadow, 80);
        s.states &= ~(GS | GA);
    } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
            rmgui_color_t c = highlight(&p);
            int d = abs(2 * x - r.w);
            c.a = (uint8_t)(disabled ? 0 : (r.w - d) * 32 / r.w);
            sk_put(fb, r.x + x, r.y + y, c);
        }
        return 0;
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR) {
        int thumb = e->part == RMGUI_SKIN_PART_THUMB ||
            e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL;
        int track = e->part == RMGUI_SKIN_PART_TRACK ||
            e->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL;
        p.base = mix(p.panel, p.background, track ? 140 : 128);
        if (thumb) p.base = mix(p.base, p.accent, disabled ? 0 : 28);
        s.vertical = e->part == RMGUI_SKIN_PART_THUMB || e->part == RMGUI_SKIN_PART_TRACK;
        s.radius_px = sk_px(2, e->tier_percent);
    } else if (e->part == RMGUI_SKIN_PART_TRACK) {
        p.base = mix(p.panel, p.background, 140);
        s.radius_px = sk_px(2, e->tier_percent);
    } else if (e->target == RMGUI_SKIN_TARGET_SLIDER) {
        if (e->part == RMGUI_SKIN_PART_FILL) p.base = p.accent;
        else if (e->part == RMGUI_SKIN_PART_THUMB) p.base = mix(p.background, p.accent, 40);
        s.radius_px = sk_px(2, e->tier_percent);
    }
    result = sk_global_caption(e->part) ? rmgui__skin_glass(fb, r, &p, &s) :
        rmgui__skin_gel(fb, r, &p, &s);
    if (result != 0) return -1;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int edge = x < r.w - 1 - x ? x : r.w - 1 - x;
        int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
        rmgui_color_t c = p.background;
        int put = 0;
        if (ey < edge) edge = ey;
        if ((tab && e->states & GS && (edge >= unit ||
                (y >= r.h - unit && x >= unit && x < r.w - unit))) ||
            (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
             (disabled || !(e->states & (GS | GP | GH))) && edge >= unit)) put = 1;
        if (!disabled && e->states & GF && edge == 2 * unit &&
            ((x / unit + y / unit) & 1)) { c = p.focus; put = 1; }
        if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
            (e->part == RMGUI_SKIN_PART_THUMB || e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL)) {
            int horizontal = e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL;
            int along = horizontal ? x - r.w / 2 : y - r.h / 2;
            int across = horizontal ? y - r.h / 2 : x - r.w / 2;
            if (abs(across) <= 3 * unit && abs(along) <= 2 * unit &&
                ((along + 2 * unit) / unit) % 2 == 0) {
                c = mix(p.border, p.base, 80); put = 1;
            }
        }
        if (put) sk_put(fb, r.x + x, r.y + y, c);
    }
    return 0;
}
