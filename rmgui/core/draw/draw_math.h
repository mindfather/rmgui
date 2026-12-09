/*
 * draw_math.h — private integer kernels shared by the library's painters:
 * span clipping, the straight-over blend, opaque and blended rectangle
 * rasterization, a bounded integer square root, floor division, the
 * premultiplied per-pixel kernels of the effect painters, and the
 * sample-coverage kernel of the anti-aliased shapes. Every helper is
 * static inline and stateless; the caller owns the framebuffer. Not
 * installed.
 */
#ifndef RMGUI_DRAW_MATH_H
#define RMGUI_DRAW_MATH_H

#include <stdint.h>
#include <string.h>

#include "draw.h"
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
 * Rows of at most 16 pixels are stored directly: copying them with a
 * library call per row costs more than the stores.
 * Preconditions: span >= 1, rows >= 1, every addressed byte writable.
 */
static inline void fill_rows(uint8_t *first, size_t stride, size_t span,
                             size_t rows, const uint8_t rgba[4])
{
    uint32_t packed;
    memcpy(&packed, rgba, sizeof packed);
    if (span <= 16) {
        for (size_t row = 0; row < rows; ++row) {
            uint8_t *px = first + row * stride;
            for (size_t col = 0; col < span; ++col, px += RMGUI_FB_BYTES_PER_PIXEL)
                memcpy(px, &packed, sizeof packed);
        }
        return;
    }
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

/*
 * The coverage kernel of draw.h's anti-aliased shapes. Geometry is Q8,
 * COVER_Q8_ONE units per px. Pixel (x, y) holds COVER_SUB x COVER_SUB
 * sample points, sample (i, j) at (256x + 16i + 8, 256y + 16j + 8); along a
 * pixel row, sample column k = COVER_SUB * x + i. A pixel's coverage is the
 * count of its samples inside the shape, 0 .. COVER_FULL, by the inside
 * test of the span generator. A shape rasterizes one pixel row at a time:
 * a span generator fills the sample columns it covers on each of the row's
 * COVER_SUB sample rows (cover_disc_spans, cover_box_spans,
 * cover_polygon_spans, merged by cover_spans_hull: a rounded rect is the
 * hull of its four corner discs and its middle band), cover_row_prepare
 * derives the row's zones, and
 * cover_run walks the row in runs of fully covered, uncovered and single
 * partial pixels, which a painter applies as it chooses (a colour, or a
 * mask over an image).
 */
#define COVER_SUB 16
#define COVER_FULL (COVER_SUB * COVER_SUB)
#define COVER_Q8_ONE 256
/* Q8 distance between neighbouring samples. */
#define COVER_STEP (COVER_Q8_ONE / COVER_SUB)

/* A Q16 value rounded to the nearest Q8 unit, halves up. */
static inline int64_t cover_q8(int32_t q16)
{
    return floor_div((int64_t)q16 + COVER_Q8_ONE / 2, COVER_Q8_ONE);
}

/* The Q8 y of sample row j of pixel row y. */
static inline int64_t cover_sample_y(int64_t y, int j)
{
    return y * COVER_Q8_ONE + (int64_t)j * COVER_STEP + COVER_STEP / 2;
}

/* ceil(a / d) for any int64 a. Precondition: d > 0. */
static inline int64_t ceil_div(int64_t a, int64_t d)
{
    return -floor_div(-a, d);
}

/* Per sample row j of one pixel row, the covered sample columns
 * [lo[j], hi[j]); lo[j] >= hi[j] covers none. */
typedef struct {
    int64_t lo[COVER_SUB], hi[COVER_SUB];
} cover_spans_t;

/* Every sample row of `s` empty. */
static inline void cover_spans_clear(cover_spans_t *s)
{
    for (int j = 0; j < COVER_SUB; ++j)
        s->lo[j] = s->hi[j] = 0;
}

/* Stores sample row j's columns [lo, hi) clamped to [k0, k1). */
static inline void cover_span_set(cover_spans_t *s, int j, int64_t lo,
                                  int64_t hi, int64_t k0, int64_t k1)
{
    s->lo[j] = lo > k0 ? lo : k0;
    s->hi[j] = hi < k1 ? hi : k1;
}

/* Every sample row of `s` clamped to the columns [k0, k1). */
static inline void cover_spans_clamp(cover_spans_t *s, int64_t k0, int64_t k1)
{
    for (int j = 0; j < COVER_SUB; ++j)
        cover_span_set(s, j, s->lo[j], s->hi[j], k0, k1);
}

/*
 * Fills `s` with the samples of pixel row y strictly inside the disc of
 * centre (cx, cy) and radius r, Q8, clamped to sample columns [k0, k1):
 * (sx - cx)^2 + (sy - cy)^2 < r^2. Preconditions: 0 < r <= 2^24,
 * |cx|, |cy| <= 2^25 and |y| < 2^38; a square is formed only for
 * |sy - cy| < r, so each stays below 2^48.
 */
static inline void cover_disc_spans(cover_spans_t *s, int64_t cx, int64_t cy,
                                    int64_t r, int64_t y, int64_t k0,
                                    int64_t k1)
{
    for (int j = 0; j < COVER_SUB; ++j) {
        int64_t dy = cover_sample_y(y, j) - cy;
        s->lo[j] = s->hi[j] = 0;
        if (dy <= -r || dy >= r)
            continue;
        /* the largest |sx - cx| with (sx - cx)^2 < r^2 - dy^2 */
        int64_t h = isqrt_bounded(r * r - dy * dy - 1, (int)r);
        cover_span_set(s, j, ceil_div(cx - h - COVER_STEP / 2, COVER_STEP),
                       floor_div(cx + h - COVER_STEP / 2, COVER_STEP) + 1, k0,
                       k1);
    }
}

/*
 * Fills `s` with the samples of pixel row y strictly inside the Q8 box
 * x0 < sx < x1, y0 < sy < y1, clamped to sample columns [k0, k1); x0 >= x1
 * or y0 >= y1 covers none. Preconditions: |x0|, |x1|, |y0|, |y1| < 2^60
 * and |y| < 2^50.
 */
static inline void cover_box_spans(cover_spans_t *s, int64_t x0, int64_t x1,
                                   int64_t y0, int64_t y1, int64_t y,
                                   int64_t k0, int64_t k1)
{
    for (int j = 0; j < COVER_SUB; ++j) {
        int64_t sy = cover_sample_y(y, j);
        s->lo[j] = s->hi[j] = 0;
        if (sy <= y0 || sy >= y1)
            continue;
        cover_span_set(s, j, floor_div(x0 - COVER_STEP / 2, COVER_STEP) + 1,
                       ceil_div(x1 - COVER_STEP / 2, COVER_STEP), k0, k1);
    }
}

/*
 * A polygon's vertices for cover_polygon_spans: `count` points, read from
 * `q16` through cover_q8 when it is non-NULL, else from `q8`; and the side
 * of every edge a -> b that is inside, `orient` * cross(b - a, s - a) > 0.
 */
typedef struct {
    const rmgui_draw_point_t *q16;
    const int64_t (*q8)[2];
    int count;
    int orient;
} cover_polygon_t;

/* Vertex i (mod count) of `p`, Q8. Precondition: count > 0. */
static inline void cover_vertex(const cover_polygon_t *p, int i, int64_t v[2])
{
    i %= p->count;
    if (p->q16 != NULL) {
        v[0] = cover_q8(p->q16[i].x_q16);
        v[1] = cover_q8(p->q16[i].y_q16);
    } else {
        v[0] = p->q8[i][0];
        v[1] = p->q8[i][1];
    }
}

/*
 * The sign of the first non-zero turn cross(b - a, c - b) over consecutive
 * vertices a, b, c of `p` (the winding of a convex polygon); 0 when every
 * turn is 0 (fewer than three distinct non-collinear points). Precondition:
 * every vertex coordinate within +-2^25, so each cross stays below 2^53.
 */
static inline int cover_polygon_orient(const cover_polygon_t *p)
{
    int64_t a[2], b[2], c[2];
    if (p->count < 3)
        return 0;
    cover_vertex(p, 0, a);
    cover_vertex(p, 1, b);
    for (int i = 0; i < p->count; ++i) {
        cover_vertex(p, i + 2, c);
        int64_t turn = (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0]);
        if (turn != 0)
            return turn > 0 ? 1 : -1;
        memcpy(a, b, sizeof a);
        memcpy(b, c, sizeof b);
    }
    return 0;
}

