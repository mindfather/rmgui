#include "skin_source.h"

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_provider_t SK_ARTWORK(lion) = {
    SK_SHEETS("lion"), SK_LION,
    {48, 22, 5, 1, 13, 14, 12, NULL, configure}, paint
};

static rmgui_color_t blend(rmgui_color_t a, rmgui_color_t b, int weight)
{
    a.r = (uint8_t)((a.r * (256 - weight) + b.r * weight) / 256);
    a.g = (uint8_t)((a.g * (256 - weight) + b.g * weight) / 256);
    a.b = (uint8_t)((a.b * (256 - weight) + b.b * weight) / 256);
    return a;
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
    sat = sk_clamp(den ? delta * 255 / den : 0, 128, 224);
    light = sk_clamp((sum + (pmax + pmin) / 2) / 3, 112, 144);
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

/* Aqua highlights a menu item under the pointer or keyboard; list rows only when selected. */
static unsigned row_lit(const rmgui_skin_t *e)
{
    return e->part == RMGUI_SKIN_PART_MENU_ITEM ? GS | GP | GH | GF : GS | GP;
}

static int content(const rmgui_skin_t *e)
{
    return e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->target == RMGUI_SKIN_TARGET_BACKDROP ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
         ((e->states & GD) || !(e->states & (row_lit(e) | GH))));
}

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    e->mode = RMGUI_SKIN_NINE_PATCH;
    e->tile_center = e->tile_edges = e->skip_center = 0;
    if (content(e)) {
        unsigned edge = e->part != RMGUI_SKIN_PART_BODY &&
            (e->states & (GF | GH)) && !(e->states & GD) ?
            RMGUI_STYLE_ROLE_FOCUS : RMGUI_STYLE_ROLE_BORDER;
        *w = *h = 16; *ix = *iy = 6;
        if (e->part == RMGUI_SKIN_PART_BODY || e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
            e->target == RMGUI_SKIN_TARGET_BACKDROP) {
            *w = *h = 8; *ix = *iy = 1;
            if (e->part == RMGUI_SKIN_PART_BODY) {
                *h = 10;
                e->tile_center = e->tile_edges = 1;
            }
        } else if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD) {
            *w = 48; *h = 22; *ix = 11; *iy = 10;
        }
        sk_role_ramp(e, edge, RMGUI_STYLE_ROLE_BACKGROUND);
        if (e->part == RMGUI_SKIN_PART_CARD) {
            e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
            e->tint = sk_grey(255, 255);
        }
        return;
    }
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part) ||
        e->part == RMGUI_SKIN_PART_SHADOW) {
        if (sk_global_glyph(e->part)) { *w = *h = 14; *ix = *iy = 0; }
        if (e->part == RMGUI_SKIN_PART_SHADOW)
            sk_role_bevel(e, RMGUI_STYLE_ROLE_TEXT, RMGUI_STYLE_ROLE_BORDER_STRONG,
                RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    /* The identity multiplier leaves the baked, role-derived material intact. */
    e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
    e->tint_role = 0;
    e->tint = sk_grey(255, 255);
    if (sk_global_caption(e->part)) {
        *w = *h = 14; *ix = *iy = 0;
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW) {
        *w = 128; *h = 32; *ix = *iy = 8;
        e->skip_center = e->part == RMGUI_SKIN_PART_FACE;
        if (e->part == RMGUI_SKIN_PART_TITLE) { *h = 28; *iy = 8; }
        if (e->part == RMGUI_SKIN_PART_TOOLBAR) { *h = 29; *ix = *iy = 0; }
        if (e->part == RMGUI_SKIN_PART_STATUS) { *h = 23; *iy = 8; }
        e->tile_center = e->tile_edges = 1;
        if (e->part == RMGUI_SKIN_PART_TITLE)
            e->tile_center = e->tile_edges = 0;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        *w = 32; *h = 18; *ix = *iy = 4;
        if (e->part == RMGUI_SKIN_PART_FILL) *ix = 1;
    } else if (e->target == RMGUI_SKIN_TARGET_DROPDOWN) {
        e->mode = RMGUI_SKIN_DROPDOWN_PATCH;
        *w = 64; *h = 22; *ix = 18; *iy = 4;
    } else if (e->target == RMGUI_SKIN_TARGET_CHOICE) {
        *w = *h = 13;
        *ix = *iy = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? 6 : 3;
        if (sk_global_choice_mark(e->part)) { *w = *h = 16; *ix = *iy = 0; }
    } else if (e->target == RMGUI_SKIN_TARGET_SLIDER) {
        *w = 24; *h = 4; *ix = *iy = 1;
        if (e->part == RMGUI_SKIN_PART_THUMB) { *w = *h = 12; *ix = *iy = 5; }
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR) {
        *w = *h = 15; *ix = *iy = 6;
        if (e->part == RMGUI_SKIN_PART_THUMB) { *w = 13; *h = 25; *ix = 6; *iy = 6; }
        if (e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL) { *w = 25; *h = 13; *ix = 6; *iy = 6; }
        if (e->part == RMGUI_SKIN_PART_TRACK ||
            e->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL) *ix = *iy = 1;
    } else if (e->target == RMGUI_SKIN_TARGET_PROGRESS) {
        *w = 36; *h = 12; *ix = 6; *iy = 5;
        e->tile_center = e->tile_edges = 1;
        if (e->part == RMGUI_SKIN_PART_STRIPES) {
            *w = *h = 12; *ix = *iy = 0; e->mode = RMGUI_SKIN_TILE;
            e->tile_center = e->tile_edges = 0;
        }
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        *w = 16; *h = 32; *ix = *iy = 1;
    } else {
        *w = 48; *h = 24; *ix = *iy = 4;
    }
}

static int radius(const rmgui_skin_t *e)
{
    int r = 5;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW) r = 8;
    if (e->target == RMGUI_SKIN_TARGET_PANEL || e->part == RMGUI_SKIN_PART_CARD) r = 6;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW || e->part == RMGUI_SKIN_PART_BODY ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU) r = 0;
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD) r = 3;
    if (e->target == RMGUI_SKIN_TARGET_BUTTON || e->target == RMGUI_SKIN_TARGET_TAB) r = 4;
    if (e->target == RMGUI_SKIN_TARGET_CHOICE) r = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? 6 : 3;
    if (e->target == RMGUI_SKIN_TARGET_SLIDER) r = e->part == RMGUI_SKIN_PART_THUMB ? 6 : 2;
    if (e->target == RMGUI_SKIN_TARGET_PROGRESS || e->target == RMGUI_SKIN_TARGET_SCROLLBAR) r = 6;
    if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
        (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL)) r = 0;
    if (e->target == RMGUI_SKIN_TARGET_DROPDOWN) r = 4;
    return sk_px(r, e->tier_percent);
}

