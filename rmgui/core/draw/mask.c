/* mask.c — owned coverage storage and deterministic shape generation. */
#include "mask.h"

#include <stdlib.h>
#include <string.h>

#include "draw_math.h"
#include "mask_sampler.h"

static int allocated(const rmgui_mask_t *mask)
{
    return mask && mask->coverage && mask->width > 0 && mask->height > 0;
}

int rmgui_mask_alloc(rmgui_mask_t *out, int width, int height)
{
    uint8_t *coverage;
    if (!out || width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / (size_t)height)
        return -1;
    coverage = calloc((size_t)width * (size_t)height, 1);
    if (!coverage)
        return -1;
    *out = (rmgui_mask_t){width, height, coverage};
    return 0;
}

void rmgui_mask_free(rmgui_mask_t *mask)
{
    if (!mask)
        return;
    free(mask->coverage);
    *mask = (rmgui_mask_t){0, 0, NULL};
}

void rmgui_mask_nine_free(rmgui_mask_nine_t *nine)
{
    int i;
    if (!nine)
        return;
    for (i = 0; i < 4; ++i) {
        rmgui_mask_free(&nine->corner[i]);
        rmgui_mask_free(&nine->edge[i]);
    }
    nine->left = nine->top = nine->right = nine->bottom = 0;
}

uint8_t rmgui_mask_sample(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y)
{
    int64_t dx = (int64_t)x - rect.x, dy = (int64_t)y - rect.y;
    size_t mx, my;
    if (!allocated(mask) || rect.w <= 0 || rect.h <= 0 ||
        dx < 0 || dy < 0 || dx >= rect.w || dy >= rect.h)
        return 0;
    mx = (size_t)(dx * mask->width / rect.w);
    my = (size_t)(dy * mask->height / rect.h);
    return mask->coverage[my * (size_t)mask->width + mx];
}

int rmgui_mask_hit(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y)
{
    return rmgui_mask_sample(mask, rect, x, y) >= RMGUI_MASK_HIT_MIN;
}

/* Squared axis distances on the exact 1/32 px sample grid. */
static void axis_distances(int pixel, int extent, int radius, int ellipse, int64_t out[16])
{
    int sample;
    int64_t centre = (int64_t)extent * 16;
    int64_t r = (int64_t)radius * 32, far = (int64_t)extent * 32 - r;
    for (sample = 0; sample < 16; ++sample) {
        int64_t position = (int64_t)pixel * 32 + 2 * sample + 1;
        int64_t distance;
        if (ellipse) {
            distance = position - centre;
            if (distance < 0) distance = -distance;
            distance = (distance * 65536 + centre / 2) / centre;
        } else {
            distance = position < r ? r - position : position > far ? position - far : 0;
        }
        out[sample] = distance * distance;
    }
}

static void generate(rmgui_mask_t *mask, int radius, int ellipse)
{
    int x, y, sx, sy;
    int64_t dx[16], dy[16];
    int64_t limit = ellipse ? INT64_C(4294967296) : (int64_t)radius * radius * 1024;
    /* Both shapes are symmetric about each axis, including odd extents. */
    for (y = 0; y < mask->height / 2 + mask->height % 2; ++y) {
        axis_distances(y, mask->height, radius, ellipse, dy);
        for (x = 0; x < mask->width / 2 + mask->width % 2; ++x) {
            unsigned count = 0;
            uint8_t coverage;
            size_t left = (size_t)x, right = (size_t)(mask->width - 1 - x);
            size_t top = (size_t)y * (size_t)mask->width;
            size_t bottom = (size_t)(mask->height - 1 - y) * (size_t)mask->width;
            axis_distances(x, mask->width, radius, ellipse, dx);
            for (sy = 0; sy < 16; ++sy)
                for (sx = 0; sx < 16; ++sx)
                    count += dx[sx] + dy[sy] < limit;
            coverage = (uint8_t)((count * 255 + 128) / 256);
            mask->coverage[top + left] = mask->coverage[top + right] = coverage;
            mask->coverage[bottom + left] = mask->coverage[bottom + right] = coverage;
        }
    }
}

