/*
 * emboss.c — the mask relief painter of emboss.h. Integer-only; the mask is
 * read through its fields with the nearest-pixel rule of mask.h.
 */
#include "emboss.h"

#include <stdint.h>

#include "draw.h"

/* The unit step toward the light, per rmgui_emboss_direction_t. */
static const int STEP[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};

/* The mask's coverage at (x, y) when stretched over rect (w, h > 0); 0
 * outside rect. */
static int coverage_at(const rmgui_mask_t *mask, rmgui_rect_t rect, int64_t x, int64_t y)
{
    int64_t dx = x - rect.x, dy = y - rect.y;
    if (dx < 0 || dy < 0 || dx >= rect.w || dy >= rect.h)
        return 0;
    int64_t mx = dx * mask->width / rect.w;
    int64_t my = dy * mask->height / rect.h;
    return mask->coverage[my * mask->width + mx];
}

/* Blend `colour` at p with its alpha scaled by amount / 255. */
static void blend_scaled(rmgui_fb_t *fb, int x, int y, rmgui_color_t colour, int amount)
{
    colour.a = (uint8_t)((colour.a * amount + 127) / 255);
    rmgui_draw_pixel(fb, x, y, colour);
}

void rmgui_draw_emboss(rmgui_fb_t *fb, rmgui_rect_t rect, const rmgui_mask_t *mask,
                       int depth_px, rmgui_emboss_direction_t direction,
                       rmgui_emboss_relief_t relief, rmgui_color_t light, rmgui_color_t dark,
                       rmgui_rect_t clip)
{
    if (fb == NULL || fb->pixels == NULL || mask == NULL || mask->coverage == NULL ||
        mask->width <= 0 || mask->height <= 0 || rect.w <= 0 || rect.h <= 0 || depth_px <= 0 ||
        (unsigned)direction > RMGUI_EMBOSS_LIGHT_NW ||
        (unsigned)relief > RMGUI_EMBOSS_RECESSED)
        return;

    rmgui_rect_t area = rmgui_rect_intersect(rmgui_rect_intersect(rect, clip),
                                             (rmgui_rect_t){0, 0, fb->width, fb->height});
    int64_t step_x = (int64_t)STEP[direction][0] * depth_px;
    int64_t step_y = (int64_t)STEP[direction][1] * depth_px;
    rmgui_color_t first = relief == RMGUI_EMBOSS_RAISED ? light : dark;
    rmgui_color_t second = relief == RMGUI_EMBOSS_RAISED ? dark : light;

    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            int here = coverage_at(mask, rect, x, y);
            if (here == 0)
                continue;
            int ahead = coverage_at(mask, rect, x + step_x, y + step_y);
            int behind = coverage_at(mask, rect, x - step_x, y - step_y);
            if (here > ahead)
                blend_scaled(fb, x, y, first, here - ahead);
            if (here > behind)
                blend_scaled(fb, x, y, second, here - behind);
        }
    }
}
