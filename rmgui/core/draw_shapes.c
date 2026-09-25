/*
 * draw_shapes.c — the geometry and style fills of the software RGBA8 draw
 * family: rectangle outline, solid fill, rounded fill, Bresenham line,
 * row-anchored vertical gradient and the raised/recessed bevel pair.
 * Responsibility: compose the blend entry points (draw.c) and the shared
 * device-rect kernel (draw_math.h) into filled and outlined geometry;
 * rmgui_draw_vgrad paints opaque render.h fill rows per logical row and bevels
 * split rmgui_draw_rect's edge ownership per corner color.
 * State/authority owner: none — stateless; the caller owns the framebuffer.
 * Integer-only: no float enters the path (rounded-rect chords stay exact via
 * draw_math.h's isqrt_bounded), and every coordinate is clipped, never
 * asserted, because mod input is untrusted.
 * Dependencies: draw.h, draw_math.h, and render.h's rmgui_fb_fill_rect/RMGUI_FB_LOGICAL_H
 * through draw.h. Boundary: consumes only the family's public surface plus
 * the private draw_math.h; no sprite, palette or text policy.
 * Provenance: the shape and style-fill units of the former
 * client/src/draw.c, relocated verbatim under client/src/rmgui/ (issue
 * #780).
 */
#include "draw.h"

#include "draw_math.h"

void rmgui_draw_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0)
        return;
    /* Top and bottom edges span the full width; left and right edges span the
     * interior height so corners are not blended twice (matters for a < 255). */
    rmgui_draw_hline(fb, x, y, w, r, g, b, a);
    if (h > 1)
        rmgui_draw_hline(fb, x, y + h - 1, w, r, g, b, a);
    if (h > 2) {
        rmgui_draw_vline(fb, x, y + 1, h - 2, r, g, b, a);
        if (w > 1)
            rmgui_draw_vline(fb, x + w - 1, y + 1, h - 2, r, g, b, a);
    }
}

void rmgui_draw_fill_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scale = RMGUI_FB_SCALE(fb);
    if (w <= 0 || h <= 0 || a == 0)
        return;
    blend_device_rect(fb, (long long)x * scale,
                      (long long)y * scale,
                      ((long long)x + (long long)w) * scale,
                      ((long long)y + (long long)h) * scale,
                      r, g, b, a);
}

void rmgui_draw_fill_rounded(rmgui_fb_t *fb, int x, int y, int w, int h, int rad,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scale = RMGUI_FB_SCALE(fb);
    if (w <= 0 || h <= 0 || a == 0)
        return;
    if (rad <= 0) {
        rmgui_draw_fill_rect(fb, x, y, w, h, r, g, b, a);
        return;
    }
    int max_rad = (w < h ? w : h) / 2;
    if (rad > max_rad)
        rad = max_rad;
    if (rad == 0) {
        rmgui_draw_fill_rect(fb, x, y, w, h, r, g, b, a);
        return;
    }

    long long radius_sq = (long long)rad * (long long)rad;
    for (int row = 0; row < h; ++row) {
        int d = row;
        if (h - 1 - row < d)
            d = h - 1 - row;
        int inset = 0;
        if (d < rad) {
            long long corner_y = (long long)rad - (long long)d;
            long long chord_sq = radius_sq - corner_y * corner_y;
            inset = rad - isqrt_bounded(chord_sq, rad);
        }
        long long x0 = (long long)x + inset;
        long long x1 = (long long)x + (long long)w - inset;
        long long logical_y = (long long)y + row;
        blend_device_rect(fb, x0 * scale,
                          logical_y * scale,
                          x1 * scale,
                          (logical_y + 1) * scale,
                          r, g, b, a);
    }
}

void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (a == 0)
        return;
    /* Integer Bresenham, all-octant. The loop is bounded by the longer axis;
     * each step is unconditional, so it always terminates. */
    int dx = x1 - x0;
    if (dx < 0)
        dx = -dx;
    int dy = y1 - y0;
    if (dy < 0)
        dy = -dy;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    int x = x0;
    int y = y0;
    for (;;) {
        rmgui_draw_pixel(fb, x, y, r, g, b, a);
        if (x == x1 && y == y1)
            break;
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x += sx;
        }
        if (e2 < dx) {
            err += dx;
            y += sy;
        }
    }
}

