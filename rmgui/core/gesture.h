/* gesture.h — allocation-free, integer-only touch recognition. */
#ifndef RMGUI_GESTURE_H
#define RMGUI_GESTURE_H

#include <stddef.h>
#include <stdint.h>
#include "input.h"

/* All distances are logical pixels, times are milliseconds. A movement
 * strictly greater than a slop crosses it; duration limits are inclusive.
 * Zero is valid for every threshold (long_press_ms == 0 fires immediately).
 * Configuration is copied by init and stays fixed until the next init. */
typedef struct {
    uint32_t tap_slop, pan_slop, double_tap_slop;
    uint64_t tap_ms, double_tap_ms, long_press_ms;
} rmgui_gesture_config_t;

/* Results can combine flags, notably PAN_END | PINCH_BEGIN on a second down.
 * A tap is reported immediately on release; a qualifying next tap reports
 * DOUBLE_TAP instead of TAP. LONG_PRESS fires once and prevents a tap, but
 * movement can still start a pan. Pinch excludes tap/long-press recognition. */
#define RMGUI_GESTURE_TAP          (1u << 0)
#define RMGUI_GESTURE_DOUBLE_TAP   (1u << 1)
#define RMGUI_GESTURE_LONG_PRESS   (1u << 2)
#define RMGUI_GESTURE_PAN_BEGIN    (1u << 3)
#define RMGUI_GESTURE_PAN_UPDATE   (1u << 4)
#define RMGUI_GESTURE_PAN_END      (1u << 5)
#define RMGUI_GESTURE_PINCH_BEGIN  (1u << 6)
#define RMGUI_GESTURE_PINCH_UPDATE (1u << 7)
#define RMGUI_GESTURE_PINCH_END    (1u << 8)
#define RMGUI_GESTURE_CANCEL       (1u << 9)

/* Signed Q16 values use 65536 units per pixel/scale/turn. x/y are the
 * single-contact position or the two-contact midpoint; dx/dy are translation
 * from the down position or initial midpoint (not from the previous call).
 * scale is distance / initial distance, and rotation is the shortest signed
 * turn from the initial vector, in [-32768,32768). Screen-positive y means
 * positive rotation is clockwise. Pinch uses the first two contacts; id is
 * the first contact's ID. Non-pinch scale is 65536 and rotation is zero.
 * Combined transition flags describe the new pinch geometry. At coincident
 * positions an active pinch reports scale/rotation zero. Fractional results
 * truncate toward zero; lengths use normalized integer square root.
 * Flags zero means no recognized result; other members are then unspecified.
 * Integer square root and CORDIC make results identical on native and wasm. */
typedef struct {
    unsigned flags;
    uint32_t id;
    int64_t x_q16, y_q16, dx_q16, dy_q16, scale_q16, rotation_q16;
} rmgui_gesture_result_t;

/* Caller storage, read-only between calls. No fixed contact limit: provide
 * capacity entries, all borrowed exclusively until reinitialization. */
typedef struct {
    uint32_t id;
    int x, y;
} rmgui_gesture_contact_t;

/* Caller-owned recognizer, initialized by init; members are private state.
 * No allocation, clock access, callbacks, floating point or global state.
 * Once either pinch contact lifts, remaining contacts are drained without
 * starting a new gesture. Extra contacts never replace the original pair.
 * CANCEL of any known contact cancels the whole gesture, forgets pending
 * double-tap history and drains the others; it never emits normal END flags.
 * Coincident pinch contacts wait for a nonzero distance before PINCH_BEGIN. */
typedef struct {
    rmgui_gesture_contact_t *contacts;
    size_t capacity, count;
    rmgui_gesture_config_t config;
    uint64_t now_ms, down_ms, tap_ms;
    int start_x, start_y, tap_x, tap_y;
    int64_t pair_x_q16, pair_y_q16, pair_distance_q16, pair_angle;
    uint32_t primary_id, pair_id;
    unsigned initialized, clock_set, moved, long_pressed, panning;
    unsigned multi, pinching, draining, tap_pending;
} rmgui_gesture_t;

/* Initialize/reinitialize with capacity > 0 and non-NULL arguments. Refusal
 * returns -1 without changing state or contact storage. Success returns 0,
 * discards previous recognition and leaves contact storage untouched.
 * state, config and contact storage must not overlap. */
int rmgui_gesture_init(rmgui_gesture_t *state,
                       rmgui_gesture_contact_t *contacts, size_t capacity,
                       const rmgui_gesture_config_t *config);

/* Feed TOUCH_DOWN/MOVE/UP/CANCEL, or event == NULL to advance the clock and
 * recognize a stationary long press. now_ms must be nondecreasing, including
 * non-touch calls. Non-touch events are accepted but do not recognize gestures.
 * The host supplies all times; timer calls are needed without incoming events.
 * UP/MOVE positions count toward movement before recognition; UP never starts
 * a long press. Duplicate down, unknown move/up/cancel, exhausted storage,
 * backward time, uninitialized state, or NULL state/out returns -1, leaving
 * state, contact storage and *out unchanged. Accepted calls return 0 and write
 * *out (possibly flags == 0). event/out/state/storage must not overlap.
 * Threshold crossings cancel a pending tap even if the contact moves back;
 * double-tap time is measured from previous UP to next DOWN and both taps
 * must independently satisfy tap_ms/tap_slop. All IDs, including 0, are valid. */
int rmgui_gesture_input(rmgui_gesture_t *state, const rmgui_input_t *event,
                        uint64_t now_ms, rmgui_gesture_result_t *out);

#endif /* RMGUI_GESTURE_H */
