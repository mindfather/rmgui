#ifndef RMGUI_BACKDROP_INTERNAL_H
#define RMGUI_BACKDROP_INTERNAL_H

#include "backdrop.h"

/* Preserve rect-relative tile and mask sampling while restricting writes to
 * clip intersect framebuffer. Identical no-op/blend rules to backdrop.h. */
void rmgui__backdrop_tile_clipped(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_fb_t *, int, int, rmgui_draw_mode_t);
void rmgui__backdrop_tile_shaped_clipped(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_fb_t *, int, int, const rmgui_mask_t *, rmgui_draw_mode_t);

/* One piece of a nine-slice shape laid over a rect: where it lies, its mask
 * (NULL: whole), and the tile offsets that keep the tile where the whole
 * rect's offsets put it. */
typedef struct {
    rmgui_rect_t rect;
    const rmgui_mask_t *shape;
    int offset_x, offset_y;
} rmgui__backdrop_piece_t;

/* The non-empty pieces of `shape` over `rect`, the centre first; 0 when the
 * rect cannot hold the bands or shape or tile is NULL or empty. */
int rmgui__backdrop_nine_pieces(rmgui_rect_t rect, const rmgui_mask_nine_t *shape,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    rmgui__backdrop_piece_t out[9]);

#endif
