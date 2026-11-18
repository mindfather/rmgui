#ifndef RMGUI_TARGET_LAYER_H
#define RMGUI_TARGET_LAYER_H

#include "draw_target.h"

int rmgui_layer_composite_to(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow);

int rmgui_layer_composite_cached_to(rmgui_layer_t *layer,
    rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow);

void rmgui_draw_frame_shadow_to(rmgui_target_t *, rmgui_rect_t rect,
    rmgui_rect_t clip, int radius, int blur, rmgui_color_t color);

#endif
