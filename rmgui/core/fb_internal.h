/* fb_internal.h — image compositing with independent artwork and cut-outs. */
#ifndef RMGUI_FB_INTERNAL_H
#define RMGUI_FB_INTERNAL_H

#include "fb.h"

/* Verbatim RGBA copies with fb.h sampling; clip does not rebase the map.
 * Source and destination storage must be disjoint. No allocation. */
void rmgui__fb_blit_clip(rmgui_fb_t *, const rmgui_fb_t *, int, int,
                          rmgui_rect_t);
void rmgui__fb_blit_scaled_clip(rmgui_fb_t *, const rmgui_fb_t *, int, int, int,
                                 rmgui_rect_t);
void rmgui__fb_blit_stretch_clip(rmgui_fb_t *, const rmgui_fb_t *,
                                  rmgui_rect_t, rmgui_rect_t);

/* Composite src_rect into rect, inside clip and the rounded `mask` (radius
 * in px, same coverage as rmgui_fb_blit_masked). Optional shape is mapped
 * over shape_rect and multiplies alpha after rounded coverage. Nonzero
 * nearest uses floor(i * src_extent / rect_extent) sampling, otherwise the
 * sampling of rmgui_fb_blit_filtered. Tint and refusals follow the public
 * masked blit; an empty non-NULL shape paints nothing. No allocation. */
void rmgui__fb_composite(rmgui_fb_t *dst, const rmgui_fb_t *src,
                         rmgui_rect_t src_rect, rmgui_rect_t rect,
                         rmgui_rect_t clip, rmgui_rect_t mask, int radius,
                         const rmgui_mask_t *shape, rmgui_rect_t shape_rect,
                         int nearest, rmgui_color_t tint);

#endif
