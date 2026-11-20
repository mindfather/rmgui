#ifndef RMGUI_FB_H
#define RMGUI_FB_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"

typedef struct rmgui_mask rmgui_mask_t;

#define RMGUI_FB_BYTES_PER_PIXEL 4

/**
 * Software RGBA8 framebuffer. Rows are contiguous and unpadded; each pixel
 * is four bytes in R, G, B, A order, not a packed integer.
 *
 * - Empty: zero width and height, `pixels == NULL`. Zero-initialized and
 *   freed framebuffers are empty; drawing and blitting paint nothing.
 * - Allocated: positive dimensions and a library-owned pixel block from
 *   rmgui_fb_alloc() or rmgui_fb_resize(). Callers may write pixel bytes but
 *   must not assign the fields. Release it with rmgui_fb_free().
 * - Borrowed source: the host sets positive dimensions and points `pixels`
 *   to tightly packed RGBA8 rows, repacking padded rows first. The header
 *   and bytes must stay alive and immutable for every const-source use.
 *   Never pass it to free, resize, or destination/drawing APIs.
 */
typedef struct {
    int width;
    int height;
    uint8_t *pixels;
} rmgui_fb_t;

int rmgui_fb_alloc(rmgui_fb_t *out, int width, int height);

int rmgui_fb_resize(rmgui_fb_t *fb, int width, int height);

void rmgui_fb_free(rmgui_fb_t *fb);

void rmgui_fb_clear(rmgui_fb_t *fb, rmgui_color_t color);

void rmgui_fb_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color);

void rmgui_fb_blit(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y);

void rmgui_fb_blit_scaled(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                          int k);

void rmgui_fb_blit_stretch(rmgui_fb_t *dst, const rmgui_fb_t *src,
                           rmgui_rect_t rect);

void rmgui_fb_blit_filtered(rmgui_fb_t *dst, const rmgui_fb_t *src,
                            rmgui_rect_t src_rect, rmgui_rect_t rect,
                            rmgui_rect_t clip);

void rmgui_fb_blit_masked(rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t src_rect, rmgui_rect_t rect,
                          rmgui_rect_t clip, rmgui_rect_t mask, int radius,
                          rmgui_color_t tint);

void rmgui_fb_blit_shaped(rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t src_rect, rmgui_rect_t rect,
                          rmgui_rect_t clip, const rmgui_mask_t *shape,
                          rmgui_color_t tint);

#endif /* RMGUI_FB_H */