/*
 * Fills `s` with the samples of pixel row y strictly inside every edge of
 * `p` (orient != 0), clamped to sample columns [k0, k1). An edge a -> b is
 * E(s) = A * sx + B with A = -orient * (b.y - a.y) and B = orient *
 * (b.x - a.x) * (sy - a.y) - A * a.x; a zero-length edge is skipped.
 * Preconditions: every vertex coordinate within +-2^25 and y within 2 px of
 * the vertices' rows, so every product stays below 2^53.
 */
static inline void cover_polygon_spans(cover_spans_t *s,
                                       const cover_polygon_t *p, int64_t y,
                                       int64_t k0, int64_t k1)
{
    for (int j = 0; j < COVER_SUB; ++j) {
        s->lo[j] = k0;
        s->hi[j] = k1;
    }
    int64_t a[2], b[2];
    cover_vertex(p, 0, a);
    for (int i = 1; i <= p->count; ++i, memcpy(a, b, sizeof a)) {
        cover_vertex(p, i, b);
        int64_t dx = b[0] - a[0], dy = b[1] - a[1];
        if (dx == 0 && dy == 0)
            continue;
        int64_t coef = -p->orient * dy;
        for (int j = 0; j < COVER_SUB; ++j) {
            int64_t sy = cover_sample_y(y, j);
            int64_t off = p->orient * dx * (sy - a[1]) - coef * a[0];
            /* E = coef * (16k + 8) + off > 0 */
            if (coef > 0) {
                int64_t lo = ceil_div(1 - off - coef * (COVER_STEP / 2),
                                      coef * COVER_STEP);
                if (lo > s->lo[j])
                    s->lo[j] = lo;
            } else if (coef < 0) {
                int64_t hi = floor_div(off - 1 + coef * (COVER_STEP / 2),
                                       -coef * COVER_STEP) + 1;
                if (hi < s->hi[j])
                    s->hi[j] = hi;
            } else if (off <= 0) {
                s->hi[j] = s->lo[j];
            }
        }
    }
}

