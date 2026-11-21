#include "hud.h"

#include <stdio.h>
#include <string.h>

#define Q16 65536

static void label(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t clip,
                  int x, int y, const char *text, int px, rmgui_color_t color)
{
    rmgui_font_draw(font, fb, clip, x, y, text, strlen(text), px, color);
}

static void solid(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                  rmgui_color_t color)
{
    rmgui_fb_fill_rect(fb, rmgui_rect_intersect(clip, rect), color);
}

static int paint_card(const hud_t *h, rmgui_fb_t *fb, rmgui_font_t *font,
                      rmgui_rect_t clip, const hud_face_t *face, int i)
{
    const hud_item_t *item = &hud_items[i];
    const int s = h->scale;
    rmgui_rect_t box = hud_rect(h, h->cards[i]);
    int32_t zoom = rmgui_tracks_value(&h->tracks, HUD_ZOOM(i), Q16);
    int shift = rmgui_tracks_value(&h->tracks, HUD_SHIFT(i), 0) / Q16;
    int grow_w = (int)((int64_t)box.w * (zoom - Q16) / Q16);
    int grow_h = (int)((int64_t)box.h * (zoom - Q16) / Q16);
    box.x += shift - grow_w / 2;
    box.y -= grow_h / 2;
    box.w += grow_w;
    box.h += grow_h;
    rmgui_rect_t inside = rmgui_rect_intersect(clip, box);
    if (inside.w <= 0 || inside.h <= 0) return 0;

    rmgui_style_resolved_t style = {.scale_percent = 100 * s,
                                    .states = h->buttons[i].states};
    if (h->window_focus && h->focus == i) style.states |= RMGUI_STYLE_STATE_FOCUSED;
    if (h->equipped == i) style.states |= RMGUI_STYLE_STATE_SELECTED;
    rmgui_target_t target = rmgui_target_cpu(fb);
    if (rmgui_recipe_paint_to(&target, face->card, &style, NULL, box, clip,
                             NULL, NULL)) return -1;

    int x = box.x + 15 * s, y = box.y + 15 * s;
    rmgui_color_t color = item->points ? face->accent : face->warn;
    solid(fb, inside, (rmgui_rect_t){x, y, 26 * s, 22 * s}, face->rule);
    for (int j = 0; j <= i; ++j)
        solid(fb, inside, (rmgui_rect_t){x + (5 + j * 6) * s,
            y + (12 - j * 3) * s, 4 * s, (5 + j * 3) * s}, color);
    label(fb, font, inside, x, box.y + 46 * s, item->label, 18 * s, face->ink);
    char gain[24];
    const char *status = "LOCKED";
    if (h->equipped == i) status = "EQUIPPED";
    else if (item->points) {
        snprintf(gain, sizeof(gain), "+%d CHARGE", item->points);
        status = gain;
    }
    label(fb, font, inside, x, box.y + 76 * s, status, 11 * s, color);
    return 0;
}

int hud_paint(const hud_t *h, rmgui_fb_t *fb, rmgui_font_t *font,
              rmgui_rect_t clip)
{
    const hud_face_t *face = &hud_faces[h->theme];
    const int s = h->scale;
    const int w = h->view.w;
    rmgui_fb_fill_rect(fb, clip, face->backdrop);
    if (h->particles_live) {
        rmgui_particle_paint(fb, rmgui_rect_intersect(hud_burst_rect(h), clip),
                             h->particles, HUD_PARTICLES, RMGUI_DRAW_MODE_OVER,
                             RMGUI_MOTION_EASE_LINEAR, 0);
    }
    if (clip.y < 68 * s) {
        solid(fb, clip, (rmgui_rect_t){26 * s, 22 * s, 3 * s, 35 * s},
              face->accent);
        label(fb, font, clip, 37 * s, 17 * s, "FIELD TERMINAL / 07", 10 * s,
              face->muted);
        label(fb, font, clip, 35 * s, 31 * s, "Loadout", 27 * s, face->ink);
        label(fb, font, clip, w - 121 * s, 31 * s,
              h->theme ? "RELAY" : "ORBITAL", 13 * s, face->accent);
        solid(fb, clip, (rmgui_rect_t){26 * s, 67 * s, w - 52 * s, s},
              face->rule);
    }
    for (int i = 0; i < HUD_N; ++i)
        if (paint_card(h, fb, font, clip, face, i)) return -1;
    rmgui_rect_t meter = hud_rect(h, h->meter);
    if (clip.y + clip.h > meter.y) {
        int current = rmgui_tracks_value(&h->tracks, HUD_CHARGE, h->score * Q16);
        if (current < 0) current = 0;
        if (current > 100 * Q16) current = 100 * Q16;
        int fill = (int)((int64_t)meter.w * current / (100 * Q16));
        char value[16];
        snprintf(value, sizeof(value), "%d%%", current / Q16);
        label(fb, font, clip, meter.x, meter.y, "SUIT CHARGE", 12 * s,
              face->ink);
        label(fb, font, clip, meter.x + meter.w - 38 * s, meter.y, value,
              12 * s, face->accent);
        solid(fb, clip, (rmgui_rect_t){meter.x, meter.y + 23 * s, meter.w, 8 * s},
              face->rule);
        solid(fb, clip, (rmgui_rect_t){meter.x, meter.y + 23 * s, fill, 8 * s},
              face->accent);
        label(fb, font, clip, meter.x, meter.y + 47 * s,
              h->locked >= 0 ? "Access denied" : "Click or press Enter to equip",
              11 * s, h->locked >= 0 ? face->warn : face->muted);
        label(fb, font, clip, meter.x + meter.w - 148 * s, meter.y + 47 * s,
              h->reduced ? "M: motion off  /  T: skin" : "M: motion on  /  T: skin",
              11 * s, face->muted);
    }
    return 0;
}