int rmgui_mask_rounded_rect(rmgui_mask_t *mask, int radius)
{
    if (!allocated(mask))
        return -1;
    if (radius < 0) radius = 0;
    if (radius > 64) radius = 64;
    if (radius > mask->width / 2) radius = mask->width / 2;
    if (radius > mask->height / 2) radius = mask->height / 2;
    if (!radius)
        memset(mask->coverage, 255, (size_t)mask->width * (size_t)mask->height);
    else
        generate(mask, radius, 0);
    return 0;
}

int rmgui_mask_ellipse(rmgui_mask_t *mask)
{
    if (!allocated(mask))
        return -1;
    generate(mask, 0, 1);
    return 0;
}

int rmgui_mask_polygon(rmgui_mask_t *mask, const rmgui_draw_point_t *points, int count)
{
    rmgui_fb_t fb = {0, 0, NULL};
    int result;
    if (!allocated(mask) || !points || count < 0)
        return -1;
    if (count < 3) {
        memset(mask->coverage, 0, (size_t)mask->width * (size_t)mask->height);
        return 0;
    }
    if (rmgui_fb_alloc(&fb, mask->width, mask->height) != 0)
        return -1;
    rmgui_draw_aa_polygon(&fb, (rmgui_rect_t){0, 0, fb.width, fb.height}, points, count,
                          (rmgui_color_t){255, 255, 255, 255}, RMGUI_DRAW_MODE_OVER);
    result = rmgui_mask_from_alpha(mask, &fb);
    rmgui_fb_free(&fb);
    return result;
}

int rmgui_mask_from_alpha(rmgui_mask_t *mask, const rmgui_fb_t *src)
{
    int x, y;
    if (!allocated(mask) || !src || !src->pixels || src->width <= 0 || src->height <= 0)
        return -1;
    for (y = 0; y < mask->height; ++y) {
        size_t row = (size_t)((int64_t)y * src->height / mask->height) * (size_t)src->width;
        for (x = 0; x < mask->width; ++x) {
            size_t column = (size_t)((int64_t)x * src->width / mask->width);
            mask->coverage[(size_t)y * (size_t)mask->width + (size_t)x] =
                src->pixels[(row + column) * RMGUI_FB_BYTES_PER_PIXEL + 3];
        }
    }
    return 0;
}

void rmgui_mask_fill(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                     const rmgui_mask_t *shape, rmgui_color_t color)
{
    int64_t left = rect.x > clip.x ? rect.x : clip.x;
    int64_t top = rect.y > clip.y ? rect.y : clip.y;
    int64_t right_rect = (int64_t)rect.x + rect.w, right_clip = (int64_t)clip.x + clip.w;
    int64_t bottom_rect = (int64_t)rect.y + rect.h, bottom_clip = (int64_t)clip.y + clip.h;
    int c0, c1, r0, r1;
    if (!fb || !fb->pixels || !allocated(shape) || color.a == 0 || rect.w <= 0 || rect.h <= 0 ||
        clip.w <= 0 || clip.h <= 0 ||
        !clip_span(left, right_rect < right_clip ? right_rect : right_clip, fb->width, &c0, &c1) ||
        !clip_span(top, bottom_rect < bottom_clip ? bottom_rect : bottom_clip, fb->height, &r0,
                   &r1))
        return;
    mask_axis_t first_mask_col = mask_axis_start(shape->width, rect.w, (int64_t)c0 - rect.x);
    mask_axis_t mask_rows = mask_axis_start(shape->height, rect.h, (int64_t)r0 - rect.y);
    for (int y = r0; y < r1; ++y) {
        const uint8_t *mask_row = shape->coverage +
            (size_t)mask_axis_next(&mask_rows) * (size_t)shape->width;
        mask_axis_t mask_cols = first_mask_col;
        uint8_t *px = fb->pixels +
                      ((size_t)y * (size_t)fb->width + (size_t)c0) * RMGUI_FB_BYTES_PER_PIXEL;
        for (int x = c0; x < c1; ++x, px += RMGUI_FB_BYTES_PER_PIXEL) {
            unsigned alpha = divide_255((unsigned)color.a * mask_row[mask_axis_next(&mask_cols)]);
            if (alpha != 0)
                blend_over(px, color.r, color.g, color.b, (uint8_t)alpha);
        }
    }
}
