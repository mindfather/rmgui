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
#include "ui_context.h"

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

/** A sample plot borrowing a chart window and a live series. The palette
 * index is 0..5; flags combine RMGUI_CHART_PLOT_LINE, RMGUI_CHART_PLOT_AREA
 * and RMGUI_CHART_PLOT_BAND. */
typedef struct {
    const rmgui_chart_view_t *view;
    const rmgui_chart_series_t *series;
    int series_index;
    unsigned flags;
} rmgui_chart_plot_samples_view_t;

/** A plot borrowing a chart window and count reduced columns. The index
 * and flags use the sample plot's options. Zero columns draw nothing. */
typedef struct {
    const rmgui_chart_view_t *view;
    const rmgui_chart_column_t *columns;
    size_t count;
    int series_index;
    unsigned flags;
} rmgui_chart_plot_columns_view_t;

/** A legend borrowing count names and their UTF-8 byte lengths. Count is
 * nonnegative and an empty legend draws nothing. */
typedef struct {
    const char *const *names;
    const uint32_t *name_lens;
    int count;
} rmgui_chart_legend_view_t;

/** Draw a valid sample plot. Returns 0 or -1 for invalid arguments or
 * style; paint errors are reported by the target. */
int rmgui_chart_plot_samples_draw(const rmgui_ui_t *ui,
                                  const rmgui_chart_plot_samples_view_t *plot,
                                  rmgui_rect_t rect);

/** Draw reduced columns. Returns 0 or -1 for invalid arguments or style;
 * paint errors are reported by the target. */
int rmgui_chart_plot_columns_draw(const rmgui_ui_t *ui,
                                  const rmgui_chart_plot_columns_view_t *plot,
                                  rmgui_rect_t rect);

/** Draw a crosshair at a valid sample index in the plot, without text.
 * Returns 0 or -1 for invalid arguments or style; paint errors are reported
 * by the target. */
int rmgui_chart_crosshair_draw(const rmgui_ui_t *ui,
                               const rmgui_chart_plot_samples_view_t *plot,
                               size_t index, rmgui_rect_t rect);

/** Prepare the legend's labels before recording. CPU targets and contexts
 * without a font need no preparation. Returns 0 or -1 on error. */
int rmgui_chart_legend_prepare(const rmgui_ui_t *ui,
                               const rmgui_chart_legend_view_t *legend);

/** Draw legend swatches and labels; without a font nothing is drawn.
 * Returns 0 or -1 for invalid arguments or style; paint errors are reported
 * by the target. */
int rmgui_chart_legend_draw(const rmgui_ui_t *ui, const rmgui_chart_legend_view_t *legend,
                            rmgui_rect_t rect);

#endif /* RMGUI_CHART_PLOT_H */
