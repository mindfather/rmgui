#ifndef RMGUI_GESTURE_H
#define RMGUI_GESTURE_H

#include <stddef.h>
#include <stdint.h>
#include "input.h"

typedef struct {
    uint32_t tap_slop, pan_slop, double_tap_slop;
    uint64_t tap_ms, double_tap_ms, long_press_ms;
} rmgui_gesture_config_t;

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

typedef struct {
    unsigned flags;
    uint32_t id;
    int64_t x_q16, y_q16, dx_q16, dy_q16, scale_q16, rotation_q16;
} rmgui_gesture_result_t;

typedef struct {
    uint32_t id;
    int x, y;
} rmgui_gesture_contact_t;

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

int rmgui_gesture_init(rmgui_gesture_t *state,
                       rmgui_gesture_contact_t *contacts, size_t capacity,
                       const rmgui_gesture_config_t *config);

int rmgui_gesture_input(rmgui_gesture_t *state, const rmgui_input_t *event,
                        uint64_t now_ms, rmgui_gesture_result_t *out);

#endif /* RMGUI_GESTURE_H */
