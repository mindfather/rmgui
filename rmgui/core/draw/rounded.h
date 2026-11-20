/**
 * @file
 * @brief Rounded-rectangle geometry and painters.
 */

#ifndef RMGUI_ROUNDED_H
#define RMGUI_ROUNDED_H

#include <stdint.h>
#include "draw.h"

/**
 * @brief Corner radii in device pixels, clockwise from the top left.
 *
 * Painters clamp each radius independently to
 * `[0, floor(min(rect.w, rect.h) / 2)]`, so adjacent radii cannot sum
 * to more than the length of their shared side.
 */
typedef struct {
    int top_left, top_right, bottom_right, bottom_left;
} rmgui_corner_radii_t;

/** @brief Four equal device-pixel radii, for a uniform face and its shadow. */
static inline rmgui_corner_radii_t rmgui_corner_radii_uniform(int radius)
{
    return (rmgui_corner_radii_t){radius, radius, radius, radius};
}

/** @brief Nonnegative integer pixel insets, clockwise from the top side. */
typedef struct {
    int top, right, bottom, left;
} rmgui_insets_t;

/**
 * @brief Store the rectangle inset on each side in `out`.
 *
 * Returns 0 on success; zero output extents are allowed. Returns -1
 * without changing `out` if it is null, any extent or inset is negative,
 * opposing insets exceed the corresponding extent, or an inset origin
 * is not representable as `int`. Sums are checked in widened arithmetic;
 * the input coordinates may be arbitrary `int` values.
 */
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
