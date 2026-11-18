# spinbox.h contracts

Fixed-point spinbutton composed with the existing editable field.

## `rmgui_spinbox_config_t`

All numeric quantities use integer units of 10^-decimals, decimals 0..9.
Bounds may be equal; step/page_step are positive. Timings are ms;
repeat_interval_ms and fast_interval_ms &gt;0. Acceleration begins at
accelerate_ms from press (0 means immediately). Caller may change timing
only while not holding. suffix is borrowed UTF-8, NULL means absent.

## `rmgui_spinbox_t`

Caller-owned, no allocation. field is the real rmgui_field_t, not a second
editor. Configure its host/history/preedit/clipboard after init; do not
change multiline/actions or bind it separately. Host may set DISABLED.
Other members are read-only except suffix. Pending bytes may be invalid;
value always remains the last valid committed number.

## `rmgui_spinbox_init`

Initialize canonical decimal text into storage (capacity EXCLUDES NUL).
capacity must fit both formatted bounds, &lt;= RMGUI_FIELD_CAPACITY_MAX.
storage/self/config must not overlap. Returns 0, or -1 invalid with self
AND storage unchanged. Any previous state must be retired before init.

## `rmgui_spinbox_set`

Set a bounded value, replacing draft with canonical fixed-point text.
commit accepts optional '-', digits, optional '.' followed by 1..decimals
digits; no whitespace/exponents/rounding. Missing fractional places are
zero-padded. Invalid/out-of-range commit returns -1 with all state/storage
unchanged. revert restores value without accepting draft. All return 0
success, -1 invalid/unbound/refused unchanged.

## `rmgui_spinbox_geometry`

Extension class requires nonnegative LENGTH button-width, suffix-width,
COLOR background/border/text. Widths reserve the right strip; buttons
split vertically. Too-small rect shrinks strips, never negative. 0 success,
-1 invalid unchanged. This same geometry is used by input and painters.

## `rmgui_spinbox_layout`

Lay out the existing field in geometry.field using supplied TEXT_FIELD
style and metrics. Return field_layout status; invalid geometry refuses
unchanged. Caller repeats after set/commit/revert/step and before paint.

## `rmgui_spinbox_input`

KEY UP/DOWN step, PAGE_UP/DOWN page, wheel positive decrements, primary
button press steps immediately then captures for dt repeat. Drag outside
that button cancels repeat; release/leave/focus loss cancels capture.
ENTER/focus loss commit; invalid draft reverts with CANCEL. ESC reverts.
Other editing is delegated to field_input (including clipboard/IME).
Numeric steps discard a pending draft. At bounds actions are consumed
without CHANGE. DISABLED refuses inside press and ignores value actions.
Invalid pointers/geometry yield zero result unchanged. Layout must have
been produced by spinbox_layout. Re-layout after repaint before painting.

## `rmgui_spinbox_step`

Advance a held button; accelerated repeats are dt-partition invariant.
Returns 1 if committed value or draft changed, 0 idle/boundary/dt=0,
-1 NULL/invalid state unchanged. Caller re-layouts on 1.

## `rmgui_spinbox_a11y`

Accessibility helper replaces out with SPINBUTTON and numeric value,
minimum/maximum/step in fixed-point units, name and canonical/draft text
borrowed. Action direction -1/+1 steps, 0 sets exact value; disabled and
invalid actions return -1 unchanged. Helpers do not depend on a11y module.

## `rmgui_spinbox_paint_to`

Pure CPU/RECORD painters: field uses caller's resolved TEXT_FIELD style;
suffix/button chrome uses caller-resolved extension class above. No style
lookup/registration, timing or input. Prepare field/suffix glyphs before
RECORD; resources remain immutable through submit/discard. No allocation
by these controls; existing CPU font drawing obeys font cache contract.
Invalid geometry paints nothing; target failures latch.
