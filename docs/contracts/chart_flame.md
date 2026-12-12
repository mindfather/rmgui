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
rect.y + (d+1)*rect.h/(max_depth+1) over the deepest structurally valid
depth, even if its cells have zero width. A frame with a non-positive
value or invalid parent chain (out of range, itself, or a cycle) is not
painted, nor are its descendants. For compatibility, distinct negative
parent indices are treated as separate root groups; use -1 for roots.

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
total &lt;= 0). When malformed negative-root groups overlap, the hit
belongs to the first matching frame in input order.

## `rmgui_chart_flame_paint_to`

Explicit destination flame paint; prepare label glyphs before RECORD.
Frame geometry is unchanged; bounded command and glyph failures latch.

## `rmgui_chart_flame_cell_t`

The prepared geometry of one input frame. `rect` is relative to the
chart origin and may be empty because of clamping, rounding, or a
nonpositive value in the parent chain. `depth` is zero for roots and -1
for an invalid parent chain (whose cell is always empty).

## `rmgui_chart_flame_layout_t`

A prepared chart borrowing the caller's cells and frames. Cells remain
indexed by the original frame indices, even for dropped frames. The
layout reads only the labels from the borrowed frames when painting. Keep
the storage live and do not overwrite the prepared cells while the layout
is in use. A zero-initialized layout paints nothing and has no hits.

## `rmgui_chart_flame_layout_prepare`

Prepares the same geometry as a direct flame paint for the given `width`
and `height`, in caller-owned storage of at least `flame->count` cells.
Preparation takes linear time in the frame count, including reordered
parents, and allocates nothing. Resize or change the frames' parent indices,
values, order, count, or `total` by preparing again; position, style, font
and clip do not require preparation.

Returns 0 on success, including an empty view (which may use NULL cells).
Requires a positive total and dimensions, a count at most INT32_MAX, and
valid, nonoverlapping input and output storage for a nonempty view.
Returns -1 for a missing required pointer, an invalid size or count, or
insufficient capacity. On refusal, the result is reset to empty if
supplied, and the cell storage is untouched.

## `rmgui_chart_flame_paint_prepared`

Paints a prepared layout like `rmgui_chart_flame_paint`, with `(x, y)` as
the chart's destination origin and `clip` in destination coordinates. An
empty layout or NULL framebuffer, style, or layout paints nothing. A
placement whose right or bottom edge would exceed `INT_MAX` paints
nothing. A NULL font omits labels.

## `rmgui_chart_flame_paint_prepared_to`

The same prepared paint for an explicit target. A NULL target paints
nothing. Prepare label glyphs before RECORD (for example, use
`rmgui_chart_flame_prepare` with the view and matching font size); commands
and glyphs report capacity failures through the target as with direct paint.

## `rmgui_chart_flame_hit_prepared`

Tests a point relative to the chart origin, independent of any paint
destination or clip. Returns 0 and writes the original frame index on a
hit. Returns -1 and leaves `*idx` unchanged when no painted cell contains
the point or if `layout` or `idx` is NULL.
