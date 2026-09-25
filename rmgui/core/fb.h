/*
 * fb.h — software RGBA8 framebuffer: allocation, opaque fills and opaque
 * surface-to-surface copies.
 *
 * Every function here is integer-only and writes bytes in R, G, B, A order,
 * so the same inputs produce the same bytes on every platform. Coordinates
 * and extents are framebuffer pixels and may be arbitrary ints: whatever
 * falls outside the destination is dropped, never asserted. Rects and
 * colors pass by value (geom.h). A NULL framebuffer argument, or a blit
 * whose dst and src are the same framebuffer, is refused: nothing is
 * written.
 */
#ifndef RMGUI_FB_H
#define RMGUI_FB_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"

/* Bytes per pixel: R, G, B, A. */
#define RMGUI_FB_BYTES_PER_PIXEL 4

/*
 * A software RGBA8 framebuffer: `height` rows of `width` pixels, rows
 * contiguous and unpadded, each pixel RMGUI_FB_BYTES_PER_PIXEL bytes R, G,
 * B, A (byte order, not a packed integer).
 *
 * A framebuffer is in exactly one of two states:
 *   - empty: width == 0, height == 0, pixels == NULL. A zero-initialized
 *     struct and the result of rmgui_fb_free. Every drawing and blit
 *     function accepts an empty framebuffer and paints nothing into it.
 *   - allocated: produced by rmgui_fb_alloc or rmgui_fb_resize; width and
 *     height are positive and `pixels` is a library-owned block released
 *     only by rmgui_fb_free.
 * Callers read every field and may write pixel bytes; they never assign the
 * fields themselves.
 */
typedef struct {
    int width;
    int height;
    uint8_t *pixels;
} rmgui_fb_t;

/*
 * Allocate a width x height framebuffer into *out, every pixel transparent
 * black (all bytes 0).
 *
 * *out must not hold an allocated framebuffer: it is overwritten, not
 * released (use rmgui_fb_resize to change the size of an allocated one).
 * Returns 0 on success. Returns -1, leaving *out unchanged, when out is
 * NULL, width or height is not positive, the byte size does not fit in
 * size_t, or the allocation fails.
 */
int rmgui_fb_alloc(rmgui_fb_t *out, int width, int height);

/*
 * Give fb the dimensions width x height, every pixel transparent black.
 * fb may be empty or allocated.
 *
 * Returns 0 on success. Returns -1, leaving fb unchanged (dimensions and
 * pixel contents intact), when fb is NULL, width or height is not
 * positive, the byte size does not fit in size_t, or the allocation fails.
 */
int rmgui_fb_resize(rmgui_fb_t *fb, int width, int height);

/*
 * Release fb's pixel block and leave fb empty. fb may be NULL or empty
 * (no-op).
 */
void rmgui_fb_free(rmgui_fb_t *fb);

/* Set every pixel of fb to `color`, written verbatim (no blending). */
void rmgui_fb_clear(rmgui_fb_t *fb, rmgui_color_t color);

/*
 * Set every pixel of `rect`, clipped to fb, to `color`, written verbatim
 * (no blending; draw.h's rmgui_draw_fill_rect blends). Non-positive w or h
 * paints nothing.
 */
void rmgui_fb_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color);

/*
 * Copy all of src into dst with src's top-left pixel at (x, y), clipped to
 * dst. All four channels are copied verbatim (an opaque copy, not a blend).
 */
void rmgui_fb_blit(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y);

/*
 * Copy all of src into dst magnified k times with src's top-left pixel at
 * (x, y), clipped to dst: dst pixel (x + i, y + j) for 0 <= i < k *
 * src->width, 0 <= j < k * src->height receives src pixel (i / k, j / k),
 * all four channels verbatim. Clipping never shifts the sampling. k <= 0
 * paints nothing.
 */
void rmgui_fb_blit_scaled(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                          int k);

/*
 * Resample all of src into `rect` of dst, clipped to dst, by
 * nearest-neighbour point sampling with corners anchored: rect column i
 * samples src column round(i * (src->width - 1) / (rect.w - 1)) (column 0
 * when rect.w == 1), rows likewise, rounding halves up. The rect's corner
 * pixels therefore reproduce src's corner pixels exactly, at any factor
 * up or down. All four channels are copied verbatim. Clipping never shifts
 * the sampling. Non-positive w or h, or an empty src, paints nothing.
 */
void rmgui_fb_blit_stretch(rmgui_fb_t *dst, const rmgui_fb_t *src,
                           rmgui_rect_t rect);

#endif /* RMGUI_FB_H */
