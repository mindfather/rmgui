#include "rmgui_showcase_skin_internal.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_lion = {
    48, 28, 12, 1, 22, 24, 12, paint, configure
};

static int gel(const rmgui_skin_t *e)
{
    return e->part == RMGUI_SKIN_PART_FILL ||
           e->part == RMGUI_SKIN_PART_THUMB ||
           ((e->target == RMGUI_SKIN_TARGET_BUTTON ||
             e->target == RMGUI_SKIN_TARGET_TAB ||
             e->target == RMGUI_SKIN_TARGET_LIST_ROW) && (e->states & (GS | GA)));
}

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    unsigned low = RMGUI_STYLE_ROLE_BORDER_STRONG;
    unsigned high = RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_BODY) {
        *w = *h = 8;
        *ix = *iy = 1;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (sk_global_glyph(e->part) || sk_global_caption(e->part)) {
        *w = *h = 24;
        *ix = *iy = 0;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        if (sk_global_caption(e->part) && (e->states & (GD | GI)))
            sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_PANEL);
        return;
    }
    if (sk_global_arrow(e->part))
        return;
    if (e->part == RMGUI_SKIN_PART_SHADOW) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER_STRONG, RMGUI_STYLE_ROLE_BORDER_STRONG);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->part == RMGUI_SKIN_PART_CARD) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE) {
        *w = *h = 24;
        *ix = *iy = 8;
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_TITLE) {
        *w = 32;
        *h = 28;
        *ix = 8;
        *iy = 2;
    } else if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD) {
        *w = 32;
        *ix = *iy = 5;
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        *w = 24;
        *ix = *iy = 1;
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        *w = 36;
        *ix = 9;
        *iy = 4;
    } else if (e->part == RMGUI_SKIN_PART_THUMB) {
        *w = *h = 22;
        *ix = *iy = 10;
    }
    if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
        (e->part == RMGUI_SKIN_PART_TITLE || e->part == RMGUI_SKIN_PART_FACE)) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
        low = RMGUI_STYLE_ROLE_PANEL; high = RMGUI_STYLE_ROLE_BACKGROUND;
    } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
        low = RMGUI_STYLE_ROLE_ACCENT;
        high = RMGUI_STYLE_ROLE_RAISED;
    } else if (gel(e)) {
        low = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (e->states & GD) {
        low = RMGUI_STYLE_ROLE_BORDER;
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_PANEL;
    } else if (e->states & GP) {
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_PRESSED;
    } else if (e->states & GH) {
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_HOVER;
        if (!gel(e)) low = RMGUI_STYLE_ROLE_FOCUS;
    } else if (e->states & GF) {
        low = RMGUI_STYLE_ROLE_FOCUS;
    }
    if (e->states & GI) {
        low = e->part == RMGUI_SKIN_PART_TITLE ? RMGUI_STYLE_ROLE_RAISED : RMGUI_STYLE_ROLE_BORDER;
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->part == RMGUI_SKIN_PART_TITLE ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_PANEL;
    }
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GP)))
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    if ((e->part == RMGUI_SKIN_PART_FILL || e->part == RMGUI_SKIN_PART_THUMB) &&
        !(e->states & (GD | GI)))
        sk_role_bevel(e, RMGUI_STYLE_ROLE_TEXT, RMGUI_STYLE_ROLE_ACCENT,
                      RMGUI_STYLE_ROLE_BACKGROUND);
    else if (!gel(e) && !(e->states & (GD | GP | GH | GF | GI)) &&
             (e->target == RMGUI_SKIN_TARGET_BUTTON || e->target == RMGUI_SKIN_TARGET_DROPDOWN ||
              e->target == RMGUI_SKIN_TARGET_TAB))
        sk_role_bevel(e, RMGUI_STYLE_ROLE_BORDER_STRONG, RMGUI_STYLE_ROLE_PANEL,
                      RMGUI_STYLE_ROLE_BACKGROUND);
    else
        sk_role_ramp(e, low, high);
}

static int cover(int x, int y, int w, int h, int radius, int top_only)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return 0;
    return sk_global_cover(SK_LION, x, y, w, h, radius, top_only);
}

static void caption(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, d = r.w < r.h ? r.w : r.h;
    int ox = (r.w - d) / 2, oy = (r.h - d) / 2;
    int bw = d / 14 + 1;
    for (y = 0; y < d; ++y)
        for (x = 0; x < d; ++x) {
            int outer = cover(x, y, d, d, d / 2, 0);
            int inner = cover(x - bw, y - bw, d - 2 * bw, d - 2 * bw,
                              (d - 2 * bw) / 2, 0);
            int t = y * 255 / d;
            int v = t < 112 ? 255 - t / 4 : 155 + (t - 112) / 3;
            if (e->states & GI) v = 210 - t / 5;
            if (e->states & GH) v += 38;
            if (e->states & GF) v += 18;
            if (e->states & GP) v = v * 2 / 3;
            if (e->states & GD) v = 210 - t / 5;
            if (inner < 128) v = e->states & GH ? 125 : 78;
            sk_put(fb, r.x + ox + x, r.y + oy + y, sk_grey(v, outer));
        }
}