static void focus(rmgui_fb_t *fb, const rmgui_skin_t *e, const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    int x, y, unit = sk_px(1, e->tier_percent), rad = radius(e);
    if (!(e->states & GF) || (e->states & GD) || e->target == RMGUI_SKIN_TARGET_TAB ||
        e->target == RMGUI_SKIN_TARGET_WINDOW || e->part == RMGUI_SKIN_PART_MENU_ITEM ||
        sk_global_caption(e->part)) return;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int outer = sk_global_cover(SK_LION, x, y, r.w, r.h, rad, 0);
        int ring = sk_global_cover(SK_LION, x - 2 * unit, y - 2 * unit,
            r.w - 4 * unit, r.h - 4 * unit, rad > 2 * unit ? rad - 2 * unit : 0, 0);
        int face = sk_global_cover(SK_LION, x - 3 * unit, y - 3 * unit,
            r.w - 6 * unit, r.h - 6 * unit, rad > 3 * unit ? rad - 3 * unit : 0, 0);
        if (ring < outer) {
            rmgui_color_t c = content(e) ? sk_grey(0, (outer - ring) / 2) :
                blend(p->focus, p->background, 128);
            if (!content(e)) c.a = (uint8_t)(c.a * (outer - ring) / 510);
            sk_put(fb, r.x + x, r.y + y, c);
        } else if (face < ring) {
            uint8_t *pixel = fb->pixels + ((size_t)(r.y + y) * (size_t)fb->width +
                (size_t)(r.x + x)) * 4;
            pixel[3] = (uint8_t)(pixel[3] * face / 255);
        }
    }
}

