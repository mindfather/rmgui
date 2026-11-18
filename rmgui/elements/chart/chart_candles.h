/* chart_candles.h — the candlestick painter: one open/high/low/close slot
 * per candle across rect. */
#ifndef RMGUI_CHART_CANDLES_H
#define RMGUI_CHART_CANDLES_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"

/* The value/time window the chart painters map; chart_axis.h declares the
 * same type and the guard reconciles the copies. v0 < v1 and t0 < t1:
 * painters refuse a view that violates either bound. */
#ifndef RMGUI_CHART_VIEW_T_DEFINED
#define RMGUI_CHART_VIEW_T_DEFINED
typedef struct { int32_t v0, v1; uint32_t t0, t1; } rmgui_chart_view_t;
#endif

/* One open/high/low/close bar. The fields are raw values in whatever unit
 * the caller declares; the library never scales them. */
typedef struct { int32_t open, high, low, close; } rmgui_chart_candle_t;

/*
 * Paints `count` candles of `candles` left to right across `rect`, clipped
 * to `clip`. Candle i owns the slot starting at
 * rect.x + i*rect.w/count (64-bit arithmetic); its body is the slot's
 * rect.w/count px wide with at most a 1px gap, never under 1px (a count
 * above rect.w still paints 1px columns), and its wick is the 1px vertical
 * line at the slot centre from high to low. The body spans open to close;
 * close >= open fills rs->up, otherwise rs->down, and the wick takes the
 * body's colour. Every open/high/low/close clamps into
 * [view->v0, view->v1] before mapping (v1 on rect's top row, v0 on its
 * bottom row), so a candle outside the view paints at the rect's edge and
 * every painted pixel stays inside rect. A malformed bar (high < low,
 * low > max(open, close)) is the caller's problem, never a refusal: each
 * field clamps independently and the bar paints clamped. NULL fb/rs/view/
 * candles, a zero count, an empty rect, or a view with v0 >= v1 or
 * t0 >= t1 paints nothing; view->t0/t1 take part only in that check, since
 * the slots map by index, not by time.
 */
void rmgui_chart_candles_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_rect_t clip,
                               const rmgui_chart_view_t *view,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_chart_candle_t *candles,
                               size_t count);

/* Explicit destination candles, preserving CPU geometry and clipping.
 * RECORD appends bounded commands without allocation; failures latch. */
void rmgui_chart_candles_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_chart_view_t *, const rmgui_style_resolved_t *,
    const rmgui_chart_candle_t *, size_t);

#endif /* RMGUI_CHART_CANDLES_H */
