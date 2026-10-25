#include "rmgui_showcase_skin_internal.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_experience = {
    32, 28, 3, 1, 18, 15, 8, paint, configure
};

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    unsigned low = RMGUI_STYLE_ROLE_BORDER_STRONG, high = RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_BODY) {
        *w = *h = 8;
        *ix = *iy = 1;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->part == RMGUI_SKIN_PART_CARD ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
         ((e->states & GD) || !(e->states & (GS | GH | GP))))) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part) ||
        e->part == RMGUI_SKIN_PART_SHADOW || e->part == RMGUI_SKIN_PART_STRIPES)
        return;
    if (sk_global_caption(e->part)) {
        if (e->tint_kind == RMGUI_SKIN_TINT_LITERAL) return;
        low = e->states & (GI | GD) ? RMGUI_STYLE_ROLE_BORDER : RMGUI_STYLE_ROLE_PRESSED;
        high = e->states & (GI | GD) ? RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_ACCENT;
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
               (e->part == RMGUI_SKIN_PART_TITLE || e->part == RMGUI_SKIN_PART_FACE)) {
        low = RMGUI_STYLE_ROLE_PRESSED;
        high = e->states & GI ? RMGUI_STYLE_ROLE_BORDER_STRONG : RMGUI_STYLE_ROLE_ACCENT;
        *w = 32; *h = e->part == RMGUI_SKIN_PART_TITLE ? 28 : 32;
        *ix = *iy = 8;
        sk_role_ramp(e, low, high);
        return;
    } else if (e->part == RMGUI_SKIN_PART_FILL) {
        if (e->tint_kind == RMGUI_SKIN_TINT_LITERAL) return;
        low = RMGUI_STYLE_ROLE_PRESSED; high = RMGUI_STYLE_ROLE_ACCENT;
    } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
        low = RMGUI_STYLE_ROLE_BACKGROUND; high = RMGUI_STYLE_ROLE_PANEL;
    } else if (e->part == RMGUI_SKIN_PART_TRACK ||
               e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
               e->part == RMGUI_SKIN_PART_INDICATOR || e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        high = RMGUI_STYLE_ROLE_BACKGROUND;
    }
    if (e->states & GD) {
        low = RMGUI_STYLE_ROLE_BORDER; high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_PANEL;
    } else if (e->states & GP && !sk_global_caption(e->part)) {
        low = RMGUI_STYLE_ROLE_ACCENT;
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ? RMGUI_STYLE_ROLE_BACKGROUND :
            e->target == RMGUI_SKIN_TARGET_BUTTON || e->target == RMGUI_SKIN_TARGET_DROPDOWN ?
                RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_PRESSED;
    } else if (e->states & GH && !sk_global_caption(e->part)) {
        low = RMGUI_STYLE_ROLE_FOCUS;
        high = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
            RMGUI_STYLE_ROLE_BACKGROUND : RMGUI_STYLE_ROLE_PANEL;
    } else if (e->states & (GF | GA) && !sk_global_caption(e->part)) {
        low = e->states & GF ? RMGUI_STYLE_ROLE_FOCUS : RMGUI_STYLE_ROLE_ACCENT;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB && e->states & GS) {
        low = RMGUI_STYLE_ROLE_ACCENT; high = RMGUI_STYLE_ROLE_PANEL;
    } else if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && e->states & GS) {
        low = RMGUI_STYLE_ROLE_ACCENT; high = RMGUI_STYLE_ROLE_HOVER;
    } else if (e->target == RMGUI_SKIN_TARGET_CHOICE && e->states & GS) {
        low = RMGUI_STYLE_ROLE_ACCENT; high = RMGUI_STYLE_ROLE_BACKGROUND;
    }
    if (!sk_global_caption(e->part) && e->target != RMGUI_SKIN_TARGET_BACKDROP &&
        e->part != RMGUI_SKIN_PART_FILL && !(e->states & (GH | GF | GA)) &&
        !(e->states & GP && (e->target == RMGUI_SKIN_TARGET_BUTTON ||
                            e->target == RMGUI_SKIN_TARGET_DROPDOWN)) &&
        !(e->states & GS && (e->target == RMGUI_SKIN_TARGET_TAB ||
                            e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
                            e->target == RMGUI_SKIN_TARGET_CHOICE)))
        sk_role_bevel(e,
            e->part == RMGUI_SKIN_PART_TRACK ||
            e->part == RMGUI_SKIN_PART_INDICATOR || e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ||
            e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->target == RMGUI_SKIN_TARGET_PANEL ||
            e->part == RMGUI_SKIN_PART_CARD
                ? RMGUI_STYLE_ROLE_BORDER_STRONG : RMGUI_STYLE_ROLE_BACKGROUND,
            high, e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
                RMGUI_STYLE_ROLE_BORDER_STRONG : RMGUI_STYLE_ROLE_TEXT_MUTED);
    else
        sk_role_ramp(e, low, high);
    if (e->target == RMGUI_SKIN_TARGET_DROPDOWN) {
        *w = 48; *ix = 16; *iy = 3;
    } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
        *ix = *iy = 4;
    } else if (e->target == RMGUI_SKIN_TARGET_SLIDER && e->part == RMGUI_SKIN_PART_THUMB) {
        *w = 16; *h = 22; *ix = 4; *iy = 6;
    } else if (e->part == RMGUI_SKIN_PART_TRACK) {
        *ix = *iy = 3;
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR && e->part == RMGUI_SKIN_PART_THUMB) {
        *ix = 3; *iy = 11;
    } else if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
               e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
        *ix = *iy = 1;
    }
}

