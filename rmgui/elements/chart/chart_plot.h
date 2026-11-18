#ifndef RMGUI_CHART_PLOT_H
#define RMGUI_CHART_PLOT_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"

#include "chart_axis.h"
#include "chart_series.h"
#include "draw_target.h"

enum { RMGUI_CHART_PLOT_LINE = 1, RMGUI_CHART_PLOT_AREA = 2, RMGUI_CHART_PLOT_BAND = 4 };

void rmgui_chart_plot_samples(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_series_t *series, int series_index,
                              unsigned flags);
void rmgui_chart_plot_samples_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
                                  const rmgui_chart_view_t *,
                                  const rmgui_style_resolved_t *,
                                  const rmgui_chart_series_t *, int, unsigned);

void rmgui_chart_plot_columns(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_column_t *cols, size_t n,
                              int series_index, unsigned flags);

int rmgui_chart_plot_hit(const rmgui_rect_t *rect, const rmgui_chart_view_t *view,
                         const rmgui_chart_series_t *series, int x, size_t *idx);

void rmgui_chart_crosshair_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                                 const rmgui_chart_view_t *view,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_chart_series_t *series, size_t idx,
                                 rmgui_font_t *font, int font_px);

void rmgui_chart_legend_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_style_resolved_t *rs, rmgui_font_t *font,
                              int font_px, const char *const *names,
                              const uint32_t *name_lens, int count);

void rmgui_chart_plot_columns_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_chart_view_t *, const rmgui_style_resolved_t *,
    const rmgui_chart_column_t *, size_t, int, unsigned);
void rmgui_chart_crosshair_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_chart_view_t *, const rmgui_style_resolved_t *,
    const rmgui_chart_series_t *, size_t, rmgui_font_t *, int);
void rmgui_chart_legend_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, rmgui_font_t *, int, const char *const *,
    const uint32_t *, int);

#endif /* RMGUI_CHART_PLOT_H */