void rmgui_draw_vgrad(rmgui_fb_t *fb, int x, int y, int w, int h,
                const rmgui_draw_vgrad_stop_t *stops, int n_stops)
{
    if (w <= 0 || h <= 0 || stops == NULL || n_stops <= 0)
        return;
    if (n_stops > RMGUI_DRAW_VGRAD_MAX_STOPS)
        n_stops = RMGUI_DRAW_VGRAD_MAX_STOPS;

    /* Clip the row band in 64-bit BEFORE the per-row loop so an arbitrary
     * logical y can never overflow y + row, and clipped-away rows cost
     * nothing. `row` stays measured from the rect's own top, so clipping
     * never shifts the ramp: a partially visible gradient keeps the exact
     * colors of its visible rows. Horizontal clipping is rmgui_fb_fill_rect's. */
    long long row0 = 0;
    long long row1 = h;
    long long fb_h = RMGUI_FB_LOGICAL_H(fb);
    if ((long long)y < 0)
        row0 = -(long long)y;
    if ((long long)y + row1 > fb_h)
        row1 = fb_h - (long long)y;
    if (row0 >= row1)
        return; /* fully clipped: silently dropped */

    for (long long rr = row0; rr < row1; ++rr) {
        int row = (int)rr; /* rr < h <= INT_MAX */
        const rmgui_draw_vgrad_stop_t *lo = &stops[0];
        const rmgui_draw_vgrad_stop_t *hi = &stops[n_stops - 1];
        uint8_t r;
        uint8_t g;
        uint8_t b;
        if (row <= lo->row) { /* clamp above the first stop */
            r = lo->r;
            g = lo->g;
            b = lo->b;
        } else if (row >= hi->row) { /* clamp at/below the last stop */
            r = hi->r;
            g = hi->g;
            b = hi->b;
        } else {
            /* Find the segment with s0->row <= row < s1->row. Terminates
             * because row < hi->row here. */
            int i = 0;
            while (i + 2 < n_stops && row >= stops[i + 1].row)
                ++i;
            const rmgui_draw_vgrad_stop_t *s0 = &stops[i];
            const rmgui_draw_vgrad_stop_t *s1 = &stops[i + 1];
            int den = s1->row - s0->row;
            if (den <= 0) { /* non-ascending pair: flat, never divide */
                r = s0->r;
                g = s0->g;
                b = s0->b;
            } else {
                /* Integer lerp (draw.h formula). 0 <= num < den, so the
                 * quotient magnitude stays below |c1 - c0| and the sum
                 * stays in 0..255. 64-bit product: den can be any int. */
                long long num = row - s0->row;
                r = (uint8_t)(s0->r
                              + (int)((long long)(s1->r - s0->r) * num
                                      / den));
                g = (uint8_t)(s0->g
                              + (int)((long long)(s1->g - s0->g) * num
                                      / den));
                b = (uint8_t)(s0->b
                              + (int)((long long)(s1->b - s0->b) * num
                                      / den));
            }
        }
        /* One opaque logical row, rasterized at RMGUI_FB_DEFAULT_SCALE by the
         * render.h fill (verbatim bytes, not a blend). */
        rmgui_fb_fill_rect(fb, x, y + row, w, 1, r, g, b, 255);
    }
}

/*
 * Shared bevel geometry (issue #52): tl_rgb paints the top run and the
 * left interior column, br_rgb the bottom run and the right interior
 * column -- rmgui_draw_rect's exact edge ownership, colors split per edge. See
 * rmgui_draw_bevel_raised in draw.h for the contract.
 */
static void bevel_edges(rmgui_fb_t *fb, int x, int y, int w, int h,
                        const uint8_t tl_rgb[3], const uint8_t br_rgb[3])
{
    if (w <= 0 || h <= 0 || tl_rgb == NULL || br_rgb == NULL)
        return;
    rmgui_draw_hline(fb, x, y, w, tl_rgb[0], tl_rgb[1], tl_rgb[2], 255);
    if (h > 1)
        rmgui_draw_hline(fb, x, y + h - 1, w,
                   br_rgb[0], br_rgb[1], br_rgb[2], 255);
    if (h > 2) {
        rmgui_draw_vline(fb, x, y + 1, h - 2,
                   tl_rgb[0], tl_rgb[1], tl_rgb[2], 255);
        if (w > 1)
            rmgui_draw_vline(fb, x + w - 1, y + 1, h - 2,
                       br_rgb[0], br_rgb[1], br_rgb[2], 255);
    }
}

void rmgui_draw_bevel_raised(rmgui_fb_t *fb, int x, int y, int w, int h,
                       const uint8_t light_rgb[3],
                       const uint8_t dark_rgb[3])
{
    bevel_edges(fb, x, y, w, h, light_rgb, dark_rgb);
}

void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, int x, int y, int w, int h,
                         const uint8_t light_rgb[3],
                         const uint8_t dark_rgb[3])
{
    bevel_edges(fb, x, y, w, h, dark_rgb, light_rgb);
}
