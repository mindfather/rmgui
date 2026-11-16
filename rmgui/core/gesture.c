/* gesture.c — caller-owned touch recognition, with deterministic Q16 math. */
#include "gesture.h"

#include <limits.h>

static uint64_t magnitude(int64_t value)
{
    return (uint64_t)(value < 0 ? -value : value);
}

static int beyond(int x, int y, int origin_x, int origin_y, uint32_t slop)
{
    uint64_t dx = magnitude((int64_t)x - origin_x);
    uint64_t dy = magnitude((int64_t)y - origin_y);
    uint64_t limit = (uint64_t)slop * slop;
    return dx > slop || dy > slop || dx * dx > limit - dy * dy;
}

static uint64_t integer_sqrt(uint64_t value)
{
    uint64_t result = 0, bit = UINT64_C(1) << 62;
    while (bit > value)
        bit >>= 2;
    while (bit) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return result;
}

/* Normalize before squaring: two full-range int coordinate differences can
 * require 65 bits. Scaling also preserves fractional lengths for short spans. */
static int64_t distance_q16(int64_t x, int64_t y)
{
    uint64_t a = magnitude(x), b = magnitude(y), largest = a > b ? a : b;
    uint64_t length;
    int shift = 0;
    if (!largest)
        return 0;
    if (largest > INT32_MAX) {
        a >>= 1;
        b >>= 1;
        shift = -1;
    } else {
        while (largest < (UINT64_C(1) << 30)) {
            a <<= 1;
            b <<= 1;
            largest <<= 1;
            ++shift;
        }
    }
    length = integer_sqrt(a * a + b * b);
    return (int64_t)(shift > 16 ? length >> (shift - 16) : length << (16 - shift));
}

/* CORDIC angles are Q32 turns. Division (not signed right shift) makes the
 * negative-vector rounding explicit and portable. Coordinates are 32-bit
 * logical pixels on the supported native/wasm targets. */
static int64_t angle_turns(int64_t x, int64_t y)
{
    static const int32_t angles[] = {
        536870912, 316933406, 167458907, 85004756, 42667331,
        21354465, 10679838, 5340245, 2670163, 1335087,
        667544, 333772, 166886, 83443, 41722, 20861, 10430,
        5215, 2608, 1304, 652, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1
    };
    int64_t angle = 0;
    size_t i;
    if (x < 0) {
        angle = y < 0 ? -INT64_C(2147483648) : INT64_C(2147483648);
        x = -x;
        y = -y;
    }
    x *= INT64_C(16777216);
    y *= INT64_C(16777216);
    for (i = 0; i < sizeof(angles) / sizeof(angles[0]) && y; ++i) {
        int64_t divisor = INT64_C(1) << i;
        int64_t next_x;
        if (y > 0) {
            next_x = x + y / divisor;
            y -= x / divisor;
            angle += angles[i];
        } else {
            next_x = x - y / divisor;
            y += x / divisor;
            angle -= angles[i];
        }
        x = next_x;
    }
    return angle;
}

/* Division with fractional bits, without overflowing numerator * 65536. */
static int64_t ratio_q16(int64_t numerator, int64_t denominator)
{
    uint64_t whole = (uint64_t)(numerator / denominator);
    uint64_t remainder = (uint64_t)(numerator % denominator);
    unsigned fraction = 0, i;
    for (i = 0; i < 16; ++i) {
        remainder *= 2;
        fraction <<= 1;
        if (remainder >= (uint64_t)denominator) {
            remainder -= (uint64_t)denominator;
            fraction |= 1;
        }
    }
    return (int64_t)(whole * 65536 + fraction);
}

static size_t contact_index(const rmgui_gesture_t *state, uint32_t id)
{
    size_t i;
    for (i = 0; i < state->count; ++i)
        if (state->contacts[i].id == id)
            return i;
    return state->count;
}

static void single_result(const rmgui_gesture_t *state,
                          rmgui_gesture_result_t *result)
{
    const rmgui_gesture_contact_t *contact = &state->contacts[0];
    result->id = contact->id;
    result->x_q16 = (int64_t)contact->x * 65536;
    result->y_q16 = (int64_t)contact->y * 65536;
    result->dx_q16 = ((int64_t)contact->x - state->start_x) * 65536;
    result->dy_q16 = ((int64_t)contact->y - state->start_y) * 65536;
    result->scale_q16 = 65536;
}

