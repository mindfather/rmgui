#ifndef RMGUI_CHART_HEAT_H
#define RMGUI_CHART_HEAT_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

rmgui_color_t rmgui_chart_heat_color(const rmgui_style_resolved_t *rs,
                                     int32_t v, int32_t v0, int32_t v1);

void rmgui_chart_heat_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs,
                            const int32_t *cells, size_t rows, size_t cols,
                            int32_t v0, int32_t v1);

void rmgui_chart_heat_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, const int32_t *, size_t, size_t, int32_t, int32_t);

/** A heat map borrowing rows * cols row-major values, with ramp stops
 * at v0 < v1. An empty dimension draws nothing. */
typedef struct {
    const int32_t *cells;
    size_t rows, cols;
    int32_t v0, v1;
} rmgui_chart_heat_view_t;

/** Draw the heat map. Returns 0 or -1 for invalid arguments or style;
 * paint errors are reported by the target. */
int rmgui_chart_heat_draw(const rmgui_ui_t *ui, const rmgui_chart_heat_view_t *heat,
                          rmgui_rect_t rect);

#endif /* RMGUI_CHART_HEAT_H */
