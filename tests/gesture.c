/* Synthetic touch streams; the same digest is consumed by native/wasm parity. */
#include <rmgui/gesture.h>

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const rmgui_gesture_config_t config = {5, 8, 12, 200, 300, 500};
static uint32_t hash = 2166136261u;

static void hash_value(uint64_t value)
{
    unsigned i;
    for (i = 0; i < 8; ++i) {
        hash ^= (uint8_t)value;
        hash *= 16777619u;
        value >>= 8;
    }
}

static rmgui_gesture_result_t accept(rmgui_gesture_t *state,
                                      const rmgui_input_t *event, uint64_t time,
                                      unsigned flags)
{
    rmgui_gesture_result_t result;
    assert(rmgui_gesture_input(state, event, time, &result) == 0);
    assert(result.flags == flags);
    hash_value(result.flags);
    hash_value(result.id);
    hash_value((uint64_t)result.x_q16);
    hash_value((uint64_t)result.y_q16);
    hash_value((uint64_t)result.dx_q16);
    hash_value((uint64_t)result.dy_q16);
    hash_value((uint64_t)result.scale_q16);
    hash_value((uint64_t)result.rotation_q16);
    return result;
}

static rmgui_gesture_result_t touch(rmgui_gesture_t *state,
                                     rmgui_input_kind_t kind, uint32_t id,
                                     int x, int y, uint64_t time, unsigned flags)
{
    rmgui_input_t event = {.kind = kind, .u.touch = {id, x, y}};
    return accept(state, &event, time, flags);
}

static int close_to(int64_t actual, int64_t expected, int64_t error)
{
    return actual >= expected - error && actual <= expected + error;
}

static void taps(void)
{
    rmgui_gesture_t state;
    rmgui_gesture_contact_t contacts[2];
    rmgui_gesture_result_t result;
    assert(rmgui_gesture_init(&state, contacts, 2, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 0, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 0, 3, 4, 100, 0);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 0, 3, 4, 200,
                   RMGUI_GESTURE_TAP);
    assert(result.id == 0 && result.x_q16 == 3 * 65536);
    assert(result.y_q16 == 4 * 65536 && result.scale_q16 == 65536);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, UINT32_MAX, 15, 4, 500, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, UINT32_MAX, 15, 4, 700,
          RMGUI_GESTURE_DOUBLE_TAP);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, 15, 4, 800, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 1, 15, 4, 801, RMGUI_GESTURE_TAP);
    /* Expired double-tap interval and spatially unrelated taps stay singles. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 2, 15, 4, 1102, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 2, 15, 4, 1103, RMGUI_GESTURE_TAP);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 3, 28, 4, 1104, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 3, 28, 4, 1105, RMGUI_GESTURE_TAP);
    /* A contact cannot leave the tap radius and recover a tap by moving back. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 4, 28, 4, 1106, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 4, 34, 4, 1107, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 4, 28, 4, 1108, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 4, 28, 4, 1109, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 5, 28, 4, 1110, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 5, 28, 4, 1311, 0);
    /* The final UP position participates in slop recognition. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 6, 0, 0, 1400, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 6, 6, 0, 1401, 0);
}

static void long_press_and_pan(void)
{
    rmgui_gesture_t state;
    rmgui_gesture_contact_t contacts[2];
    rmgui_gesture_result_t result;
    rmgui_input_t non_touch = {.kind = RMGUI_INPUT_KIND_POINTER_MOVE};
    uint64_t start = UINT64_MAX - 1000;
    assert(rmgui_gesture_init(&state, contacts, 2, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 7, -10, 20, start, 0);
    accept(&state, NULL, start + 499, 0);
    accept(&state, &non_touch, start + 500, 0);
    result = accept(&state, NULL, start + 500, RMGUI_GESTURE_LONG_PRESS);
    assert(result.x_q16 == -10 * 65536 && result.y_q16 == 20 * 65536);
    accept(&state, NULL, start + 501, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 7, -2, 20, start + 502, 0);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 7, -1, 20, start + 503,
                   RMGUI_GESTURE_PAN_BEGIN);
    assert(result.dx_q16 == 9 * 65536 && result.dy_q16 == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 7, -10, 20, start + 504,
          RMGUI_GESTURE_PAN_UPDATE);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 7, -20, 21, start + 505,
                   RMGUI_GESTURE_PAN_END);
    assert(result.dx_q16 == -10 * 65536 && result.dy_q16 == 65536);
    /* A release can cross the pan threshold and begin/end in one call. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 8, 0, 0, start + 600, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 8, 9, 0, start + 601,
          RMGUI_GESTURE_PAN_BEGIN | RMGUI_GESTURE_PAN_END);
    /* A move observes the long-press clock, but movement beyond tap slop wins. */
    assert(rmgui_gesture_init(&state, contacts, 2, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 8, 0, 0, 0, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 8, 3, 4, 500,
          RMGUI_GESTURE_LONG_PRESS);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 8, 3, 4, 501, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 9, 0, 0, 600, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 9, 6, 0, 1100, 0);
    accept(&state, NULL, 1200, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 9, 6, 0, 1201, 0);
}

