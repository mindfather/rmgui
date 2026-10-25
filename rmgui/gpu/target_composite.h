#ifndef RMGUI_TARGET_COMPOSITE_H
#define RMGUI_TARGET_COMPOSITE_H

#include "draw_target.h"

/* RMGUI_CMD_COMPOSITE uses blit.src/tint, rect/clip and source resource.
 * blit.extra points to this payload. Rounded coverage is applied before
 * optional shape coverage. Nearest uses floor(i*S/D); otherwise filtering
 * is exactly fb.h's alpha-weighted bilinear/area sampling. shape_resource
 * UINT32_MAX means no shape. Shape maps independently over shape_rect.
 */
typedef struct {
    rmgui_rect_t mask, shape_rect;
    int radius, nearest;
    uint32_t shape_resource;
} rmgui_target_composite_args_t;

/* Explicit destination counterpart of fb_internal.h's combined composite.
 * All coordinates/sampling/tint/no-op rules are unchanged. Sources and the
 * optional shape are pinned until submit/discard. Recording never allocates.
 */
void rmgui_fb_composite_to(rmgui_target_t *target, const rmgui_fb_t *source,
    rmgui_rect_t source_rect, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t rounded_mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint);

#endif
