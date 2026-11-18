# gesture.h contracts

gesture.h — allocation-free, integer-only touch recognition.

## `rmgui_gesture_config_t`

All distances are logical pixels, times are milliseconds. A movement
strictly greater than a slop crosses it; duration limits are inclusive.
Zero is valid for every threshold (long_press_ms == 0 fires immediately).
Configuration is copied by init and stays fixed until the next init.

## `RMGUI_GESTURE_TAP`

Results can combine flags, notably PAN_END | PINCH_BEGIN on a second down.
A tap is reported immediately on release; a qualifying next tap reports
DOUBLE_TAP instead of TAP. LONG_PRESS fires once and prevents a tap, but
movement can still start a pan. Pinch excludes tap/long-press recognition.

## `rmgui_gesture_result_t`

Signed Q16 values use 65536 units per pixel/scale/turn. x/y are the
single-contact position or the two-contact midpoint; dx/dy are translation
from the down position or initial midpoint (not from the previous call).
scale is distance / initial distance, and rotation is the shortest signed
turn from the initial vector, in [-32768,32768). Screen-positive y means
positive rotation is clockwise. Pinch uses the first two contacts; id is
the first contact's ID. Non-pinch scale is 65536 and rotation is zero.
Combined transition flags describe the new pinch geometry. At coincident
positions an active pinch reports scale/rotation zero. Fractional results
truncate toward zero; lengths use normalized integer square root.
Flags zero means no recognized result; other members are then unspecified.
Integer square root and CORDIC make results identical on native and wasm.

## `rmgui_gesture_contact_t`

Caller storage, read-only between calls. No fixed contact limit: provide
capacity entries, all borrowed exclusively until reinitialization.

## `rmgui_gesture_t`

Caller-owned recognizer, initialized by init; members are private state.
No allocation, clock access, callbacks, floating point or global state.
Once either pinch contact lifts, remaining contacts are drained without
starting a new gesture. Extra contacts never replace the original pair.
CANCEL of any known contact cancels the whole gesture, forgets pending
double-tap history and drains the others; it never emits normal END flags.
Coincident pinch contacts wait for a nonzero distance before PINCH_BEGIN.

## `rmgui_gesture_init`

Initialize/reinitialize with capacity &gt; 0 and non-NULL arguments. Refusal
returns -1 without changing state or contact storage. Success returns 0,
discards previous recognition and leaves contact storage untouched.
state, config and contact storage must not overlap.

## `rmgui_gesture_input`

Feed TOUCH_DOWN/MOVE/UP/CANCEL, or event == NULL to advance the clock and
recognize a stationary long press. now_ms must be nondecreasing, including
non-touch calls. Non-touch events are accepted but do not recognize gestures.
The host supplies all times; timer calls are needed without incoming events.
UP/MOVE positions count toward movement before recognition; UP never starts
a long press. Duplicate down, unknown move/up/cancel, exhausted storage,
backward time, uninitialized state, or NULL state/out returns -1, leaving
state, contact storage and *out unchanged. Accepted calls return 0 and write
*out (possibly flags == 0). event/out/state/storage must not overlap.
Threshold crossings cancel a pending tap even if the contact moves back;
double-tap time is measured from previous UP to next DOWN and both taps
must independently satisfy tap_ms/tap_slop. All IDs, including 0, are valid.
