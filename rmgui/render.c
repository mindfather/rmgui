/* render.c — software blitter implementation. See render.h for the contract. */
#include "render.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

void uk_damage_reset(uk_damage_t *damage)
{
    if (damage != NULL) {
        damage->count = 0;
        damage->full = 0;
    }
}

void uk_damage_set_full(uk_damage_t *damage)
{
    if (damage != NULL) {
        damage->count = 0;
        damage->full = 1;
    }
}

static int damage_clip(uk_damage_rect_t *rect, int target_w, int target_h)
{
    long long x0, y0, x1, y1;
    if (target_w <= 0 || target_h <= 0 || rect->w <= 0 || rect->h <= 0)
        return 0;
    x0 = rect->x;
    y0 = rect->y;
    x1 = x0 + (long long)rect->w;
    y1 = y0 + (long long)rect->h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > target_w) x1 = target_w;
    if (y1 > target_h) y1 = target_h;
    if (x0 >= x1 || y0 >= y1)
        return 0;
    rect->x = (int)x0;
    rect->y = (int)y0;
    rect->w = (int)(x1 - x0);
    rect->h = (int)(y1 - y0);
    return 1;
}

static int damage_touches(uk_damage_rect_t a, uk_damage_rect_t b)
{
    long long ar = (long long)a.x + a.w;
    long long ab = (long long)a.y + a.h;
    long long br = (long long)b.x + b.w;
    long long bb = (long long)b.y + b.h;
    return (long long)a.x <= br && (long long)b.x <= ar &&
           (long long)a.y <= bb && (long long)b.y <= ab;
}

static uk_damage_rect_t damage_bounds(uk_damage_rect_t a, uk_damage_rect_t b)
{
    long long ar = (long long)a.x + a.w;
    long long ab = (long long)a.y + a.h;
    long long br = (long long)b.x + b.w;
    long long bb = (long long)b.y + b.h;
    int x0 = a.x < b.x ? a.x : b.x;
    int y0 = a.y < b.y ? a.y : b.y;
    long long x1 = ar > br ? ar : br;
    long long y1 = ab > bb ? ab : bb;
    uk_damage_rect_t result = {x0, y0, (int)(x1 - x0), (int)(y1 - y0)};
    return result;
}

static int damage_half_target(const uk_damage_t *damage,
                              int target_w, int target_h)
{
    unsigned long long target =
        (unsigned long long)(unsigned)target_w * (unsigned)target_h;
    unsigned long long limit = target / 2u + (target & 1u);
    unsigned long long area = 0;
    unsigned i;
    for (i = 0; i < damage->count; ++i) {
        unsigned long long next =
            (unsigned long long)(unsigned)damage->rects[i].w *
            (unsigned)damage->rects[i].h;
        if (next >= limit || area >= limit - next)
            return 1;
        area += next;
    }
    return 0;
}

void uk_damage_add(uk_damage_t *damage, int target_w, int target_h,
                   uk_damage_rect_t rect)
{
    unsigned i;
    if (damage == NULL || damage->full)
        return;
    if (damage->count > UK_DAMAGE_RECT_CAP) {
        uk_damage_set_full(damage);
        return;
    }
    if (target_w <= 0 || target_h <= 0) {
        uk_damage_set_full(damage);
        return;
    }
    if (!damage_clip(&rect, target_w, target_h))
        return;
    for (i = 0; i < damage->count; ++i) {
        if (!damage_touches(damage->rects[i], rect))
            continue;
        damage->rects[i] = damage_bounds(damage->rects[i], rect);
        /*
         * A merge can bridge entries that were previously disjoint. Restart
         * after every fold; each fold removes one entry, so at most 31 folds
         * can occur.
         */
        for (;;) {
            unsigned j;
            int folded = 0;
            for (j = 0; j < damage->count; ++j) {
                if (j == i ||
                    !damage_touches(damage->rects[i], damage->rects[j]))
                    continue;
                damage->rects[i] =
                    damage_bounds(damage->rects[i], damage->rects[j]);
                damage->rects[j] = damage->rects[damage->count - 1u];
                damage->count--;
                if (i == damage->count)
                    i = j;
                folded = 1;
                break;
            }
            if (!folded)
                break;
        }
        if (damage_half_target(damage, target_w, target_h))
            uk_damage_set_full(damage);
        return;
    }
    if (damage->count == UK_DAMAGE_RECT_CAP) {
        uk_damage_set_full(damage);
        return;
    }
    damage->rects[damage->count++] = rect;
    if (damage_half_target(damage, target_w, target_h))
        uk_damage_set_full(damage);
}

