#ifndef RMGUI_MOTION_H
#define RMGUI_MOTION_H

#include <stdint.h>

#include "geom.h"

#define RMGUI_MOTION_ONE 65536

typedef enum {
    RMGUI_MOTION_EASE_LINEAR,
    RMGUI_MOTION_EASE_IN_QUAD,
    RMGUI_MOTION_EASE_OUT_QUAD,
    RMGUI_MOTION_EASE_IN_OUT_QUAD,
    RMGUI_MOTION_EASE_OUT_BACK
} rmgui_motion_ease_t;

int32_t rmgui_motion_ease(rmgui_motion_ease_t ease, uint32_t elapsed_ms,
                          uint32_t duration_ms);

int32_t rmgui_motion_mix(int32_t from, int32_t to, int32_t progress_q16);

rmgui_color_t rmgui_motion_mix_color(rmgui_color_t from, rmgui_color_t to,
                                     int32_t progress_q16);

typedef struct {
    uint32_t elapsed_ms;
    uint32_t duration_ms;
    rmgui_motion_ease_t ease;
} rmgui_motion_tween_t;

int rmgui_motion_tween_step(rmgui_motion_tween_t *tween, uint16_t dt_ms);

int rmgui_motion_tween_retime(rmgui_motion_tween_t *tween, uint32_t duration_ms);

int rmgui_motion_tween_phase_step(rmgui_motion_tween_t *tween,
                                  uint32_t *phase_ms, uint16_t dt_ms);

typedef struct {
    int32_t from, to;
    uint16_t divisor;
} rmgui_motion_map_t;

int32_t rmgui_motion_map(const rmgui_motion_map_t *map, int32_t input);

typedef enum { RMGUI_MOTION_WAVE_SINE, RMGUI_MOTION_WAVE_NOISE } rmgui_motion_wave_kind_t;

typedef struct {
    rmgui_motion_wave_kind_t kind;
    uint32_t period_ms;
} rmgui_motion_wave_t;

int32_t rmgui_motion_wave(const rmgui_motion_wave_t *wave,
                          const rmgui_motion_tween_t *envelope,
                          uint32_t phase_ms, uint32_t seed, int32_t amplitude);

typedef struct {
    int64_t position;
    int64_t velocity;
    int64_t damping_remainder;
    int32_t value_q16;
    int32_t target_q16;
    uint16_t stiffness;
    uint16_t damping;
} rmgui_motion_spring_t;

int rmgui_motion_spring_init(rmgui_motion_spring_t *spring, int32_t value_q16,
                             uint16_t stiffness, uint16_t damping);

int rmgui_motion_spring_step(rmgui_motion_spring_t *spring, uint16_t dt_ms);

typedef struct {
    uint16_t units;
    int32_t limit_q16;
} rmgui_motion_impulse_t;

int rmgui_motion_spring_impulse(rmgui_motion_spring_t *spring,
                                const rmgui_motion_impulse_t *impulse,
                                int32_t amplitude_q16);

int32_t rmgui_motion_sine(int32_t turns_q16);

int32_t rmgui_motion_noise(uint32_t seed, int32_t x_q16);

typedef struct {
    uint32_t state;
} rmgui_motion_rng_t;

void rmgui_motion_rng_seed(rmgui_motion_rng_t *rng, uint32_t seed);

uint32_t rmgui_motion_rng_next(rmgui_motion_rng_t *rng);

#endif /* RMGUI_MOTION_H */