/*
 * A line's four half-planes, stepped in sample-row order. Each sloped
 * edge stores floor(n / d) and its nonnegative remainder; adding the
 * predivided change in n replaces all divisions after initialization.
 * Slots 0..1 are lower bounds, 2..3 upper bounds (missing edges keep the
 * bounding box). Horizontal edges restrict the open sample-y interval.
 * Storage is fixed, on the caller's stack; no geometry is retained.
 */
typedef struct {
    int64_t value, remainder, divisor, step, step_remainder;
} cover_edge_step_t;

typedef struct {
    cover_edge_step_t edges[4];
    int64_t sy, min_y, max_y;
} cover_quad_step_t;

static inline void cover_quad_step_begin(cover_quad_step_t *state,
                                         const cover_polygon_t *p, int64_t y,
                                         int64_t k0, int64_t k1)
{
    state->sy = cover_sample_y(y, 0);
    state->min_y = INT64_MIN;
    state->max_y = INT64_MAX;
    for (int i = 0; i < 4; ++i)
        state->edges[i] = (cover_edge_step_t){i < 2 ? k0 : k1, 0, 1, 0, 0};
    int lower = 0, upper = 2;
    for (int i = 0; i < 4; ++i) {
        int64_t a[2], b[2];
        cover_vertex(p, i, a);
        cover_vertex(p, i + 1, b);
        int64_t dx = p->orient * (b[0] - a[0]);
        int64_t coef = -p->orient * (b[1] - a[1]);
        if (coef == 0) {
            if (dx > 0 && a[1] > state->min_y)
                state->min_y = a[1];
            if (dx < 0 && a[1] < state->max_y)
                state->max_y = a[1];
            continue;
        }
        int64_t off = dx * (state->sy - a[1]) - coef * a[0];
        int64_t d = (coef > 0 ? coef : -coef) * COVER_STEP;
        int64_t n = coef > 0 ? -off - coef * (COVER_STEP / 2) + d
                             : off - 1 + coef * (COVER_STEP / 2) + d;
        int64_t delta = (coef > 0 ? -dx : dx) * COVER_STEP;
        cover_edge_step_t *edge = &state->edges[coef > 0 ? lower++ : upper++];
        edge->value = floor_div(n, d);
        edge->remainder = n - edge->value * d;
        edge->divisor = d;
        edge->step = floor_div(delta, d);
        edge->step_remainder = delta - edge->step * d;
    }
}

