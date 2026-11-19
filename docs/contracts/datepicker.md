# datepicker.h contracts

Caller-owned Gregorian calendar, no allocation, libc calendar or clock.
Years are 1..9999, serial days are relative to 1970-01-01. All integer
divisions in geometry round down; remainder pixels go to later cells.
Status functions return 0 or -1, with output/state unchanged on refusal.
NULL required arguments are refused; NULL font paints geometry only.
Strings and callback/user storage are borrowed until reinitialization.
Public state may change states/time_part; use operations for other fields.

## `rmgui_date_t`

One civil date; month/day are one-based and year is 1..9999.

## `rmgui_iso_week_t`

ISO week-year, week 1..53, weekday 1 Monday .. 7 Sunday.

## `rmgui_datepicker_disabled_fn`

Nonzero disables a date. Must be deterministic and not mutate the picker.

## `rmgui_datepicker_config_t.month_count`, `rmgui_datepicker_config_t.weekday_count`

&gt;=12 and &gt;=7; every string non-NULL

## `rmgui_datepicker_config_t.week_start`

0 Sunday .. 6 Saturday; weekdays indexed Sunday first

## `rmgui_datepicker_config_t.seconds`

0..86399, independent of date; spinner wraps each part

## `rmgui_datepicker_config_t.align`

Zero/default `START` places the text origin two pixels from the left of
each caption rectangle. `CENTER` centers the horizontal glyph ink, not
the text advance, in that same rectangle before clipping. An odd spare
pixel falls on the right. A color image substituted by the font counts
by its fitted rectangle. Both modes clip to the caption and paint clip
without changing layout, hit targets or navigation.

## `rmgui_datepicker_t.hover`, `rmgui_datepicker_t.pressed`

-1 means none

## `rmgui_datepicker_t.selected`, `rmgui_datepicker_t.pending`, `rmgui_datepicker_t.time_part`

0 grid, 1 hour, 2 min, 3 sec

## `rmgui_datepicker_layout_t`

42 cells in month view; 12 in year/decade view. Navigation item IDs are
42 previous, 43 zoom out, 44 next, 45..50 hour-/+, minute-/+, second-/+.
Layout refuses nonpositive extents or unrepresentable right/bottom edges.
Empty cells from tiny rectangles have zero extents and cannot be hit.

## `rmgui_date_valid`

Return 1 for a Gregorian civil date in the supported domain, else 0.

## `rmgui_date_days_from_civil`

Convert a valid civil date to days since 1970-01-01.

## `rmgui_date_civil_from_days`

Inverse serial conversion; out-of-domain serials refuse unchanged.

## `rmgui_date_iso_week`

Compute ISO 8601 week-year, week and weekday for a valid civil date.

## `rmgui_datepicker_init`

Bind localization/configuration. Initial date must be enabled and within
ordered min/max. Initialization focuses it without selecting a value.

## `rmgui_datepicker_cells`

Grid needs capacity &gt;=42, even at zoom; refuses atomically. Out-of-domain
adjacent days are invalid cells. No caller output is retained.

## `rmgui_datepicker_layout`

Calculate month/zoom cells and controls for positive, representable bounds.

## `rmgui_datepicker_select`

Select commits a single day, or alternates range anchor/completed range.
Every day in a completed range must be enabled, including interior days.
Selection refuses disabled/out-of-bound dates without partial mutation.

## `rmgui_datepicker_navigate`

Navigate by months/years/decades according to zoom; never wraps years.
Focus retains its day where possible (Feb clamps). Selection is unchanged.

## `rmgui_datepicker_zoom`

Change view without selection changes; disabled state or invalid zoom refuses.

## `rmgui_datepicker_time`

Step part 1 hour, 2 minute or 3 second without carrying into other parts.
Each part wraps independently; time_row must be enabled.

## `rmgui_datepicker_input`

Arrows move days/weeks (months/years at zoom); Home/End week boundaries,
Ctrl Home/End month boundaries; PageUp/Down months (Shift/Ctrl years).
Ctrl Up zooms out, Ctrl Down zooms in. Enter/Space selects; Escape drops
a pending range or zooms in. Tab cycles optional time parts (Shift reverse).
Time arrows adjust active part. Disabled press reports REFUSED, no capture.
Pointer activation requires press/release on the same item.

## `rmgui_datepicker_style_register`

Registers extension class "datepicker". Nine COLOR properties, in order:
background,text,selection,selection-text,disabled,today,focus,border,muted.
Resolve normally with rmgui_style_resolve_class into caller property storage;
painter requires all nine matching COLOR properties. font_px is 1..512.
CPU and _to geometry/pixels agree. RECORD uses prepared immutable glyphs
and bounded target storage; normal target failures latch.

## `rmgui_a11y_from_datepicker`

GRID builds grid semantics; cell IDs build selected/disabled/focused CELL
records (including zoom cells). Other item IDs build BUTTON/SPINBUTTON.
Names are caller-borrowed. operation: 0=set value, 1=increment,
-1=decrement, 2=press, 3=focus. Grid values are serial days; time values
are component values. Grid increment/decrement navigates. Returns 0
handled, 1 unsupported, -1 invalid; nonzero leaves out unchanged.
Disabled actions return REFUSED.
