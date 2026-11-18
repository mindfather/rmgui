# slider.h contracts

slider.h — the slider element: an integer value in [minimum, maximum]
shown as a thumb travelling a track, with optional detent notches.

## `rmgui_slider_t`

Retained slider state, built by rmgui_slider_init.
Invariant (kept by init and input): minimum &lt; maximum and
minimum &lt;= value &lt;= maximum.
`states`  HOVER, PRESSED, FOCUSED are written by rmgui_slider_input;
          DISABLED and SELECTED belong to the host. The host paints the
          set `states` (plus any host-only bits).
`capture` 1 while a press that began inside is dragging (input-owned).

## `rmgui_slider_init`

Initializes `self` to `value` in [minimum, maximum] with an empty state
set and no capture. Returns 0, or -1 with `self` unchanged when `self` is
NULL, `minimum >= maximum`, or `value` lies outside the range.

## `rmgui_slider_measure`

Minimum outer size of a slider: {2 * thumb_width, max(thumb_width, track_height) + 4},
so the thumb travels at least its own width, stands at least as tall as
it is wide inside its 2-pixel top and bottom margins, and the detent
ticks (track_height + 4 tall) fit. `rs` is resolved for SLIDER; NULL yields
{0, 0}.

## `rmgui_slider_thumb_rect`

The thumb's rect for `self`'s value in the slider arranged at `rect`:
with track_x = rect.x + thumb_width / 2 and track_w = max(0, rect.w - thumb_width),
its centre column is
  thumb_x = track_x + (value - minimum) * track_w / (maximum - minimum)
(int64_t, truncating), its rect {thumb_x - thumb_width / 2, rect.y + 2,
thumb_width, max(0, rect.h - 4)}. A value outside the range is clamped; a
state with minimum &gt;= maximum places the thumb at track_x. NULL `rs` or
`self` yields a zero rect.

## `rmgui_slider_paint`

Paints the slider arranged at `rect`: the track (`rs->background`, track_w wide,
`rs->track_height` tall, centred vertically), the filled part from track_x up
to the thumb column (`rs->track_filled`), one `rs->tick` mark per detent (1
pixel wide, track_height + 4 tall, at the detent's thumb column; detents
outside [minimum, maximum] are skipped), then the thumb
(rmgui_slider_thumb_rect, `rs->thumb` with a `rs->border` stroke).
Writes only pixels inside the intersection of `rect` and `clip`. NULL
`fb`, `rs` or `self` paints nothing; `detents` may be NULL only when
`detent_count` is 0.

## `rmgui_slider_input`

Applies one event to the slider arranged at `rect` (`rs` resolved for
SLIDER). The pointer maps to
  value = minimum + (clamp(x - track_x, 0, track_w) * (maximum - minimum)
          + track_w / 2) / track_w
(int64_t; no mapping when track_w &lt;= 0). PRESS inside captures and sets
the mapped value; MOVE and RELEASE while captured set the mapped value
(RELEASE then ends the capture); PRESSED holds while captured and inside.
KEY: LEFT/DOWN -1, RIGHT/UP +1, PAGE_DOWN/PAGE_UP by
max(1, (maximum - minimum) / 10), HOME minimum, END maximum, clamped.
Every value change reports CHANGE with the new value. LEAVE clears HOVER,
PRESSED and the capture; FOCUS_IN/FOCUS_OUT set/clear FOCUSED. While
DISABLED an inside PRESS reports REFUSED (value 0, consumed 1, captured
0); otherwise result kind stays NONE, value stays fixed, PRESSED/capture
clear and HOVER/FOCUSED still track. NULL `self`, `rs` or `in`, or a state
breaking the invariant, returns an all-zero result.

## `rmgui_slider_paint_to`

Explicit slider destination with identical detents and skin dispatch.
RECORD pins sheets and appends bounded value commands; failures latch.
