#ifndef RMGUI_CHART_BARS_H
#define RMGUI_CHART_BARS_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"

void rmgui_chart_bars_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs,
                            const int32_t *values, size_t groups,
                            size_t series_per, int32_t v_max, int stacked);

void rmgui_chart_bar_h(rmgui_fb_t *fb, rmgui_rect_t row, rmgui_rect_t clip,
                       const rmgui_style_resolved_t *rs, int32_t value,
                       int32_t v_max, rmgui_color_t fill);

void rmgui_chart_bars_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, const int32_t *, size_t, size_t, int32_t, int);
void rmgui_chart_bar_h_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, int32_t, int32_t, rmgui_color_t);

#endif /* RMGUI_CHART_BARS_H */
