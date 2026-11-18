#ifndef RMGUI_TARGET_FONT_H
#define RMGUI_TARGET_FONT_H

#include "draw_target.h"
#include "font.h"

int rmgui_font_prepare_to(rmgui_font_t *, rmgui_target_t *, const char *, size_t, int);

void rmgui_font_draw_to(rmgui_font_t *, rmgui_target_t *, rmgui_rect_t,
    int, int, const char *, size_t, int, rmgui_color_t);

void rmgui_font_draw_with_metrics_to(rmgui_font_t *, rmgui_font_metrics_t *,
    rmgui_target_t *, rmgui_rect_t, int, int, const char *, size_t, int,
    rmgui_color_t);

#endif
