/* Rounded-rectangle strokes and outer glows, without allocation. */
#ifndef RMGUI_ROUNDED_H
#define RMGUI_ROUNDED_H

#include <stdint.h>
#include "draw.h"

/* Corner radii in device pixels, clockwise from the top left. Each is
 * clamped independently to [0, floor(min(rect.w, rect.h) / 2)], so adjacent
 * radii never sum to more than their shared side. */
typedef struct {
    int top_left, top_right, bottom_right, bottom_left;
} rmgui_corner_radii_t;

/* Paint the rounded rect less its inset by width_q16 / 65536 device px.
 * The width is rounded to 1/256 px, halves up (a rounded zero paints
 * nothing); each inner radius is max(outer radius - rounded width, 0).
 * An empty inner rect covers nothing.
 * Samples strictly inside the outer shape but not strictly inside the inner
 * shape contribute coverage on draw.h's 16 x 16 sample grid. Paint once at
 * alpha (color.a * coverage + 128) / 256, using mode's OVER or ADD rule.
 * Writes are confined to rect intersect clip intersect fb. Arbitrary int
 * coordinates are safe; work is bounded by that intersection's pixels.
 * Returns 0 (also for an empty fb, rect or clip, or transparent color), or
 * -1 unchanged for NULL fb, an invalid mode, width_q16 <= 0, or width_q16
 * greater than min(rect.w, rect.h) * 32768 for a nonempty rect. */
int rmgui_draw_stroke_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                               rmgui_rect_t rect, rmgui_corner_radii_t radii,
                               int32_t width_q16, rmgui_color_t color,
                               rmgui_draw_mode_t mode);

/* Paint only pixel centres strictly outside the rounded rect. Let d be
 * their Euclidean distance to its boundary. Round d to 1/256 px, halves up,
 * obtaining D, and let B = blur * 256. Centres inside or on the boundary,
 * and D >= B, are untouched. Otherwise paint once at alpha
 * round(color.a * (B-D)^2 * (B+2D) / B^3), halves up, in mode's OVER or ADD
 * rule. RGB is color's straight RGB. There is no animation state: callers
 * animate the glow by changing color.a. Writes and work are bounded by
 * rect grown by blur, intersect clip intersect fb; the rect interior is
 * untouched. Coordinates may be arbitrary ints. Returns 0, including for
 * empty fb/rect/clip or transparent color; -1 unchanged for NULL fb, an
 * invalid mode, or blur outside 1..64. */
int rmgui_draw_glow_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect, rmgui_corner_radii_t radii,
                             int blur, rmgui_color_t color,
                             rmgui_draw_mode_t mode);

#endif /* RMGUI_ROUNDED_H */
