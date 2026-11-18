# chart_candles.h contracts

chart_candles.h — the candlestick painter: one open/high/low/close slot
per candle across rect.

The value/time window the chart painters map; chart_axis.h declares the
same type and the guard reconciles the copies. v0 &lt; v1 and t0 &lt; t1:
painters refuse a view that violates either bound.

## `rmgui_chart_candle_t`

One open/high/low/close bar. The fields are raw values in whatever unit
the caller declares; the library never scales them.

## `rmgui_chart_candles_paint`

Paints `count` candles of `candles` left to right across `rect`, clipped
to `clip`. Candle i owns the slot starting at
rect.x + i*rect.w/count (64-bit arithmetic); its body is the slot's
rect.w/count px wide with at most a 1px gap, never under 1px (a count
above rect.w still paints 1px columns), and its wick is the 1px vertical
line at the slot centre from high to low. The body spans open to close;
close &gt;= open fills rs-&gt;up, otherwise rs-&gt;down, and the wick takes the
body's colour. Every open/high/low/close clamps into
[view-&gt;v0, view-&gt;v1] before mapping (v1 on rect's top row, v0 on its
bottom row), so a candle outside the view paints at the rect's edge and
every painted pixel stays inside rect. A malformed bar (high &lt; low,
low &gt; max(open, close)) is the caller's problem, never a refusal: each
field clamps independently and the bar paints clamped. NULL fb/rs/view/
candles, a zero count, an empty rect, or a view with v0 &gt;= v1 or
t0 &gt;= t1 paints nothing; view-&gt;t0/t1 take part only in that check, since
the slots map by index, not by time.

## `rmgui_chart_candles_paint_to`

Explicit destination candles, preserving CPU geometry and clipping.
RECORD appends bounded commands without allocation; failures latch.