static void pinch_result(rmgui_gesture_t *state,
                         rmgui_gesture_result_t *result)
{
    const rmgui_gesture_contact_t *first =
        &state->contacts[contact_index(state, state->primary_id)];
    const rmgui_gesture_contact_t *second =
        &state->contacts[contact_index(state, state->pair_id)];
    int64_t x = (int64_t)second->x - first->x;
    int64_t y = (int64_t)second->y - first->y;
    int64_t distance = distance_q16(x, y);
    int64_t angle = angle_turns(x, y), rotation;
    result->id = first->id;
    result->x_q16 = ((int64_t)first->x + second->x) * 32768;
    result->y_q16 = ((int64_t)first->y + second->y) * 32768;
    if (!state->pinching && distance) {
        state->pinching = 1;
        state->pair_x_q16 = result->x_q16;
        state->pair_y_q16 = result->y_q16;
        state->pair_distance_q16 = distance;
        state->pair_angle = angle;
        result->flags |= RMGUI_GESTURE_PINCH_BEGIN;
    }
    if (!state->pinching)
        return;
    result->dx_q16 = result->x_q16 - state->pair_x_q16;
    result->dy_q16 = result->y_q16 - state->pair_y_q16;
    result->scale_q16 = ratio_q16(distance, state->pair_distance_q16);
    /* At zero distance rotation is undefined; report neutral until separated. */
    rotation = distance ? angle - state->pair_angle : 0;
    if (rotation >= INT64_C(2147483648))
        rotation -= INT64_C(4294967296);
    if (rotation < -INT64_C(2147483648))
        rotation += INT64_C(4294967296);
    result->rotation_q16 = rotation / 65536;
}

static void single_movement(rmgui_gesture_t *state,
                            rmgui_gesture_result_t *result)
{
    const rmgui_gesture_contact_t *contact = &state->contacts[0];
    if (beyond(contact->x, contact->y, state->start_x, state->start_y,
               state->config.tap_slop)) {
        state->moved = 1;
        state->tap_pending = 0;
    }
    if (!state->panning &&
        beyond(contact->x, contact->y, state->start_x, state->start_y,
               state->config.pan_slop)) {
        state->panning = 1;
        state->tap_pending = 0;
        result->flags |= RMGUI_GESTURE_PAN_BEGIN;
    } else if (state->panning) {
        result->flags |= RMGUI_GESTURE_PAN_UPDATE;
    }
    single_result(state, result);
}

static void long_press(rmgui_gesture_t *state, uint64_t now_ms,
                       rmgui_gesture_result_t *result)
{
    if (state->count == 1 && !state->multi && !state->draining &&
        !state->moved && !state->panning && !state->long_pressed &&
        now_ms - state->down_ms >= state->config.long_press_ms) {
        state->long_pressed = 1;
        state->tap_pending = 0;
        result->flags |= RMGUI_GESTURE_LONG_PRESS;
        single_result(state, result);
    }
}

int rmgui_gesture_init(rmgui_gesture_t *state,
                       rmgui_gesture_contact_t *contacts, size_t capacity,
                       const rmgui_gesture_config_t *config)
{
    rmgui_gesture_t initial = {0};
    if (!state || !contacts || !config || !capacity ||
        capacity > SIZE_MAX / sizeof(*contacts))
        return -1;
    initial.contacts = contacts;
    initial.capacity = capacity;
    initial.config = *config;
    initial.initialized = 1;
    *state = initial;
    return 0;
}

