/* fb.c — framebuffer allocation, opaque fills and opaque blits (fb.h). */
#include "fb.h"
#include "fb_internal.h"
#include "draw_internal.h"

#include <stdlib.h>
#include <string.h>

#include "draw_math.h"
#include "mask.h"
#include "mask_sampler.h"

/* Byte size of a width x height framebuffer; 0 when a dimension is not
 * positive or the size does not fit in size_t. */
static size_t fb_bytes(int width, int height)
{
    if (width <= 0 || height <= 0)
        return 0;
    size_t row_bytes = (size_t)width * RMGUI_FB_BYTES_PER_PIXEL;
    if (row_bytes / RMGUI_FB_BYTES_PER_PIXEL != (size_t)width ||
        (size_t)height > SIZE_MAX / row_bytes)
        return 0;
    return row_bytes * (size_t)height;
}

int rmgui_fb_alloc(rmgui_fb_t *out, int width, int height)
{
    size_t bytes = fb_bytes(width, height);
    if (out == NULL || bytes == 0)
        return -1;
    uint8_t *pixels = calloc(bytes, 1);
    if (pixels == NULL)
        return -1;
    out->width = width;
    out->height = height;
    out->pixels = pixels;
    return 0;
}

int rmgui_fb_resize(rmgui_fb_t *fb, int width, int height)
{
    size_t bytes = fb_bytes(width, height);
    if (fb == NULL || bytes == 0)
        return -1;
    uint8_t *pixels = realloc(fb->pixels, bytes);
    if (pixels == NULL)
        return -1;
    memset(pixels, 0, bytes);
    fb->width = width;
    fb->height = height;
    fb->pixels = pixels;
    return 0;
}

void rmgui_fb_free(rmgui_fb_t *fb)
{
    if (fb == NULL)
        return;
    free(fb->pixels);
    fb->pixels = NULL;
    fb->width = 0;
    fb->height = 0;
}

void rmgui_fb_clear(rmgui_fb_t *fb, rmgui_color_t color)
{
    if (fb == NULL)
        return;
    rmgui_fb_fill_rect(fb, (rmgui_rect_t){0, 0, fb->width, fb->height}, color);
}

