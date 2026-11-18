# particle.h contracts

particle.h — particles in a caller-owned pool: spawn from an emitter
descriptor with a caller-owned generator, step with physics, paint as
rects, streaks or dots. A pool is an array of `capacity` slots the caller
owns; a zero slot is free. Nothing is ever written past `capacity`.

## `rmgui_particle_shape_t`

How a particle is painted.

## `RMGUI_PARTICLE_SHAPE_RECT`

w*|cos(spin)| x h rect centred on the position: flutter

## `RMGUI_PARTICLE_SHAPE_STREAK`

line from the position back along the velocity

## `RMGUI_PARTICLE_SHAPE_DOT`

w x h rect centred on the position

## `rmgui_particle_t`

One slot. life_ms == 0: free. Written by emit and step; readable.

## `rmgui_particle_t.x_q16`, `rmgui_particle_t.y_q16`

px

## `rmgui_particle_t.vx_q16`, `rmgui_particle_t.vy_q16`

px/s

## `rmgui_particle_t.spin_turns_q16`

wraps

## `rmgui_particle_t.spin_rate`

turns_q16 per ms

## `rmgui_particle_t.w`, `rmgui_particle_t.h`, `rmgui_particle_t.shape`

px, px, rmgui_particle_shape_t

## `rmgui_particle_emitter_t`

What one emit spawns; every range is inclusive and drawn uniformly.
colors is a borrowed non-NULL array of color_count entries, read only
during emit. Count is bounded by UINT32_MAX and SIZE_MAX / sizeof(color);
the caller chooses its storage and workload budget.

## `rmgui_particle_emitter_t.x_q16`, `rmgui_particle_emitter_t.y_q16`

spawn centre, px

## `rmgui_particle_emitter_t.spread_w`, `rmgui_particle_emitter_t.spread_h`

spawn box around it, px

## `rmgui_particle_emitter_t.angle_turns_q16`

launch direction: 0 is +x, 16384 is +y (down)

## `rmgui_particle_emitter_t.angle_spread_q16`

+- half-range, turns, 0..32768

## `rmgui_particle_emitter_t.speed_min`, `rmgui_particle_emitter_t.speed_max`

px/s, 0 &lt;= min &lt;= max &lt;= 32767

## `rmgui_particle_emitter_t.life_min_ms`, `rmgui_particle_emitter_t.life_max_ms`

1 &lt;= min &lt;= max

## `rmgui_particle_emitter_t.spin_rate_max`

+- turns_q16 per ms, &gt;= 0

## `rmgui_particle_emitter_t.color_count`

1..UINT32_MAX

## `rmgui_particle_emitter_t.colors`

borrowed color_count entries; live during emit

## `rmgui_particle_physics_t`

Forces on a pool.

## `rmgui_particle_physics_t.gravity_x`, `rmgui_particle_physics_t.gravity_y`

px/s^2

## `rmgui_particle_physics_t.drag`

linear drag, 1/256 of the velocity per second

## `rmgui_particle_emit`

Spawns up to `count` particles into the free slots of pool[0, capacity),
lowest index first, drawing from `rng` in a fixed order per particle
(position x, y, angle, speed, life, spin rate, w, h, colour). Returns how
many it spawned: min(count, free slots). 0, changing nothing, when an
argument is NULL, colors is NULL, its byte extent overflows size_t, or
the emitter breaks a range above. Emitted slots copy the chosen color
and never retain the borrowed palette.

## `rmgui_particle_step`

Advances every live particle by dt_ms 1 ms substeps: velocity += gravity
and -= drag share, position += velocity, spin += spin_rate, age += 1; a
particle whose age reaches life_ms becomes a free (all-zero) slot.
Velocity and position saturate at the int32 range; spin is kept in
[0, 65536). Returns 1 when dt_ms &gt; 0 and any slot was live at the start
(it changed), 0 otherwise.

## `rmgui_particle_paint`

Paints every live particle inside `clip` with `mode`, its colour's alpha
scaled by ONE - rmgui_motion_ease(fade, age_ms, life_ms). A STREAK runs
from the position back streak_ms of travel (rmgui_draw_line's point set).
