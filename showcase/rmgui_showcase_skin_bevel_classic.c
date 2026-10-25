#include "rmgui_showcase_skin_internal.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_bevel_classic = {
    28, 24, 0, 2, 18, 18, 8, paint, configure
};

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    unsigned face = e->states & GH ? RMGUI_STYLE_ROLE_HOVER : RMGUI_STYLE_ROLE_RAISED;
    if (e->states & (GD | GI))
        face = RMGUI_STYLE_ROLE_PANEL;
    sk_role_bevel(e, RMGUI_STYLE_ROLE_BACKGROUND, face, RMGUI_STYLE_ROLE_TEXT_MUTED);
    if (e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->part == RMGUI_SKIN_PART_CARD) {
        sk_role_bevel(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND,
                      RMGUI_STYLE_ROLE_BORDER_STRONG);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
        ((e->states & GD) || !(e->states & (GS | GH | GP)))) {
        sk_role_bevel(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND,
                      RMGUI_STYLE_ROLE_BORDER_STRONG);
        return;
    }
    if (sk_global_caption(e->part) || sk_global_glyph(e->part) ||
        sk_global_arrow(e->part)) {
        *w = *h = 18;
        *ix = *iy = 0;
    }
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_RAISED,
                     e->states & (GD | GI) ? RMGUI_STYLE_ROLE_TEXT_MUTED :
                                            RMGUI_STYLE_ROLE_TEXT);
    } else if (e->part == RMGUI_SKIN_PART_TITLE) {
        sk_role_ramp(e, e->states & GI ? RMGUI_STYLE_ROLE_BORDER :
                                        RMGUI_STYLE_ROLE_ACCENT,
                     e->states & GI ? RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_RAISED);
        *w = 64;
        *ix = 2;
        *iy = 1;
    } else if (e->part == RMGUI_SKIN_PART_BODY) {
        *w = *h = 8;
        *ix = *iy = 1;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
    } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BACKGROUND, RMGUI_STYLE_ROLE_PANEL);
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BACKGROUND,
                     e->states & GD ? RMGUI_STYLE_ROLE_PANEL :
                     e->states & GS ? RMGUI_STYLE_ROLE_ACCENT :
                     e->states & GH ? RMGUI_STYLE_ROLE_HOVER : RMGUI_STYLE_ROLE_RAISED);
    } else if (e->part == RMGUI_SKIN_PART_FILL) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_ACCENT,
                     e->states & GD ? RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_HOVER);
        if (e->target == RMGUI_SKIN_TARGET_PROGRESS) {
            *w = 8;
            *ix = 0;
            *iy = 2;
            e->tile_center = e->tile_edges = 1;
        }
    } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_ACCENT, RMGUI_STYLE_ROLE_RAISED);
    } else if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
               e->target == RMGUI_SKIN_TARGET_CHOICE ||
               e->part == RMGUI_SKIN_PART_TRACK) {
        sk_role_bevel(e, RMGUI_STYLE_ROLE_BACKGROUND,
                     e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ? RMGUI_STYLE_ROLE_BACKGROUND :
                     e->states & GD ? RMGUI_STYLE_ROLE_PANEL :
                     e->states & GH ? RMGUI_STYLE_ROLE_HOVER :
                     e->target == RMGUI_SKIN_TARGET_CHOICE ? RMGUI_STYLE_ROLE_PANEL :
                                                            RMGUI_STYLE_ROLE_BACKGROUND,
                     RMGUI_STYLE_ROLE_TEXT_MUTED);
    }
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        *w = *h = 18;
        *ix = *iy = 0;
    }
    if (e->target == RMGUI_SKIN_TARGET_TAB)
        *ix = *iy = 3;
    if (e->part == RMGUI_SKIN_PART_TRACK &&
        e->target != RMGUI_SKIN_TARGET_PROGRESS)
        e->tile_center = 1;
    if (e->mode != RMGUI_SKIN_TILE && (e->states & (GF | GA)) &&
        e->part == RMGUI_SKIN_PART_FACE && e->target != RMGUI_SKIN_TARGET_WINDOW) {
        *ix = *iy = 5;
        e->tile_edges = 1;
    }
}