void uk_damage_union(uk_damage_t *damage, int target_w, int target_h,
                     const uk_damage_t *addition)
{
    unsigned i;
    if (damage == NULL || addition == NULL || damage->full ||
        damage == addition)
        return;
    if (addition->full || addition->count > UK_DAMAGE_RECT_CAP) {
        uk_damage_set_full(damage);
        return;
    }
    for (i = 0; i < addition->count && !damage->full; ++i)
        uk_damage_add(damage, target_w, target_h, addition->rects[i]);
}

int fb_alloc(Framebuffer *out, int width, int height)
{
    return fb_alloc_scaled(out, width, height, RENDER_SCALE);
}

int fb_alloc_scaled(Framebuffer *out, int width, int height, int scale)
{
    if (out == NULL || width <= 0 || height <= 0 || scale <= 0 ||
        width > INT_MAX / scale || height > INT_MAX / scale) {
        return -1;
    }

    width *= scale;
    height *= scale;
    size_t pixel_count = (size_t)width * (size_t)height;
    if (pixel_count / (size_t)width != (size_t)height) {
        return -1;
    }
    size_t bytes = pixel_count * (size_t)FB_BYTES_PER_PIXEL;
    if (bytes / (size_t)FB_BYTES_PER_PIXEL != pixel_count) {
        return -1;
    }

    uint8_t *buffer = calloc(bytes, 1);
    if (buffer == NULL) {
        return -1;
    }

    out->width = width;
    out->height = height;
    out->pixels = buffer;
    out->scale = scale;
    return 0;
}

void fb_free(Framebuffer *fb)
{
    if (fb == NULL) {
        return;
    }
    free(fb->pixels);
    fb->pixels = NULL;
    fb->width = 0;
    fb->height = 0;
    fb->scale = 0;
}

void fb_clear(Framebuffer *fb, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    fill_rect(fb, 0, 0, FB_LOGICAL_W(fb), FB_LOGICAL_H(fb), r, g, b, a);
}

void fill_rect(Framebuffer *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (w <= 0 || h <= 0) {
        return; /* nothing to paint */
    }

    int scale = FB_SCALE(fb);
    long long x0 = (long long)x * scale;
    long long y0 = (long long)y * scale;
    long long x1 = x0 + (long long)w * scale;
    long long y1 = y0 + (long long)h * scale;
    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x1 > fb->width) {
        x1 = fb->width;
    }
    if (y1 > fb->height) {
        y1 = fb->height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return; /* fully clipped away */
    }

    /* Pack by copying the RGBA bytes, not by assuming host endianness.
     * Fixed-size memcpy also permits unaligned byte-backed framebuffers and
     * avoids writing through an incompatible uint32_t alias. */
    const uint8_t rgba[FB_BYTES_PER_PIXEL] = {r, g, b, a};
    uint32_t packed;
    memcpy(&packed, rgba, sizeof packed);
    size_t stride = (size_t)fb->width * FB_BYTES_PER_PIXEL;
    for (int row = (int)y0; row < (int)y1; ++row) {
        uint8_t *pixel = fb->pixels + (size_t)row * stride +
                         (size_t)x0 * FB_BYTES_PER_PIXEL;
        for (int col = (int)x0; col < (int)x1; ++col) {
            memcpy(pixel, &packed, sizeof packed);
            pixel += FB_BYTES_PER_PIXEL;
        }
    }
}

void fb_blit(Framebuffer *dst, const Framebuffer *src, int x, int y)
{
    int dst_scale = FB_SCALE(dst);
    long long dx = (long long)x * dst_scale;
    long long dy = (long long)y * dst_scale;

    long long x0 = dx < 0 ? 0 : dx;
    long long y0 = dy < 0 ? 0 : dy;
    long long x1 = dx + (long long)src->width;  /* exclusive right edge */
    long long y1 = dy + (long long)src->height; /* exclusive bottom edge */
    if (x1 > dst->width) {
        x1 = dst->width;
    }
    if (y1 > dst->height) {
        y1 = dst->height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return; /* fully clipped away */
    }

    if (FB_SCALE(src) == dst_scale) {
        size_t bpp = (size_t)FB_BYTES_PER_PIXEL;
        size_t span = (size_t)(x1 - x0) * bpp;
        size_t src_x0 = (size_t)(x0 - dx);
        for (long long row = y0; row < y1; ++row) {
            size_t src_off =
                ((size_t)(row - dy) * (size_t)src->width + src_x0) * bpp;
            size_t dst_off =
                ((size_t)row * (size_t)dst->width + (size_t)x0) * bpp;
            memcpy(&dst->pixels[dst_off], &src->pixels[src_off], span);
        }
        return;
    }
    fb_blit_stretch(dst, src, x, y, FB_LOGICAL_W(src), FB_LOGICAL_H(src));
}

