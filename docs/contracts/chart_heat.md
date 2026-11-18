# chart_heat.h contracts

chart_heat.h — a rows x cols heatmap grid with a two-stop colour ramp.
Values are raw int32 in the caller's unit; the ramp blends in integer
RGB only.

## `rmgui_chart_heat_color`

The ramp colour of value `v` between `v0` and `v1`: rs-&gt;background at
v0, rs-&gt;series[0] at v1, linear in between, each channel
(bg*(256-t) + fg*t + 128) &gt;&gt; 8 with t = (v - v0)*256/(v1 - v0) computed
in 64 bits; alpha is 255. Values outside [v0, v1] clamp to the nearest
stop. v1 &lt;= v0 (an empty ramp) returns rs-&gt;background; NULL rs returns
transparent black.

## `rmgui_chart_heat_paint`

Paints the `rows` x `cols` grid of `cells[r * cols + c]` over `rect`:
cell (r, c) spans x rect.x + c*rect.w/cols to rect.x + (c+1)*rect.w/cols
and y likewise over rect.h, filled with rmgui_chart_heat_color of its
value. NULL fb, rs or cells, zero rows or cols, an empty rect, or
v1 &lt;= v0 paints nothing. Pixels are written only inside clip ∩ rect.

## `rmgui_chart_heat_paint_to`

Explicit destination heat cells with the CPU color ramp and clipping.
RECORD appends bounded value commands; failures latch without allocation.
