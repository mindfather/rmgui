# chart_flame.h contracts

chart_flame.h — icicle (flame) graph: a flat frame array with parent
indices, laid out root-first from the top of the rect. Values are
inclusive int32 weights; all geometry is integer pixels computed in
64 bits; nothing is allocated.

## `rmgui_chart_frame_t`

One flame frame. parent is the index of the parent frame, or -1 for a
root (child of the chart total). text[0, text_len) is the cell label;
NULL text paints no label. value is the inclusive weight: the children's
values sum to at most their parent's, and layout clamps any overshoot to
the parent's span.

## `rmgui_chart_flame_paint`

Paints the icicle of `frames[0, count)`: root frames (parent -1) on the
top row share `rect`'s width proportionally to their values against
`total`; each frame's children sit on the row below, laid out left to
right in array order inside their parent's span, widths proportional to
their values against the parent's value and clamped to the parent's span
(overflowing children are cut at the parent's right edge, never painted
wider). Row depth d spans y rect.y + d*rect.h/(max_depth+1) to
rect.y + (d+1)*rect.h/(max_depth+1) over the deepest painted depth
max_depth. A frame with a non-positive value, an invalid parent (out of
range, itself, or a cycle) is not painted, nor are its descendants'
widths derived from it (they still resolve through their own chain).

A frame at depth d paints rs-&gt;series[d % 6] blended d steps toward
rs-&gt;background: each step maps every channel c to (c*224 + background*32)/256,
alpha stays 255. The label `text` uses whichever of rs-&gt;text and
rs-&gt;background is farther in (54R+183G+19B)/256 luminance from its fill.
It paints at `font_px` through `font`, top-left inset 2 px, vertically
centred in the cell, and clipped to the cell.

NULL fb, rs or frames, zero count, an empty rect, or total &lt;= 0 paints
nothing. Count must fit INT32_MAX, the parent-index type ceiling; larger
counts are refused without painting. Ancestor walks use no scratch.
A NULL font paints the cells without their labels. Pixels are
written only inside clip ∩ rect.

## `rmgui_chart_flame_hit`

Hit test of the layout rmgui_chart_flame_paint paints: on a hit returns
0 and writes the index of the frame whose cell contains (x, y) to *idx;
returns -1 when no painted cell contains the point (outside `rect`, on a
zero-width or dropped frame) or any argument is NULL or empty (count 0,
total &lt;= 0). Cells are the paint cells exactly, so the cell centre of
every painted frame round-trips to that frame.

## `rmgui_chart_flame_paint_to`

Explicit destination flame paint; prepare label glyphs before RECORD.
Frame geometry is unchanged; bounded command and glyph failures latch.