void fb_blit_scaled(Framebuffer *dst, const Framebuffer *src, int x, int y,
                    int k)
{
    if (k <= 0) {
        return; /* nothing to paint */
    }

    int dst_scale = FB_SCALE(dst);
    int src_scale = FB_SCALE(src);
    long long dx = (long long)x * dst_scale;
    long long dy = (long long)y * dst_scale;

    long long x0 = dx < 0 ? 0 : dx;
    long long y0 = dy < 0 ? 0 : dy;
    long long x1 = dx + (long long)FB_LOGICAL_W(src) * k * dst_scale;
    long long y1 = dy + (long long)FB_LOGICAL_H(src) * k * dst_scale;
    if (x1 > dst->width) {
        x1 = dst->width;
    }
    if (y1 > dst->height) {
        y1 = dst->height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return; /* fully clipped away */
    }

    size_t bpp = (size_t)FB_BYTES_PER_PIXEL;
    long long denominator = (long long)k * dst_scale;
    for (long long row = y0; row < y1; ++row) {
        size_t src_y = (size_t)(((row - dy) * src_scale) / denominator);
        size_t dst_off = ((size_t)row * (size_t)dst->width + (size_t)x0) * bpp;
        for (long long col = x0; col < x1; ++col) {
            size_t src_x =
                (size_t)(((col - dx) * src_scale) / denominator);
            size_t src_off =
                (src_y * (size_t)src->width + src_x) * bpp;
            memcpy(&dst->pixels[dst_off], &src->pixels[src_off], bpp);
            dst_off += bpp;
        }
    }
}

/* fb_blit_stretch -- see render.h. Point-sampled (nearest-neighbor) in
 * DEVICE space: each axis step is truncated once ((src_dim << 16) /
 * dst_dim_dev) and then accumulated by addition, so every coordinate is
 * a deterministic function of the integers alone. Truncating the step
 * can only UNDERshoot the source extent (the accumulated span stays <=
 * the source size), so every tap index lands inside [0, src_dim - 1]
 * with no clamping at all. Coordinates never go negative (edge-anchored
 * map, clipped offsets are >= 0), so every shift below operates on
 * non-negative values. */
void fb_blit_stretch(Framebuffer *dst, const Framebuffer *src, int x, int y,
                     int w, int h)
{
    if (dst == NULL || src == NULL || dst->pixels == NULL ||
        src->pixels == NULL || w <= 0 || h <= 0) {
        return; /* nothing to paint */
    }

    int dst_scale = FB_SCALE(dst);
    long long dx = (long long)x * dst_scale;
    long long dy = (long long)y * dst_scale;
    long long dw = (long long)w * dst_scale;
    long long dh = (long long)h * dst_scale;

    long long x0 = dx < 0 ? 0 : dx;
    long long y0 = dy < 0 ? 0 : dy;
    long long x1 = dx + dw;
    long long y1 = dy + dh;
    if (x1 > dst->width) {
        x1 = dst->width;
    }
    if (y1 > dst->height) {
        y1 = dst->height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return; /* fully clipped away */
    }

    const long long sw = src->width;
    const long long sh = src->height;
    const long long xstep = (sw << 16) / dw;
    const long long ystep = (sh << 16) / dh;
    const size_t bpp = (size_t)FB_BYTES_PER_PIXEL;
    long long ys = (y0 - dy) * ystep;

    for (long long row = y0; row < y1; ++row, ys += ystep) {
        const uint8_t *srow = src->pixels
                              + (size_t)(ys >> 16) * (size_t)sw * bpp;
        uint8_t *out = dst->pixels
                       + ((size_t)row * (size_t)dst->width + (size_t)x0)
                         * bpp;
        long long xs = (x0 - dx) * xstep;

        for (long long col = x0; col < x1; ++col, xs += xstep, out += bpp) {
            const uint8_t *p = srow + (size_t)(xs >> 16) * bpp;
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            out[3] = p[3];
        }
    }
}
