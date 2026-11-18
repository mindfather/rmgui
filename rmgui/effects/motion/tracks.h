#ifndef RMGUI_TRACKS_H
#define RMGUI_TRACKS_H
#include <stddef.h>
#include <stdint.h>
#include "motion.h"
#include "particle.h"
#include "layer.h"

typedef enum {
    RMGUI_TRACK_OFFSET_X, RMGUI_TRACK_OFFSET_Y,
    RMGUI_TRACK_SCALE_X, RMGUI_TRACK_SCALE_Y, RMGUI_TRACK_ROTATION,
    RMGUI_TRACK_OPACITY, RMGUI_TRACK_TINT_R, RMGUI_TRACK_TINT_G,
    RMGUI_TRACK_TINT_B, RMGUI_TRACK_TINT_A,
    RMGUI_TRACK_GLOW_BLUR, RMGUI_TRACK_GLOW_X, RMGUI_TRACK_GLOW_Y,
    RMGUI_TRACK_GLOW_R, RMGUI_TRACK_GLOW_G, RMGUI_TRACK_GLOW_B, RMGUI_TRACK_GLOW_A,
    RMGUI_TRACK_SHADOW_BLUR, RMGUI_TRACK_SHADOW_X, RMGUI_TRACK_SHADOW_Y,
    RMGUI_TRACK_SHADOW_R, RMGUI_TRACK_SHADOW_G, RMGUI_TRACK_SHADOW_B, RMGUI_TRACK_SHADOW_A,
    RMGUI_TRACK_RADIUS_TOP_LEFT, RMGUI_TRACK_RADIUS_TOP_RIGHT,
    RMGUI_TRACK_RADIUS_BOTTOM_RIGHT, RMGUI_TRACK_RADIUS_BOTTOM_LEFT,
    RMGUI_TRACK_USER = 256
} rmgui_track_channel_t;
typedef enum {
    RMGUI_TRACK_HOVER_ENTER, RMGUI_TRACK_HOVER_LEAVE, RMGUI_TRACK_PRESS,
    RMGUI_TRACK_RELEASE, RMGUI_TRACK_FOCUS, RMGUI_TRACK_APPEAR,
    RMGUI_TRACK_DISAPPEAR, RMGUI_TRACK_VALUE_CHANGED, RMGUI_TRACK_IMPACT,
    RMGUI_TRACK_REFUSE, RMGUI_TRACK_REWARD, RMGUI_TRACK_LEVEL_UP
} rmgui_track_trigger_t;
typedef enum { RMGUI_TRACK_OVERRIDE, RMGUI_TRACK_ADD, RMGUI_TRACK_MULTIPLY } rmgui_track_blend_t;
typedef enum { RMGUI_TRACK_TWEEN, RMGUI_TRACK_SPRING, RMGUI_TRACK_KEYFRAMES,
               RMGUI_TRACK_SHAKE, RMGUI_TRACK_WAVE } rmgui_track_kind_t;
