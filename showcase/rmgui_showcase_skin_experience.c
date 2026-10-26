#include "rmgui_showcase_desktop_art.h"

#include <stdlib.h>

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_experience = {
    40, 24, 3, 1, 17, 18, 8, paint, configure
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

/* Semantic hue retains the scheme accent's saturation and scheme lightness. */
static rmgui_color_t semantic(const sk_material_palette_t *p, int hue_degrees)
{
    int hi = p->accent.r, lo = hi, ph = p->panel.r, pl = ph;
    int sum, delta, light, sat, chroma, cross, m, h = hue_degrees % 360;
    rmgui_color_t c = {0, 0, 0, p->accent.a};
    hi = p->accent.g > hi ? p->accent.g : hi; lo = p->accent.g < lo ? p->accent.g : lo;
    hi = p->accent.b > hi ? p->accent.b : hi; lo = p->accent.b < lo ? p->accent.b : lo;
    ph = p->panel.g > ph ? p->panel.g : ph; pl = p->panel.g < pl ? p->panel.g : pl;
    ph = p->panel.b > ph ? p->panel.b : ph; pl = p->panel.b < pl ? p->panel.b : pl;
    sum = hi + lo; delta = hi - lo;
    sat = delta ? delta * 255 / (255 - abs(sum - 255)) : 0;
    sat = sk_clamp(sat, 64, 208);
    light = sk_clamp((sum + (ph + pl) / 2) / 3, 48, 208);
    chroma = (255 - abs(2 * light - 255)) * sat / 255;
    cross = chroma * (60 - abs(h % 120 - 60)) / 60; m = light - chroma / 2;
    if (h < 60) { c.r = (uint8_t)chroma; c.g = (uint8_t)cross; }
    else if (h < 120) { c.r = (uint8_t)cross; c.g = (uint8_t)chroma; }
    else if (h < 180) { c.g = (uint8_t)chroma; c.b = (uint8_t)cross; }
    else if (h < 240) { c.g = (uint8_t)cross; c.b = (uint8_t)chroma; }
    else if (h < 300) { c.r = (uint8_t)cross; c.b = (uint8_t)chroma; }
    else { c.r = (uint8_t)chroma; c.b = (uint8_t)cross; }
    c.r = (uint8_t)(c.r + m); c.g = (uint8_t)(c.g + m); c.b = (uint8_t)(c.b + m);
    return c;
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
    if (e->target == RMGUI_SKIN_TARGET_WINDOW) {
        if (sk_global_caption(e->part) || sk_global_glyph(e->part)) {
            *w = e->part == RMGUI_SKIN_PART_CLOSE ||
                e->part == RMGUI_SKIN_PART_CLOSE_GLYPH ? 42 : 24;
            *h = 18; *ix = *iy = 0;
            if (sk_global_caption(e->part)) *ix = *iy = 3;
        } else if (e->part != RMGUI_SKIN_PART_SHADOW) {
            *w = 96; *h = e->part == RMGUI_SKIN_PART_FACE ? 72 : 24;
            *ix = 8; *iy = e->part == RMGUI_SKIN_PART_FACE ? 8 : 4;
        }
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        *w = 32; *h = 24; *ix = *iy = 3;
    } else if (e->target == RMGUI_SKIN_TARGET_CHOICE) {
        *w = *h = 13;
        *ix = *iy = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? 6 : 2;
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR) {
        *w = 17; *h = e->part == RMGUI_SKIN_PART_THUMB ? 64 : 17;
        *ix = *iy = sk_global_arrow(e->part) ? 0 : 2;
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
        else {
            int a = e->part == RMGUI_SKIN_PART_ARROW_LEFT || e->part == RMGUI_SKIN_PART_ARROW_RIGHT;
            int across = a ? dy : dx, along = a ? dx : dy;
            if (e->part == RMGUI_SKIN_PART_ARROW_UP || e->part == RMGUI_SKIN_PART_ARROW_LEFT)
                along = -along;
            on = along >= -2 && along <= 1 && abs(across) <= 1 - along;
            ink = e->states & GD ? p->muted : p->foreground;
        }
        if (on) {
            if (sk_global_glyph(e->part) && x + unit < r.w && y + unit < r.h)
                sk_put(fb, r.x + x + unit, r.y + y + unit, p->shadow);
            sk_put(fb, r.x + x, r.y + y, ink);
        }
    }
}

static void chrome(rmgui_fb_t *fb, const rmgui_skin_t *e,
                   const sk_material_palette_t *palette)
{
    static uint8_t pixels[192 * 144 * 4];
    int width = sk_px(96, e->tier_percent), height = sk_px(72, e->tier_percent);
    rmgui_fb_t tile = {0};
    rmgui_rect_t full = {0, 0, width, height}, r = e->source;
    sk_material_palette_t p = *palette;
    desktop_material_spec_t s = {0};
    int x, y, offset = 0, border = sk_px(6, e->tier_percent);
    p.base = mix(p.panel, p.accent, 208);
    s.scale_percent = e->tier_percent; s.radius_px = sk_px(8, e->tier_percent);
    s.border_px = sk_px(1, e->tier_percent); s.pitch_px = 1;
    s.states = e->states & (GI | GD); s.rounded_corners = DESKTOP_MATERIAL_CORNERS_ALL;
    tile.width = width; tile.height = height; tile.pixels = pixels;
    if (desktop_material_glass(&tile, full, &p, &s) != 0) return;
    if (e->part == RMGUI_SKIN_PART_TOOLBAR) offset = sk_px(24, e->tier_percent);
    else if (e->part == RMGUI_SKIN_PART_STATUS) offset = sk_px(48, e->tier_percent);
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        const uint8_t *src = pixels + ((size_t)(y + offset) * (size_t)width + (size_t)x) * 4;
        rmgui_color_t c = {src[0], src[1], src[2], src[3]};
        if (e->part == RMGUI_SKIN_PART_FACE && x >= border && x < r.w - border &&
            y >= border && y < r.h - border) c.a = 0;
        if ((e->part == RMGUI_SKIN_PART_TOOLBAR || e->part == RMGUI_SKIN_PART_STATUS) &&
            y == r.h - 1) c = p.border;
        sk_put(fb, r.x + x, r.y + y, c);
    }
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    const sk_art_context_t *context = sk_art_context_current();
    rmgui_rect_t r = e->source;
    sk_material_palette_t p;
    desktop_material_spec_t s = {0};
    int x, y, unit = sk_px(1, e->tier_percent), result;
    int disabled = (e->states & GD) != 0;
    int tab = e->target == RMGUI_SKIN_TARGET_TAB;
    (void)skin;
    if (!context) return;
    p = context->palette;
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) { glyph(fb, e, &p); return; }
    if (e->part == RMGUI_SKIN_PART_SHADOW) {
        for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
            int ex = x < r.w - 1 - x ? x : r.w - 1 - x;
            int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
            rmgui_color_t c = p.shadow;
            c.a = (uint8_t)sk_clamp((ex < ey ? ex : ey) * 9 / unit, 0, 56);
            sk_put(fb, r.x + x, r.y + y, c);
        }
        return;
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
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && !sk_global_caption(e->part)) {
        chrome(fb, e, &p); return;
    }
    s.scale_percent = e->tier_percent; s.radius_px = sk_px(3, e->tier_percent);
    s.border_px = unit; s.pitch_px = sk_px(4, e->tier_percent);
    s.rounded_corners = DESKTOP_MATERIAL_CORNERS_ALL; s.states = e->states;
    p.base = mix(p.panel, p.background, 180);
    if (!disabled && e->states & (GH | GF | GA)) p.border = p.focus;
    if (sk_global_caption(e->part)) {
        s.rounded_corners = e->part == RMGUI_SKIN_PART_CLOSE ? DESKTOP_MATERIAL_CORNER_BR :
            e->part == RMGUI_SKIN_PART_MINIMIZE ? DESKTOP_MATERIAL_CORNER_BL : 0;
        p.base = mix(p.panel, p.accent, 140);
        if (e->part == RMGUI_SKIN_PART_CLOSE && !(e->states & (GI | GD))) {
            p.base = p.accent = semantic(&p, 4);
            p.border = mix(p.base, p.shadow, 128);
        }
        s.states &= ~(GS | GA);
    } else if (tab) {
        s.rounded_corners = DESKTOP_MATERIAL_CORNER_TL | DESKTOP_MATERIAL_CORNER_TR;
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
        return;
    } else if (e->part == RMGUI_SKIN_PART_TRACK) {
        p.base = mix(p.panel, p.background, 140);
        s.radius_px = sk_px(2, e->tier_percent);
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR) {
        p.base = mix(p.panel, p.background, 128);
        if (e->part == RMGUI_SKIN_PART_THUMB) p.base = mix(p.base, p.accent, disabled ? 0 : 28);
        s.radius_px = sk_px(2, e->tier_percent);
    } else if (e->target == RMGUI_SKIN_TARGET_SLIDER) {
        if (e->part == RMGUI_SKIN_PART_FILL) p.base = p.accent;
        else if (e->part == RMGUI_SKIN_PART_THUMB) p.base = mix(p.background, p.accent, 40);
        s.radius_px = sk_px(2, e->tier_percent);
    }
    result = sk_global_caption(e->part) ? desktop_material_glass(fb, r, &p, &s) :
        desktop_material_gel(fb, r, &p, &s);
    if (result != 0) return;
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
        if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR && e->part == RMGUI_SKIN_PART_THUMB &&
            abs(x - r.w / 2) <= 3 * unit && abs(y - r.h / 2) <= 2 * unit &&
            ((y - r.h / 2 + 2 * unit) / unit) % 2 == 0) {
            c = mix(p.border, p.base, 80); put = 1;
        }
        if (put) sk_put(fb, r.x + x, r.y + y, c);
    }
}
