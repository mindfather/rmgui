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
 *     blended exactly once per call, every color channel becoming
 *     round((a*src + (255-a)*dst) / 255) and alpha becoming
 *     a + round(dst_alpha * (255-a) / 255). a == 255 writes (r, g, b, 255);
 *     a == 0 paints nothing.
 * Precondition for every function taking fb: fb != NULL.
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
void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* Blend the `len` pixels (x .. x+len-1, y). len <= 0 paints nothing. */
void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* Blend the `len` pixels (x, y .. y+len-1). len <= 0 paints nothing. */
void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the one-pixel outline of the rect (x, y, w, h). The top and bottom
 * runs span the full width and own the corners; the side runs span the
 * h-2 interior rows. Non-positive w or h paints nothing.
 */
void rmgui_draw_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* Blend every pixel of the rect (x, y, w, h). Non-positive w or h paints
 * nothing. fb.h's rmgui_fb_fill_rect is the verbatim (non-blending) fill. */
void rmgui_draw_fill_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the rect (x, y, w, h) with rounded corners of radius `rad`, clamped
 * to half the shorter side. Row d rows from the nearer horizontal edge
 * (d < rad) is inset on both sides by rad - isqrt(rad^2 - (rad-d)^2).
 * rad <= 0 is rmgui_draw_fill_rect. Non-positive w or h paints nothing.
 */
void rmgui_draw_fill_rounded(rmgui_fb_t *fb, int x, int y, int w, int h, int rad,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the 8-connected line from (x0, y0) to (x1, y1), endpoints
 * inclusive. With D the larger and d the smaller of |x1-x0| and |y1-y0|,
 * the point i steps along the major axis (x on ties) for i = 0 .. D and
 * floor((2*d*i + D - 1) / (2*D)) steps along the minor axis toward the
 * end point: the Bresenham line, exact halves resolved toward the start.
 */
void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Gradient stop for rmgui_draw_vgrad: `row` counts from the top row of the
 * gradient rect (row 0), independent of clipping; (r, g, b) is the exact
 * color of that row.
 */
typedef struct {
    int row;
    uint8_t r;
    uint8_t g;
    uint8_t b;
} rmgui_draw_vgrad_stop_t;

/*
 * Fill the rect (x, y, w, h) with a vertical gradient, written verbatim
 * with alpha 255 (not blended). Each rect row `row` is one flat color from
 * `stops` (n_stops entries): rows at or above stops[0].row take its color,
 * rows at or below stops[n_stops-1].row take the last color, and a row
 * between the consecutive stops s0 and s1 with s0.row <= row < s1.row takes,
 * per channel, c0 + (c1 - c0) * (row - s0.row) / (s1.row - s0.row) with C
 * truncating division, so each stop row gets its stop's exact color. A
 * pair with s1.row <= s0.row paints s0's color over its span. Non-positive
 * w, h or n_stops, or NULL stops, paints nothing.
 */
void rmgui_draw_vgrad(rmgui_fb_t *fb, int x, int y, int w, int h,
                const rmgui_draw_vgrad_stop_t *stops, int n_stops);

/*
 * The color rmgui_draw_vgrad paints on gradient row `row` for the given
 * stops, alpha 255. Precondition: stops != NULL, n_stops >= 1.
 */
rmgui_color_t rmgui_draw_vgrad_color(const rmgui_draw_vgrad_stop_t *stops,
                                     int n_stops, int row);

/*
 * Write the 1px raised bevel of the rect (x, y, w, h) verbatim with alpha
 * 255: light_rgb on the top run and left interior column, dark_rgb on the
 * bottom run and right interior column, with rmgui_draw_rect's edge
 * ownership. light_rgb and dark_rgb are R, G, B triples; NULL, or
 * non-positive w or h, paints nothing.
 */
void rmgui_draw_bevel_raised(rmgui_fb_t *fb, int x, int y, int w, int h,
                       const uint8_t light_rgb[3],
                       const uint8_t dark_rgb[3]);

/* rmgui_draw_bevel_raised with the two colors swapped: dark_rgb on top and
 * left, light_rgb on bottom and right. */
void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, int x, int y, int w, int h,
                         const uint8_t light_rgb[3],
                         const uint8_t dark_rgb[3]);

#endif /* RMGUI_DRAW_H */
