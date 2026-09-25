/* fb.c — framebuffer allocation, opaque fills and opaque blits (fb.h). */
#include "fb.h"

#include <stdlib.h>
#include <string.h>

#include "draw_math.h"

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

void rmgui_fb_blit(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src ||
        !clip_span(x, (int64_t)x + src->width, dst->width, &c0, &c1) ||
        !clip_span(y, (int64_t)y + src->height, dst->height, &r0, &r1))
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

void rmgui_fb_blit_scaled(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                          int k)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src || k <= 0 ||
        !clip_span(x, (int64_t)x + (int64_t)src->width * k, dst->width,
                   &c0, &c1) ||
        !clip_span(y, (int64_t)y + (int64_t)src->height * k, dst->height,
                   &r0, &r1))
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

void rmgui_fb_blit_stretch(rmgui_fb_t *dst, const rmgui_fb_t *src,
                           rmgui_rect_t rect)
{
    int c0, c1, r0, r1;
    if (dst == NULL || src == NULL || dst == src || rect.w <= 0 ||
        rect.h <= 0 || src->width <= 0 || src->height <= 0 ||
        !clip_span(rect.x, (int64_t)rect.x + rect.w, dst->width, &c0, &c1) ||
        !clip_span(rect.y, (int64_t)rect.y + rect.h, dst->height, &r0, &r1))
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
