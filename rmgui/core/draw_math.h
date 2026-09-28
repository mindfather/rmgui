/*
 * draw_math.h — private integer kernels shared by the library's painters:
 * span clipping, the straight-over blend, opaque and blended rectangle
 * rasterization, a bounded integer square root, floor division, and the
 * premultiplied per-pixel kernels of the effect painters. Every helper is
 * static inline and stateless; the caller owns the framebuffer. Not
 * installed.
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
 * The SWAR kernels operate on one RGBA8 pixel held in a uint32_t, or two
 * adjacent pixels held in a uint64_t, loaded and stored with memcpy.
 * PREMUL_LANES (PREMUL_LANES64) splits the word into two lanes of two
 * (four) channels each, 16 bits per channel, so no carry crosses a
 * channel; every operation is per channel and byte-order neutral. Alpha is
 * read by byte index (byte 3), never by shifting.
 */
#define PREMUL_LANES 0x00FF00FFu
#define PREMUL_LANES64 UINT64_C(0x00FF00FF00FF00FF)

/* Per channel divide_255(n) of a lane word holding n + 128 in each 16-bit
 * channel, returned in PREMUL_LANES position. Precondition: n <= 65025. */
static inline uint32_t lanes_divide_255(uint32_t biased)
{
    return ((biased + ((biased >> 8) & PREMUL_LANES)) >> 8) & PREMUL_LANES;
}

/*
 * The source-dependent terms of a straight-over blend of (r, g, b) at
 * coverage a: `low` and `high` hold a * channel + 128 in each lane of the
 * source pixel (r, g, b, 255), `inverse` is 255 - a.
 */
typedef struct {
    uint32_t low, high;
    unsigned inverse;
} blend_source_t;

/* The blend terms of (r, g, b) at coverage a. */
static inline blend_source_t blend_source(uint8_t r, uint8_t g, uint8_t b,
                                          uint8_t a)
{
    const uint8_t rgba[4] = {r, g, b, 255};
    uint32_t s;
    memcpy(&s, rgba, sizeof s);
    blend_source_t source = {(s & PREMUL_LANES) * a + 0x00800080u,
                             ((s >> 8) & PREMUL_LANES) * a + 0x00800080u,
                             255u - a};
    return source;
}

/* The pixel `d` after the blend `source` over it: per channel
 * divide_255(a * s + (255 - a) * d), alpha's source channel being 255. */
static inline uint32_t blend_pixel(uint32_t d, blend_source_t source)
{
    uint32_t low = (d & PREMUL_LANES) * source.inverse + source.low;
    uint32_t high = ((d >> 8) & PREMUL_LANES) * source.inverse + source.high;
    return lanes_divide_255(low) | (lanes_divide_255(high) << 8);
}

/* blend_pixel on each of the two pixels held in `d`. */
static inline uint64_t blend_pixel_pair(uint64_t d, blend_source_t source)
{
    uint64_t low_source = ((uint64_t)source.low << 32) | source.low;
    uint64_t high_source = ((uint64_t)source.high << 32) | source.high;
    uint64_t low = (d & PREMUL_LANES64) * source.inverse + low_source;
    uint64_t high =
        ((d >> 8) & PREMUL_LANES64) * source.inverse + high_source;
    low = ((low + ((low >> 8) & PREMUL_LANES64)) >> 8) & PREMUL_LANES64;
    high = ((high + ((high >> 8) & PREMUL_LANES64)) >> 8) & PREMUL_LANES64;
    return low | (high << 8);
}

/*
 * One RGBA8 pixel spread over the four 16-bit lanes of a uint64_t, each
 * channel in the low byte of its own lane (PREMUL_LANES64 position).
 * lanes_gather inverts it for a word whose lanes are at most 255. Like the
 * other kernels, the pair is byte-order neutral: channel k of every spread
 * word shares one lane.
 */
static inline uint64_t lanes_spread(uint32_t p)
{
    return ((uint64_t)p | ((uint64_t)p << 24)) & PREMUL_LANES64;
}

static inline uint32_t lanes_gather(uint64_t lanes)
{
    return (uint32_t)(lanes | (lanes >> 24));
}

/* The source term of blend_spread for (r, g, b) at alpha a:
 * lanes_spread of (r, g, b, 255) times a, plus 128 in every lane. */
