#ifndef RMGUI_TARGET_NATIVE_GEOMETRY_H
#define RMGUI_TARGET_NATIVE_GEOMETRY_H

#include "draw_target.h"

void rmgui_draw_aa_ellipse(rmgui_fb_t *fb, rmgui_rect_t clip,
    rmgui_draw_point_t centre, int32_t rx_q16, int32_t ry_q16,
    rmgui_color_t color, rmgui_draw_mode_t mode);

void rmgui_draw_aa_ellipse_to(rmgui_target_t *target, rmgui_rect_t clip,
    rmgui_draw_point_t centre, int32_t rx_q16, int32_t ry_q16,
    rmgui_color_t color, rmgui_draw_mode_t mode);

#endif
