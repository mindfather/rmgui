#include "rmgui_showcase_desktop_art.h"

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *entry);
static void configure(rmgui_skin_t *entry, int *w, int *h, int *ix, int *iy);

const sk_global_style_t sk_style_remix = {
    24, 28, 4, 1, 14, 18, 8, paint, configure
};

static int content(const rmgui_skin_t *e)
{
    return e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD || e->target == RMGUI_SKIN_TARGET_BACKDROP ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GP)));
}

static void configure(rmgui_skin_t *e, int *w, int *h, int *ix, int *iy)
{
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part) ||
        e->part == RMGUI_SKIN_PART_SHADOW)
        return;
    if (content(e)) {
        sk_role_ramp(e, RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_BACKGROUND);
        if (e->part == RMGUI_SKIN_PART_BODY) {
            *w = *h = 8;
            *ix = *iy = 1;
            e->mode = RMGUI_SKIN_NINE_PATCH;
        }
        return;
    }
    e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
    e->tint_role = 0;
    if (e->target == RMGUI_SKIN_TARGET_BUTTON && e->states == 0)
        e->tint_kind = RMGUI_SKIN_TINT_NONE;
    e->tint = e->tint_kind == RMGUI_SKIN_TINT_NONE ?
        (rmgui_color_t){0} : sk_grey(255, 255);
    if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
        (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE)) {
        *w = 32;
        *h = e->part == RMGUI_SKIN_PART_TITLE ? 28 : 32;
        *ix = 4;
        *iy = e->part == RMGUI_SKIN_PART_TITLE ? 2 : 4;
    }
    if (e->part == RMGUI_SKIN_PART_STRIPES) {
        e->mode = RMGUI_SKIN_TILE;
        *w = *h = 8;
        *ix = *iy = 0;
    }
}

static void paint_content(rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, bw = sk_px(1, e->tier_percent);
    int radius = e->mode == RMGUI_SKIN_TILE || e->part == RMGUI_SKIN_PART_BODY ||
        e->target == RMGUI_SKIN_TARGET_LIST_ROW ? 0 : sk_px(3, e->tier_percent);
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int edge = x < bw || y < bw || x >= r.w - bw || y >= r.h - bw;
            int alpha = sk_global_cover(SK_REMIX, x, y, r.w, r.h, radius, 0);
            if (e->target == RMGUI_SKIN_TARGET_BACKDROP ||
                e->target == RMGUI_SKIN_TARGET_LIST_ROW) edge = 0;
            sk_put(fb, r.x + x, r.y + y, sk_grey(edge ? 0 : 255, alpha));
        }
}

static void paint(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    const sk_art_context_t *context = sk_art_context_current();
    rmgui_rect_t r = e->source;
    desktop_material_spec_t spec = {0};
    sk_material_palette_t palette;
    int x, y, result;
    int accented = e->part == RMGUI_SKIN_PART_FILL || e->part == RMGUI_SKIN_PART_THUMB ||
        (e->target == RMGUI_SKIN_TARGET_CHOICE && (e->states & GS)) ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW) ||
        (e->target == RMGUI_SKIN_TARGET_TAB && (e->states & GS));
    if (sk_global_glyph(e->part)) { sk_global_draw_glyph(skin, fb, e); return; }
    if (sk_global_arrow(e->part)) { sk_global_draw_arrow(SK_EXPERIENCE, fb, e); return; }
    if (content(e)) { paint_content(fb, e); return; }
    if (e->part == RMGUI_SKIN_PART_SHADOW) {
        for (y = 0; y < r.h; ++y)
            for (x = 0; x < r.w; ++x) {
                int edge = x < r.w - x - 1 ? x : r.w - x - 1;
                int ey = y < r.h - y - 1 ? y : r.h - y - 1;
                if (ey < edge) edge = ey;
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, sk_clamp(edge * 5, 0, 60)));
            }
        return;
    }
    if (!context) return;
    palette = context->palette;
    spec.scale_percent = e->tier_percent;
    spec.radius_px = sk_px(sk_global_caption(e->part) ? 3 : 4, e->tier_percent);
    spec.border_px = sk_px(1, e->tier_percent);
    spec.pitch_px = sk_px(4, e->tier_percent);
    spec.states = (rmgui_style_states_t)e->states;
    spec.rounded_corners = DESKTOP_MATERIAL_CORNERS_ALL;
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR)
        spec.radius_px = (r.w < r.h ? r.w : r.h) / 2;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_TITLE)
        spec.rounded_corners = DESKTOP_MATERIAL_CORNER_TL | DESKTOP_MATERIAL_CORNER_TR;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW || e->target == RMGUI_SKIN_TARGET_TAB ||
        e->target == RMGUI_SKIN_TARGET_BUTTON || e->target == RMGUI_SKIN_TARGET_DROPDOWN) {
        spec.states = (rmgui_style_states_t)(e->states & ~(GS | GA));
        if (e->states & (GS | GA)) palette.border = palette.accent;
        if (e->target == RMGUI_SKIN_TARGET_LIST_ROW) {
            spec.radius_px = 0;
            palette.base = palette.background;
        }
        accented = 0;
    }
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_INDICATOR ||
        e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        palette.base = palette.background;
        palette.surface = palette.panel;
    }
    if (accented && !(e->states & (GD | GI))) {
        palette.base = palette.surface = palette.accent;
        result = desktop_material_gel(fb, r, &palette, &spec);
    } else if (e->part == RMGUI_SKIN_PART_STRIPES) {
        spec.radius_px = spec.border_px = 0;
        result = desktop_material_pinstripe(fb, r, &palette, &spec);
    } else if (palette.panel.r > palette.panel.b) {
        result = desktop_material_metal(fb, r, &palette, &spec);
    } else {
        result = desktop_material_glass(fb, r, &palette, &spec);
    }
    if (result == 0 && e->part == RMGUI_SKIN_PART_STRIPES)
        for (y = 0; y < r.h; ++y)
            for (x = 0; x < r.w; ++x) {
                uint8_t *p = fb->pixels + ((size_t)(r.y + y) * (size_t)fb->width +
                    (size_t)(r.x + x)) * 4u;
                p[3] = (uint8_t)(((x + y) % r.w < r.w / 2) ? 72 : 0);
            }
    if (result != 0) note_diagnostic("remix material geometry is invalid");
}
