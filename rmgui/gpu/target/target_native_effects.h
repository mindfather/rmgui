#ifndef RMGUI_TARGET_NATIVE_EFFECTS_H
#define RMGUI_TARGET_NATIVE_EFFECTS_H

#include "draw_target.h"

typedef struct {
    enum { RMGUI_COMPOSITE_IMAGE, RMGUI_COMPOSITE_SUBSTREAM } kind;
    union { const rmgui_fb_t *image; rmgui_target_t *stream; } value;
} rmgui_composite_source_t;

typedef struct {
    rmgui_rect_t source_rect, rect, clip, mask, shape_rect;
    float sigma;
    int radius;
    const rmgui_mask_t *shape;
    rmgui_color_t tint;
} rmgui_blur_desc_t;

typedef struct {
    rmgui_rect_t mask, shape_rect;
    int radius;
    uint32_t shape_resource;
    float sigma;
    uint32_t support;
} rmgui_target_blur_args_t;

size_t rmgui_blur_scratch_size(int width, int height, float sigma);

int rmgui_image_blur_to(rmgui_target_t *target,
    const rmgui_composite_source_t *source, const rmgui_blur_desc_t *desc,
    void *scratch, size_t scratch_capacity);

int rmgui_backdrop_blur_to(rmgui_target_t *target,
    const rmgui_blur_desc_t *desc, void *scratch, size_t scratch_capacity);

#endif