static int glyph_pixel(unsigned part, int x, int y)
{
    switch (part) {
    case RMGUI_SKIN_PART_CLOSE_GLYPH:
        return x >= 5 && x <= 12 && y >= 5 && y <= 12 &&
               (x == y || x + y == 17 || x == y + 1 || x + y == 18);
    case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
        return x >= 4 && x <= 11 && y >= 11 && y <= 12;
    case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
        return x >= 4 && x <= 12 && y >= 4 && y <= 12 &&
               (x == 4 || x == 12 || y == 4 || y == 5 || y == 12);
    default:
        return (x >= 4 && x <= 10 && y >= 7 && y <= 13 &&
                (x == 4 || x == 10 || y == 7 || y == 8 || y == 13)) ||
               (x >= 7 && x <= 13 && y >= 4 && y <= 10 &&
                (y == 4 || y == 5 || x == 13 || (x >= 11 && y == 10)));
    }
}

static int arrow_pixel(unsigned part, int x, int y)
{
    int swap, dx;
    if (part == RMGUI_SKIN_PART_ARROW_DOWN)
        y = 17 - y;
    else if (part == RMGUI_SKIN_PART_ARROW_LEFT) {
        swap = x; x = y; y = swap;
    } else if (part == RMGUI_SKIN_PART_ARROW_RIGHT) {
        swap = x; x = y; y = 17 - swap;
    }
    dx = x > 8 ? x - 8 : 8 - x;
    return y >= 6 && y <= 10 && dx <= y - 6;
}

static void paint_symbol(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, shift = (e->states & GP) != 0;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 18 / r.w - shift, ly = y * 18 / r.h - shift;
            int on = sk_global_glyph(e->part) ? glyph_pixel(e->part, lx, ly) :
                                              arrow_pixel(e->part, lx, ly);
            int emboss = (e->states & GD) &&
                (sk_global_glyph(e->part) ? glyph_pixel(e->part, lx - 1, ly - 1) :
                                          arrow_pixel(e->part, lx - 1, ly - 1));
            if (on || emboss)
                sk_put(fb, r.x + x, r.y + y, sk_grey(on ? 255 : 0, 255));
        }
}

