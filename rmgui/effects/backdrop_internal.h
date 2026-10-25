#ifndef RMGUI_BACKDROP_INTERNAL_H
#define RMGUI_BACKDROP_INTERNAL_H

#include "backdrop.h"

/* Preserve rect-relative tile and mask sampling while restricting writes to
 * clip intersect framebuffer. Identical no-op/blend rules to backdrop.h. */
void rmgui__backdrop_tile_clipped(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_fb_t *, int, int, rmgui_draw_mode_t);
void rmgui__backdrop_tile_shaped_clipped(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_fb_t *, int, int, const rmgui_mask_t *, rmgui_draw_mode_t);

#endif
