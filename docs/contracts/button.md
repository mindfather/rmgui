# button.h contracts

button.h — the button element: a face with a flowed, centred label that
activates on click completion or SPACE/ENTER.

## `rmgui_button_t`

Retained button state; all-zero is the initial state.
`states`: HOVER, PRESSED, FOCUSED are written by rmgui_button_input;
          DISABLED and SELECTED belong to the host. The host paints the
          set `states` (plus any host-only bits).
`capture`: 1 while a press that began inside is held (input-owned).

## `rmgui_button_measure`

Minimum outer size of a BUTTON face showing `label` (NULL = empty) in
`font`: the label flowed with rmgui_text_flow_line_prefix at wrap width
`max_w - 2 * inset.x` (unbounded when `max_w <= 0`), plus the
rmgui_paint_face_inset on both sides. The height is at least `rs->min_height`
and the width at least `rs->min_width`. `rs` is resolved for BUTTON; a NULL
`rs` yields {0, 0}. A label `font` cannot measure (NULL, or holding no
face) measures as an empty label. There is no label byte-length cap.

## `rmgui_button_paint`

Paints the button face (`rs->background`, with `rs->overlay_disabled`
composited over it under DISABLED, then a one-pixel `rs->border` stroke),
then `label` in `font` flowed at the content-box width exactly as
rmgui_button_measure flows it, each line centred horizontally and the
block centred vertically (one pixel lower under PRESSED), in `rs->text`.
Writes only pixels inside the intersection of `rect` and `clip`.
NULL `fb` or `rs` paints nothing; NULL `label` or `font` paints no label.

## `rmgui_button_paint_to`

Explicit destination button paint; RECORD labels require prepared glyphs
and immutable skin sheets until submit/discard. Errors latch; no allocation.

## `rmgui_button_input`

Applies one event to the button whose arranged rect is `rect`.
For shaped buttons, the host first filters the event with
rmgui_input_shape using the node's shape and this rect.
Pointer: HOVER follows the pointer; PRESS inside captures, and PRESSED
holds while the captured pointer is inside; RELEASE ends the capture and
reports ACTIVATE (value 0) when it lands inside. LEAVE clears HOVER,
PRESSED and the capture. KEY SPACE/ENTER reports ACTIVATE.
FOCUS_IN/FOCUS_OUT set/clear FOCUSED. While DISABLED an inside PRESS
reports REFUSED (value 0, consumed 1, captured 0); other events report
NONE, PRESSED/capture clear, HOVER/FOCUSED still track. NULL `self` or `in`
returns an all-zero result.
