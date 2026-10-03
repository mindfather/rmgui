/*
 * mask.h — 8-bit coverage masks: the one shape representation. A mask says,
 * per pixel, how much of an element lies there; the same bytes clip what an
 * element paints, decide where the pointer hits it and give embossing its
 * height field.
 *
 * A mask is stretched over a rect by nearest-pixel mapping: rect pixel
 * (x, y) reads mask pixel ((x - rect.x) * width / rect.w,
 * (y - rect.y) * height / rect.h). Integer-only, so every platform reads the
 * same byte.
 */
#ifndef RMGUI_MASK_H
#define RMGUI_MASK_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"

/* Coverage at or above this value is "inside" for hit-testing. */
#define RMGUI_MASK_HIT_MIN 128

/*
 * `height` rows of `width` coverage bytes, 0 (outside) to 255 (inside), rows
 * contiguous and unpadded. Like rmgui_fb_t, a mask is in exactly one of two
 * states:
 *   - empty: width == 0, height == 0, coverage == NULL (zero-initialized,
 *     and the result of rmgui_mask_free);
 *   - allocated: produced by rmgui_mask_alloc; width and height are positive
 *     and `coverage` is a library-owned block released only by
 *     rmgui_mask_free.
 * Callers read every field and may write coverage bytes; they never assign
 * the fields themselves. A mask a layout node points at must stay allocated
 * and unmodified for as long as any snapshot published from that node is
 * queried.
 */
typedef struct {
    int width;
    int height;
    uint8_t *coverage;
} rmgui_mask_t;

/*
 * Allocate a width x height mask into *out, every byte 0. *out must not hold
 * an allocated mask (it is overwritten, not released). Returns 0, or -1
 * leaving *out unchanged when out is NULL, width or height is not positive,
 * the byte size does not fit in size_t, or the allocation fails.
 */
int rmgui_mask_alloc(rmgui_mask_t *out, int width, int height);

/* Release the mask's block and leave it empty. NULL or empty: no-op. */
void rmgui_mask_free(rmgui_mask_t *mask);

/*
 * The coverage of the mask stretched over `rect` at point (x, y); 0 when
 * mask is NULL or empty, rect has a non-positive extent, or (x, y) is
 * outside rect.
 */
uint8_t rmgui_mask_sample(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y);

/* 1 when rmgui_mask_sample is at least RMGUI_MASK_HIT_MIN, else 0. */
int rmgui_mask_hit(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y);

#endif /* RMGUI_MASK_H */