static int content_paint(const rmgui__skin_build_t *context, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, bw = sk_px(1, e->tier_percent), rad = radius(e);
    int plain = e->target == RMGUI_SKIN_TARGET_LIST_ROW || e->target == RMGUI_SKIN_TARGET_BACKDROP;
    if (e->part == RMGUI_SKIN_PART_CARD) {
        sk_material_spec_t s = {e->tier_percent, 0, 0, rad, bw,
            sk_px(4, e->tier_percent), e->states & (GD | GI),
            SK_MATERIAL_CORNERS_ALL, 0, 0};
        if (rmgui__skin_pinstripe(fb, r, &context->palette, &s) != 0) return -1;
        for (y = bw; y < r.h - bw; ++y) for (x = bw; x < r.w - bw; ++x)
            if (sk_global_cover(SK_LION, x - bw, y - bw, r.w - 2 * bw,
                r.h - 2 * bw, rad - bw, 0) >= 128)
                sk_put(fb, r.x + x, r.y + y, context->palette.background);
        return 0;
    }
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int a = sk_global_cover(SK_LION, x, y, r.w, r.h, rad, 0);
        int inner = x >= bw && y >= bw && x < r.w - bw && y < r.h - bw ?
            sk_global_cover(SK_LION, x - bw, y - bw, r.w - 2 * bw,
                r.h - 2 * bw, rad > bw ? rad - bw : 0, 0) : 0;
        int value = plain || inner >= 128 ? 255 : 0;
        if (e->part == RMGUI_SKIN_PART_BODY && inner >= 128)
            value = (y / sk_px(1, e->tier_percent)) % 4 == 0 ? 226 : 244;
        sk_put(fb, r.x + x, r.y + y, sk_grey(value, a));
    }
    return 0;
}

/* Bars are whole device pixels centred on the button; the cross is two
 * anti-aliased strokes of the same weight. */
static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    rmgui_color_t ink = sk_grey(255, 255);
    int weight = sk_px(3, e->tier_percent) / 2, span = r.w * 8 / 14;
    if (!(e->states & (GH | GP | GF)) || (e->states & GD)) return;
    weight += (r.h - weight) & 1;
    span += (r.w - span) & 1;
    if (e->part == RMGUI_SKIN_PART_CLOSE_GLYPH) {
        int32_t width = (int32_t)weight * 45875;
        rmgui_draw_aa_line(fb, r, sk_point(r, 20, 20), sk_point(r, 44, 44), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_line(fb, r, sk_point(r, 44, 20), sk_point(r, 20, 44), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        return;
    }
    rmgui_draw_fill_rect(fb, (rmgui_rect_t){r.x + (r.w - span) / 2,
        r.y + (r.h - weight) / 2, span, weight}, ink);
    if (e->part != RMGUI_SKIN_PART_MINIMIZE_GLYPH)
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){r.x + (r.w - weight) / 2,
            r.y + (r.h - span) / 2, weight, span}, ink);
}

static void choice_mark(rmgui_fb_t *fb, const rmgui_skin_t *e,
                        const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    int disabled = (e->states & GD) != 0;
    rmgui_color_t ink = disabled ? p->muted : p->foreground;
    if (e->part == RMGUI_SKIN_PART_CHECK_MARK) {
        sk_rounded_angle(fb, r, sk_point(r, 16, 35), sk_point(r, 27, 48),
            sk_point(r, 50, 15), r.w * 6656, ink);
        return;
    }
    /* A centered blue bead with a dark centre and an offset gel highlight.
     * Distances use sixteenths of a pixel, including the half-pixel rim. */
    int radius = 4 * r.w;
    rmgui_color_t core = blend(ink, p->accent, 48);
    for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) {
        int dx = (2 * x + 1 - r.w) * 8, dy = (2 * y + 1 - r.h) * 8;
        int d = (int)sk_isqrt((unsigned)(dx * dx + dy * dy));
        int coverage = sk_clamp((radius + 8 - d) * 255 / 16, 0, 255);
        if (coverage == 0) continue;
        rmgui_color_t c = ink;
        if (!disabled) {
            int h = dy + radius / 2;
            int shine = (int)sk_isqrt((unsigned)(dx * dx + 2 * h * h));
            c = blend(core, p->accent, sk_clamp(d * 384 / radius - 120, 0, 256));
            c = blend(c, p->background, sk_clamp(152 - shine * 256 / radius, 0, 152));
        }
        c.a = (uint8_t)((c.a * coverage + 127) / 255);
        sk_put(fb, r.x + x, r.y + y, c);
    }
}

static void stripes(rmgui_fb_t *fb, const rmgui_skin_t *e,
                    const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    int x, y, period = sk_px(12, e->tier_percent);
    rmgui_color_t c = e->states & GD ? p->muted : p->background;
    c.a = (uint8_t)(c.a / 5);
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x)
        if ((x + y) % period < period / 3) sk_put(fb, r.x + x, r.y + y, c);
}