static inline uint64_t spread_source(uint64_t spread_rgb255, unsigned a)
{
    return spread_rgb255 * a + UINT64_C(0x0080008000800080);
}

/*
 * blend_pixel(d, blend_source(r, g, b, a)) with the source term precomputed:
 * `source` = spread_source(lanes_spread of (r, g, b, 255), a). Every lane
 * holds (255 - a) * d + a * s + 128 <= 65153, so no carry crosses a lane.
 * Precondition: a <= 255.
 */
static inline uint32_t blend_spread(uint32_t d, uint64_t source, unsigned a)
{
    uint64_t sum = lanes_spread(d) * (255u - a) + source;
    sum = ((sum + ((sum >> 8) & PREMUL_LANES64)) >> 8) & PREMUL_LANES64;
    return lanes_gather(sum);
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
    uint32_t d;
    memcpy(&d, px, sizeof d);
    d = blend_pixel(d, blend_source(r, g, b, a));
    memcpy(px, &d, sizeof d);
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
    if (a == 0 || !clip_span(x0, x1, fb->width, &c0, &c1) ||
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
    blend_source_t source = blend_source(r, g, b, a);
    for (int row = r0; row < r1; ++row, first += stride) {
        uint8_t *px = first;
        size_t col = 0;
        for (; col + 2 <= span; col += 2, px += 2 * RMGUI_FB_BYTES_PER_PIXEL) {
            uint64_t pair;
            memcpy(&pair, px, sizeof pair);
            pair = blend_pixel_pair(pair, source);
            memcpy(px, &pair, sizeof pair);
        }
        if (col < span) {
            uint32_t d;
            memcpy(&d, px, sizeof d);
            d = blend_pixel(d, source);
            memcpy(px, &d, sizeof d);
        }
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

/* floor(a / d) for any int64 a. Precondition: d > 0. */
static inline int64_t floor_div(int64_t a, int64_t d)
{
    int64_t quotient = a / d;
    if (a % d != 0 && a < 0)
        --quotient;
    return quotient;
}

/* Byte 3 (alpha) of the pixel `p`. */
static inline unsigned premul_alpha(uint32_t p)
{
    uint8_t bytes[4];
    memcpy(bytes, &p, sizeof bytes);
    return bytes[3];
}

/* Per channel (a*(256-f) + b*f + 128) >> 8. Precondition: f <= 256. */
static inline uint32_t premul_lerp(uint32_t a, uint32_t b, unsigned f)
{
    uint32_t g = 256u - f;
    uint32_t low = (((a & PREMUL_LANES) * g + (b & PREMUL_LANES) * f +
                     0x00800080u) >> 8) & PREMUL_LANES;
    uint32_t high = ((((a >> 8) & PREMUL_LANES) * g +
                      ((b >> 8) & PREMUL_LANES) * f + 0x00800080u) >> 8) &
                    PREMUL_LANES;
    return low | (high << 8);
}

/* Per channel divide_255(c * m). Precondition: m <= 255. */
static inline uint32_t premul_scale(uint32_t p, unsigned m)
{
    uint32_t low = (p & PREMUL_LANES) * m + 0x00800080u;
    uint32_t high = ((p >> 8) & PREMUL_LANES) * m + 0x00800080u;
    return lanes_divide_255(low) | (lanes_divide_255(high) << 8);
}

/* The premultiplied source `s` over the destination `d`:
 * s + premul_scale(d, 255 - alpha(s)). Precondition: every colour channel
 * of s is at most its alpha, so no channel of the sum exceeds 255. */
static inline uint32_t premul_over(uint32_t d, uint32_t s)
{
    return s + premul_scale(d, 255u - premul_alpha(s));
}

/* Per channel min(255, d + s). */
static inline uint32_t premul_add(uint32_t d, uint32_t s)
{
    uint32_t low = (d & PREMUL_LANES) + (s & PREMUL_LANES);
    uint32_t high = ((d >> 8) & PREMUL_LANES) + ((s >> 8) & PREMUL_LANES);
    low |= ((low >> 8) & 0x00010001u) * 0xFFu;
    high |= ((high >> 8) & 0x00010001u) * 0xFFu;
    return (low & PREMUL_LANES) | ((high & PREMUL_LANES) << 8);
}

#endif /* RMGUI_DRAW_MATH_H */
