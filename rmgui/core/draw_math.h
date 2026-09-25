/*
 * draw_math.h — private integer kernels shared by fb.c, draw.c,
 * draw_shapes.c and font_draw.c: span clipping, the straight-over blend,
 * opaque and blended rectangle rasterization, and a bounded integer square
 * root. Every helper is static inline and stateless; the caller owns the
 * framebuffer. Not installed.
 */
#ifndef RMGUI_DRAW_MATH_H
#define RMGUI_DRAW_MATH_H

#include <stdint.h>
#include <string.h>

#include "fb.h"

/*
 * Clip the half-open span [start, end) to [0, limit). Returns 1 and stores
 * the clipped bounds when a non-empty part remains; returns 0 and leaves
 * *lo and *hi untouched otherwise. Precondition: limit >= 0.
 */
static inline int clip_span(int64_t start, int64_t end, int limit,
                            int *lo, int *hi)
{
    if (start < 0)
        start = 0;
    if (end > limit)
        end = limit;
    if (start >= end)
        return 0;
    *lo = (int)start;
    *hi = (int)end;
    return 1;
}

/* round(n / 255) with halves rounded up, exact for 0 <= n <= 65025. */
static inline uint8_t divide_255(unsigned int n)
{
    unsigned int v = n + 128;
    return (uint8_t)((v + (v >> 8)) >> 8);
}

/*
 * Straight-over blend of the color (r, g, b) at coverage a onto the RGBA8
 * pixel px: each color channel becomes round((a*src + (255-a)*dst) / 255)
 * and alpha becomes a + round(dst_alpha * (255-a) / 255), which never
 * exceeds 255. a == 255 stores (r, g, b, 255); a == 0 leaves px unchanged.
 * Precondition: px addresses RMGUI_FB_BYTES_PER_PIXEL writable bytes.
 */
static inline void blend_over(uint8_t *px, uint8_t r, uint8_t g, uint8_t b,
                              uint8_t a)
{
    unsigned int inverse = 255u - a;
    px[0] = divide_255(a * r + inverse * px[0]);
    px[1] = divide_255(a * g + inverse * px[1]);
    px[2] = divide_255(a * b + inverse * px[2]);
    px[3] = (uint8_t)(a + divide_255(inverse * px[3]));
}

/*
 * Store the 4 bytes `rgba` verbatim into `rows` rows of `span` pixels each,
 * the first starting at `first`, consecutive rows `stride` bytes apart.
 * Preconditions: span >= 1, rows >= 1, every addressed byte writable.
 */
static inline void fill_rows(uint8_t *first, size_t stride, size_t span,
                             size_t rows, const uint8_t rgba[4])
{
    uint32_t packed;
    memcpy(&packed, rgba, sizeof packed);
    uint8_t *px = first;
    for (size_t col = 0; col < span; ++col, px += RMGUI_FB_BYTES_PER_PIXEL)
        memcpy(px, &packed, sizeof packed);
    size_t bytes = span * RMGUI_FB_BYTES_PER_PIXEL;
    for (size_t row = 1; row < rows; ++row)
        memcpy(first + row * stride, first, bytes);
}

/*
 * Blend (r, g, b) at coverage a over every pixel of [x0, x1) x [y0, y1)
 * clipped to fb, each pixel exactly once. Bounds are 64-bit so callers
 * can form them from arbitrary int coordinates and extents without
 * overflow.
 */
static inline void blend_rect(rmgui_fb_t *fb, int64_t x0, int64_t y0,
                              int64_t x1, int64_t y1,
                              uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int c0, c1, r0, r1;
    if (!clip_span(x0, x1, fb->width, &c0, &c1) ||
        !clip_span(y0, y1, fb->height, &r0, &r1))
        return;
    size_t stride = (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *first = fb->pixels + (size_t)r0 * stride +
                     (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    size_t span = (size_t)(c1 - c0);
    if (a == 255) {
        const uint8_t rgba[4] = {r, g, b, 255};
        fill_rows(first, stride, span, (size_t)(r1 - r0), rgba);
        return;
    }
    for (int row = r0; row < r1; ++row, first += stride) {
        uint8_t *px = first;
        for (size_t col = 0; col < span; ++col, px += RMGUI_FB_BYTES_PER_PIXEL)
            blend_over(px, r, g, b, a);
    }
}

/* Integer square root of value rounded down, searched over [0, limit].
 * Precondition: limit >= 0. */
static inline int isqrt_bounded(int64_t value, int limit)
{
    int low = 0;
    int high = limit;
    int result = 0;
    while (low <= high) {
        int mid = low + (high - low) / 2;
        int64_t square = (int64_t)mid * mid;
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