int rmgui_gesture_input(rmgui_gesture_t *state, const rmgui_input_t *event,
                        uint64_t now_ms, rmgui_gesture_result_t *out)
{
    rmgui_gesture_result_t result = {0};
    size_t index = 0;
    int touch = event && event->kind >= RMGUI_INPUT_KIND_TOUCH_DOWN &&
                event->kind <= RMGUI_INPUT_KIND_TOUCH_CANCEL;
    if (!state || !out || state->initialized != 1 ||
        (state->clock_set && now_ms < state->now_ms))
        return -1;
    if (touch) {
        index = contact_index(state, event->u.touch.id);
        if (event->kind == RMGUI_INPUT_KIND_TOUCH_DOWN) {
            if (index != state->count || state->count == state->capacity)
                return -1;
        } else if (index == state->count) {
            return -1;
        }
    }
    state->now_ms = now_ms;
    state->clock_set = 1;
    if (!event) {
        long_press(state, now_ms, &result);
    } else if (touch && event->kind == RMGUI_INPUT_KIND_TOUCH_DOWN) {
        if (!state->count) {
            state->down_ms = now_ms;
            state->start_x = event->u.touch.x;
            state->start_y = event->u.touch.y;
            state->primary_id = event->u.touch.id;
            state->moved = state->long_pressed = state->panning = 0;
            state->multi = state->pinching = state->draining = 0;
            if (state->tap_pending &&
                (now_ms - state->tap_ms > state->config.double_tap_ms ||
                 beyond(event->u.touch.x, event->u.touch.y,
                        state->tap_x, state->tap_y, state->config.double_tap_slop)))
                state->tap_pending = 0;
        }
        state->contacts[state->count++] = (rmgui_gesture_contact_t){
            event->u.touch.id, event->u.touch.x, event->u.touch.y
        };
        if (state->count == 2 && !state->draining) {
            state->multi = 1;
            state->tap_pending = 0;
            state->pair_id = event->u.touch.id;
            if (state->panning) {
                result.flags |= RMGUI_GESTURE_PAN_END;
                state->panning = 0;
            }
            pinch_result(state, &result);
        } else if (state->count == 1) {
            long_press(state, now_ms, &result);
        }
    } else if (touch) {
        int participating = event->u.touch.id == state->primary_id ||
                            event->u.touch.id == state->pair_id;
        if (event->kind == RMGUI_INPUT_KIND_TOUCH_CANCEL) {
            if (!state->draining) {
                if (state->multi && state->count >= 2)
                    pinch_result(state, &result);
                else
                    single_result(state, &result);
                result.flags = RMGUI_GESTURE_CANCEL;
            }
            state->tap_pending = 0;
            state->draining = 1;
            state->panning = state->pinching = 0;
        } else {
            state->contacts[index].x = event->u.touch.x;
            state->contacts[index].y = event->u.touch.y;
            if (!state->draining && state->multi && participating) {
                int was_pinching = (int)state->pinching;
                pinch_result(state, &result);
                if (event->kind == RMGUI_INPUT_KIND_TOUCH_UP) {
                    if (state->pinching)
                        result.flags |= RMGUI_GESTURE_PINCH_END;
                    state->draining = 1;
                    state->pinching = 0;
                } else if (was_pinching) {
                    result.flags |= RMGUI_GESTURE_PINCH_UPDATE;
                }
            } else if (!state->draining && !state->multi) {
                single_movement(state, &result);
                if (event->kind == RMGUI_INPUT_KIND_TOUCH_UP) {
                    result.flags &= ~RMGUI_GESTURE_PAN_UPDATE;
                    if (state->panning) {
                        result.flags |= RMGUI_GESTURE_PAN_END;
                    } else if (!state->moved && !state->long_pressed &&
                               now_ms - state->down_ms <= state->config.tap_ms) {
                        if (state->tap_pending) {
                            result.flags |= RMGUI_GESTURE_DOUBLE_TAP;
                            state->tap_pending = 0;
                        } else {
                            result.flags |= RMGUI_GESTURE_TAP;
                            state->tap_pending = 1;
                            state->tap_ms = now_ms;
                            state->tap_x = event->u.touch.x;
                            state->tap_y = event->u.touch.y;
                        }
                    } else {
                        state->tap_pending = 0;
                    }
                } else {
                    long_press(state, now_ms, &result);
                }
            }
        }
        if (event->kind == RMGUI_INPUT_KIND_TOUCH_UP ||
            event->kind == RMGUI_INPUT_KIND_TOUCH_CANCEL) {
            if (index + 1 != state->count)
                state->contacts[index] = state->contacts[state->count - 1];
            --state->count;
        }
    }
    *out = result;
    return 0;
}