typedef struct {
    uint32_t time_ms;
    int32_t value_q16;
    rmgui_motion_ease_t ease;
} rmgui_track_key_t;
typedef struct {
    uint32_t channel, event_id, delay_ms, duration_ms, repeat;
    rmgui_track_kind_t kind;
    rmgui_track_blend_t blend;
    rmgui_motion_ease_t ease;
    int32_t from_q16, to_q16, velocity_q16;
    uint16_t stiffness, damping;
    uint8_t yoyo, hold;
    uint32_t seed;
    rmgui_motion_wave_t wave;
    const rmgui_track_key_t *keys;
    size_t key_count;
    const rmgui_particle_emitter_t *burst;
    size_t burst_count;
} rmgui_track_spec_t;
typedef struct {
    rmgui_track_spec_t spec;
    rmgui_motion_spring_t spring, spring_origin;
    uint64_t age_ms, order;
    uint32_t fraction_q16;
    int32_t value_q16, velocity_q16;
    uint8_t occupied, completed, paused;
} rmgui_track_t;
typedef struct {
    size_t slot;
    uint32_t event_id;
    const rmgui_particle_emitter_t *burst;
    size_t burst_count;
} rmgui_track_event_t;
typedef struct {
    rmgui_track_t *slots;
    size_t capacity;
    rmgui_track_event_t *events;
    size_t event_capacity, event_count;
    uint64_t next_order;
    uint32_t time_scale_q16;
    uint8_t paused;
} rmgui_tracks_t;
typedef enum { RMGUI_TRACK_PARALLEL, RMGUI_TRACK_SEQUENCE } rmgui_track_group_t;
typedef enum { RMGUI_TRACK_FROM_FIRST, RMGUI_TRACK_FROM_LAST, RMGUI_TRACK_FROM_CENTRE } rmgui_track_origin_t;
typedef struct {
    uint32_t trigger;
    const rmgui_track_spec_t *specs;
    size_t count;
    rmgui_track_group_t group;
} rmgui_track_binding_t;

int rmgui_tracks_init(rmgui_tracks_t *tracks, rmgui_track_t *slots, size_t capacity,
                      rmgui_track_event_t *events, size_t event_capacity);
int rmgui_tracks_play(rmgui_tracks_t *tracks, const rmgui_track_spec_t *specs,
                      size_t count, rmgui_track_group_t group, size_t *handles);
int rmgui_tracks_trigger(rmgui_tracks_t *tracks, const rmgui_track_binding_t *bindings,
                         size_t count, uint32_t trigger);
int rmgui_tracks_step(rmgui_tracks_t *tracks, uint16_t dt_ms);
int32_t rmgui_tracks_value(const rmgui_tracks_t *tracks, uint32_t channel, int32_t base_q16);
int rmgui_tracks_retarget(rmgui_tracks_t *tracks, size_t slot, int32_t target_q16, uint32_t duration_ms);
int rmgui_tracks_seek(rmgui_tracks_t *tracks, size_t slot, uint32_t age_ms);
int rmgui_tracks_clear(rmgui_tracks_t *tracks, size_t slot);
int rmgui_tracks_finish(rmgui_tracks_t *tracks);
int rmgui_tracks_stagger(size_t index, size_t count, uint32_t step_ms,
                         rmgui_track_origin_t origin, uint32_t *delay_ms);
int rmgui_tracks_layer(const rmgui_tracks_t *tracks, rmgui_layer_transform_t *transform,
                       rmgui_layer_shadow_t *shadow, rmgui_layer_shadow_t *glow,
                       rmgui_color_t *tint);

typedef enum {
    RMGUI_TRACK_FEEL_SHAKE, RMGUI_TRACK_FEEL_FLASH, RMGUI_TRACK_FEEL_PUNCH,
    RMGUI_TRACK_FEEL_TICKER, RMGUI_TRACK_FEEL_FLOAT_RISE,
    RMGUI_TRACK_FEEL_FLOAT_FADE, RMGUI_TRACK_FEEL_FLOAT_POP,
    RMGUI_TRACK_FEEL_COOLDOWN, RMGUI_TRACK_FEEL_LAG, RMGUI_TRACK_FEEL_COMBO
} rmgui_track_feel_t;
typedef struct {
    rmgui_track_spec_t spec;
    uint16_t duration_divisor, delay_divisor, velocity_factor;
    uint8_t return_to_from;
} rmgui_track_feel_recipe_t;
const rmgui_track_feel_recipe_t *rmgui_tracks_feel_recipe(rmgui_track_feel_t feel);
int rmgui_tracks_feel(rmgui_track_spec_t *out, rmgui_track_feel_t feel,
                      uint32_t channel, int32_t from_q16, int32_t to_q16,
                      uint32_t duration_ms);
int32_t rmgui_tracks_number(int32_t value_q16, int32_t *digit_roll_q16);
#endif
