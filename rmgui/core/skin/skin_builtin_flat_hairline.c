#include "skin_source.h"

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);
static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy);

const sk_provider_t SK_ARTWORK(flat_hairline) = {
    SK_SHEETS("flat-hairline"), SK_FLAT,
    {28, 28, 2, 1, 18, 24, 4, NULL, configure}, paint
};

static int accented(const rmgui_skin_t *e)
{
    return ((e->target == RMGUI_SKIN_TARGET_CHOICE ||
             e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
             e->target == RMGUI_SKIN_TARGET_BUTTON) && (e->states & GS)) ||
           (e->target == RMGUI_SKIN_TARGET_BUTTON && (e->states & GA));
}

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    unsigned edge = RMGUI_STYLE_ROLE_BORDER;
    unsigned fill = RMGUI_STYLE_ROLE_RAISED;
    int disabled = (e->states & GD) != 0;
    if (e->part == RMGUI_SKIN_PART_BODY) {
        *w = *h = 8;
        *ix = *iy = 1;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW &&
         ((e->states & GD) || !(e->states & (GS | GH | GP))))) {
        sk_role_ramp(e, e->target == RMGUI_SKIN_TARGET_PANEL ?
                     RMGUI_STYLE_ROLE_BORDER_STRONG : RMGUI_STYLE_ROLE_BORDER,
                     RMGUI_STYLE_ROLE_BACKGROUND);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_DROPDOWN)
        fill = RMGUI_STYLE_ROLE_PANEL;
    if (e->target == RMGUI_SKIN_TARGET_BACKDROP ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->target == RMGUI_SKIN_TARGET_LIST_ROW)
        fill = RMGUI_STYLE_ROLE_BACKGROUND;
    if (e->target == RMGUI_SKIN_TARGET_BACKDROP)
        edge = RMGUI_STYLE_ROLE_PANEL;
    if (e->part == RMGUI_SKIN_PART_TRACK)
        fill = RMGUI_STYLE_ROLE_PANEL;
    if (e->part == RMGUI_SKIN_PART_TITLE)
        fill = e->states & GI ? RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_FILL) {
        fill = RMGUI_STYLE_ROLE_ACCENT;
        edge = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (accented(e)) {
        edge = RMGUI_STYLE_ROLE_ACCENT;
        fill = RMGUI_STYLE_ROLE_PANEL;
    }
    if (e->target == RMGUI_SKIN_TARGET_SLIDER && e->part == RMGUI_SKIN_PART_THUMB)
        fill = RMGUI_STYLE_ROLE_ACCENT;
    if (e->states & GH) {
        fill = RMGUI_STYLE_ROLE_HOVER;
        edge = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (e->states & GP) {
        fill = RMGUI_STYLE_ROLE_PRESSED;
        edge = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (e->states & GF)
        edge = RMGUI_STYLE_ROLE_ACCENT;
    if (e->target == RMGUI_SKIN_TARGET_TAB) {
        fill = e->states & (GH | GP) ? fill : RMGUI_STYLE_ROLE_PANEL;
        if (e->states & GS)
            edge = RMGUI_STYLE_ROLE_ACCENT;
    }
    if (disabled) {
        edge = RMGUI_STYLE_ROLE_BORDER;
        fill = RMGUI_STYLE_ROLE_PANEL;
    }
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD)
        fill = RMGUI_STYLE_ROLE_BACKGROUND;
    sk_role_ramp(e, edge, fill);
    if (sk_global_caption(e->part)) {
        *w = 24;
        *h = 24;
        *ix = *iy = 0;
        e->mode = RMGUI_SKIN_NINE_PATCH;
        if (e->part == RMGUI_SKIN_PART_CLOSE && (e->states & GH) &&
            !(e->states & (GD | GI))) {
            e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
            e->tint_role = 0;
            e->tint = (rmgui_color_t){232, 74, 63, 255};
        }
    } else if (sk_global_glyph(e->part) || sk_global_arrow(e->part)) {
        if (sk_global_glyph(e->part)) {
            *w = *h = 16;
        }
        e->tint_kind = RMGUI_SKIN_TINT_ROLE;
        e->tint = (rmgui_color_t){0};
        e->tint_role = (uint8_t)(e->states & (GD | GI) ?
            RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT);
    } else if (e->part == RMGUI_SKIN_PART_THUMB &&
               e->target == RMGUI_SKIN_TARGET_SLIDER) {
        *w = *h = 18;
        *ix = *iy = 8;
    } else if (e->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
               e->part == RMGUI_SKIN_PART_THUMB) {
        *w = *h = 18;
        *ix = *iy = 8;
        sk_role_ramp(e, RMGUI_STYLE_ROLE_PANEL,
            disabled ? RMGUI_STYLE_ROLE_BORDER :
            e->states & (GH | GP) ? RMGUI_STYLE_ROLE_ACCENT : RMGUI_STYLE_ROLE_TEXT_MUTED);
    } else if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_FILL) {
        *w = *h = 12;
        *ix = *iy = 5;
    } else if (e->part == RMGUI_SKIN_PART_INDICATOR ||
               e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        *ix = *iy = 7;
    } else if (e->part != RMGUI_SKIN_PART_BODY &&
               e->part != RMGUI_SKIN_PART_SHADOW &&
               e->part != RMGUI_SKIN_PART_STRIPES &&
               e->target != RMGUI_SKIN_TARGET_BACKDROP) {
        *ix = *iy = 4;
    }
}

