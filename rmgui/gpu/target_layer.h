#ifndef RMGUI_TARGET_LAYER_H
#define RMGUI_TARGET_LAYER_H

#include "draw_target.h"

/* Composite the child's premultiplied region {0,0,rect.w,rect.h} into parent
 * using layer.h geometry, clipping, sampling and opacity. Targets must have
 * the same kind. CPU uses an unallocated layer: a visible shadow is invalid.
 * RECORD refuses visible shadows/glows, invalid geometry/transforms, failed
 * or consumed children, cycles and nesting beyond submit's 32-stream limit.
 * An open child is sealed. On success its stream and all storage/resources
 * must remain immutable and alive until parent submit/discard, which releases
 * the child recursively. A failed append does not acquire the child, but may
 * have sealed it; its caller must discard it. No allocation. Return 0 on
 * success, -1 on failure; RECORD latches the first named failure on parent.
 */
int rmgui_layer_composite_to(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow);

#endif
