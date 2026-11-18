# tooltip.h contracts

Caller-owned tooltip arbitration, timing, placement and pure painting.

## `rmgui_tooltip_side_t`

Preferred side; placement flips to its opposite when that fits better.

## `rmgui_tooltip_t`

Zero-initialize states and group. A state belongs to exactly one group;
state/group addresses must remain stable until the group is idle. Members
are read-only to the host. The group owns all timers: step it once/frame,
not once/tooltip. No IDs, allocation, global clock or global arbitration.

## `rmgui_tooltip_group_init`

Initialize an idle group. NULL returns -1; otherwise 0. Durations may be
zero. Reinitialize only when no state remains associated with the group.

## `rmgui_tooltip_input`

Route pointer MOVE/LEAVE and FOCUS_IN/OUT for this anchor. Press (primary,
auxiliary or touch), WHEEL and ESC cancel the group's active tooltip even
when routed for another anchor. Cancellation blocks the cancelled state
until both triggers have left; then reentry may arm it again. Replacing a
pending/visible anchor hides it immediately. Input never consumes events.
Returns 1 when timing/visibility/trigger state changes, 0 otherwise; -1 for
NULL or nonpositive anchor extents, unchanged.

## `rmgui_tooltip_step`

Advance delay/hide/warm countdowns, including leftover dt at transitions.
Warm-up starts when a visible tooltip closes; a new anchor in that window
opens immediately. Leaving a pending anchor cancels its delay. Leaving a
visible anchor starts hide_ms; reentry cancels that hide. 1 changed, 0 idle
or dt=0, -1 NULL unchanged.

## `rmgui_tooltip_visible`

1 only for the group's currently visible state, otherwise 0.

## `rmgui_tooltip_place`

Compute a box of requested outer size, shift into bounds and flip if the
opposite side has more room and the preferred side cannot fit. Oversize
boxes shrink to bounds. gap/arrow_size/padding &gt;= 0; anchor/bounds/size &gt;0;
coordinates plus extents must be representable by int. Arrow is optional
(size=0), fitted within bounds, and omitted if no gap remains. Returns 0,
or -1 invalid with out untouched. Content is rect inset by padding.

## `rmgui_tooltip_content_fn`

Optional rich-content hook, invoked once after chrome, through the SAME
target for CPU and RECORD. It must be allocation-free, pure with respect to
widget state, and honor content intersect clip. user is borrowed.

## `rmgui_tooltip_paint_to`

Caller-resolved extension class requires COLOR background/border and
nonnegative LENGTH border-width. Invalid/missing properties paint nothing.
Placement (including padding/arrow) is already resolved by place(). Text
and rich content are host-owned; RECORD glyphs must be prepared before
this call, resources immutable through submit/discard. No allocation;
stream failures latch. Neither painter changes group or widget state.
