# toggle.h contracts

Integer-only switch, optional mixed state, caller-resolved styling.

## `rmgui_toggle_t`

Public value/states are readable. Set DISABLED through states; input owns
HOVER/PRESSED/FOCUSED, the host may also set FOCUSED. Other fields private.
No allocation, borrowed label or retained input pointer. Position is
0..65535 (OFF=0, ON=65535, MIXED=32768).

## `rmgui_toggle_init`

Status functions return 0, or -1 with self unchanged for NULL/invalid enum,
invalid invariant or MIXED when allow_mixed=0. allow_mixed must be 0 or 1.
Init is instantaneous. Set restarts a damped motion.h spring
from the displayed position; duration_ms maps its 500 ms canonical spring
trajectory onto caller time. duration_ms=0 or reduced_motion is instant.
Set cancels capture. Repeated set does not restart its transition.

## `rmgui_toggle_tick`

Advance by host delta, never wall clock. Canonical spring time is
floor(500*elapsed/duration), advanced by integer 1 ms motion substeps.
Clamps to the knob track and reaches the exact endpoint at duration.
Returns 1 iff position changed, 0 otherwise (including invalid self).

## `rmgui_toggle_measure`

Resolved extension properties, all caller-owned: LENGTH track-width,
track-height, knob-inset, label-gap; INT font-px, transition-ms; COLOR off,
on, mixed, knob, border, text. Width &gt; height &gt;= 2, inset &gt;=0 with
2*inset &lt; height, gap &gt;=0, font-px &gt;=1, transition-ms &gt;=0. Optional COLOR
focus outlines the whole element when focused. Property IDs/class name are
unrestricted; matching uses names. Missing/wrong/invalid required geometry
returns empty geometry/measure, zero input, or paints nothing. Missing
required colors only affects painters. Label NULL means empty. Label is
single-line UTF-8, not retained. Label side changes track placement, never
input semantics; the entire rect is clickable. Size/geometry arithmetic
saturates measure at INT_MAX; overflowing rect endpoints are refused.

## `rmgui_toggle_input`

SPACE/ENTER and a primary click toggle OFF&lt;-&gt;ON (MIXED-&gt;ON). Press captures;
release outside cancels a click. Horizontal drag &gt;=3 pixels selects OFF/ON
by the dragged knob midpoint, including release outside. Preview position
follows the drag; value commits only on release. Touch uses the same path
with one owning ID, ignoring other touches. LEAVE/CANCEL/FOCUS_OUT cancel
preview and restore the committed value via transition. Disabled primary
press reports REFUSED, and disabled state cancels capture. CHANGE.value is
the new enum. Caller routes keys only when focused. reduced_motion is used
for every transition. Input uses no clock; host calls tick independently.

## `rmgui_toggle_paint_to`

Pure CPU/RECORD painters share clipping and geometry. Track uses committed
value's off/on/mixed color; knob uses animated position. RECORD labels need
prepared glyphs, as rmgui_paint_text_to; no implicit preparation/allocation.
CPU labels follow font.h's existing cache contract: warm glyphs before
painting when allocation-free CPU painting is required. NULL font omits
label only. Invalid self/style/geometry paints nothing.
