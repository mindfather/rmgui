# text_shape.h contracts

text_shape.h — opt-in bidi, font fallback and host shaping.

## `rmgui_text_caret_policy_t`

Arrow policy. AUTO is visual in odd-level runs and logical elsewhere.

## `rmgui_text_affinity_t`

Boundary association: the following or preceding logical cluster.

## `rmgui_text_glyph_t`

One positioned glyph, in visual paint order; clusters remain logical byte
offsets into the original input, including across wraps.

## `rmgui_text_shaped_line_t`

One visual line, with logical [start,end) and its consumed next offset.

## `rmgui_text_shape_storage_t`

Caller-owned mutable workspace. Every array has capacity entries unless
named otherwise; offsets and clusters need capacity+1 entries. Glyph arrays
have glyph_capacity entries, lines line_capacity. Workspaces must not alias
input or each other. All workspace content may change even on refusal;
previously returned layouts using this workspace are invalidated on entry.
No allocation. Counts are size_t; geometry refusing overflow is int.

## `rmgui_text_options_t`

NULL options at existing entry points preserves legacy behaviour. An explicit
request borrows all pointers; shaper NULL means simple. fallback NULL means
the supplied primary font, including legacy missing-glyph substitution.
script/language pass through to a host shaper; script 0 leaves detection to
that host. Wrap uses the existing blank/token line breaker.

## `rmgui_text_shaped_t`

Borrowed workspace result. Offsets are always logical UTF-8 byte offsets,
suitable for field edits and accessibility text ranges.

## `rmgui_text_shape`

Shapes and wraps text using bidi -&gt; fallback -&gt; shaper, visually reordered
separately on each line. max_w &gt;= 0 (0 unwrapped). font_px &gt; 0. Refuses
malformed arguments, insufficient workspace, callback failure or geometry
overflow with -1 and *out unchanged. Input may contain malformed UTF-8;
maximal subparts become U+FFFD as in the legacy path.

## `rmgui_text_caret`

Caret geometry at a cluster boundary. Interior ligature offsets snap to its
leading edge for AFTER, trailing for BEFORE. Returns -1 unchanged for an
out-of-range offset or NULL; empty text has the caret (0,0).

## `rmgui_text_hit`

Nearest visual cluster edge on the nearest line; ties choose the earlier
visual edge. Returns logical byte offset and edge affinity. -1 unchanged
on invalid arguments.

## `rmgui_text_move`

Moves one cluster edge according to policy, preserving directional boundary
affinity. direction must be -1 or +1. Refuses invalid arguments unchanged;
edges clamp. Logical movement skips ligature interiors.

## `rmgui_text_selection`

Union of visual cluster pieces intersecting logical [start,end), one rect
per contiguous piece per line. A ligature is selected as a whole. NULL rects
queries count; insufficient capacity returns -1 without changing count or
rects. Coordinates relative to the text origin; line boxes have font_px+2
height. Empty ranges produce no rectangles.

## `rmgui_text_shape_prepare_to`

Prepare glyph ids, including host substitutions, outside painting. May fill
the existing allocating CPU raster cache; RECORD captures immutable coverage.
Returns -1 on raster/resource failure, including CPU cache eviction during
this call. RECORD storage can retain layouts larger than that cache. Fonts'
caches may change on refusal; RECORD also latches its resource refusal.

## `rmgui_text_shape_draw_to`

Paint a prepared layout at (x,y). Every glyph must have been prepared for
this target; CPU cache eviction requires preparation again. No allocation.
Invalid/missing preparation or coordinate overflow refuses before CPU pixels
change. RECORD failure remains latched for atomic submit. Images use legacy sizing.
