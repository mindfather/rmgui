#ifndef RMGUI_MASK_H
#define RMGUI_MASK_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"
#include "draw.h"

#define RMGUI_MASK_HIT_MIN 128

typedef struct rmgui_mask {
    int width;
    int height;
    uint8_t *coverage;
} rmgui_mask_t;

int rmgui_mask_alloc(rmgui_mask_t *out, int width, int height);

void rmgui_mask_free(rmgui_mask_t *mask);

uint8_t rmgui_mask_sample(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y);

int rmgui_mask_hit(const rmgui_mask_t *mask, rmgui_rect_t rect, int x, int y);

int rmgui_mask_rounded_rect(rmgui_mask_t *mask, int radius);

int rmgui_mask_ellipse(rmgui_mask_t *mask);

int rmgui_mask_polygon(rmgui_mask_t *mask, const rmgui_draw_point_t *points, int count);

int rmgui_mask_from_alpha(rmgui_mask_t *mask, const rmgui_fb_t *src);

void rmgui_mask_fill(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                     const rmgui_mask_t *shape, rmgui_color_t color);

typedef struct {
    int left, top, right, bottom;
    rmgui_mask_t corner[4];
    rmgui_mask_t edge[4];
} rmgui_mask_nine_t;

void rmgui_mask_nine_free(rmgui_mask_nine_t *nine);

#endif /* RMGUI_MASK_H */