static int bevel_value(int x, int y, int w, int h, int rim, int sunken)
{
    int outer = x == 0 || y == 0 || x == w - 1 || y == h - 1;
    int upper = x < rim || y < rim;
    if (x >= rim && y >= rim && x < w - rim && y < h - rim)
        return -1;
    if (sunken)
        return upper ? (outer ? 96 : 0) : (outer ? 255 : 194);
    return upper ? (outer ? 255 : 210) : (outer ? 0 : 106);
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int tier = e->tier_percent, x, y;
    int w = (r.w * 100 + tier / 2) / tier;
    int h = (r.h * 100 + tier / 2) / tier;
    int disabled = (e->states & GD) != 0;
    int pressed = !disabled && (e->states & GP);
    int hover = !disabled && (e->states & GH);
    int choice = e->target == RMGUI_SKIN_TARGET_CHOICE;
    int track = e->part == RMGUI_SKIN_PART_TRACK;
    int field = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD;
    int selected = !disabled && (e->states & GS);
    int sunken = pressed || choice || track || field ||
                 (selected && e->target == RMGUI_SKIN_TARGET_BUTTON);
    (void)skin;
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) {
        paint_symbol(fb, e);
        return;
    }
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 100 / tier, ly = y * 100 / tier;
            int rx = w - 1 - lx, by = h - 1 - ly;
            int edge = lx < rx ? lx : rx;
            int ey = ly < by ? ly : by;
            int value = 128, alpha = 255, bevel;
            if (ey < edge) edge = ey;
            bevel = bevel_value(lx, ly, w, h, 2, sunken);
            if (e->part == RMGUI_SKIN_PART_SHADOW) {
                value = 0;
                alpha = edge < 4 ? 0 : edge < 8 ? 52 : 0;
            } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
                value = 255;
                alpha = 0;
            } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
                value = 64;
            } else if (e->part == RMGUI_SKIN_PART_BODY) {
                value = edge < 1 ? 0 : 255;
            } else if (e->target == RMGUI_SKIN_TARGET_PANEL ||
                       e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
                       e->part == RMGUI_SKIN_PART_CARD) {
                value = bevel >= 0 ? bevel : 128;
            } else if (e->part == RMGUI_SKIN_PART_TITLE) {
                value = 80 + lx * 110 / (w > 1 ? w - 1 : 1);
                if (e->states & (GF | GS)) value += 14;
                if (ly == 0) value += 12;
                if (e->states & GI) value = 190;
            } else if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
                int dx = 2 * lx - (w - 1), dy = 2 * ly - (h - 1);
                int radius = w - 2;
                int d2 = dx * dx + dy * dy;
                int inner = radius - 4;
                value = 128;
                if (d2 > radius * radius) alpha = 0;
                else if (d2 > inner * inner)
                    value = dx + dy < 0 ? (d2 > (radius - 2) * (radius - 2) ? 100 : 0) :
                                                          (d2 > (radius - 2) * (radius - 2) ? 255 : 190);
                else if (hover && d2 > (inner - 2) * (inner - 2)) value = 0;
            } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
                value = disabled || !(e->states & (GS | GH | GP)) ?
                    (bevel >= 0 ? bevel : 128) : selected ? 100 : hover ? 255 : 0;
                if ((e->states & GF) && edge == 1 && ((lx + ly) & 1) == 0)
                    value = 255;
            } else if (e->part == RMGUI_SKIN_PART_FILL) {
                value = ly < 2 ? 80 : ly >= h - 2 ? 0 : 32;
                if (e->target == RMGUI_SKIN_TARGET_PROGRESS) {
                    if (lx >= 6) alpha = 0;
                    else value = lx == 0 || ly == 0 ? 65 : 0;
                }
            } else {
                if (bevel >= 0) value = bevel;
                else if (choice || field) value = 128;
                else if (track) {
                    value = e->target == RMGUI_SKIN_TARGET_PROGRESS ? 128 :
                            ((lx ^ ly) & 1) ? 96 : 160;
                } else if (pressed || selected) value = 112;
                if (e->target == RMGUI_SKIN_TARGET_TAB) {
                    if (ly < 2 && (lx < 2 - ly || rx < 2 - ly)) alpha = 0;
                    if ((e->states & GS) && by < 2 && lx >= 2 && rx >= 2)
                        value = 128;
                    if (!(e->states & GS) && ly >= 2 && edge >= 2) value = 116;
                }
                if (e->part == RMGUI_SKIN_PART_THUMB && edge >= 4) {
                    int center = w / 2;
                    if (lx >= center - 3 && lx <= center + 3 &&
                        ly >= h / 2 - 3 && ly <= h / 2 + 3)
                        value = lx % 3 == 0 ? 100 : lx % 3 == 1 ? 255 : value;
                }
                if ((e->states & GI) && sk_global_caption(e->part) && edge >= 2)
                    value = 128;
                if (hover && edge == 2) value = 255;
                if (hover && edge == 3 && !track && !field && !choice) value = 110;
                if ((e->states & (GF | GA)) && !disabled && edge == 4 &&
                    ((lx + ly) & 1) == 0) value = 0;
                if ((e->states & GA) && edge == 0) value = 0;
                if (disabled && edge >= 2) value = 128;
            }
            sk_put(fb, r.x + x, r.y + y, sk_grey(value, alpha));
        }
}