static int coverage(int x, int y, int w, int h, int radius)
{
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    return sk_global_cover(SK_FLAT, x, y, w, h, radius, 0);
}

static void glyph(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, bw = sk_px(1, e->tier_percent);
    int side = r.h * 9 / 16;
    int left = (r.w - side) / 2, top = (r.h - side) / 2;
    int right = left + side - 1, bottom = top + side - 1;
    for (y = top; y <= bottom; ++y)
        for (x = left; x <= right; ++x) {
            int on = 0;
            switch (e->part) {
            case RMGUI_SKIN_PART_CLOSE_GLYPH: {
                int d = x - left - (y - top);
                int a = x - left + y - top - side + 1;
                on = (d > -bw && d < bw) || (a > -bw && a < bw);
                break;
            }
            case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
                on = y >= bottom - bw + 1;
                break;
            case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
                on = x < left + bw || x > right - bw ||
                     y < top + bw || y > bottom - bw;
                break;
            default: {
                int shift = 2 * bw;
                on = (x <= right - shift && y >= top + shift &&
                      (x < left + bw || x > right - shift - bw ||
                       y < top + shift + bw || y > bottom - bw)) ||
                     (x >= left + shift && y <= bottom - shift &&
                      (y < top + bw || x > right - bw));
                break;
            }
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y,
                    sk_grey(255, e->states & GD ? 128 : e->states & GI ? 180 : 255));
        }
}