static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y;
    if (!(e->states & (GH | GP | GF)) || (e->states & (GD | GI))) return;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int u = (2 * x + 1) * 24 / (2 * r.w) - 12;
            int v = (2 * y + 1) * 24 / (2 * r.h) - 12;
            int au = u < 0 ? -u : u, av = v < 0 ? -v : v;
            int on;
            if (e->part == RMGUI_SKIN_PART_CLOSE_GLYPH)
                on = au <= 4 && av <= 4 && ((u - v >= -1 && u - v <= 1) ||
                                             (u + v >= -1 && u + v <= 1));
            else if (e->part == RMGUI_SKIN_PART_MINIMIZE_GLYPH)
                on = au <= 4 && av <= 1;
            else
                on = (au <= 4 && av <= 1) || (av <= 4 && au <= 1);
            if (on) sk_put(fb, r.x + x, r.y + y, sk_grey(255, e->states & GP ? 255 : 208));
        }
}

static int radius_for(const rmgui_skin_t *e, int w, int h)
{
    if (e->part == RMGUI_SKIN_PART_BODY) return 0;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) return 0;
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD) return sk_px(5, e->tier_percent);
    if (e->target == RMGUI_SKIN_TARGET_WINDOW || e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU) return sk_px(6, e->tier_percent);
    if (e->part == RMGUI_SKIN_PART_INDICATOR) return sk_px(5, e->tier_percent);
    if (e->target == RMGUI_SKIN_TARGET_TAB) return sk_px(9, e->tier_percent);
    return (w < h ? w : h) / 2;
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, tier = e->tier_percent;
    int bw = sk_px(1, tier), rad = radius_for(e, r.w, r.h);
    int tiled = e->mode == RMGUI_SKIN_TILE;
    int well = e->part == RMGUI_SKIN_PART_TRACK || e->target == RMGUI_SKIN_TARGET_TEXT_FIELD;
    int title = e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_TITLE;
    (void)skin;
    if (sk_global_caption(e->part)) { caption(fb, e); return; }
    if (sk_global_glyph(e->part)) { glyph(fb, e); return; }
    if (sk_global_arrow(e->part)) { sk_global_draw_arrow(SK_LION, fb, e); return; }
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 100 / tier, ly = y * 100 / tier;
            int t = e->target == RMGUI_SKIN_TARGET_SCROLLBAR && e->part == RMGUI_SKIN_PART_THUMB ?
                    x * 255 / r.w : y * 255 / r.h;
            int a = tiled ? 255 : cover(x, y, r.w, r.h, rad, title);
            int inner = cover(x - bw, y - bw, r.w - 2 * bw, r.h - 2 * bw,
                              rad > bw ? rad - bw : 0, title);
            int v;
            if (e->part == RMGUI_SKIN_PART_SHADOW) {
                int ex = x < r.w - x - 1 ? x : r.w - x - 1;
                int ey = y < r.h - y - 1 ? y : r.h - y - 1;
                int edge = ex < ey ? ex : ey;
                a = sk_clamp(edge * 6, 0, 64);
                v = 0;
            } else if (e->part == RMGUI_SKIN_PART_BODY) {
                v = inner < 128 ? 0 : 255;
            } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
                v = 192;
            } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
                v = 220;
                a = (lx + ly) % 12 < 5 ? 65 : 0;
            } else {
                if (well) {
                    v = 238 + t / 16;
                    if (y < 3 * bw) v = 95 + y * 130 / (3 * bw);
                } else if (title) {
                    v = 200 - t / 2;
                    v += ly % 3 == 0 ? 5 : 0;
                } else if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE) {
                    v = 180;
                    a = a * (255 - inner) / 255;
                } else if (e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
                           e->part == RMGUI_SKIN_PART_CARD) {
                    v = ly % 4 == 0 ? 214 : ly % 4 == 1 ? 238 : 248;
                } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GP))) {
                    v = 255;
                } else {
                    v = t < 112 ? 250 - t / 3 : 144 + (t - 112) * 93 / 143;
                    if (gel(e)) v = t < 112 ? 210 - t * 3 / 4 : 90 + (t - 112) * 60 / 143;
                    if (e->target == RMGUI_SKIN_TARGET_PROGRESS && e->part == RMGUI_SKIN_PART_FILL)
                        v += (lx + ly) % 12 < 6 ? 30 : -12;
                    if (y == bw) v = 255;
                    if (y == r.h - 2 * bw) v = gel(e) ? 145 : 245;
                }
                if (gel(e) && e->part != RMGUI_SKIN_PART_FILL &&
                    e->part != RMGUI_SKIN_PART_THUMB)
                    v = 190 + v / 4;
                if (e->states & GP) v = v * 3 / 4;
                if (e->states & GH) v += 22;
                if (e->states & GD) v = 195 + v / 5;
                if (inner < 128 && !(e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
                    !(e->states & (GS | GH | GP | GF))))
                    v = e->states & (GF | GH) ? 0 : 28;
                if ((e->states & (GH | GF)) && inner >= 128 &&
                    cover(x - 2 * bw, y - 2 * bw, r.w - 4 * bw, r.h - 4 * bw,
                          rad > 2 * bw ? rad - 2 * bw : 0, title) < 128)
                    v = 225;
                if (inner >= 128 &&
                    (e->target == RMGUI_SKIN_TARGET_PANEL ||
                     e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
                     e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
                     e->part == RMGUI_SKIN_PART_CARD ||
                     (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GP)))))
                    v = 255;
            }
            sk_put(fb, r.x + x, r.y + y, sk_grey(v, a));
        }
}