/* Coverage at (x, y) of window art inside its bw px border: a rect of corner
 * radius rad - bw, concentric with the outline. A title has no border below
 * and rounds only its top. */
static int metal_inner(int x, int y, int w, int h, int bw, int rad, int title)
{
    if (x < bw || y < bw || x >= w - bw || (!title && y >= h - bw))
        return 0;
    return sk_global_cover(SK_LION, x - bw, y - bw, w - 2 * bw, h - 2 * bw,
                           rad > bw ? rad - bw : 0, title);
}

static int metal(rmgui_fb_t *fb, const rmgui_skin_t *e,
                 const sk_material_palette_t *p, sk_material_spec_t s)
{
    rmgui_rect_t r = e->source;
    int y, x, bw = s.border_px;
    sk_material_palette_t palette = *p;
    palette.base = blend(palette.surface, palette.border, 104);
    s.states &= GI | GD;
    s.radius_px = s.border_px = 0;
    s.rounded_corners = 0;
    if (rmgui__skin_metal(fb, r, &palette, &s) != 0) return -1;
    const int title = e->part == RMGUI_SKIN_PART_TITLE;
    const int band = e->part == RMGUI_SKIN_PART_TOOLBAR || e->part == RMGUI_SKIN_PART_STATUS;
    const int rad = radius(e);
    const rmgui_color_t rule = blend(p->background, palette.base, 64);
    /* The title's rule is a highlight below its border. Where the scheme's
     * background is darker than the metal it would be a dark rule cutting the
     * border off as a separate bar, so the title goes without. */
    const int title_rule = title && sk_art_luminance(rule) > sk_art_luminance(palette.base);
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int a = band ? 255 : sk_global_cover(SK_LION, x, y, r.w, r.h, rad, title);
        /* The border is the outline less the art inside it, and the title's
         * rule is that inside less itself one px lower: both run on around
         * the corner arcs rather than stopping where they begin. Along
         * straight edges they are the bw outer rows and the row below. */
        int inner = band ? 255 : metal_inner(x, y, r.w, r.h, bw, rad, title);
        int lit = title_rule ? inner - metal_inner(x, y - 1, r.w, r.h, bw, rad, title) : 0;
        uint8_t *pixel = fb->pixels + ((size_t)(r.y + y) * (size_t)fb->width + (size_t)(r.x + x)) * 4;
        rmgui_color_t c;
        if (band && (x == 0 || y == 0)) {
            const uint8_t *sample = fb->pixels + ((size_t)(r.y + (y ? y : 1)) *
                (size_t)fb->width + (size_t)(r.x + (x ? x : 1))) * 4;
            pixel[0] = sample[0]; pixel[1] = sample[1]; pixel[2] = sample[2];
        }
        c = (rmgui_color_t){pixel[0], pixel[1], pixel[2], 255};
        if (lit > 0)
            c = blend(c, rule, lit * 256 / 255);
        if (e->part == RMGUI_SKIN_PART_TOOLBAR && y == r.h - 1)
            c = rule;
        if (inner == 0)
            c = p->border;
        else if (inner < a)
            c = blend(p->border, c, inner * 256 / a);
        pixel[0] = c.r; pixel[1] = c.g; pixel[2] = c.b;
        pixel[3] = (uint8_t)(pixel[3] * a / 255);
    }
    return 0;
}

static void selection(rmgui_fb_t *fb, const rmgui_skin_t *e,
                      const sk_material_palette_t *p)
{
    rmgui_rect_t r = e->source;
    int x, y;
    rmgui_color_t base = e->states & GI ? p->base : p->focus;
    if (!(e->states & row_lit(e))) base = p->background;
    for (y = 0; y < r.h; ++y) {
        int t = r.h > 1 ? y * 256 / (r.h - 1) : 128;
        rmgui_color_t c = blend(base, p->background, (256 - t) / 10);
        for (x = 0; x < r.w; ++x) sk_put(fb, r.x + x, r.y + y, c);
    }
}

