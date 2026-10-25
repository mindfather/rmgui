#include "rmgui_showcase_skin_internal.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_pixel_retro = {
    24, 24, 4, 2, 18, 18, 8, paint, configure
};

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    unsigned low = RMGUI_STYLE_ROLE_BACKGROUND;
    unsigned high = RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_BODY) {
        *w = *h = 8;
        *ix = *iy = 1;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) {
        e->tint_kind = RMGUI_SKIN_TINT_ROLE;
        e->tint = (rmgui_color_t){0};
        e->tint_role = e->states & GD ? RMGUI_STYLE_ROLE_TEXT_MUTED :
                      sk_global_glyph(e->part) && (e->states & GH) ?
                          RMGUI_STYLE_ROLE_BACKGROUND :
                      e->states & GI ? RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT;
        return;
    }
    if (e->mode != RMGUI_SKIN_TILE && !sk_global_caption(e->part)) {
        e->tile_center = e->tile_edges = 1;
        *ix = *iy = 4;
        if (e->part == RMGUI_SKIN_PART_TRACK ||
            (e->part == RMGUI_SKIN_PART_FILL &&
             e->target != RMGUI_SKIN_TARGET_PROGRESS))
            *ix = *iy = 3;
        if (e->part == RMGUI_SKIN_PART_FILL && e->target == RMGUI_SKIN_TARGET_PROGRESS) {
            *ix = 0;
            *iy = 3;
        }
    }
    if (e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
         ((e->states & GD) || !(e->states & (GS | GH | GP))))) {
        sk_role_bevel(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND,
                      RMGUI_STYLE_ROLE_BORDER_STRONG);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
        low = RMGUI_STYLE_ROLE_PANEL;
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    } else if (e->part == RMGUI_SKIN_PART_SHADOW) {
        high = low;
    } else if (e->part == RMGUI_SKIN_PART_TRACK || (e->states & (GI | GD))) {
        high = RMGUI_STYLE_ROLE_PANEL;
    } else if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
               e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
               e->part == RMGUI_SKIN_PART_INDICATOR ||
               e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    }
    if (!(e->states & (GD | GI))) {
        if (e->states & GP)
            high = RMGUI_STYLE_ROLE_PRESSED;
        else if (e->states & GH)
            high = RMGUI_STYLE_ROLE_HOVER;
        if (e->states & (GF | GA))
            low = RMGUI_STYLE_ROLE_FOCUS;
        else if (e->states & GS)
            low = RMGUI_STYLE_ROLE_ACCENT;
        if (e->part == RMGUI_SKIN_PART_FILL)
            high = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD)
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    if (sk_global_caption(e->part) && (e->states & GH) && !(e->states & GD)) {
        low = RMGUI_STYLE_ROLE_RAISED;
        high = RMGUI_STYLE_ROLE_TEXT;
    }
    if (e->target == RMGUI_SKIN_TARGET_BACKDROP ||
        e->part == RMGUI_SKIN_PART_SHADOW ||
        (sk_global_caption(e->part) && (e->states & GH) && !(e->states & GD)))
        sk_role_ramp(e, low, high);
    else
        sk_role_bevel(e, low, high, e->states & GD ?
                      RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT);
    if (e->part == RMGUI_SKIN_PART_THUMB) {
        *w = 18;
        *h = 20;
        *ix = *iy = 4;
    } else if (e->part == RMGUI_SKIN_PART_SHADOW) {
        *w = *h = 24;
        *ix = *iy = 6;
    }
}

/* A two-step cutout is kept in the fixed nine-slice corners. */
static int inside(int x, int y, int w, int h, int notch, int top_only)
{
    int ex, ey;
    if (x < 0 || y < 0 || x >= w || y >= h)
        return 0;
    ex = x < w - 1 - x ? x : w - 1 - x;
    ey = top_only || y < h - 1 - y ? y : h - 1 - y;
    return notch == 0 || ex >= notch || ey >= notch || ex + ey >= notch;
}

static int dither(int x, int y, int row, int height, int pressed, int hover)
{
    static const unsigned char order[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
    };
    int density = height > 1 ? row * 12 / (height - 1) : 6;
    if (pressed)
        density = 15 - density;
    if (hover)
        return order[y & 3][x & 3] < density ? 128 : 148;
    return order[y & 3][x & 3] < density ? 112 : 136;
}

static int caption_pixel(unsigned part, int x, int y)
{
    switch (part) {
    case RMGUI_SKIN_PART_CLOSE_GLYPH:
        return x >= 1 && x <= 7 && y >= 1 && y <= 7 &&
               ((x - y >= -1 && x - y <= 1) ||
                (x + y >= 7 && x + y <= 9));
    case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
        return x >= 1 && x <= 7 && y >= 6 && y <= 7;
    case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
        return x >= 1 && x <= 7 && y >= 1 && y <= 7 &&
               (x == 1 || x == 7 || y <= 2 || y == 7);
    default:
        return (x >= 3 && x <= 7 && y >= 1 && y <= 5 &&
                (x == 7 || y <= 2 || (x == 3 && y <= 3))) ||
               (x >= 1 && x <= 5 && y >= 3 && y <= 7 &&
                (x == 1 || x == 5 || y == 3 || y == 7));
    }
}

