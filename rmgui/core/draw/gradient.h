#ifndef RMGUI_GRADIENT_H
#define RMGUI_GRADIENT_H

#include <stdint.h>

#include "draw.h"

typedef struct {
    uint16_t pos;
    rmgui_color_t color;
} rmgui_gradient_stop_t;

rmgui_color_t rmgui_gradient_color(const rmgui_gradient_stop_t *stops,
                                    int n_stops, uint16_t pos);

int rmgui_gradient_linear(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                          rmgui_draw_point_t from, rmgui_draw_point_t to,
                          const rmgui_gradient_stop_t *stops, int n_stops,
                          rmgui_draw_mode_t mode);

int rmgui_gradient_radial(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                          rmgui_draw_point_t centre, int32_t radius_x_q16,
                          int32_t radius_y_q16,
                          const rmgui_gradient_stop_t *stops, int n_stops,
                          rmgui_draw_mode_t mode);

int rmgui_gradient_conic(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                         rmgui_draw_point_t centre, int32_t angle_q16,
                         const rmgui_gradient_stop_t *stops, int n_stops,
                         rmgui_draw_mode_t mode);

#endif /* RMGUI_GRADIENT_H */
