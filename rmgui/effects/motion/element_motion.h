#ifndef RMGUI_ELEMENT_MOTION_H
#define RMGUI_ELEMENT_MOTION_H

#include <stdint.h>

#include "layer.h"
#include "motion.h"
#include "style.h"

#define RMGUI_ELEMENT_MOTION_HOVER 0x1u
#define RMGUI_ELEMENT_MOTION_PRESSED 0x2u
#define RMGUI_ELEMENT_MOTION_LIFTED 0x4u
#define RMGUI_ELEMENT_MOTION_SHAKE 0x8u
#define RMGUI_ELEMENT_MOTION_REFUSAL 0x10u

typedef struct {
    const char *name;
    unsigned channel;
    rmgui_motion_map_t value, alpha, shadow_offset;
    uint16_t alpha_divisor;
    rmgui_motion_wave_t wave;
    rmgui_motion_ease_t ease;
    rmgui_motion_impulse_t impulse;
    uint16_t full_speed_px_s, idle_ms;
} rmgui_element_motion_recipe_t;

#define RMGUI_ELEMENT_MOTION_RECIPE_COUNT 6
extern const rmgui_element_motion_recipe_t
    rmgui_element_motion_recipes[RMGUI_ELEMENT_MOTION_RECIPE_COUNT];

typedef struct {
    rmgui_motion_spring_t hover, press, lift;
    rmgui_motion_tween_t shake, refusal;
    uint32_t shake_ms, refusal_ms;
    uint32_t refusal_seed;
    unsigned levels;
} rmgui_element_motion_t;

void rmgui_element_motion_init(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style);

int rmgui_element_motion_set_levels(rmgui_element_motion_t *m, unsigned levels);

int rmgui_element_motion_shake(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style);

int rmgui_element_motion_refuse(rmgui_element_motion_t *m,
                                const rmgui_style_motion_resolved_t *style,
                                uint32_t seed);

int rmgui_element_motion_step(rmgui_element_motion_t *m,
                              const rmgui_style_motion_resolved_t *style,
                              uint16_t dt_ms);

int rmgui_element_motion_is_at_rest(const rmgui_element_motion_t *m);

int rmgui_element_motion_is_moving(const rmgui_element_motion_t *m);

int32_t rmgui_element_motion_progress(const rmgui_element_motion_t *m, unsigned channel);

#define RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM 0x1u
#define RMGUI_ELEMENT_MOTION_VISUAL_SHADOW 0x2u

unsigned rmgui_element_motion_visual(const rmgui_element_motion_t *m,
                                     const rmgui_style_resolved_t *rs,
                                     rmgui_corner_radii_t radii,
                                     rmgui_layer_transform_t *t,
                                     rmgui_layer_shadow_t *shadow);

typedef struct {
    rmgui_motion_spring_t lean;
    int32_t travel_px;
    uint32_t sample_ms;
    uint32_t idle_ms;
    uint8_t dragging;
} rmgui_element_sway_t;

void rmgui_element_sway_init(rmgui_element_sway_t *s,
                             const rmgui_style_motion_resolved_t *style);

int rmgui_element_sway_grab(rmgui_element_sway_t *s);

int rmgui_element_sway_drag(rmgui_element_sway_t *s, int dx_px, int scale_percent);

int rmgui_element_sway_release(rmgui_element_sway_t *s);

int rmgui_element_sway_impulse(rmgui_element_sway_t *s, int32_t amplitude_q16);

int rmgui_element_sway_step(rmgui_element_sway_t *s,
                            const rmgui_style_motion_resolved_t *style, uint16_t dt_ms);

int rmgui_element_sway_is_moving(const rmgui_element_sway_t *s);

int32_t rmgui_element_sway_turns_q16(const rmgui_element_sway_t *s, int32_t max_deg_q16);

#endif /* RMGUI_ELEMENT_MOTION_H */
