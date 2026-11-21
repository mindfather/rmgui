#ifndef RMGUI_CHART_CANDLES_H
#define RMGUI_CHART_CANDLES_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

#ifndef RMGUI_CHART_VIEW_T_DEFINED
#define RMGUI_CHART_VIEW_T_DEFINED
typedef struct { int32_t v0, v1; uint32_t t0, t1; } rmgui_chart_view_t;
#endif

typedef struct { int32_t open, high, low, close; } rmgui_chart_candle_t;

void rmgui_chart_candles_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_rect_t clip,
                               const rmgui_chart_view_t *view,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_chart_candle_t *candles,
                               size_t count);

void rmgui_chart_candles_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_chart_view_t *, const rmgui_style_resolved_t *,
    const rmgui_chart_candle_t *, size_t);

/** Candles borrowing count oldest-first records and an ascending window
 * (v0 < v1, t0 < t1). Zero candles draw nothing. */
typedef struct {
    const rmgui_chart_view_t *view;
    const rmgui_chart_candle_t *candles;
    size_t count;
} rmgui_chart_candles_view_t;

/** Draw the candles. Returns 0 or -1 for invalid arguments or style;
 * paint errors are reported by the target. */
int rmgui_chart_candles_draw(const rmgui_ui_t *ui,
                             const rmgui_chart_candles_view_t *candles,
                             rmgui_rect_t rect);

#endif /* RMGUI_CHART_CANDLES_H */