void rmgui_fb_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color)
{
    int c0, c1, r0, r1;
    if (fb == NULL || rect.w <= 0 || rect.h <= 0 ||
        !clip_span(rect.x, (int64_t)rect.x + rect.w, fb->width, &c0, &c1) ||
        !clip_span(rect.y, (int64_t)rect.y + rect.h, fb->height, &r0, &r1))
        return;
    const uint8_t rgba[RMGUI_FB_BYTES_PER_PIXEL] = {color.r, color.g, color.b,
                                                    color.a};
    size_t stride = (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    fill_rows(fb->pixels + (size_t)r0 * stride +
                  (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL,
              stride, (size_t)(c1 - c0), (size_t)(r1 - r0), rgba);
}

void rmgui__fb_blit_clip(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                          rmgui_rect_t clip)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src ||
        !rmgui__clip_span(x, (int64_t)x + src->width, clip.x, clip.w,
                         dst->width, &c0, &c1) ||
        !rmgui__clip_span(y, (int64_t)y + src->height, clip.y, clip.h,
                         dst->height, &r0, &r1))
        return;
    size_t dst_stride = (size_t)dst->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t src_stride = (size_t)src->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t bytes = (size_t)(c1 - c0) * RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *out = dst->pixels + (size_t)r0 * dst_stride +
                   (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    const uint8_t *in = src->pixels +
                        (size_t)((int64_t)r0 - y) * src_stride +
                        (size_t)((int64_t)c0 - x) * RMGUI_FB_BYTES_PER_PIXEL;
    for (int row = r0; row < r1; ++row, out += dst_stride, in += src_stride)
        memcpy(out, in, bytes);
}

void rmgui_fb_blit(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y)
{
    if (dst == NULL)
        return;
    rmgui__fb_blit_clip(dst, src, x, y,
                          (rmgui_rect_t){0, 0, dst->width, dst->height});
}

/*
 * Write `count` pixels to `out`, each a copy of src_row pixel `col`
 * repeated k times, starting `skip` copies into the first pixel's run.
 * Preconditions: 0 <= skip < k, the addressed src pixels exist.
 */
static void replicate_row(uint8_t *out, const uint8_t *src_row, int64_t col,
                          int64_t skip, int k, int64_t count)
{
    const uint8_t *in = src_row + (size_t)col * RMGUI_FB_BYTES_PER_PIXEL;
    int64_t run = k - skip;
    while (count > 0) {
        uint32_t packed;
        memcpy(&packed, in, sizeof packed);
        if (run > count)
            run = count;
        for (int64_t i = 0; i < run; ++i, out += RMGUI_FB_BYTES_PER_PIXEL)
            memcpy(out, &packed, sizeof packed);
        count -= run;
        in += RMGUI_FB_BYTES_PER_PIXEL;
        run = k;
    }
}

void rmgui__fb_blit_scaled_clip(rmgui_fb_t *dst, const rmgui_fb_t *src,
                                 int x, int y, int k, rmgui_rect_t clip)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src || k <= 0 ||
        !rmgui__clip_span(x, (int64_t)x + (int64_t)src->width * k,
                         clip.x, clip.w, dst->width, &c0, &c1) ||
        !rmgui__clip_span(y, (int64_t)y + (int64_t)src->height * k,
                         clip.y, clip.h, dst->height, &r0, &r1))
        return;
    size_t dst_stride = (size_t)dst->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t src_stride = (size_t)src->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t bytes = (size_t)(c1 - c0) * RMGUI_FB_BYTES_PER_PIXEL;
    int64_t col_offset = (int64_t)c0 - x;
    int64_t row_offset = (int64_t)r0 - y;
    int64_t src_y = row_offset / k;
    int64_t row_skip = row_offset % k;
    uint8_t *out = dst->pixels + (size_t)r0 * dst_stride +
                   (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    int row = r0;
    while (row < r1) {
        uint8_t *first = out;
        replicate_row(first, src->pixels + (size_t)src_y * src_stride,
                      col_offset / k, col_offset % k, k, c1 - c0);
        int64_t repeats = k - row_skip;
        if (repeats > r1 - row)
            repeats = r1 - row;
        out += dst_stride;
        for (int64_t i = 1; i < repeats; ++i, out += dst_stride)
            memcpy(out, first, bytes);
        row += (int)repeats;
        ++src_y;
        row_skip = 0;
    }
}

void rmgui_fb_blit_scaled(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                          int k)
{
    if (dst == NULL)
        return;
    rmgui__fb_blit_scaled_clip(dst, src, x, y, k,
                                 (rmgui_rect_t){0, 0, dst->width, dst->height});
}

/*
 * Corner-anchored nearest-neighbour map from a destination extent of
 * dst_len pixels onto a source extent of src_len pixels, stepped by
 * quotient and remainder: position i maps to
 * floor((2*i*(src_len-1) + (dst_len-1)) / (2*(dst_len-1))), or 0 when
 * dst_len == 1. Every quantity stays below 2^64.
 */
typedef struct {
    uint64_t index;     /* current source position */
    uint64_t remainder; /* numerator remainder, < denominator */
    uint64_t step;      /* whole source positions per destination step */
    uint64_t step_rem;  /* remainder added per destination step */
    uint64_t denominator;
} stretch_map_t;

/* Position the map at destination offset `start` (0 <= start < dst_len). */
static stretch_map_t stretch_map(int src_len, int dst_len, int64_t start)
{
    stretch_map_t m = {0, 0, 0, 0, 1};
    if (dst_len == 1)
        return m;
    uint64_t numerator_step = 2 * (uint64_t)(src_len - 1);
    uint64_t numerator = numerator_step * (uint64_t)start +
                         (uint64_t)(dst_len - 1);
    m.denominator = 2 * (uint64_t)(dst_len - 1);
    m.index = numerator / m.denominator;
    m.remainder = numerator % m.denominator;
    m.step = numerator_step / m.denominator;
    m.step_rem = numerator_step % m.denominator;
    return m;
}

