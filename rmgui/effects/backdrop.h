#ifndef RMGUI_BACKDROP_H
#define RMGUI_BACKDROP_H

#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "mask.h"

typedef struct {
    uint8_t at;
    rmgui_color_t color;
} rmgui_backdrop_stop_t;

typedef struct {
    rmgui_color_t colors[256];
} rmgui_backdrop_palette_t;

int rmgui_backdrop_palette(rmgui_backdrop_palette_t *out,
                           const rmgui_backdrop_stop_t *stops, size_t count);

void rmgui_backdrop_radial(rmgui_fb_t *fb, rmgui_rect_t rect, int center_x, int center_y,
                           int radius, const rmgui_backdrop_palette_t *palette,
                           rmgui_draw_mode_t mode);

void rmgui_backdrop_noise(rmgui_fb_t *fb, rmgui_rect_t rect, uint32_t seed, int cell_log2,
                          int offset_x, int offset_y, const rmgui_backdrop_palette_t *palette,
                          rmgui_draw_mode_t mode);

void rmgui_backdrop_tile(rmgui_fb_t *fb, rmgui_rect_t rect, const rmgui_fb_t *tile,
                         int offset_x, int offset_y, rmgui_draw_mode_t mode);

void rmgui_backdrop_tile_shaped(rmgui_fb_t *fb, rmgui_rect_t rect, const rmgui_fb_t *tile,
                                int offset_x, int offset_y, const rmgui_mask_t *shape,
                                rmgui_draw_mode_t mode);

void rmgui_backdrop_tile_nine(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_fb_t *tile, int offset_x, int offset_y,
                              const rmgui_mask_nine_t *shape, rmgui_draw_mode_t mode);

#endif /* RMGUI_BACKDROP_H */