static void pinch_and_rotation(void)
{
    rmgui_gesture_t state;
    rmgui_gesture_contact_t contacts[4];
    rmgui_gesture_result_t result;
    assert(rmgui_gesture_init(&state, contacts, 4, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 10, 0, 0, 0, 0);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 11, 10, 0, 1,
                   RMGUI_GESTURE_PINCH_BEGIN);
    assert(result.x_q16 == 5 * 65536 && result.scale_q16 == 65536);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 11, 15, 0, 2,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(result.x_q16 == 15 * 32768 && result.scale_q16 == 98304);
    assert(result.dx_q16 == 5 * 32768);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 11, 0, 20, 3,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(result.scale_q16 == 2 * 65536);
    assert(close_to(result.rotation_q16, 16384, 1));
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 11, -10, 10, 4,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(close_to(result.scale_q16, 92681, 1));
    assert(close_to(result.rotation_q16, 24576, 1));
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 11, 0, -10, 5,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(close_to(result.rotation_q16, -16384, 1));
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 12, 500, 500, 6, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 12, 1000, 1000, 7, 0);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 10, 0, 0, 8,
                   RMGUI_GESTURE_PINCH_END);
    assert(result.id == 10 && result.scale_q16 == 65536);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 11, 20, 0, 9, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 12, 1000, 1000, 10, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 11, 20, 0, 11, 0);
    assert(state.count == 0);
    /* A fresh sequence is usable after all old contacts drain. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 13, 0, 0, 12, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 13, 9, 0, 13,
          RMGUI_GESTURE_PAN_BEGIN);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 14, 19, 0, 14,
                   RMGUI_GESTURE_PAN_END | RMGUI_GESTURE_PINCH_BEGIN);
    assert(result.x_q16 == 14 * 65536 && result.dx_q16 == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 14, 19, 0, 15,
          RMGUI_GESTURE_PINCH_END);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 13, 9, 0, 16, 0);
    /* Coincident contacts defer the baseline, and collapse has neutral rotation. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 15, 0, 0, 17, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 16, 0, 0, 18, 0);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 16, 1, 1, 19,
                   RMGUI_GESTURE_PINCH_BEGIN);
    assert(result.x_q16 == 32768 && result.y_q16 == 32768);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 16, 0, 0, 20,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(result.scale_q16 == 0 && result.rotation_q16 == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 16, 0, 0, 21,
          RMGUI_GESTURE_PINCH_END);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 15, 0, 0, 22, 0);
}

static void cancellation_and_capacity(void)
{
    rmgui_gesture_t state;
    rmgui_gesture_contact_t contacts[300];
    unsigned i;
    assert(rmgui_gesture_init(&state, contacts, 300, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 0, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 0, 0, 0, 1, RMGUI_GESTURE_TAP);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 2, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 0, 0, 0, 3, RMGUI_GESTURE_CANCEL);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 4, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 0, 0, 0, 5, RMGUI_GESTURE_TAP);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 6, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 0, 9, 0, 7, RMGUI_GESTURE_PAN_BEGIN);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 0, 0, 0, 8, RMGUI_GESTURE_CANCEL);
    /* Caller capacity, rather than a library maximum, bounds contact count. */
    for (i = 0; i < 300; ++i)
        touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, i, (int)i, 0, 10 + i,
              i == 1 ? RMGUI_GESTURE_PINCH_BEGIN : 0);
    assert(state.count == 300);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 299, 0, 0, 310,
          RMGUI_GESTURE_CANCEL);
    for (i = 0; i < 299; ++i)
        touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, i, (int)i, 0, 311 + i, 0);
    assert(state.count == 0);
    accept(&state, NULL, 10000, 0);
    /* Canceled coincident contacts do not accidentally begin a pinch. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 0, 0, 0, 10001, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, 0, 0, 10002, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 1, 9, 0, 10003,
          RMGUI_GESTURE_CANCEL);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 0, 0, 0, 10004, 0);
}

static void refusal(rmgui_gesture_t *state, const rmgui_input_t *event,
                    uint64_t time)
{
    rmgui_gesture_t before = *state;
    rmgui_gesture_contact_t contacts[2];
    rmgui_gesture_result_t output, previous;
    assert(state->capacity == 2);
    memcpy(contacts, state->contacts, sizeof contacts);
    memset(&output, 0xa5, sizeof output);
    memcpy(&previous, &output, sizeof output);
    assert(rmgui_gesture_input(state, event, time, &output) == -1);
    assert(memcmp(&before, state, sizeof before) == 0);
    assert(memcmp(contacts, state->contacts, sizeof contacts) == 0);
    assert(memcmp(&previous, &output, sizeof output) == 0);
}

static void refusals(void)
{
    rmgui_gesture_t state = {0}, before;
    rmgui_gesture_contact_t contacts[2] = {{0}};
    rmgui_gesture_result_t output, previous;
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_TOUCH_DOWN,
                           .u.touch = {1, 0, 0}};
    memset(&output, 0xa5, sizeof output);
    memcpy(&previous, &output, sizeof output);
    assert(rmgui_gesture_input(NULL, &event, 0, &output) == -1);
    assert(rmgui_gesture_input(&state, &event, 0, &output) == -1);
    assert(memcmp(&previous, &output, sizeof output) == 0);
    assert(rmgui_gesture_init(&state, contacts, 2, &config) == 0);
    before = state;
    assert(rmgui_gesture_init(NULL, contacts, 2, &config) == -1);
    assert(rmgui_gesture_init(&state, NULL, 2, &config) == -1);
    assert(rmgui_gesture_init(&state, contacts, 0, &config) == -1);
    assert(rmgui_gesture_init(&state, contacts, 2, NULL) == -1);
    assert(rmgui_gesture_init(&state, contacts, SIZE_MAX, &config) == -1);
    assert(rmgui_gesture_input(&state, &event, 0, NULL) == -1);
    assert(memcmp(&before, &state, sizeof state) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, 0, 0, 100, 0);
    refusal(&state, &event, 101); /* duplicate down */
    event.u.touch.id = 2;
    refusal(&state, &event, 99); /* backward time */
    event.kind = RMGUI_INPUT_KIND_TOUCH_MOVE;
    refusal(&state, &event, 101);
    event.kind = RMGUI_INPUT_KIND_TOUCH_UP;
    refusal(&state, &event, 101);
    event.kind = RMGUI_INPUT_KIND_TOUCH_CANCEL;
    refusal(&state, &event, 101);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 2, 10, 0, 101,
          RMGUI_GESTURE_PINCH_BEGIN);
    event.kind = RMGUI_INPUT_KIND_TOUCH_DOWN;
    event.u.touch.id = 3;
    refusal(&state, &event, 102); /* full caller storage */
    refusal(&state, NULL, 100);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 2, 10, 0, 102,
          RMGUI_GESTURE_PINCH_END);
    /* The refused third down did not alter recognition or the clock. */
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 1, 0, 0, 103, 0);
}