static inline void cover_edge_step_advance(cover_edge_step_t *edge)
{
    edge->value += edge->step;
    edge->remainder += edge->step_remainder;
    if (edge->remainder >= edge->divisor) {
        ++edge->value;
        edge->remainder -= edge->divisor;
    }
}

/* Preconditions: p at begin was a nondegenerate line rectangle; calls
 * consume consecutive pixel rows starting at begin's y. The bounds k0/k1
 * are the unclipped hull bounds, as for cover_polygon_spans. */
static inline void cover_quad_step_spans(cover_quad_step_t *state,
                                         cover_spans_t *s,
                                         int64_t k0, int64_t k1)
{
    for (int j = 0; j < COVER_SUB; ++j) {
        int64_t lo = state->edges[0].value > state->edges[1].value
                         ? state->edges[0].value : state->edges[1].value;
        int64_t hi = state->edges[2].value < state->edges[3].value
                         ? state->edges[2].value : state->edges[3].value;
        if (lo < k0)
            lo = k0;
        if (hi > k1)
            hi = k1;
        cover_edge_step_advance(&state->edges[0]);
        cover_edge_step_advance(&state->edges[1]);
        cover_edge_step_advance(&state->edges[2]);
        cover_edge_step_advance(&state->edges[3]);
        s->lo[j] = lo;
        s->hi[j] = state->sy > state->min_y && state->sy < state->max_y ? hi : lo;
        state->sy += COVER_STEP;
    }
}

/* Each sample row of `s` becomes the hull of its span and t's: the union
 * when the two overlap or touch. An empty span adds nothing. */
static inline void cover_spans_hull(cover_spans_t *s, const cover_spans_t *t)
{
    for (int j = 0; j < COVER_SUB; ++j) {
        if (t->lo[j] >= t->hi[j])
            continue;
        if (s->lo[j] >= s->hi[j]) {
            s->lo[j] = t->lo[j];
            s->hi[j] = t->hi[j];
            continue;
        }
        if (t->lo[j] < s->lo[j])
            s->lo[j] = t->lo[j];
        if (t->hi[j] > s->hi[j])
            s->hi[j] = t->hi[j];
    }
}

/*
 * One pixel row's coverage: the samples of `in` less those of `out`, each
 * sample row of `out` inside the same row of `in`, every column >= 0.
 * cover_row_prepare fills the pixel zones: [first, end) holds every pixel
 * with a sample of `in`; `in` covers all of [full_lo, full_hi), `out`
 * touches no pixel outside [out_lo, out_hi) and covers all of
 * [void_lo, void_hi).
 */