static int paint(const rmgui__skin_build_t *context, int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    (void)context;
    int tier = e->tier_percent, x, y;
    int bw = sk_px(e->states & GF ? 2 : 1, tier);
    int radius = sk_px(2, tier);
    int caption = sk_global_caption(e->part);
    int slider = e->target == RMGUI_SKIN_TARGET_SLIDER;
    int scroll = e->target == RMGUI_SKIN_TARGET_SCROLLBAR;
    int thumb = e->part == RMGUI_SKIN_PART_THUMB;
    int track = e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_FILL;
    int tile = e->mode == RMGUI_SKIN_TILE;
    int content = e->part == RMGUI_SKIN_PART_CARD ||
                  e->target == RMGUI_SKIN_TARGET_PANEL ||
                  e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
                  e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
                  e->target == RMGUI_SKIN_TARGET_TEXT_FIELD;
    if (caption && (e->states & GF))
        bw = sk_px(3, tier);
    if (sk_global_glyph(e->part)) {
        glyph(fb, e);
        return 0;
    }
    if (sk_global_arrow(e->part)) {
        sk_global_draw_arrow(skin, fb, e);
        return 0;
    }
    if (caption || tile || e->part == RMGUI_SKIN_PART_TITLE ||
        e->part == RMGUI_SKIN_PART_BODY)
        radius = 0;
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR || (slider && thumb))
        radius = (r.w < r.h ? r.w : r.h) / 2;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int value = 255, alpha = 255;
            int cover = coverage(x, y, r.w, r.h, radius);
            int inner = coverage(x - bw, y - bw, r.w - 2 * bw,
                r.h - 2 * bw, radius > bw ? radius - bw : 0);
            int border = inner < 128;
            if (e->part == RMGUI_SKIN_PART_SHADOW) {
                /* Elevation is a hairline, never a drop shadow. */
                int margin = sk_px(11, tier);
                int outer = coverage(x - margin, y - margin,
                    r.w - 2 * margin, r.h - 2 * margin, radius);
                int inside = coverage(x - margin - bw, y - margin - bw,
                    r.w - 2 * (margin + bw), r.h - 2 * (margin + bw), radius);
                alpha = outer * (255 - inside) / 510;
                value = 0;
            } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
                alpha = 0;
            } else if (tile || e->part == RMGUI_SKIN_PART_BODY) {
                value = e->part == RMGUI_SKIN_PART_BODY ? (border ? 0 : 255) :
                    e->target == RMGUI_SKIN_TARGET_BACKDROP ? 232 : 255;
            } else if (caption) {
                value = (e->states & (GF | GH)) && border ? 0 : 255;
                if (e->tint_kind == RMGUI_SKIN_TINT_LITERAL)
                    value = 255;
                alpha = e->states & GD ? 100 : 255;
            } else if (track && slider) {
                int inset = sk_px(4, tier);
                cover = coverage(x, y - inset, r.w, r.h - 2 * inset, sk_px(2, tier));
                value = e->part == RMGUI_SKIN_PART_FILL ? 255 : 0;
            } else if (track && e->target == RMGUI_SKIN_TARGET_PROGRESS) {
                /* The bar is the stretched centre of a nine-patch whose
                 * insets are this margin, so it must be uniform there: a
                 * rounded centre stretches into steps from 200% up. Every
                 * tier keeps the 100% bar's opacity, the coverage of its
                 * 2 px rounded centre. */
                int inset = sk_px(5, tier);
                cover = x >= inset && x < r.w - inset && y >= inset && y < r.h - inset ?
                    coverage(0, 0, 2, 2, sk_px(2, 100)) : 0;
                value = e->part == RMGUI_SKIN_PART_FILL ? 255 : 0;
            } else if (scroll && thumb) {
                int inset = sk_px(e->states & (GH | GP) ? 3 : 5, tier);
                cover = coverage(x - inset, y - inset, r.w - 2 * inset,
                    r.h - 2 * inset, sk_px(3, tier));
                value = 255;
                alpha = e->states & GD ? 90 : e->states & GP ? 210 : 255;
            } else if (scroll && e->part == RMGUI_SKIN_PART_TRACK) {
                value = 255;
                alpha = e->states & (GH | GP) ? 255 : 130;
            } else if (e->target == RMGUI_SKIN_TARGET_TAB) {
                int underline = y >= r.h - sk_px(e->states & GS ? 3 : 1, tier);
                value = underline || ((e->states & GF) && border) ? 0 : 255;
            } else if (e->part == RMGUI_SKIN_PART_TITLE) {
                value = y >= r.h - sk_px(1, tier) ? 0 : 255;
            } else {
                value = border ? 0 : 255;
                if (accented(e) && !border)
                    value = 192;
                if ((e->states & GD) && !content && !border)
                    alpha = 190;
                if ((e->states & GI) && border)
                    alpha = 160;
            }
            if ((e->states & GA) && !caption && border)
                value = 0;
            if (e->part != RMGUI_SKIN_PART_SHADOW)
                alpha = alpha * cover / 255;
            sk_put(fb, r.x + x, r.y + y, sk_grey(value, alpha));
        }
    return 0;
}