static void stretch_advance(stretch_map_t *m)
{
    m->index += m->step;
    m->remainder += m->step_rem;
    if (m->remainder >= m->denominator) {
        m->remainder -= m->denominator;
        ++m->index;
    }
}

void rmgui__fb_blit_stretch_clip(rmgui_fb_t *dst, const rmgui_fb_t *src,
                                  rmgui_rect_t rect, rmgui_rect_t clip)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src || rect.w <= 0 ||
        rect.h <= 0 || src->width <= 0 || src->height <= 0 ||
        !rmgui__clip_span(rect.x, (int64_t)rect.x + rect.w, clip.x, clip.w,
                         dst->width, &c0, &c1) ||
        !rmgui__clip_span(rect.y, (int64_t)rect.y + rect.h, clip.y, clip.h,
                         dst->height, &r0, &r1))
        return;
    size_t dst_stride = (size_t)dst->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t src_stride = (size_t)src->width * RMGUI_FB_BYTES_PER_PIXEL;
    size_t bytes = (size_t)(c1 - c0) * RMGUI_FB_BYTES_PER_PIXEL;
    stretch_map_t rows = stretch_map(src->height, rect.h, (int64_t)r0 - rect.y);
    stretch_map_t first_col = stretch_map(src->width, rect.w, (int64_t)c0 - rect.x);
    uint8_t *out = dst->pixels + (size_t)r0 * dst_stride +
                   (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    const uint8_t *previous = NULL;
    uint64_t previous_index = 0;
    for (int row = r0; row < r1; ++row, out += dst_stride) {
        if (previous != NULL && rows.index == previous_index) {
            memcpy(out, previous, bytes);
        } else {
            const uint8_t *src_row = src->pixels +
                                     (size_t)rows.index * src_stride;
            stretch_map_t cols = first_col;
            uint8_t *px = out;
            for (int col = c0; col < c1; ++col) {
                memcpy(px, src_row + (size_t)cols.index *
                                         RMGUI_FB_BYTES_PER_PIXEL,
                       RMGUI_FB_BYTES_PER_PIXEL);
                px += RMGUI_FB_BYTES_PER_PIXEL;
                stretch_advance(&cols);
            }
            previous = out;
            previous_index = rows.index;
        }
        stretch_advance(&rows);
    }
}

void rmgui_fb_blit_stretch(rmgui_fb_t *dst, const rmgui_fb_t *src,
                           rmgui_rect_t rect)
{
    if (dst == NULL)
        return;
    rmgui__fb_blit_stretch_clip(dst, src, rect,
                                  (rmgui_rect_t){0, 0, dst->width, dst->height});
}

/* The bilinear axis total and the largest src_rect a filtered blit reads:
 * W = Tx * Ty stays at most 2^47, so 2 * C + A < 2^64. */
#define FILTER_ONE 65536
#define FILTER_MAX_PIXELS ((uint64_t)1 << 47)

/* Fixed stack storage; wider paints visit consecutive column windows. */
#define FILTER_COLUMNS 64

/*
 * The taps of one destination position on one source axis (fb.h's
 * rmgui_fb_blit_filtered): `count` source positions from `first` (within
 * src), weighing the first w0, the last w1 and each one between them mid,
 * weights summing to `total`. A box axis weighs a position by its part of
 * the destination pixel's source span, so only its ends are partial; a
 * bilinear axis has at most two taps.
 */
typedef struct {
    int64_t first, count;
    uint64_t w0, w1, mid, total;
} filter_axis_t;

/* The taps of position i of a destination extent d over a source extent
 * s starting at `origin`. Preconditions: 0 <= i < d, s >= 1. */
