#ifndef RMGUI_TARGET_COMPOSITE_H
#define RMGUI_TARGET_COMPOSITE_H

#include "draw_target.h"

typedef struct {
    rmgui_rect_t mask, shape_rect;
    int radius, nearest;
    uint32_t shape_resource;
} rmgui_target_composite_args_t;

void rmgui_fb_composite_to(rmgui_target_t *target, const rmgui_fb_t *source,
    rmgui_rect_t source_rect, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t rounded_mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint);

int rmgui_fb_composite_stream_to(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t source_rect, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t rounded_mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint);

#endif
