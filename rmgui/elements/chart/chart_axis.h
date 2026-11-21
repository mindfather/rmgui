#ifndef RMGUI_CHART_AXIS_H
#define RMGUI_CHART_AXIS_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

#ifndef RMGUI_CHART_VIEW_T_DEFINED
#define RMGUI_CHART_VIEW_T_DEFINED
/**
 * Visible chart value range `[v0, v1]` and time window `[t0, t1]` in ms.
 * Valid when `v0 < v1` and `0 < (int32_t)(t1 - t0)`: t1 follows t0 in
 * wrapping order by at most INT32_MAX ms. An invalid view paints nothing.
 */
typedef struct {
    int32_t v0, v1;
    uint32_t t0, t1;
} rmgui_chart_view_t;
#endif

size_t rmgui_chart_ticks(int32_t v0, int32_t v1, int max_ticks, int32_t *out, size_t cap);

size_t rmgui_chart_time_ticks(uint32_t t0, uint32_t t1, int max_ticks, uint32_t *out,
                              size_t cap);

size_t rmgui_chart_time_label(uint32_t t_ms, char *out, size_t cap);

void rmgui_chart_axis_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                            const rmgui_chart_view_t *view, const rmgui_style_resolved_t *rs,
                            rmgui_font_t *font, int font_px);

void rmgui_chart_axis_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_chart_view_t *, const rmgui_style_resolved_t *, rmgui_font_t *, int);

/** Prepare the time-label glyphs before recording. CPU targets and contexts
 * without a font need no preparation. Returns 0 or -1 on error. */
int rmgui_chart_axis_prepare(const rmgui_ui_t *ui);

/** Draw the grid and time labels for a valid view. With no font the axis
 * draws nothing. Returns 0 or -1 for invalid arguments or style; paint
 * errors are reported by the target. */
int rmgui_chart_axis_draw(const rmgui_ui_t *ui, const rmgui_chart_view_t *view,
                         rmgui_rect_t rect);

#endif /* RMGUI_CHART_AXIS_H */