static filter_axis_t filter_axis(int64_t origin, int64_t s, int64_t d,
                                 int64_t i)
{
    filter_axis_t a = {0};
    int64_t relative;
    if (s > 2 * d) {
        int64_t lo = i * s, hi = lo + s;
        relative = lo / d;
        a.count = (hi + d - 1) / d - relative;
        a.mid = (uint64_t)d;
        a.w0 = (uint64_t)(((relative + 1) * d < hi ? (relative + 1) * d : hi) - lo);
        a.w1 = (uint64_t)(hi - (relative + a.count - 1) * d);
        a.total = (uint64_t)s;
    } else {
        int64_t last = 2 * d * (s - 1);
        int64_t t = (2 * i + 1) * s - d;
        t = t < 0 ? 0 : t > last ? last : t;
        uint64_t far = ((uint64_t)(t % (2 * d)) * FILTER_ONE + (uint64_t)d) /
                       (uint64_t)(2 * d);
        relative = t / (2 * d);
        a.count = far == 0 || far == FILTER_ONE ? 1 : 2;
        a.w0 = FILTER_ONE - far;
        a.w1 = far;
        if (far == FILTER_ONE) {
            ++relative;
            a.w0 = FILTER_ONE;
        }
        a.total = FILTER_ONE;
    }
    a.first = origin + relative;
    return a;
}

/* Weighted sums of taps: r, g, b as sum(w * alpha * c), a as sum(w * alpha). */
typedef struct {
    uint64_t r, g, b, a;
} filter_sum_t;

/* s plus pixel px at weight w. */
static inline filter_sum_t filter_tap(filter_sum_t s, const uint8_t *px, uint64_t w)
{
    uint64_t weighted = w * px[3];
    s.r += weighted * px[0];
    s.g += weighted * px[1];
    s.b += weighted * px[2];
    s.a += weighted;
    return s;
}

/* s plus t at weight w. */
static inline filter_sum_t filter_add(filter_sum_t s, filter_sum_t t, uint64_t w)
{
    s.r += w * t.r;
    s.g += w * t.g;
    s.b += w * t.b;
    s.a += w * t.a;
    return s;
}

/* The x taps of one source row. The interior taps share one weight, so
 * they are summed unweighted and scaled once. */
static inline filter_sum_t filter_row(const uint8_t *px, const filter_axis_t *x)
{
    filter_sum_t s = filter_tap((filter_sum_t){0, 0, 0, 0}, px, x->w0);
    if (x->count == 1)
        return s;
    const uint8_t *last = px + (size_t)(x->count - 1) * RMGUI_FB_BYTES_PER_PIXEL;
    if (x->count > 2) {
        filter_sum_t inner = {0, 0, 0, 0};
        for (px += RMGUI_FB_BYTES_PER_PIXEL; px < last; px += RMGUI_FB_BYTES_PER_PIXEL) {
            uint32_t alpha = px[3];
            inner.r += alpha * px[0];
            inner.g += alpha * px[1];
            inner.b += alpha * px[2];
            inner.a += alpha;
        }
        s = filter_add(s, inner, x->mid);
    }
    return filter_tap(s, last, x->w1);
}

/* The filtered pixel of src under the taps x and y, as a pixel word. */
static uint32_t filter_sample(const rmgui_fb_t *src, const filter_axis_t *x,
                              const filter_axis_t *y)
{
    size_t stride = (size_t)src->width * RMGUI_FB_BYTES_PER_PIXEL;
    const uint8_t *row = src->pixels + (size_t)y->first * stride +
                         (size_t)x->first * RMGUI_FB_BYTES_PER_PIXEL;
    uint32_t out;
    if (x->count == 1 && y->count == 1) {
        memcpy(&out, row, sizeof out);
        return out;
    }
    filter_sum_t zero = {0, 0, 0, 0};
    filter_sum_t sum = filter_add(zero, filter_row(row, x), y->w0);
    if (y->count > 1) {
        const uint8_t *last = row + (size_t)(y->count - 1) * stride;
        if (y->count > 2) {
            filter_sum_t inner = zero;
            for (row += stride; row < last; row += stride)
                inner = filter_add(inner, filter_row(row, x), 1);
            sum = filter_add(sum, inner, y->mid);
        }
        sum = filter_add(sum, filter_row(last, x), y->w1);
    }
    uint8_t rgba[4] = {0, 0, 0, 0};
    if (sum.a != 0) {
        uint64_t total = x->total * y->total, d = 2 * sum.a;
        rgba[0] = (uint8_t)((2 * sum.r + sum.a) / d);
        rgba[1] = (uint8_t)((2 * sum.g + sum.a) / d);
        rgba[2] = (uint8_t)((2 * sum.b + sum.a) / d);
        rgba[3] = (uint8_t)((2 * sum.a + total) / (2 * total));
    }
    memcpy(&out, rgba, sizeof out);
    return out;
}