static int toolbar_glass(rmgui_fb_t *fb, const rmgui_skin_t *e,
                          const sk_material_palette_t *p, const sk_material_spec_t *s)
{
    rmgui_rect_t r = e->source;
    int bw = s->border_px, half = r.h / 2;
    int selected = (s->states & (GS | GA)) && !(s->states & (GD | GI));
    rmgui_color_t light = sk_art_light(p);
    rmgui_color_t upper = selected ? blend(p->focus, light, 112) :
        blend(p->panel, p->foreground, 2);
    rmgui_color_t middle = selected ? blend(p->accent, light, 112) :
        blend(p->panel, light, 40);
    rmgui_color_t lower = selected ? blend(p->accent, light, 48) :
        blend(p->panel, p->foreground, 15);
    rmgui_color_t bottom = selected ? blend(p->accent, light, 72) :
        blend(p->panel, light, 80);
    rmgui_color_t border = blend(p->foreground, p->border, selected ? 160 : 112);
    if (s->states & GF) border = blend(border, p->focus, 144);
    if (s->states & GI) border = blend(border, p->panel, 64);
    if (s->states & GD) border = blend(border, p->panel, 128);
    for (int y = 0; y < r.h; ++y) {
        int t = y < half ? y * 256 / (half > 1 ? half - 1 : 1) :
            (y - half) * 256 / (r.h - half > 1 ? r.h - half - 1 : 1);
        rmgui_color_t fill = y < half ? blend(upper, middle, t) : blend(lower, bottom, t);
        if (s->states & GD) fill = blend(fill, p->panel, 160);
        else if (s->states & GI) fill = blend(fill, p->panel, 104);
        else if (s->states & GP) fill = blend(fill, p->shadow, 28);
        else if (s->states & GH) fill = blend(fill, light, 48);
        for (int x = 0; x < r.w; ++x) {
            int alpha = sk_art_rounded(x, y, r.w, r.h, s->radius_px, s->rounded_corners);
            int inner = x >= bw && y >= bw && x < r.w - bw && y < r.h - bw ?
                sk_art_rounded(x - bw, y - bw, r.w - 2 * bw, r.h - 2 * bw,
                    s->radius_px > bw ? s->radius_px - bw : 0, s->rounded_corners) : 0;
            rmgui_color_t c = blend(border, fill, inner * 256 / 255);
            if (!(s->rounded_corners & (SK_MATERIAL_CORNER_TL | SK_MATERIAL_CORNER_BL)) &&
                x < bw && y >= bw && y < r.h - bw)
                c = selected ? border : fill;
            if (!(s->rounded_corners & (SK_MATERIAL_CORNER_TR | SK_MATERIAL_CORNER_BR)) &&
                x >= r.w - bw && y >= bw && y < r.h - bw)
                c = selected ? border : blend(fill, p->foreground, 24);
            c.a = (uint8_t)(c.a * alpha / 255);
            sk_put(fb, r.x + x, r.y + y, c);
        }
    }
    return 0;
}

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    sk_material_palette_t p;
    sk_material_spec_t s;
    rmgui_rect_t r = e->source;
    int result;
    int scrollbar_thumb = e->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
        (e->part == RMGUI_SKIN_PART_THUMB || e->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL);
    int scrollbar_track = e->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
        (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL);
    (void)skin;
    if (content(e)) {
        if (content_paint(context, fb, e) != 0) return -1;
        focus(fb, e, &context->palette);
        return 0;
    }
    if (sk_global_glyph(e->part)) { glyph(fb, e); return 0; }
    if (sk_global_arrow(e->part)) { sk_global_draw_arrow(SK_LION, fb, e); return 0; }
    if (e->part == RMGUI_SKIN_PART_SHADOW) {
        int x, y;
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
            int dx = x < r.w - 1 - x ? x : r.w - 1 - x;
            int dy = y < r.h - 1 - y ? y : r.h - 1 - y;
            sk_put(fb, r.x + x, r.y + y, sk_grey(0, sk_clamp((dx < dy ? dx : dy) * 6, 0, 64)));
        }
        return 0;
    }
    
    p = context->palette;
    if (sk_global_choice_mark(e->part)) { choice_mark(fb, e, &p); return 0; }
    s = (sk_material_spec_t){e->tier_percent, 0, 0, radius(e),
        sk_px(1, e->tier_percent), sk_px(4, e->tier_percent), e->states,
        SK_MATERIAL_CORNERS_ALL, 0, 0};
    if (e->part == RMGUI_SKIN_PART_STRIPES) { stripes(fb, e, &p); return 0; }
    if (sk_global_caption(e->part)) {
        int gray = (e->states & (GD | GI)) != 0;
        p.accent = semantic(&p, e->part == RMGUI_SKIN_PART_CLOSE ? 4 :
            e->part == RMGUI_SKIN_PART_MINIMIZE ? 54 : 90);
        /* A window that is not the active one shows plain light gray controls,
         * the DISABLED face; hover and press on it keep their usual lightening
         * and darkening of that gray. */
        if (gray) p.accent = blend(p.panel, p.surface, 128);
        p.border = blend(gray ? p.surface : p.accent, sk_grey(0, 255), 64);
        if (e->states & GF) p.border = blend(p.border, p.focus, 32);
        s.border_px = e->tier_percent < 200 ? 1 : e->tier_percent / 100;
        s.radius_px = r.h / 2;
        s.states |= GS;
        if ((e->states & GI) && !(e->states & (GH | GP))) s.states |= GD;
        s.states &= ~(GI | GF | GA);
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW) {
        result = metal(fb, e, &p, s);
        if (result != 0) return -1;
        return 0;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        if (e->part == RMGUI_SKIN_PART_TAB_SEGMENT_FIRST)
            s.rounded_corners = SK_MATERIAL_CORNER_TL | SK_MATERIAL_CORNER_BL;
        else if (e->part == RMGUI_SKIN_PART_TAB_SEGMENT_LAST)
            s.rounded_corners = SK_MATERIAL_CORNER_TR | SK_MATERIAL_CORNER_BR;
        else if (e->part == RMGUI_SKIN_PART_FILL) s.rounded_corners = 0;
        if (e->part == RMGUI_SKIN_PART_TRACK) s.states &= ~(GS | GA);
        if (s.states & (GS | GA)) {
            p.border = blend(p.accent, p.focus, 128);
        }
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        s.rounded_corners = 0;
        if (!(e->states & row_lit(e))) {
            p.base = p.background;
            s.states &= ~GA;
        }
    } else if (e->part == RMGUI_SKIN_PART_FILL || scrollbar_thumb ||
        (e->target == RMGUI_SKIN_TARGET_SLIDER && e->part == RMGUI_SKIN_PART_THUMB)) {
        s.states |= GS;
    } else if (e->part == RMGUI_SKIN_PART_TRACK || scrollbar_track ||
        (e->target == RMGUI_SKIN_TARGET_CHOICE && !(e->states & GS))) {
        p.base = p.background;
        s.states &= ~(GS | GA);
    }
    if ((e->states & (GF | GA)) && !(e->states & GD) && !sk_global_caption(e->part))
        p.border = p.focus;
    if (scrollbar_thumb || scrollbar_track)
        s.vertical = e->part == RMGUI_SKIN_PART_THUMB || e->part == RMGUI_SKIN_PART_TRACK;
    s.smooth_gloss = scrollbar_thumb;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        selection(fb, e, &p);
        focus(fb, e, &p);
        return 0;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB || e->target == RMGUI_SKIN_TARGET_BUTTON) {
        result = toolbar_glass(fb, e, &p, &s);
    } else if (scrollbar_track || e->part == RMGUI_SKIN_PART_TRACK ||
        (e->target == RMGUI_SKIN_TARGET_DROPDOWN && (e->states & (GS | GA)))) {
        result = rmgui__skin_gel(fb, r, &p, &s);
    } else {
        if (scrollbar_thumb && !(s.states & (GD | GI))) p.border = p.accent;
        result = rmgui__skin_aqua_capsule(fb, r, &p, &s);
    }
    if (result != 0) return -1;
    if (e->target == RMGUI_SKIN_TARGET_DROPDOWN) {
        rmgui_rect_t well = {r.x + r.w - e->right, r.y, e->right, r.h};
        s.states |= GS;
        s.rounded_corners = SK_MATERIAL_CORNER_TR | SK_MATERIAL_CORNER_BR;
        if (rmgui__skin_aqua_capsule(fb, well, &p, &s) != 0) return -1;
    }
    if (e->target == RMGUI_SKIN_TARGET_PROGRESS && e->part == RMGUI_SKIN_PART_FILL) {
        int x, y, period = sk_px(12, e->tier_percent);
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x)
            if ((x + y) % period < period / 3) {
                uint8_t *pixel = fb->pixels + ((size_t)(r.y + y) * (size_t)fb->width +
                    (size_t)(r.x + x)) * 4;
                pixel[0] = (uint8_t)((4 * pixel[0] + p.background.r) / 5);
                pixel[1] = (uint8_t)((4 * pixel[1] + p.background.g) / 5);
                pixel[2] = (uint8_t)((4 * pixel[2] + p.background.b) / 5);
            }
    }
    focus(fb, e, &p);
    return 0;
}
