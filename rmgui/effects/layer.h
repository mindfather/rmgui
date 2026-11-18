#ifndef RMGUI_LAYER_H
#define RMGUI_LAYER_H

#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "motion.h"
#include "rounded.h"

typedef enum {
    RMGUI_LAYER_FILTER_NEAREST,
    RMGUI_LAYER_FILTER_BILINEAR
} rmgui_layer_filter_t;

typedef struct {
    int32_t offset_x_q16, offset_y_q16;
    int32_t scale_x_q16, scale_y_q16;
    int32_t rotation_turns_q16;
    int32_t pivot_x_q16, pivot_y_q16;
    uint8_t opacity;
    rmgui_layer_filter_t filter;
} rmgui_layer_transform_t;

#define RMGUI_LAYER_IDENTITY \
    {0, 0, RMGUI_MOTION_ONE, RMGUI_MOTION_ONE, 0, 0, 0, 255, RMGUI_LAYER_FILTER_BILINEAR}

typedef struct {
    int offset_x, offset_y;
    rmgui_corner_radii_t radii;
    int blur_px;
    rmgui_color_t color;
    rmgui_draw_mode_t mode;
} rmgui_layer_shadow_t;

typedef struct {
    rmgui_fb_t surface;
    rmgui_fb_t mask;
    rmgui_fb_t *dst;
    rmgui_rect_t rect, clip;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
    int mask_w, mask_h, mask_blur;
    rmgui_corner_radii_t mask_radii;
    int max_blur_px;
    uint8_t phase;
} rmgui_layer_t;

int rmgui_layer_alloc(rmgui_layer_t *layer, int max_w, int max_h, int max_blur_px);

void rmgui_layer_free(rmgui_layer_t *layer);

typedef struct {
    rmgui_fb_t *fb;
    rmgui_rect_t rect, clip;
} rmgui_layer_target_t;

int rmgui_layer_begin(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t rect,
                      rmgui_rect_t clip, const rmgui_layer_transform_t *transform,
                      const rmgui_layer_shadow_t *shadow, rmgui_layer_target_t *out);

void rmgui_layer_end(rmgui_layer_t *layer);

int rmgui_layer_composite(rmgui_layer_t *layer, rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t rect, rmgui_rect_t clip,
                          const rmgui_layer_transform_t *transform,
                          const rmgui_layer_shadow_t *shadow);

rmgui_rect_t rmgui_layer_bounds(rmgui_rect_t rect, const rmgui_layer_transform_t *transform,
                                const rmgui_layer_shadow_t *shadow, int max_blur_px);

#endif /* RMGUI_LAYER_H */
