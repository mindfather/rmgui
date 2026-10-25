#include "rmgui_showcase_skin_internal.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e);

const sk_global_style_t sk_style_experience = {
    32, 28, 4, 3, 20, 20, 8, paint, NULL
};

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    const sk_global_style_t *s = &sk_style_experience;
    rmgui_rect_t r = e->source;
    int tier = e->tier_percent, x, y;
    int logical_w = (r.w * 100 + tier / 2) / tier;
    int logical_h = (r.h * 100 + tier / 2) / tier;
    int radius = sk_px(sk_global_radius(skin, e, logical_w, logical_h), tier);
    int border = sk_px(s->border, tier);
    int recessed = e->part == RMGUI_SKIN_PART_TRACK ||
                   e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
                   e->part == RMGUI_SKIN_PART_INDICATOR ||
                   e->part == RMGUI_SKIN_PART_RADIO_INDICATOR || (e->states & GP);
    int top_only = skin == SK_EXPERIENCE &&
                   (e->target == RMGUI_SKIN_TARGET_TAB ||
                    (e->target == RMGUI_SKIN_TARGET_WINDOW &&
                     (e->part == RMGUI_SKIN_PART_FACE ||
                      e->part == RMGUI_SKIN_PART_TITLE)));
    if (sk_global_glyph(e->part)) {
        sk_global_draw_glyph(skin, fb, e);
        return;
    }
    if (sk_global_arrow(e->part)) {
        sk_global_draw_arrow(skin, fb, e);
        return;
    }
    if (e->target == RMGUI_SKIN_TARGET_TAB && skin == SK_EXPERIENCE)
        radius = sk_px(6, tier);
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int ex = x < r.w - 1 - x ? x : r.w - 1 - x;
            int ey = y < r.h - 1 - y ? y : r.h - 1 - y;
            int edge = ex < ey ? ex : ey;
            int lx = x * 100 / tier, ly = y * 100 / tier;
            int value = 248, alpha = 255;
            int shaped = e->mode != RMGUI_SKIN_TILE &&
                         e->part != RMGUI_SKIN_PART_SHADOW;
            int cover = shaped ? sk_global_cover(skin, x, y, r.w, r.h,
                                                  radius, top_only) : 255;
            int on_border = edge < border;
            if (shaped && radius > 0 && !on_border)
                on_border = sk_global_cover(skin, x - border, y - border,
                    r.w - 2 * border, r.h - 2 * border,
                    radius > border ? radius - border : 0, top_only) < 128;
            if (e->part == RMGUI_SKIN_PART_SHADOW) {
                int extent = sk_px(skin == SK_FLAT ? 2 : skin == SK_RETRO ? 4 : 8, tier);
                int distance = ex < ey ? ex : ey;
                value = 160;
                alpha = skin == SK_RETRO ? (distance < extent ? 255 : 0) :
                        sk_clamp(distance * 64 / (extent ? extent : 1), 0, 64);
            } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
                value = 255;
                if (skin == SK_LION)
                    alpha = ((lx + ly) % s->tile) < s->tile / 2 ? 88 : 0;
                else if (skin == SK_RETRO || skin == SK_EXPERIENCE)
                    alpha = 0;
                else
                    alpha = ((lx + ly) & 7) < 3 ? 40 : 0;
            } else if (e->part == RMGUI_SKIN_PART_BODY ||
                       e->target == RMGUI_SKIN_TARGET_BACKDROP) {
                if (skin == SK_LION)
                    value = e->part == RMGUI_SKIN_PART_BODY ?
                            (lx % 4 == 0 ? 244 : 255) : (ly % 3 == 0 ? 231 : 255);
                else if (skin == SK_RETRO)
                    value = ((lx ^ ly) & 1) ? 228 : 255;
                else if (skin == SK_EXPERIENCE)
                    value = ly == 0 ? 244 : 255;
                else if (e->target == RMGUI_SKIN_TARGET_BACKDROP)
                    value = skin == SK_BEVEL ? 232 : 224;
                else
                    value = 255;
            } else {
                    value = recessed ? 222 + y * 30 / r.h : 225 + y * 30 / r.h;
                    if (on_border)
                        value = edge < sk_px(1, tier) ? 135 :
                                (x < border || y < border) ? 255 : 190;
                    if (e->part == RMGUI_SKIN_PART_TITLE && !on_border)
                        value = y < r.h / 4 ? 255 : 225 - y * 18 / r.h;
                    if (sk_global_caption(e->part) && edge >= sk_px(1, tier) &&
                        edge < sk_px(2, tier))
                        value = 255;

                if (e->target == RMGUI_SKIN_TARGET_PROGRESS &&
                    e->part == RMGUI_SKIN_PART_FILL) {
                    if (skin == SK_RETRO || skin == SK_EXPERIENCE) {
                        value = lx < 2 ? 135 : ly < 3 ? 255 : 225;
                        alpha = lx >= s->tile - 2 ? 0 : 255;
                    } else if (skin == SK_LION && !on_border) {
                        value = (lx + ly) % s->tile < s->tile / 2 ? 255 : 190;
                    }
                }
                if (e->part == RMGUI_SKIN_PART_THUMB && skin != SK_LION &&
                    lx >= logical_w / 2 - 2 && lx <= logical_w / 2 + 2 &&
                    ly >= logical_h / 2 - 4 && ly <= logical_h / 2 + 4 &&
                    ly % 3 == 0)
                    value = 136;
                if (e->target == RMGUI_SKIN_TARGET_TAB && (e->states & GS) &&
                    y >= r.h - border)
                    value = skin == SK_FLAT ? 128 : 255;
                if ((e->states & GD) && skin != SK_RETRO)
                    value = 200 + value * 55 / 255;
                if (e->states & GP)
                    value -= 12;
                if (skin == SK_EXPERIENCE && sk_global_caption(e->part) &&
                    e->part != RMGUI_SKIN_PART_CLOSE)
                    value = value * 148 / 255;
            }
            if ((e->states & GH) && !(e->states & GD))
                value += 20;
            if (skin == SK_EXPERIENCE && e->part == RMGUI_SKIN_PART_TITLE)
                alpha = 128;
            if (e->mode != RMGUI_SKIN_TILE && e->part != RMGUI_SKIN_PART_SHADOW)
                alpha = alpha * cover / 255;
            sk_put(fb, r.x + x, r.y + y, sk_grey(value, alpha));
        }
}
