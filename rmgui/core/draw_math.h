/*
 * draw_math.h — the private integer math kernel shared inside the draw
 * family (client/src/rmgui/draw*.c): the device-raster blend rectangle
 * (blend_device_rect with divide_255) and the bounded integer square root
 * (isqrt_bounded). Responsibility: keep one byte-exact implementation of the
 * "logical coordinates in, RMGUI_FB_DEFAULT_SCALE-supersampled blend out" rule so every
 * primitive in the family rasters identically; bounds arrive in 64-bit so
 * untrusted logical coordinates cannot overflow.
 * State/authority owner: none — every helper is stateless and the framebuffer
 * surface is owned by the caller (render.h). The helpers are static inline so
 * the family adds zero link symbols and no translation unit sees a copy of
 * the arithmetic that could drift.
 * Dependencies: render.h (rmgui_fb_t, RMGUI_FB_SCALE, RMGUI_FB_BYTES_PER_PIXEL) and
 * <stdint.h>. Boundary: family-private — product callers include draw.h, and
 * only draw*.c under src/rmgui/ include this header (the rmgui boundary gate
 * allowlists it). Provenance: extracted verbatim from the former
 * client/src/draw.c (issue #780). The issue planned to share only
 * isqrt_bounded through this header; at the landing base the device-raster
 * blend kernel is the seam both the blend entry points and the shape fills
 * need, so it is shared here too — one definition, same bytes, no behavior
 * change (drift reported in the issue receipt).
 */
#ifndef RMGUI_DRAW_MATH_H
#define RMGUI_DRAW_MATH_H

#include <stdint.h>

#include "fb.h"


/* Exact round(n / 255) for 0 <= n <= 65025. With v = n + 128,
 * (v + (v >> 8)) >> 8 equals (n + 127) / 255 over that entire range. */
static inline uint8_t divide_255(unsigned int n)
{
    unsigned int v = n + 128;
    return (uint8_t)((v + (v >> 8)) >> 8);
}

/*
 * Blend the DEVICE-pixel rectangle [x0, x1) x [y0, y1) over fb, clipped to
 * the device bounds. Bounds arrive in 64-bit, already multiplied by
 * RMGUI_FB_DEFAULT_SCALE, so untrusted logical coordinates can never overflow. Every
 * logical-coordinate primitive funnels through here: the "one logical pixel
 * == one RMGUI_FB_DEFAULT_SCALE x RMGUI_FB_DEFAULT_SCALE device block" rule (render.h) lives in
 * exactly one place, and each device pixel is blended exactly once per
 * primitive call (alpha behavior is unchanged from the logical-resolution
 * renderer, just at finer raster).
 */
static inline void blend_device_rect(rmgui_fb_t *fb, long long x0, long long y0,
                              long long x1, long long y1,
                              uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > fb->width)
        x1 = fb->width;
    if (y1 > fb->height)
        y1 = fb->height;
    if (x0 >= x1 || y0 >= y1)
        return; /* fully clipped: silently dropped, mods are untrusted */
    size_t stride = (size_t)fb->width * (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *pixels = fb->pixels;
    if (a == 255) {
        for (int row = (int)y0; row < (int)y1; ++row) {
            uint8_t *px = pixels + (size_t)row * stride +
                          (size_t)x0 * RMGUI_FB_BYTES_PER_PIXEL;
            for (int col = (int)x0; col < (int)x1; ++col, px += RMGUI_FB_BYTES_PER_PIXEL) {
                px[0] = r;
                px[1] = g;
                px[2] = b;
                px[3] = 255;
            }
        }
        return;
    }
    unsigned int inverse = 255 - a;
    unsigned int red = a * r, green = a * g, blue = a * b;
    for (int row = (int)y0; row < (int)y1; ++row) {
        uint8_t *px = pixels + (size_t)row * stride +
                      (size_t)x0 * RMGUI_FB_BYTES_PER_PIXEL;
        for (int col = (int)x0; col < (int)x1; ++col, px += RMGUI_FB_BYTES_PER_PIXEL) {
            px[0] = divide_255(red + inverse * px[0]);
            px[1] = divide_255(green + inverse * px[1]);
            px[2] = divide_255(blue + inverse * px[2]);
            /* a + round(dst_a * (255-a) / 255) is always <= 255. */
            px[3] = (uint8_t)(a + divide_255(inverse * px[3]));
        }
    }
}

/* Integer square root, rounded down. `limit` bounds the result so every
 * candidate multiplication remains representable in signed 64-bit. */
static inline int isqrt_bounded(long long value, int limit)
{
    int low = 0;
    int high = limit;
    int result = 0;
    while (low <= high) {
        int mid = low + (high - low) / 2;
        long long square = (long long)mid * (long long)mid;
        if (square <= value) {
            result = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return result;
}

#endif /* RMGUI_DRAW_MATH_H */
