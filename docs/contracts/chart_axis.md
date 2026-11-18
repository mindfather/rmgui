# chart_axis.h contracts

chart_axis.h — the visible range of a chart, 1/2/5 tick selection for
value and time axes, time labels, and the axis grid painter. Values are
raw int32 and never scaled; times are uint32 ms relative to an origin the
caller owns, ordered with wrapping subtraction as in chart_series.h.

## `rmgui_chart_view_t`

The visible range every chart painter maps through: values [v0, v1] and
times [t0, t1]. Valid only when v0 &lt; v1 and 0 &lt; (int32_t)(t1 - t0) (t1
after t0 in wrapping order, at most INT32_MAX ms later); painters paint
nothing for an invalid view.

## `rmgui_chart_ticks`

Ticks for the value range [v0, v1]: the step is the least of 1, 2, 5,
10, 20, 50, ... whose multiples in [v0, v1] number at most max_ticks, and
the ticks are those multiples in ascending order (possibly none). Writes
at most `cap` of them to `out` and returns how many it wrote, never more
than max_ticks. Returns 0 with `out` unchanged for NULL `out`, cap 0,
max_ticks &lt; 1 or v0 &gt;= v1.

## `rmgui_chart_time_ticks`

rmgui_chart_ticks for the time window [t0, t1] in ms: the step is the
least of 1, 2, 5, 10, ... ms whose multiples in [t0, t0 + (t1 - t0)]
(counted without wrapping) number at most max_ticks; each tick is written
as that multiple reduced mod 2^32, ascending in wrapping order. Returns 0
with `out` unchanged for NULL `out`, cap 0, max_ticks &lt; 1 or a window
not valid for rmgui_chart_view_t.

## `rmgui_chart_time_label`

Formats t_ms, floored to whole seconds, as "m:ss" below one hour and
"h:mm:ss" from one hour on (0 -&gt; "0:00", 59999 -&gt; "0:59", 3600000 -&gt;
"1:00:00"; at most 10 characters). Writes at most cap - 1 characters and
a NUL, and returns the full label's length (excluding the NUL), so a
return &gt;= cap means `out` holds a truncated prefix. Returns 0 with `out`
unchanged for NULL `out` or cap 0.

## `rmgui_chart_axis_paint`

Paints the grid of `view` inside `rect`, with L = rmgui_font_line_height(
font_px):
  - one row per value tick (rmgui_chart_ticks with max_ticks
    clamp(rect.h / (2 * L), 1, 16)), at y = rect.y + (v1 - v) * rect.h /
    (v1 - v0) (int64_t, floored), in rs-&gt;grid_strong for the value 0 and
    rs-&gt;grid otherwise;
  - one column per time tick (rmgui_chart_time_ticks with max_ticks
    clamp(rect.w / (6 * font_px), 1, 16)), at x = rect.x + (t - t0) *
    rect.w / (t1 - t0) (int64_t, floored), in rs-&gt;grid;
  - each time tick's rmgui_chart_time_label in rs-&gt;text at font_px
    through rmgui_paint_text, its line box's top-left at (x + 2,
    rect.y + rect.h - L).
A position on the rect's far edge moves onto its last row or column. Rows
paint before columns, labels last, blended. Value labels are the host's
(from rmgui_chart_ticks). Writes only pixels inside the intersection of
`rect` and `clip`. NULL `fb`, `view`, `rs` or `font`, font_px &lt; 1, an
invalid view, or an empty intersection paints nothing. Label drawing may
fill `font`'s glyph cache (font.h).

## `rmgui_chart_axis_paint_to`

Explicit destination axis paint; prepared glyphs are required for RECORD.
Geometry and labels match the CPU painter; bounded failures latch.
