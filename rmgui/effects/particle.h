#ifndef RMGUI_PARTICLE_H
#define RMGUI_PARTICLE_H

#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "motion.h"

typedef enum {
    RMGUI_PARTICLE_SHAPE_RECT,
    RMGUI_PARTICLE_SHAPE_STREAK,
    RMGUI_PARTICLE_SHAPE_DOT
} rmgui_particle_shape_t;

typedef struct {
    int32_t x_q16, y_q16;
    int32_t vx_q16, vy_q16;
    int32_t spin_turns_q16;
    int16_t spin_rate;
    uint16_t age_ms, life_ms;
    uint8_t w, h, shape;
    rmgui_color_t color;
} rmgui_particle_t;

typedef struct {
    int32_t x_q16, y_q16;
    uint16_t spread_w, spread_h;
    int32_t angle_turns_q16;
    int32_t angle_spread_q16;
    int32_t speed_min, speed_max;
    uint16_t life_min_ms, life_max_ms;
    int16_t spin_rate_max;
    uint8_t w_min, w_max, h_min, h_max;
    rmgui_particle_shape_t shape;
    uint32_t color_count;
    const rmgui_color_t *colors;
} rmgui_particle_emitter_t;

typedef struct {
    int32_t gravity_x, gravity_y;
    uint16_t drag;
} rmgui_particle_physics_t;

size_t rmgui_particle_emit(rmgui_particle_t *pool, size_t capacity,
                           const rmgui_particle_emitter_t *emitter,
                           rmgui_motion_rng_t *rng, size_t count);

int rmgui_particle_step(rmgui_particle_t *pool, size_t capacity,
                        const rmgui_particle_physics_t *physics, uint16_t dt_ms);

void rmgui_particle_paint(rmgui_fb_t *fb, rmgui_rect_t clip,
                          const rmgui_particle_t *pool, size_t capacity,
                          rmgui_draw_mode_t mode, rmgui_motion_ease_t fade,
                          uint16_t streak_ms);

#endif /* RMGUI_PARTICLE_H */
