# progress.h contracts

Caller-owned progress activity, geometry, painting and accessibility data.

## `rmgui_progress_mode_t`

Activity mode is independent of the resolved fill presentation.

## `rmgui_progress_orientation_t`

Horizontal fills left-to-right; vertical fills bottom-to-top.

## `rmgui_progress_fill_t`

Style fill-mode values, applicable to either activity mode.

## `rmgui_progress_t`

maximum is positive and value &lt;= maximum. label is borrowed NUL-terminated
metadata, not automatically painted. Host-writeable mode/orientation must
be valid enums and reduced_motion 0/1. Phases are private to init/step.

## `rmgui_progress_accessibility_t`

Plain bytes-out progressbar metadata. Indeterminate value is retained, not
announced as a percentage; host bridges expose current only if determinate.

## `rmgui_progress_init`

Initialize phases/reduced_motion to zero. NULL label means empty name.
Returns 0; invalid self, zero maximum, value &gt; maximum or invalid enum
returns -1 with self unchanged.

## `rmgui_progress_set_value`

Returns 0 for a valid value; -1 for invalid self/value, unchanged.

## `rmgui_progress_measure`

Return resolved length/thickness sizes, swapped for vertical. Minimum
thickness is at least 2*(border_width+padding)+1, and preferred thickness
is at least that raised minimum even at small UI scales. Font/text do not
affect sizes. Invalid/NULL inputs return -1 leaving both outputs unchanged.

## `rmgui_progress_paint`

Paint clipped to rect, clip and framebuffer. NULL font or empty/NULL text
paints no text; other NULL/invalid inputs paint nothing. Determinate extent
is floor(inner_extent*value/maximum). Segments light only complete visible
candidates. Indeterminate sweeps triangularly; reduced motion centres it.
BARBERSHOP tiles stripes with phase-anchored device origin; reduced motion
uses offset zero. Missing skins paint each complete procedural part.
No allocation or mutation of self or borrowed assets occurs.

## `rmgui_progress_step`

Advance activity only if indeterminate, stripes only if BARBERSHOP,
normalizing retained phases modulo current positive style periods first.
Fixed valid style/mode/preferences preserve partition invariance.
Returns 1 if either phase changes; NULL/invalid, dt=0, DISABLED or reduced
motion changes nothing and returns 0. No clocks/timers/allocation.

## `rmgui_progress_accessibility`

Write minimum=0, exact maximum/value/name and indeterminate flag. Invalid
self or NULL output returns -1 unchanged; success returns 0.

## `rmgui_progress_paint_to`

Explicit progress destination with identical track, fill and phase behavior.
RECORD requires prepared text glyphs and immutable sheets; failures latch.
