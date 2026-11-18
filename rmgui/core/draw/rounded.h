#ifndef RMGUI_ROUNDED_H
#define RMGUI_ROUNDED_H

#include <stdint.h>
#include "draw.h"

typedef struct {
    int top_left, top_right, bottom_right, bottom_left;
} rmgui_corner_radii_t;

static inline rmgui_corner_radii_t rmgui_corner_radii_uniform(int radius)
{
    return (rmgui_corner_radii_t){radius, radius, radius, radius};
}

typedef struct {
    int top, right, bottom, left;
} rmgui_insets_t;

int rmgui_rect_inset(rmgui_rect_t rect, rmgui_insets_t insets,
                      rmgui_rect_t *out);

int rmgui_draw_fill_rounded_corners(rmgui_fb_t *fb, rmgui_rect_t clip,
                                     rmgui_rect_t rect,
                                     rmgui_corner_radii_t radii,
                                     rmgui_color_t color,
                                     rmgui_draw_mode_t mode);

int rmgui_draw_border_rect(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect, rmgui_insets_t widths,
                             rmgui_color_t color, rmgui_draw_mode_t mode);

int rmgui_draw_stroke_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                               rmgui_rect_t rect, rmgui_corner_radii_t radii,
                               int32_t width_q16, rmgui_color_t color,
                               rmgui_draw_mode_t mode);

int rmgui_draw_glow_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect, rmgui_corner_radii_t radii,
                             int blur, rmgui_color_t color,
                             rmgui_draw_mode_t mode);

#endif /* RMGUI_ROUNDED_H */
