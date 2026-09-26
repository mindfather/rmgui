/*
 * draw.h — blended RGBA8 draw primitives over an rmgui_fb_t: pixels, runs,
 * rectangle outlines and fills, rounded fills, lines, vertical gradients
 * and bevels.
 *
 * Every primitive shares these invariants:
 *   - Integer-only: the same inputs yield the same bytes on every platform.
 *   - Clipped, never asserted: coordinates and extents may be arbitrary
 *     ints and fb may be empty (fb.h); whatever falls outside fb is dropped,
 *     and the work done is bounded by the visible part, never by the
 *     requested extent.
 *   - Straight-over alpha unless stated otherwise: each touched pixel is
 *     blended exactly once per call with color = (r, g, b, a), every color
 *     channel becoming round((a*src + (255-a)*dst) / 255) and alpha becoming
 *     a + round(dst_alpha * (255-a) / 255). a == 255 writes (r, g, b, 255);
 *     a == 0 paints nothing.
 *   - Refusal, never a crash: a NULL fb (or any other NULL pointer
 *     argument) paints nothing.
 * Rects and colors pass by value (geom.h); a rect with non-positive w or h
 * paints nothing.
 */
#ifndef RMGUI_DRAW_H
#define RMGUI_DRAW_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"

/*
 * The color rmgui_draw_fill_rect leaves on a pixel of color `under` when
 * painting top.r, top.g, top.b at coverage top.a (the straight-over rule
 * above).
 */
rmgui_color_t rmgui_draw_blend(rmgui_color_t under, rmgui_color_t top);

/* Blend the pixel (x, y). */
void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t color);

/* Blend the `len` pixels (x .. x+len-1, y). len <= 0 paints nothing. */
void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color);

/* Blend the `len` pixels (x, y .. y+len-1). len <= 0 paints nothing. */
void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color);

/*
 * Blend the one-pixel outline of `rect`. The top and bottom runs span the
 * full width and own the corners; the side runs span the h-2 interior rows.
 */
void rmgui_draw_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color);

/* Blend every pixel of `rect`. fb.h's rmgui_fb_fill_rect is the verbatim
 * (non-blending) fill. */
void rmgui_draw_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect,
                          rmgui_color_t color);

/*
 * Blend `rect` with rounded corners of radius `radius`, clamped to half the
 * shorter side. Row d rows from the nearer horizontal edge (d < radius) is
 * inset on both sides by radius - isqrt(radius^2 - (radius-d)^2).
 * radius <= 0 is rmgui_draw_fill_rect.
 */
void rmgui_draw_fill_rounded(rmgui_fb_t *fb, rmgui_rect_t rect, int radius,
                             rmgui_color_t color);

/*
 * Blend the 8-connected line from (x0, y0) to (x1, y1), endpoints
 * inclusive. With D the larger and d the smaller of |x1-x0| and |y1-y0|,
 * the point i steps along the major axis (x on ties) for i = 0 .. D and
 * floor((2*d*i + D - 1) / (2*D)) steps along the minor axis toward the
 * end point: the Bresenham line, exact halves resolved toward the start.
 */
void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
                     rmgui_color_t color);

/*
 * Gradient stop for rmgui_draw_vgrad: `row` counts from the top row of the
 * gradient rect (row 0), independent of clipping; color.r, color.g, color.b
 * is the exact color of that row. color.a is not read: gradients are
 * opaque.
 */
typedef struct {
    int row;
    rmgui_color_t color;
} rmgui_draw_vgrad_stop_t;

/*
 * Fill `rect` with a vertical gradient, written verbatim with alpha 255
 * (not blended). Each rect row `row` is one flat color from `stops`
 * (n_stops entries): rows at or above stops[0].row take its color, rows at
 * or below stops[n_stops-1].row take the last color, and a row between the
 * consecutive stops s0 and s1 with s0.row <= row < s1.row takes, per
 * channel, c0 + (c1 - c0) * (row - s0.row) / (s1.row - s0.row) with C
 * truncating division, so each stop row gets its stop's exact color. A
 * pair with s1.row <= s0.row paints s0's color over its span. n_stops <= 0
 * paints nothing.
 */
void rmgui_draw_vgrad(rmgui_fb_t *fb, rmgui_rect_t rect,
                      const rmgui_draw_vgrad_stop_t *stops, int n_stops);

/*
 * The color rmgui_draw_vgrad paints on gradient row `row` for the given
 * stops, alpha 255. NULL stops or n_stops <= 0 (a gradient that paints
 * nothing) returns transparent black.
 */
rmgui_color_t rmgui_draw_vgrad_color(const rmgui_draw_vgrad_stop_t *stops,
                                     int n_stops, int row);

/*
 * Write the 1px raised bevel of `rect` verbatim with alpha 255: `light` on
 * the top run and left interior column, `dark` on the bottom run and right
 * interior column, with rmgui_draw_rect's edge ownership. The colors' a is
 * not read: bevels are opaque.
 */
void rmgui_draw_bevel_raised(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_color_t light, rmgui_color_t dark);

/* rmgui_draw_bevel_raised with the two colors swapped: `dark` on top and
 * left, `light` on bottom and right. */
void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_color_t light, rmgui_color_t dark);

/*
 * How a source pixel combines with the pixel under it:
 *   OVER  source over destination. A straight colour (r, g, b) at coverage
 *         a follows the straight-over rule above (what rmgui_draw_fill_rect
 *         does). A premultiplied source s of alpha a (a layer surface or
 *         shadow, a backdrop tile) makes every channel, alpha included,
 *         s + round(dst * (255-a) / 255);
 *   ADD   each colour channel becomes min(255, dst + round(a*src/255)) and
 *         alpha becomes min(255, dst_alpha + a): light accumulates.
 * Used by the effect painters (layer.h, particle.h, backdrop.h).
 */
typedef enum { RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD } rmgui_draw_mode_t;

#endif /* RMGUI_DRAW_H */
