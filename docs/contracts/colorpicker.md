# colorpicker.h contracts

Caller-owned encoded-RGBA colour picker; no allocation or OS calls.

## `rmgui_colorpicker_hsva_t`

Hue is tenths of a degree [0,3599], S/V tenths of a percent [0,1000].
Conversion is gamma-agnostic: bytes are encoded channels, not linear light.
Integer division rounds nearest (ties away from zero). RGB -&gt; HSV -&gt; RGB
differs by at most ONE byte per RGB channel; alpha is exact. Achromatic RGB
has hue zero. HSV -&gt; RGB -&gt; HSV need not preserve hue on greys/black.

## `RMGUI_COLORPICKER_ACTION_EYEDROPPER`

ACTION result value: host starts its screen sampler, then calls set_rgba.
The library never reads a screen/framebuffer or assumes a colour profile.

## `rmgui_colorpicker_fields_t`

Optional caller-owned fields, independently arranged by the host. Bind before
attachment. Host owns metrics, font lifetime, field host/history/scratch;
normal field.h clipboard/IME/caret/capture semantics remain available.

## `rmgui_colorpicker_init`

All status APIs return 0/-1; NULL required pointers, bad ranges/capacities
refuse without changing state/output/storage. Void painters refuse NULL.
Arrays are borrowed, nonaliasing, and remain alive while attached. Counts
are caller-defined (no fixed palette/recent limit), &lt;= INT_MAX-5 in total.
Empty arrays accept NULL; nonempty arrays require storage. Init clears the
recent ring without touching its bytes. Only states DISABLED/host may be
changed directly. Other members are read-only after init.

## `rmgui_colorpicker_remember`

Append current RGBA unless equal to newest. Full rings overwrite oldest;
newest index 0, then older. Zero capacity refuses, never silently allocates.

## `rmgui_colorpicker_bind_fields`

Fields contain HEX R G B H S V A. HEX is exactly `#RRGGBBAA`; decimal fields
use integer units above (RGB/A 0..255). Commit also accepts `#RRGGBB`,
preserving alpha. Invalid/partial drafts stay editable and commit refuses
without changing the colour; hosts may annotate invalid drafts separately.
Bind requires all eight buffers: capacity &gt;=9 for HEX, &gt;=4 others, excluding
terminator, &lt;=RMGUI_FIELD_CAPACITY_MAX. Existing bytes are replaced. The bank
must be zero-initialized (or detached); host configuration is preserved.
A picker may omit fields. Every accepted colour change synchronizes them.

## `rmgui_colorpicker_fields_layout`

Layout all eight fields before painting, and after any colour change.
Metrics/style must match the field painter. Like field_layout, a failure
may leave earlier layouts refreshed. RECORD requires each visible field,
hint/action/preedit glyph prepared with rmgui_font_prepare_to beforehand;
CPU follows field.h's existing glyph-cache contract.

## `rmgui_colorpicker_fields_paint_to`

Paint all numeric fields; caret is a blink decision for the focused field
only. Unfocused fields never paint a caret.

## `RMGUI_COLORPICKER_STYLE_PROPERTIES`

Extension class "colorpicker": gap, strip-width, swatch-size, checker-size
(LENGTH), background, border, marker, checker-light, checker-dark (COLOR).
Register needs one class and nine property slots; resolve normally through
rmgui_style_resolve_class into nine caller-owned resolved properties.

## `rmgui_colorpicker_geometry_t`

Top: SV square, vertical hue/alpha strips. Bottom: palette and recent rows,
eyedropper at row end. Swatches beyond row width are clipped, not rescaled;
keyboard TAB reaches all entries. Fields have independent host rectangles.
Geometry refuses coordinate overflow or insufficient height/width.

## `rmgui_colorpicker_paint_to`

CPU and explicit targets share byte-identical rendering. RECORD stores
value commands only (no borrowed picker/palette/recent pointers). The SV
plane is one opaque rectangular command using the original, unclipped
sampling coordinates; CPU replay and native rendering use the same integer
HSV rounding. Strips and checkers use clipped runs. Bounded
stream exhaustion latches and refuses the entire submission, never grows.
Invalid geometry/style/state or NULL pointers paint nothing.

## `rmgui_colorpicker_input`

Primary drag captures SV/hue/alpha, clamps outside coordinates, commits a
recent colour on release. LEAVE/focus loss cancel capture. TAB/SHIFT TAB
cycles components and swatches. Arrows +/-1, PAGE +/-10, HOME/END bounds;
in SV SHIFT UP/DOWN selects value, otherwise saturation. SPACE/ENTER on a
swatch selects/remembers, on eyedropper emits ACTION. Disabled presses
refuse; host cursor requests are synchronous and optional. Invalid/NULL
input returns an all-zero result. No field event is implicitly routed.

## `rmgui_a11y_from_colorpicker`

Four slider nodes plus an eyedropper button. Builder refuses invalid
component/NULL, leaving output unchanged. Action operations: 0 SET_VALUE,
1 INCREMENT, -1 DECREMENT, 2 PRESS (eyedropper only); disabled refuses.
Numeric SET_VALUE is range-checked, never clamped.