static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, dim = (e->states & GD) ? 112 : (e->states & GI) ? 176 : 255;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int lx = x * 20 / r.w, ly = y * 20 / r.h;
        int px = lx - ((e->states & GP) ? 1 : 0);
        int py = ly - ((e->states & GP) ? 1 : 0);
        int unit = sk_px(1, e->tier_percent);
        int edge = x < r.w - 1 - x ? x : r.w - 1 - x;
        int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
        int on = 0, alpha = 0;
        if (ey < edge) edge = ey;
        if (e->part == RMGUI_SKIN_PART_CLOSE_GLYPH)
            on = px >= 6 && px <= 13 && py >= 6 && py <= 13 &&
                 ((px - py >= -1 && px - py <= 1) || (px + py >= 18 && px + py <= 20));
        else if (e->part == RMGUI_SKIN_PART_MINIMIZE_GLYPH)
            on = px >= 5 && px <= 13 && py >= 12 && py <= 13;
        else if (e->part == RMGUI_SKIN_PART_MAXIMIZE_GLYPH)
            on = px >= 5 && px <= 14 && py >= 5 && py <= 14 &&
                 (px <= 6 || px >= 13 || py <= 6 || py >= 13);
        else
            on = (px >= 5 && px <= 11 && py >= 8 && py <= 14 &&
                  (px <= 6 || px >= 10 || py <= 9 || py >= 13)) ||
                 (px >= 8 && px <= 14 && py >= 5 && py <= 11 &&
                  (py <= 6 || px >= 13));
        if (edge >= unit) {
            int outer = sk_global_cover(SK_EXPERIENCE, x - unit, y - unit,
                r.w - 2 * unit, r.h - 2 * unit, 2 * unit, 0);
            int inner = edge >= 2 * unit ? sk_global_cover(SK_EXPERIENCE,
                x - 2 * unit, y - 2 * unit, r.w - 4 * unit, r.h - 4 * unit, unit, 0) : 0;
            int strength = e->states & GP ? 100 : e->states & GH ? 255 : 200;
            alpha = outer * (255 - inner) / 255 * strength / 255;
        }
        if (on) alpha = dim;
        if ((e->states & GF) && edge < unit && ((x / unit + y / unit) & 1)) alpha = 255;
        if (alpha) sk_put(fb, r.x + x, r.y + y, sk_grey(255, alpha));
    }
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int tier = e->tier_percent, x, y;
    int unit = sk_px(1, tier), radius = sk_px(3, tier);
    int title = e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_TITLE;
    int frame = e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE;
    int caption = sk_global_caption(e->part);
    int well = e->part == RMGUI_SKIN_PART_TRACK || e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
               e->part == RMGUI_SKIN_PART_INDICATOR || e->part == RMGUI_SKIN_PART_RADIO_INDICATOR;
    int flat = e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
               e->target == RMGUI_SKIN_TARGET_PANEL || e->part == RMGUI_SKIN_PART_CARD;
    int tab = e->target == RMGUI_SKIN_TARGET_TAB;
    int pressed = (e->states & GP) != 0;
    int bevel = e->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL;
    if (sk_global_glyph(e->part)) { glyph(fb, e); return; }
    if (sk_global_arrow(e->part)) { sk_global_draw_arrow(skin, fb, e); return; }
    if (title || frame) radius = sk_px(7, tier);
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) radius = r.h / 2;
    if (flat || e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->part == RMGUI_SKIN_PART_BODY) radius = 0;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int lx = x * 100 / tier, ly = y * 100 / tier;
        int ex = x < r.w - 1 - x ? x : r.w - 1 - x;
        int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
        int edge = ex < ey ? ex : ey;
        int cover = e->mode == RMGUI_SKIN_TILE ? 255 :
            sk_global_cover(skin, x, y, r.w, r.h, radius, title || frame || tab);
        int inner = edge >= unit ? sk_global_cover(skin, x - unit, y - unit,
            r.w - 2 * unit, r.h - 2 * unit, radius > unit ? radius - unit : 0,
            title || frame || tab) : 0;
        int outline = inner < 128;
        int value = bevel ? 148 - y * 26 / r.h : 248 - y * 28 / r.h, alpha = cover;
        if (e->part == RMGUI_SKIN_PART_SHADOW) {
            value = 170; alpha = sk_clamp(edge * 7, 0, 48);
        } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
            alpha = 0;
        } else if (e->part == RMGUI_SKIN_PART_BODY) {
            value = edge < unit ? 0 : 255;
        } else if (e->target == RMGUI_SKIN_TARGET_BACKDROP) {
            value = ly == 0 ? 24 : 0;
        } else if (frame) {
            int thickness = sk_px(3, tier);
            int hole = edge >= thickness ? sk_global_cover(skin, x - thickness, y - thickness,
                r.w - 2 * thickness, r.h - 2 * thickness,
                radius - thickness, 1) : 0;
            alpha = cover * (255 - hole) / 255;
            value = outline ? 96 : edge < 2 * unit ? 246 : 180;
        } else if (title) {
            value = ly == 0 ? 150 : ly == 1 ? 255 :
                    ly < 6 ? 242 - (ly - 2) * 10 : 218 - (ly - 6) * 3;
            if (e->states & GI) value -= 20;
        } else if (caption) {
            value = pressed ? 175 + y * 58 / r.h : 255 - y * 70 / r.h;
            if (outline) value = 120;
            else if (edge < 2 * unit) value = pressed ? 150 : 252;
            if (e->states & GH) value += outline ? 48 : 20;
            if (e->states & GD) value = 180 + value / 5;
        } else if (e->target == RMGUI_SKIN_TARGET_PROGRESS && e->part == RMGUI_SKIN_PART_FILL) {
            value = ly < 2 ? 255 : 236 - y * 58 / r.h;
            if (lx < 1) value = 145;
            if (lx >= 6) alpha = 0;
        } else if (flat) {
            value = outline ? 0 : bevel ? 128 : 255;
            if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GF)))
                value = bevel ? 128 : 255;
        } else {
            if (well) value = e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ?
                (bevel ? 128 : 255) : bevel ? 112 + y * 16 / r.h : 228 + y * 27 / r.h;
            if (pressed && e->target != RMGUI_SKIN_TARGET_TEXT_FIELD)
                value = bevel ? 108 + y * 20 / r.h : 212 + y * 36 / r.h;
            if (outline) value = 0;
            else if (edge < 2 * unit && e->target != RMGUI_SKIN_TARGET_TEXT_FIELD)
                value = (y < 2 * unit || x < 2 * unit) != pressed ? 255 : bevel ? 64 : 190;
            if (tab && e->states & GS) {
                value = ly < 2 ? 0 : 255;
            }
            if (e->target == RMGUI_SKIN_TARGET_DROPDOWN && x >= r.w - sk_px(16, tier)) {
                if (x == r.w - sk_px(16, tier)) value = 0;
                else if (!outline) value -= 26;
            }
            if (e->target == RMGUI_SKIN_TARGET_SLIDER && e->part == RMGUI_SKIN_PART_THUMB) {
                int half = r.w / 2, dist = x > half ? x - half : half - x;
                if (y >= r.h - sk_px(5, tier)) {
                    int width = (r.h - 1 - y) * 2 + unit;
                    if (dist > width) alpha = 0;
                    else if (dist >= width - unit) value = 0;
                }
                if (lx >= 5 && lx <= 10 && ly >= 6 && ly <= 12 && lx % 2 == 1)
                    value = 110;
            }
            if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR && e->part == RMGUI_SKIN_PART_THUMB &&
                lx >= 5 && lx <= 11 && ly >= 5 && ly <= 9 && ly % 2 == 1)
                value = 64;
            if (tab && e->states & GS && y >= r.h - unit) value = 255;
            if (e->states & GH && edge < 2 * unit && !outline) value = 112;
            if (e->states & GF && edge >= 2 * unit && edge < 3 * unit && ((lx + ly) & 1))
                value = 0;
            if (e->states & GA && edge < 2 * unit) value = outline ? 0 : 80;
        }
        sk_put(fb, r.x + x, r.y + y, sk_grey(value, alpha));
    }
}
