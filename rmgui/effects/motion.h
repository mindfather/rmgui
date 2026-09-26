/* motion.h — values that change over time: easing curves, tweens, damped
 * springs, a periodic wave, smooth noise and a seeded generator. Each is a
 * pure integer function of caller-owned state and a caller-supplied time
 * step: no clock, no allocation, no global state, the same bytes on every
 * target.
 *
 * Fixed point: a `_q16` quantity is signed 16.16 (RMGUI_MOTION_ONE is 1.0).
 * A `_turns_q16` angle counts 1/65536 of a turn, positive clockwise on the
 * y-down framebuffer, and wraps modulo 65536. Time is integer milliseconds.
 *
 * Step protocol: every *_step takes `uint16_t dt_ms` and returns 1 when it
 * changed the state (still moving, or came to rest during this call) and 0
 * when it changed nothing. Stepping by a then by b leaves exactly the state
 * stepping by a + b leaves. */
#ifndef RMGUI_MOTION_H
#define RMGUI_MOTION_H

#include <stdint.h>

#include "geom.h"

/* 1.0 in the 16.16 fixed point every `_q16` quantity uses. */
#define RMGUI_MOTION_ONE 65536

/* Largest spring damping rmgui_motion_spring_init accepts, 1/s. */
#define RMGUI_MOTION_SPRING_DAMPING_MAX 1000

/* An easing curve: progress over normalised time p in [0, 1]. */
typedef enum {
    RMGUI_MOTION_EASE_LINEAR,      /* p */
    RMGUI_MOTION_EASE_IN_QUAD,     /* p^2 */
    RMGUI_MOTION_EASE_OUT_QUAD,    /* 1 - (1-p)^2 */
    RMGUI_MOTION_EASE_IN_OUT_QUAD, /* 2p^2 below 1/2, 1 - 2(1-p)^2 from 1/2 */
    RMGUI_MOTION_EASE_OUT_BACK     /* 1 + c3(p-1)^3 + c1(p-1)^2, c1 = 111514/65536, c3 = c1 + 1 */
} rmgui_motion_ease_t;

/*
 * Progress of `ease` after `elapsed_ms` of `duration_ms`, Q16. With
 * p = floor(min(elapsed, duration) * ONE / duration), each product in the
 * curve's formula is floored to Q16. The result is 0 at elapsed 0, and
 * exactly RMGUI_MOTION_ONE when elapsed >= duration or duration is 0.
 * Every curve but OUT_BACK stays in [0, ONE] and is non-decreasing in
 * elapsed_ms; OUT_BACK overshoots above ONE before it settles. An `ease`
 * outside the enum returns RMGUI_MOTION_ONE.
 */
int32_t rmgui_motion_ease(rmgui_motion_ease_t ease, uint32_t elapsed_ms,
                          uint32_t duration_ms);

/*
 * from + floor(((to - from) * progress_q16 + ONE/2) / ONE), computed in 64
 * bits and saturated to int32. Progress 0 is `from`, ONE is `to`; progress
 * outside [0, ONE] extrapolates.
 */
int32_t rmgui_motion_mix(int32_t from, int32_t to, int32_t progress_q16);

/* Each of r, g, b, a mixed as rmgui_motion_mix, progress clamped to [0, ONE]. */
rmgui_color_t rmgui_motion_mix_color(rmgui_color_t from, rmgui_color_t to,
                                     int32_t progress_q16);

/*
 * A running curve. The host starts one by assignment,
 * (rmgui_motion_tween_t){0, duration_ms, ease}, and reads its progress with
 * rmgui_motion_ease(t.ease, t.elapsed_ms, t.duration_ms).
 */
typedef struct {
    uint32_t elapsed_ms; /* advanced by rmgui_motion_tween_step, never past duration_ms */
    uint32_t duration_ms;
    rmgui_motion_ease_t ease;
} rmgui_motion_tween_t;

/* Advances elapsed_ms by dt_ms, saturating at duration_ms. Returns 1 when
 * elapsed_ms changed, 0 otherwise (finished, dt 0, or NULL). */
int rmgui_motion_tween_step(rmgui_motion_tween_t *tween, uint16_t dt_ms);

/*
 * A damped spring pulling value toward target: acceleration =
 * stiffness * (target - position) - damping * velocity, integrated in 1 ms
 * semi-implicit Euler substeps on 2^-26 px state; each substep moves the
 * position by exactly the velocity, so no sub-unit motion is lost. It comes
 * to rest (position = target exactly, velocity 0) at the first substep
 * where it lies within 1/64 px of the target and moves slower than
 * 1/4 px/s, and it does so for every stiffness and damping init accepts.
 * Positions and targets are within +-32767 px.
 */
typedef struct {
    int64_t position;   /* private: px in 2^-26 units */
    int64_t velocity;   /* private: px per 1 ms substep in 2^-26 units */
    int32_t value_q16;  /* the position rounded to Q16 (saturated); written by init and step */
    int32_t target_q16; /* rest position; the host writes it at any time */
    uint16_t stiffness; /* 1/s^2, >= 1; written by init */
    uint16_t damping;   /* 1/s, 1..RMGUI_MOTION_SPRING_DAMPING_MAX; written by init */
} rmgui_motion_spring_t;

/*
 * Puts `spring` at rest at `value_q16` (target = value) with the given
 * constants. Returns 0; -1, leaving *spring unchanged, when spring is NULL,
 * stiffness is 0, or damping is 0 or above RMGUI_MOTION_SPRING_DAMPING_MAX.
 */
int rmgui_motion_spring_init(rmgui_motion_spring_t *spring, int32_t value_q16,
                             uint16_t stiffness, uint16_t damping);

/*
 * Advances `spring` by dt_ms 1 ms substeps (see the type) and refreshes
 * value_q16. Returns 1 when position or velocity changed, 0 when the spring
 * was at rest on its target for the whole call (or NULL).
 */
int rmgui_motion_spring_step(rmgui_motion_spring_t *spring, uint16_t dt_ms);

/*
 * sin(2*pi * turns_q16 / 65536) in Q16: a 257-entry quarter-wave table of
 * round(sin(i*pi/512) * 65536), linearly interpolated over 64 steps. Exactly
 * 0, ONE, 0, -ONE at 0, 1/4, 1/2 and 3/4 turn; odd; |result| <= ONE. Any
 * int32 wraps. The cosine is rmgui_motion_sine(turns_q16 + 16384).
 */
int32_t rmgui_motion_sine(int32_t turns_q16);

/*
 * Smooth 1-D value noise at x_q16 for `seed`, Q16 in [-ONE, ONE): a hashed
 * lattice value at every integer x, joined by the smoothstep 3f^2 - 2f^3.
 * Continuous in x, equal to the lattice value at integers; the same seed
 * and x give the same value.
 */
int32_t rmgui_motion_noise(uint32_t seed, int32_t x_q16);

/* A seeded generator (xorshift32). Its state is never 0 once seeded. */
typedef struct {
    uint32_t state;
} rmgui_motion_rng_t;

/* Seeds `rng`; seed 0 maps to a fixed nonzero state. NULL is ignored. */
void rmgui_motion_rng_seed(rmgui_motion_rng_t *rng, uint32_t seed);

/* The next 32 random bits, advancing `rng` (shifts 13, 17, 5). NULL returns 0. */
uint32_t rmgui_motion_rng_next(rmgui_motion_rng_t *rng);

#endif /* RMGUI_MOTION_H */