static void extremes_and_zero_config(void)
{
    rmgui_gesture_t state;
    rmgui_gesture_contact_t contacts[2];
    rmgui_gesture_result_t result;
    rmgui_gesture_config_t settings = {0};
    assert(rmgui_gesture_init(&state, contacts, 2, &settings) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, 0, 0, 0,
          RMGUI_GESTURE_LONG_PRESS);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 1, 1, 0, 0, RMGUI_GESTURE_PAN_BEGIN);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 1, 1, 0, 0, RMGUI_GESTURE_CANCEL);
    /* Full int-range diagonal distances exceed UINT64_MAX when squared and
     * summed without normalization. Large scale ratios also overflow a naive
     * distance * 65536 numerator. */
    assert(rmgui_gesture_init(&state, contacts, 2, &config) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, INT_MIN, INT_MIN, 0, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 2, INT_MIN + 1, INT_MIN, 1,
          RMGUI_GESTURE_PINCH_BEGIN);
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 2, INT_MAX, INT_MAX, 2,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(result.scale_q16 > INT64_C(4294967295) * 65536);
    assert(close_to(result.rotation_q16, 8192, 1));
    result = touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 2, INT_MIN + 1, INT_MIN, 3,
                   RMGUI_GESTURE_PINCH_UPDATE);
    assert(result.scale_q16 == 65536 && result.rotation_q16 == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 1, 0, 0, 4, RMGUI_GESTURE_CANCEL);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_UP, 2, 0, 0, 5, 0);
    settings = config;
    settings.tap_slop = settings.pan_slop = UINT32_MAX;
    assert(rmgui_gesture_init(&state, contacts, 2, &settings) == 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_DOWN, 1, INT_MIN, INT_MIN, 0, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 1, INT_MAX, INT_MIN, 1, 0);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_MOVE, 1, INT_MAX, INT_MAX, 2,
          RMGUI_GESTURE_PAN_BEGIN);
    touch(&state, RMGUI_INPUT_KIND_TOUCH_CANCEL, 1, 0, 0, 3, RMGUI_GESTURE_CANCEL);
}

int main(int argc, char **argv)
{
    int digest = argc == 2 && strcmp(argv[1], "--digest") == 0;
    if (argc != 1 && !digest)
        return 2;
    taps();
    long_press_and_pan();
    pinch_and_rotation();
    cancellation_and_capacity();
    refusals();
    extremes_and_zero_config();
    if (digest)
        printf("digest=%08lx\n", (unsigned long)hash);
    else
        puts("gesture: taps, timers, pan, pinch/rotate, cancel and caller storage");
    return 0;
}