/* 1 when a filtered blit may read src_rect of src into dst. */
static int filter_source_valid(const rmgui_fb_t *dst, const rmgui_fb_t *src,
                               rmgui_rect_t src_rect)
{
    return dst != NULL && src != NULL && dst != src && src_rect.w > 0 &&
           src_rect.h > 0 && src_rect.x >= 0 && src_rect.y >= 0 &&
           (int64_t)src_rect.x + src_rect.w <= src->width &&
           (int64_t)src_rect.y + src_rect.h <= src->height &&
           (uint64_t)src_rect.w * (uint64_t)src_rect.h <= FILTER_MAX_PIXELS;
}

/* The overlap of the half-open spans [a, a + an) and [b, b + bn) clipped
 * to [0, limit): 1 and the bounds, or 0 when empty. */
static int clip_overlap(int a, int an, int b, int bn, int limit, int *lo,
                        int *hi)
{
    int64_t start = a > b ? a : b;
    int64_t end_a = (int64_t)a + an, end_b = (int64_t)b + bn;
    return an > 0 && bn > 0 &&
           clip_span(start, end_a < end_b ? end_a : end_b, limit, lo, hi);
}

void rmgui_fb_blit_filtered(rmgui_fb_t *dst, const rmgui_fb_t *src,
                            rmgui_rect_t src_rect, rmgui_rect_t rect,
                            rmgui_rect_t clip)
{
    int c0, c1, r0, r1;
    if (!filter_source_valid(dst, src, src_rect) ||
        !clip_overlap(rect.x, rect.w, clip.x, clip.w, dst->width, &c0, &c1) ||
        !clip_overlap(rect.y, rect.h, clip.y, clip.h, dst->height, &r0, &r1))
        return;
    size_t stride = (size_t)dst->width * RMGUI_FB_BYTES_PER_PIXEL;
    if (src_rect.w == rect.w && src_rect.h == rect.h) {
        size_t source_stride = (size_t)src->width * RMGUI_FB_BYTES_PER_PIXEL;
        size_t bytes = (size_t)(c1 - c0) * RMGUI_FB_BYTES_PER_PIXEL;
        const uint8_t *in = src->pixels +
            (size_t)((int64_t)src_rect.y + r0 - rect.y) * source_stride +
            (size_t)((int64_t)src_rect.x + c0 - rect.x) * RMGUI_FB_BYTES_PER_PIXEL;
        uint8_t *out = dst->pixels + (size_t)r0 * stride +
            (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
        for (int row = r0; row < r1; ++row, out += stride, in += source_stride)
            memcpy(out, in, bytes);
        return;
    }
    filter_axis_t columns[FILTER_COLUMNS];
    for (int left = c0; left < c1;) {
        int right = c1 - left > FILTER_COLUMNS ? left + FILTER_COLUMNS : c1;
        for (int col = left; col < right; ++col)
            columns[col - left] = filter_axis(src_rect.x, src_rect.w, rect.w,
                                               (int64_t)col - rect.x);
        for (int row = r0; row < r1; ++row) {
            filter_axis_t y = filter_axis(src_rect.y, src_rect.h, rect.h,
                                          (int64_t)row - rect.y);
            uint8_t *px = dst->pixels + (size_t)row * stride +
                          (size_t)left * RMGUI_FB_BYTES_PER_PIXEL;
            for (int col = left; col < right; ++col, px += RMGUI_FB_BYTES_PER_PIXEL) {
                uint32_t sample = filter_sample(src, &columns[col - left], &y);
                memcpy(px, &sample, sizeof sample);
            }
        }
        left = right;
    }
}

/* The largest mask corner radius, Q8 (cover_disc_spans' bound). */
#define MASK_MAX_RADIUS ((int64_t)1 << 24)

/* A rounded rect, Q8: the box [x0, x1) x [y0, y1) with corner radius r,
 * 0 <= r <= half the smaller side. */
typedef struct {
    int64_t x0, y0, x1, y1, r;
} mask_shape_t;

/* cover_disc_spans of the disc (cx, cy, r) at any Q8 centre: the disc is
 * rasterized about the pixel holding its centre and shifted back by whole
 * pixels, which moves no sample relative to it. */
static void mask_disc(cover_spans_t *s, int64_t cx, int64_t cy, int64_t r,
                      int64_t y, int64_t k0, int64_t k1)
{
    int64_t ox = floor_div(cx, COVER_Q8_ONE), oy = floor_div(cy, COVER_Q8_ONE);
    int64_t shift = ox * COVER_SUB;
    cover_disc_spans(s, cx - ox * COVER_Q8_ONE, cy - oy * COVER_Q8_ONE, r,
                     y - oy, k0 - shift, k1 - shift);
    for (int j = 0; j < COVER_SUB; ++j) {
        s->lo[j] += shift;
        s->hi[j] += shift;
    }
}

/* Pixel row y of `m` for sample columns [k0, k1): the hull of its middle
 * band and its four corner discs, found over the whole shape before the
 * clamp so the pixels a clip keeps are the unclipped shape's. */
static void mask_spans(const mask_shape_t *m, int64_t y, int64_t k0,
                       int64_t k1, cover_row_t *row)
{
    int64_t first = floor_div(m->x0, COVER_STEP);
    int64_t last = floor_div(m->x1, COVER_STEP);
    cover_box_spans(&row->in, m->x0, m->x1, m->y0 + m->r, m->y1 - m->r, y,
                    first, last);
    if (m->r > 0) {
        const int64_t cx[2] = {m->x0 + m->r, m->x1 - m->r};
        const int64_t cy[2] = {m->y0 + m->r, m->y1 - m->r};
        for (int i = 0; i < 4; ++i) {
            mask_disc(&row->out, cx[i & 1], cy[i >> 1], m->r, y, first, last);
            cover_spans_hull(&row->in, &row->out);
        }
    }
    cover_spans_clamp(&row->in, k0, k1);
    cover_spans_clear(&row->out);
}

/* The alpha of the filtered sample under `tint`, before any coverage. */
static unsigned tinted_alpha(uint32_t sample, rmgui_color_t tint)
{
    uint8_t s[4];
    memcpy(s, &sample, sizeof s);
    return divide_255((unsigned)s[3] * tint.a);
}

/* Blends the filtered sample under `tint` onto px at `alpha`; alpha 0 leaves
 * px untouched. */
static void tinted_blend(uint8_t *px, uint32_t sample, rmgui_color_t tint,
                         unsigned alpha)
{
    uint8_t s[4];
    memcpy(s, &sample, sizeof s);
    if (alpha == 0)
        return;
    blend_over(px, divide_255((unsigned)s[0] * tint.r),
               divide_255((unsigned)s[1] * tint.g),
               divide_255((unsigned)s[2] * tint.b), (uint8_t)alpha);
}

static void composite_unscaled(rmgui_fb_t *dst, const rmgui_fb_t *src,
    rmgui_rect_t source, rmgui_rect_t rect, int c0, int c1, int r0, int r1)
{
    for (int y = r0; y < r1; ++y) {
        const uint8_t *in = src->pixels +
            ((size_t)((int64_t)source.y + y - rect.y) * (size_t)src->width +
             (size_t)((int64_t)source.x + c0 - rect.x)) * RMGUI_FB_BYTES_PER_PIXEL;
        uint8_t *out = dst->pixels +
            ((size_t)y * (size_t)dst->width + (size_t)c0) * RMGUI_FB_BYTES_PER_PIXEL;
        for (int x = c0; x < c1; ++x, in += 4, out += 4) {
            if (in[3] == 255)
                memcpy(out, in, 4);
            else if (in[3] != 0)
                blend_over(out, in[0], in[1], in[2], in[3]);
        }
    }
}

void rmgui__fb_composite(rmgui_fb_t *dst, const rmgui_fb_t *src,
                         rmgui_rect_t src_rect, rmgui_rect_t rect,
                         rmgui_rect_t clip, rmgui_rect_t mask, int radius,
                         const rmgui_mask_t *shape_mask, rmgui_rect_t shape_rect,
                         int nearest, rmgui_color_t tint)
{
    int c0, c1, r0, r1;
    if (shape_mask != NULL && (shape_mask->coverage == NULL ||
        shape_mask->width <= 0 || shape_mask->height <= 0))
        return;
    if (tint.a == 0 || !filter_source_valid(dst, src, src_rect) ||
        !clip_overlap(rect.x, rect.w, clip.x, clip.w, dst->width, &c0, &c1) ||
        !clip_overlap(rect.y, rect.h, clip.y, clip.h, dst->height, &r0, &r1) ||
        !clip_overlap(c0, c1 - c0, mask.x, mask.w, dst->width, &c0, &c1) ||
        !clip_overlap(r0, r1 - r0, mask.y, mask.h, dst->height, &r0, &r1))
        return;
    if (shape_mask != NULL &&
        (!clip_overlap(c0, c1 - c0, shape_rect.x, shape_rect.w, dst->width, &c0, &c1) ||
         !clip_overlap(r0, r1 - r0, shape_rect.y, shape_rect.h, dst->height, &r0, &r1)))
        return;
    int unscaled = src_rect.w == rect.w && src_rect.h == rect.h;
    if (unscaled && radius <= 0 && shape_mask == NULL &&
        tint.r == 255 && tint.g == 255 && tint.b == 255 && tint.a == 255) {
        composite_unscaled(dst, src, src_rect, rect, c0, c1, r0, r1);
        return;
    }
    int64_t r = radius > 0 ? (int64_t)radius * COVER_Q8_ONE : 0;
    int64_t half = (int64_t)(mask.w < mask.h ? mask.w : mask.h) *
                   (COVER_Q8_ONE / 2);
    r = r < half ? r : half;
    r = r < MASK_MAX_RADIUS ? r : MASK_MAX_RADIUS;
    const mask_shape_t shape = {
        (int64_t)mask.x * COVER_Q8_ONE, (int64_t)mask.y * COVER_Q8_ONE,
        ((int64_t)mask.x + mask.w) * COVER_Q8_ONE,
        ((int64_t)mask.y + mask.h) * COVER_Q8_ONE, r};
    size_t stride = (size_t)dst->width * RMGUI_FB_BYTES_PER_PIXEL;
    filter_axis_t columns[FILTER_COLUMNS];
    int direct = nearest || unscaled;
    mask_axis_t first_mask_row = {0}, first_source_row = {0};
    if (shape_mask != NULL)
        first_mask_row = mask_axis_start(shape_mask->height, shape_rect.h,
                                         (int64_t)r0 - shape_rect.y);
    if (direct)
        first_source_row = mask_axis_start(src_rect.h, rect.h, (int64_t)r0 - rect.y);
    for (int left = c0; left < c1;) {
        int right = !direct && c1 - left > FILTER_COLUMNS ? left + FILTER_COLUMNS : c1;
        mask_axis_t first_mask_col = {0}, first_source_col = {0};
        if (shape_mask != NULL)
            first_mask_col = mask_axis_start(shape_mask->width, shape_rect.w,
                                             (int64_t)left - shape_rect.x);
        if (direct)
            first_source_col = mask_axis_start(src_rect.w, rect.w, (int64_t)left - rect.x);
        else
            for (int col = left; col < right; ++col)
                columns[col - left] = filter_axis(src_rect.x, src_rect.w, rect.w,
                                                   (int64_t)col - rect.x);
        mask_axis_t mask_rows = first_mask_row, source_rows = first_source_row;
        for (int row = r0; row < r1; ++row) {
            unsigned my = shape_mask != NULL ? mask_axis_next(&mask_rows) : 0;
            unsigned sy = direct ? mask_axis_next(&source_rows) : 0;
            cover_row_t cover;
            mask_spans(&shape, row, (int64_t)left * COVER_SUB,
                       (int64_t)right * COVER_SUB, &cover);
            if (!cover_row_prepare(&cover))
                continue;
            filter_axis_t y = {0};
            const uint8_t *source_row = NULL;
            if (direct)
                source_row = src->pixels +
                    (((size_t)sy + (size_t)src_rect.y) * (size_t)src->width +
                     (size_t)src_rect.x) * RMGUI_FB_BYTES_PER_PIXEL;
            else
                y = filter_axis(src_rect.y, src_rect.h, rect.h, (int64_t)row - rect.y);
            const uint8_t *mask_row = NULL;
            mask_axis_t mask_cols = first_mask_col, source_cols = first_source_col;
            if (shape_mask != NULL) {
                mask_row = shape_mask->coverage + (size_t)my * (size_t)shape_mask->width;
                mask_axis_skip(&mask_cols, (unsigned)(cover.first - left));
            }
            if (direct)
                mask_axis_skip(&source_cols, (unsigned)(cover.first - left));
            uint8_t *line = dst->pixels + (size_t)row * stride;
            for (int64_t col = cover.first; col < cover.end;) {
                int coverage;
                int64_t end = cover_run(&cover, col, &coverage);
                if (coverage == 0) {
                    if (mask_row != NULL)
                        mask_axis_skip(&mask_cols, (unsigned)(end - col));
                    if (direct)
                        mask_axis_skip(&source_cols, (unsigned)(end - col));
                    col = end;
                    continue;
                }
                for (; col < end; ++col) {
                    unsigned shaped = mask_row != NULL ? mask_row[mask_axis_next(&mask_cols)]
                                                       : 255;
                    unsigned sx = direct ? mask_axis_next(&source_cols) : 0;
                    uint32_t sample;
                    unsigned alpha;
                    if (shaped == 0)
                        continue;
                    if (direct)
                        memcpy(&sample, source_row + (size_t)sx * RMGUI_FB_BYTES_PER_PIXEL,
                               sizeof sample);
                    else
                        sample = filter_sample(src, &columns[col - left], &y);
                    alpha = (tinted_alpha(sample, tint) * (unsigned)coverage +
                             COVER_FULL / 2) / COVER_FULL;
                    if (shape_mask != NULL)
                        alpha = divide_255(alpha * shaped);
                    tinted_blend(line + (size_t)col * RMGUI_FB_BYTES_PER_PIXEL,
                                 sample, tint, alpha);
                }
            }
        }
        left = right;
    }
}

void rmgui_fb_blit_masked(rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t src_rect, rmgui_rect_t rect,
                          rmgui_rect_t clip, rmgui_rect_t mask, int radius,
                          rmgui_color_t tint)
{
    rmgui__fb_composite(dst, src, src_rect, rect, clip, mask, radius,
                        NULL, mask, 0, tint);
}

void rmgui_fb_blit_shaped(rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t src_rect, rmgui_rect_t rect,
                          rmgui_rect_t clip, const rmgui_mask_t *shape,
                          rmgui_color_t tint)
{
    if (shape == NULL)
        return;
    rmgui__fb_composite(dst, src, src_rect, rect, clip, rect, 0,
                        shape, rect, 0, tint);
}
