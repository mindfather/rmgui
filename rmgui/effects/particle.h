/* particle.h — particles in a caller-owned pool: spawn from an emitter
 * descriptor with a caller-owned generator, step with physics, paint as
 * rects, streaks or dots. A pool is an array of `capacity` slots the caller
 * owns; a zero slot is free. Nothing is ever written past `capacity`. */
#ifndef RMGUI_PARTICLE_H
#define RMGUI_PARTICLE_H

#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "motion.h"

/* How a particle is painted. */
typedef enum {
    RMGUI_PARTICLE_SHAPE_RECT,   /* w*|cos(spin)| x h rect centred on the position: flutter */
    RMGUI_PARTICLE_SHAPE_STREAK, /* line from the position back along the velocity */
    RMGUI_PARTICLE_SHAPE_DOT     /* w x h rect centred on the position */
} rmgui_particle_shape_t;

/* One slot. life_ms == 0: free. Written by emit and step; readable. */
typedef struct {
    int32_t x_q16, y_q16;    /* px */
    int32_t vx_q16, vy_q16;  /* px/s */
    int32_t spin_turns_q16;  /* wraps */
    int16_t spin_rate;       /* turns_q16 per ms */
    uint16_t age_ms, life_ms;
    uint8_t w, h, shape;     /* px, px, rmgui_particle_shape_t */
    rmgui_color_t color;
} rmgui_particle_t;

/* What one emit spawns; every range is inclusive and drawn uniformly.
 * colors is a borrowed non-NULL array of color_count entries, read only
 * during emit. Count is bounded by UINT32_MAX and SIZE_MAX / sizeof(color);
 * the caller chooses its storage and workload budget. */
typedef struct {
    int32_t x_q16, y_q16;             /* spawn centre, px */
    uint16_t spread_w, spread_h;      /* spawn box around it, px */
    int32_t angle_turns_q16;          /* launch direction: 0 is +x, 16384 is +y (down) */
    int32_t angle_spread_q16;         /* +- half-range, turns, 0..32768 */
    int32_t speed_min, speed_max;     /* px/s, 0 <= min <= max <= 32767 */
    uint16_t life_min_ms, life_max_ms;/* 1 <= min <= max */
    int16_t spin_rate_max;            /* +- turns_q16 per ms, >= 0 */
    uint8_t w_min, w_max, h_min, h_max;
    rmgui_particle_shape_t shape;
    uint32_t color_count;              /* 1..UINT32_MAX */
    const rmgui_color_t *colors;        /* borrowed color_count entries; live during emit */
} rmgui_particle_emitter_t;

/* Forces on a pool. */
typedef struct {
    int32_t gravity_x, gravity_y; /* px/s^2 */
    uint16_t drag;                /* linear drag, 1/256 of the velocity per second */
} rmgui_particle_physics_t;

/*
 * Spawns up to `count` particles into the free slots of pool[0, capacity),
 * lowest index first, drawing from `rng` in a fixed order per particle
 * (position x, y, angle, speed, life, spin rate, w, h, colour). Returns how
 * many it spawned: min(count, free slots). 0, changing nothing, when an
 * argument is NULL, colors is NULL, its byte extent overflows size_t, or
 * the emitter breaks a range above. Emitted slots copy the chosen color
 * and never retain the borrowed palette.
 */
size_t rmgui_particle_emit(rmgui_particle_t *pool, size_t capacity,
                           const rmgui_particle_emitter_t *emitter,
                           rmgui_motion_rng_t *rng, size_t count);

/*
 * Advances every live particle by dt_ms 1 ms substeps: velocity += gravity
 * and -= drag share, position += velocity, spin += spin_rate, age += 1; a
 * particle whose age reaches life_ms becomes a free (all-zero) slot.
 * Velocity and position saturate at the int32 range; spin is kept in
 * [0, 65536). Returns 1 when dt_ms > 0 and any slot was live at the start
 * (it changed), 0 otherwise.
 */
int rmgui_particle_step(rmgui_particle_t *pool, size_t capacity,
                        const rmgui_particle_physics_t *physics, uint16_t dt_ms);

/*
 * Paints every live particle inside `clip` with `mode`, its colour's alpha
 * scaled by ONE - rmgui_motion_ease(fade, age_ms, life_ms). A STREAK runs
 * from the position back streak_ms of travel (rmgui_draw_line's point set).
 */
void rmgui_particle_paint(rmgui_fb_t *fb, rmgui_rect_t clip,
                          const rmgui_particle_t *pool, size_t capacity,
                          rmgui_draw_mode_t mode, rmgui_motion_ease_t fade,
                          uint16_t streak_ms);

#endif /* RMGUI_PARTICLE_H */
