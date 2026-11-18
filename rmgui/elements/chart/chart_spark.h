#ifndef RMGUI_CHART_SPARK_H
#define RMGUI_CHART_SPARK_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"

#include "chart_series.h"
#include "draw_target.h"

void rmgui_chart_spark_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             const rmgui_chart_series_t *series, int series_index,
                             int filled);

void rmgui_chart_spark_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, const rmgui_chart_series_t *, int, int);

#endif /* RMGUI_CHART_SPARK_H */
