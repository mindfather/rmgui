# scroll.h contracts

scroll.h — scroll state shared by kernel nodes and independently painted
host panes. All coordinates and dimensions are framebuffer pixels.

## `rmgui_scroll_axes_t`

Axes along which content may move.

## `rmgui_scroll_visibility_t`

Visibility policy applied independently to both enabled axes.

## Constants

Bar thickness, minimum thumb length and wheel travel at 100% UI scale.

## `rmgui_scroll_part_t`

Independent half-open scrollbar hit regions; NONE means no held part.

## `rmgui_scroll_arrows_t`

Reserve both arrows at opposite ends, together at the start/end, or none.

## `rmgui_scroll_track_action_t`

Track press either jumps into a thumb drag or pages once without repeat.

## `rmgui_scroll_bar_t`

A bar's half-open thumb lane, thumb and separate arrow rectangles.
Layout owns geometry; input/step own capture and remaining repeat delay.

## `rmgui_scroll_bar_t.repeat_ms`

Remaining delay; zero while repeat is inactive.

## `rmgui_scroll_bar_t.hover`, `rmgui_scroll_bar_t.pressed`

rmgui_scroll_part_t

## `rmgui_scroll_t`

The owner supplies key (0 for host panes), axes, visibility and a scale in
1..400 before layout. Layout stores nonnegative extents and clamps offsets;
each axis has independent geometry and one pointer may capture one bar.

## `rmgui_scroll_t.style`

Borrowed, immutable geometry/repeat declaration; NULL uses builtin.
Must outlive state use; replace only before layout, never concurrently.

## `rmgui_scroll_t.states`

Host-owned DISABLED only; all other bits must be zero.

## `rmgui_scroll_layout`

Lay out both bars against the full outer rectangle and the natural content
extent. Invalid scale, NULL or empty outer clears bar geometry and drag;
offsets remain clamped to their axis' resulting viewport. AUTO resolves
coupled gutters, ALWAYS shows enabled bars with nonempty content, HIDDEN
reserves no gutter but still allows scrolling.

## `rmgui_scroll_max_offset`

Maximum displacement for axis X or Y; zero for NULL, a disabled or invalid axis.

## `rmgui_scroll_set_offset`

Clamp and set one axis' displacement, updating its thumb. Return 1 if it
changed; zero for NULL, an invalid axis or an unchanged displacement.

## `rmgui_scroll_input`

Apply one wheel or pointer event. Wheel detents move both enabled axes
independently, with positive detents increasing offsets. A changed result
reports Y's offset if Y moved, otherwise X's; clients needing both read
the state. A pointer may capture one bar, either a thumb or a pressed part.
Arrow presses step immediately and start a host-driven repeat countdown.
Moving outside the held arrow pauses repeat and resets its initial delay.
Release/leave/disabled or disappearing geometry cancel capture. An endpoint
arrow or disabled inside press is consumed as REFUSED without capture.
A press or move that leaves a captured thumb on the same pixel leaves the
offset unchanged; the original drag anchor is retained.
NULL inputs and unrelated events return an all-zero result.

## `rmgui_scroll_paint`

Paint both visible tracks and thumbs, clipped to the framebuffer and clip;
their shared corner remains untouched. NULL pointers paint nothing.

## `rmgui_scroll_paint_styled`

Paint current parts without re-layout using a SCROLLBAR record resolved
at self.scale_percent from the same snapshot as self.style (NULL=builtin).
Local colour overrides are permitted. Hover/pressed/endpoint-disabled
states are selected per part. DECREMENT/INCREMENT skins replace the full
arrow, including its glyph. ARROW_UP/DOWN/LEFT/RIGHT optionally overlay
direction glyphs, selected by axis and decrement/increment. Procedural
ink is drawn only when neither the full-arrow nor glyph skin is present.
Lion, Experience, and Remix use centered, anti-aliased directional glyphs in
each generated tier, including the endpoint-disabled state.
Horizontal tracks/thumbs prefer TRACK_HORIZONTAL/THUMB_HORIZONTAL at the
exact normalized state and nearest tier; absent art falls back to TRACK/
THUMB. Directional declarations contain native horizontal source art:
sampling, physical insets and record/replay semantics remain unchanged.
NULL required pointers paint nothing.

## `rmgui_scroll_step`

Advance a held arrow's repeat countdown by dt_ms, with arithmetic catch-up
and saturated offsets. Returns 1 if countdown or offset changes, otherwise
0 (including NULL, dt=0 or no eligible arrow). At an endpoint repeat stops
but capture remains until release. Fixed-state time partitions are equal;
no timer, allocation or loop per elapsed interval is performed.