static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, w = (r.w * 100 + e->tier_percent / 2) / e->tier_percent;
    int h = (r.h * 100 + e->tier_percent / 2) / e->tier_percent;
    int shift = (e->states & GP) && !(e->states & GD) ? 1 : 0;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 100 / e->tier_percent - shift;
            int ly = y * 100 / e->tier_percent - shift;
            int on;
            if (sk_global_glyph(e->part)) {
                on = caption_pixel(e->part, lx - (w - 9) / 2, ly - (h - 9) / 2);
            } else {
                int u = lx - (w - 9) / 2, v = ly - (h - 9) / 2;
                int t;
                if (e->part == RMGUI_SKIN_PART_ARROW_DOWN)
                    v = 8 - v;
                else if (e->part == RMGUI_SKIN_PART_ARROW_LEFT) {
                    t = u; u = v; v = t;
                } else if (e->part == RMGUI_SKIN_PART_ARROW_RIGHT) {
                    t = u; u = v; v = 8 - t;
                }
                on = v >= 2 && v <= 5 && u >= 5 - v && u <= 3 + v;
            }
            sk_put(fb, r.x + x, r.y + y, sk_grey(255, on ? 255 : 0));
        }
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int tier = e->tier_percent, x, y;
    int w = (r.w * 100 + tier / 2) / tier;
    int h = (r.h * 100 + tier / 2) / tier;
    int disabled = (e->states & GD) != 0;
    int inactive = (e->states & GI) != 0;
    int pressed = !disabled && (e->states & GP);
    int hover = !disabled && (e->states & GH);
    int top_only = e->target == RMGUI_SKIN_TARGET_TAB || e->part == RMGUI_SKIN_PART_TITLE;
    int tile = e->mode == RMGUI_SKIN_TILE;
    int content = e->part == RMGUI_SKIN_PART_CARD ||
                  e->target == RMGUI_SKIN_TARGET_PANEL ||
                  e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
                  (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
                   ((e->states & GD) || !(e->states & (GS | GH | GP))));
    int notch = e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_FILL ? 1 : 2;
    (void)skin;
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) {
        glyph(fb, e);
        return;
    }
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 100 / tier, ly = y * 100 / tier;
            int ex = lx < w - 1 - lx ? lx : w - 1 - lx;
            int ey = ly < h - 1 - ly ? ly : h - 1 - ly;
            int edge = ex < ey ? ex : ey;
            int value = 255, alpha = 255;
            if (e->part == RMGUI_SKIN_PART_SHADOW) {
                alpha = lx >= 2 && ly >= 2 &&
                        (lx >= w - 2 || ly >= h - 2) ? 255 : 0;
                value = 0;
            } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
                alpha = 0;
            } else if (e->part == RMGUI_SKIN_PART_BODY) {
                value = edge < 1 ? 0 : 255;
            } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
                value = ((lx ^ ly) & 4) ? 208 : 255;
            } else {
                alpha = tile || inside(lx, ly, w, h, notch, top_only) ? 255 : 0;
                value = content || e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
                        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
                         !(e->states & (GH | GP | GS))) ?
                            128 : dither(lx, ly, ly, h, pressed, hover);
                if (!inside(lx - 2, ly - 2, w - 4, h - 4,
                            notch > 1 ? 1 : 0, top_only))
                    value = edge == 0 ? 0 : 32;
                else if (lx == 2 || ly == 2)
                    value = pressed ? 96 : 255;
                else if (lx == w - 3 || ly == h - 3)
                    value = pressed ? 255 : 64;
                if (disabled && !content && e->target != RMGUI_SKIN_TARGET_TEXT_FIELD && edge >= 3)
                    value = ((lx ^ ly) & 1) ? 124 : 128;
                if (inactive && !content && e->target != RMGUI_SKIN_TARGET_TEXT_FIELD && edge >= 3)
                    value = ly % 3 == 0 ? 120 : 132;
                if ((e->states & (GF | GA)) && edge == 3)
                    value = ((lx + ly) & 1) ? 255 : 0;
                if (e->target == RMGUI_SKIN_TARGET_TAB && (e->states & GS)) {
                    if (ly < 4 && ex >= 3) value = 0;
                    if (ly >= h - 2) value = 255;
                }
                if (sk_global_caption(e->part) && hover) {
                    if (edge >= 3) value = ((lx ^ ly) & 1) ? 240 : 255;
                    if (edge == 2) value = 0;
                }
                if (e->part == RMGUI_SKIN_PART_THUMB &&
                    lx >= w / 2 - 3 && lx <= w / 2 + 3 &&
                    ly >= h / 2 - 3 && ly <= h / 2 + 3 &&
                    (lx - w / 2) % 3 == 0 && (ly - h / 2) % 3 == 0)
                    value = pressed ? 255 : 0;
                if (e->target == RMGUI_SKIN_TARGET_PROGRESS &&
                    e->part == RMGUI_SKIN_PART_FILL) {
                    alpha = lx >= w - 2 ? 0 : 255;
                    value = lx == 0 || ly == h - 1 ? 0 :
                            lx == 1 || ly == 0 ? 255 :
                            ((lx ^ ly) & 1) ? 112 : 144;
                }
            }
            sk_put(fb, r.x + x, r.y + y, sk_grey(value, alpha));
        }
}