typedef struct {
    cover_spans_t in, out;
    int64_t first, end, full_lo, full_hi, out_lo, out_hi, void_lo, void_hi;
} cover_row_t;

/* Of the non-empty sample rows of `s`: the pixels any sample touches, the
 * pixels every row covers whole (empty unless every row is non-empty), and
 * whether any row is non-empty. */
static inline int cover_spans_zones(const cover_spans_t *s, int64_t *touch_lo,
                                    int64_t *touch_hi, int64_t *all_lo,
                                    int64_t *all_hi)
{
    int64_t lo_min = INT64_MAX, lo_max = 0, hi_min = INT64_MAX, hi_max = 0;
    int rows = 0;
    for (int j = 0; j < COVER_SUB; ++j) {
        if (s->lo[j] >= s->hi[j])
            continue;
        ++rows;
        lo_min = s->lo[j] < lo_min ? s->lo[j] : lo_min;
        lo_max = s->lo[j] > lo_max ? s->lo[j] : lo_max;
        hi_min = s->hi[j] < hi_min ? s->hi[j] : hi_min;
        hi_max = s->hi[j] > hi_max ? s->hi[j] : hi_max;
    }
    *touch_lo = *touch_hi = *all_lo = *all_hi = 0;
    if (rows == 0)
        return 0;
    *touch_lo = lo_min / COVER_SUB;
    *touch_hi = (hi_max + COVER_SUB - 1) / COVER_SUB;
    if (rows == COVER_SUB) {
        *all_lo = (lo_max + COVER_SUB - 1) / COVER_SUB;
        *all_hi = hi_min / COVER_SUB;
        if (*all_hi < *all_lo)
            *all_hi = *all_lo;
    }
    return 1;
}

/* Fills row's zones from its spans. Returns 0 when `in` covers no sample. */
static inline int cover_row_prepare(cover_row_t *row)
{
    if (!cover_spans_zones(&row->in, &row->first, &row->end, &row->full_lo,
                           &row->full_hi))
        return 0;
    cover_spans_zones(&row->out, &row->out_lo, &row->out_hi, &row->void_lo,
                      &row->void_hi);
    return 1;
}

/* The count of samples of `s` in pixel column x. */
static inline int cover_spans_pixel(const cover_spans_t *s, int64_t x)
{
    int64_t left = x * COVER_SUB, right = left + COVER_SUB;
    int count = 0;
    for (int j = 0; j < COVER_SUB; ++j) {
        int64_t lo = s->lo[j] > left ? s->lo[j] : left;
        int64_t hi = s->hi[j] < right ? s->hi[j] : right;
        if (hi > lo)
            count += (int)(hi - lo);
    }
    return count;
}

/* The coverage of pixel column x of a prepared row. */
static inline int cover_pixel(const cover_row_t *row, int64_t x)
{
    return cover_spans_pixel(&row->in, x) - cover_spans_pixel(&row->out, x);
}

/*
 * The run of a prepared row starting at pixel x, first <= x < end: returns
 * its end and stores its coverage, the same for every pixel of the run.
 * COVER_FULL and 0 runs may span many pixels; any other coverage is a
 * one-pixel run.
 */
static inline int64_t cover_run(const cover_row_t *row, int64_t x, int *coverage)
{
    if (x >= row->full_lo && x < row->full_hi &&
        (x < row->out_lo || x >= row->out_hi)) {
        *coverage = COVER_FULL;
        return x < row->out_lo && row->out_lo < row->full_hi ? row->out_lo
                                                             : row->full_hi;
    }
    if (x >= row->void_lo && x < row->void_hi) {
        *coverage = 0;
        return row->void_hi;
    }
    *coverage = cover_pixel(row, x);
    return x + 1;
}

#endif /* RMGUI_DRAW_MATH_H */
