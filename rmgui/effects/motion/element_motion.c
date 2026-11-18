/*
 * element_motion.c — the level springs, trigger shakes and composed visual
 * of element_motion.h, and its drag sway. Integer-only Q16: products that
 * can exceed 31 bits are int64_t.
 */
#include "element_motion.h"

#include <stddef.h>

#define ONE RMGUI_MOTION_ONE

const rmgui_element_motion_recipe_t
    rmgui_element_motion_recipes[RMGUI_ELEMENT_MOTION_RECIPE_COUNT] = {
    {.name = "Hover glow", .channel = RMGUI_ELEMENT_MOTION_HOVER,
     .value = {0, ONE, 16}, .alpha = {0, 3, 16}, .alpha_divisor = 8},
    {.name = "Press pop", .channel = RMGUI_ELEMENT_MOTION_PRESSED,
     .value = {ONE, ONE, 16}},
    {.name = "Lift scale and shadow", .channel = RMGUI_ELEMENT_MOTION_LIFTED,
     .value = {ONE, ONE, 16}, .alpha = {0, 1, 16}, .alpha_divisor = 1,
     .shadow_offset = {2, 14, 16}},
    {.name = "Attention sine shake", .channel = RMGUI_ELEMENT_MOTION_SHAKE,
     .wave = {RMGUI_MOTION_WAVE_SINE, 72}, .ease = RMGUI_MOTION_EASE_OUT_QUAD},
    {.name = "Refusal noise shake", .channel = RMGUI_ELEMENT_MOTION_REFUSAL,
     .wave = {RMGUI_MOTION_WAVE_NOISE, 36}, .ease = RMGUI_MOTION_EASE_OUT_QUAD},
    {.name = "Drag sway, settle and impulse", .value = {0, ONE, 16},
     .impulse = {16, 16 * ONE}, .full_speed_px_s = 1000, .idle_ms = 50},
};

#define HOVER_RECIPE (&rmgui_element_motion_recipes[0])
#define PRESS_RECIPE (&rmgui_element_motion_recipes[1])
#define LIFT_RECIPE (&rmgui_element_motion_recipes[2])
#define SHAKE_RECIPE (&rmgui_element_motion_recipes[3])
#define REFUSAL_RECIPE (&rmgui_element_motion_recipes[4])
#define SWAY_RECIPE (&rmgui_element_motion_recipes[5])

/* Each binding names a spring in the caller-owned state and its recipe. */
static const size_t LEVEL_OFFSETS[] = {
    offsetof(rmgui_element_motion_t, hover),
    offsetof(rmgui_element_motion_t, press),
    offsetof(rmgui_element_motion_t, lift),
};

static rmgui_motion_spring_t *level_spring(rmgui_element_motion_t *m, size_t index)
{
    return (rmgui_motion_spring_t *)((unsigned char *)m + LEVEL_OFFSETS[index]);
}

/* layer.h's transform scale range. */
#define SCALE_MIN_Q16 (ONE / 256)
#define SCALE_MAX_Q16 (64 * ONE)

/* The largest whole-pixel offset whose Q16 fits int32. */
#define OFFSET_MAX_PX 32767

#define LEVELS_ALL \
    (RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED | RMGUI_ELEMENT_MOTION_LIFTED)

static int clamp(int64_t value, int64_t lo, int64_t hi)
{
    return (int)(value < lo ? lo : value > hi ? hi : value);
}

/* value * percent / 100, rounded half away from zero. */
static int scaled(int value, int percent)
{
    int64_t magnitude = value < 0 ? -(int64_t)value : (int64_t)value;
    int64_t device = (magnitude * percent + 50) / 100;
    return (int)(value < 0 ? -device : device);
}

/* Writes style's constants, clamped into what rmgui_motion_spring_init
 * accepts, keeping position and velocity. */
static void apply_constants(rmgui_motion_spring_t *spring,
                            const rmgui_style_motion_resolved_t *style)
{
    spring->stiffness = style->spring_stiffness == 0 ? 1 : style->spring_stiffness;
    spring->damping = style->spring_damping == 0 ? 1 : style->spring_damping;
}

static void spring_rest_at_zero(rmgui_motion_spring_t *spring,
                                const rmgui_style_motion_resolved_t *style)
{
    *spring = (rmgui_motion_spring_t){.stiffness = 1, .damping = 1};
    apply_constants(spring, style);
}

/* 1 while `spring` is off its target or moving: a copy stepped by 1 ms
 * reports a change exactly then. */
static int spring_moving(const rmgui_motion_spring_t *spring)
{
    rmgui_motion_spring_t probe = *spring;
    return rmgui_motion_spring_step(&probe, 1);
}

static int tween_running(const rmgui_motion_tween_t *t)
{
    return t->elapsed_ms < t->duration_ms;
}


void rmgui_element_motion_init(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style)
{
    if (m == NULL || style == NULL)
        return;
    for (size_t i = 0; i < sizeof LEVEL_OFFSETS / sizeof LEVEL_OFFSETS[0]; ++i)
        spring_rest_at_zero(level_spring(m, i), style);
    m->shake = (rmgui_motion_tween_t){0, 0, SHAKE_RECIPE->ease};
    m->refusal = (rmgui_motion_tween_t){0, 0, REFUSAL_RECIPE->ease};
    m->shake_ms = 0;
    m->refusal_ms = 0;
    m->refusal_seed = 0;
    m->levels = 0;
}

int rmgui_element_motion_set_levels(rmgui_element_motion_t *m, unsigned levels)
{
    unsigned held = levels & LEVELS_ALL;
    if (m == NULL || m->levels == held)
        return 0;
    m->levels = held;
    for (size_t i = 0; i < sizeof LEVEL_OFFSETS / sizeof LEVEL_OFFSETS[0]; ++i)
        level_spring(m, i)->target_q16 = (held & rmgui_element_motion_recipes[i].channel)
            ? rmgui_element_motion_recipes[i].value.divisor * ONE : 0;
    return 1;
}

int rmgui_element_motion_shake(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style)
{
    if (m == NULL || style == NULL || style->press_shake_amplitude_px == 0 ||
        style->press_shake_duration_ms == 0)
        return 0;
    m->shake = (rmgui_motion_tween_t){0, style->press_shake_duration_ms,
                                      SHAKE_RECIPE->ease};
    m->shake_ms = 0;
    return 1;
}

int rmgui_element_motion_refuse(rmgui_element_motion_t *m,
                                const rmgui_style_motion_resolved_t *style,
                                uint32_t seed)
{
    if (m == NULL || style == NULL || style->refusal_shake_amplitude_px == 0 ||
        style->refusal_shake_duration_ms == 0)
        return 0;
    m->refusal = (rmgui_motion_tween_t){0, style->refusal_shake_duration_ms,
                                        REFUSAL_RECIPE->ease};
    m->refusal_ms = 0;
    m->refusal_seed = seed;
    return 1;
}


int rmgui_element_motion_step(rmgui_element_motion_t *m,
                              const rmgui_style_motion_resolved_t *style,
                              uint16_t dt_ms)
{
    int changed = 0;
    if (m == NULL || style == NULL)
        return 0;
    for (size_t i = 0; i < sizeof LEVEL_OFFSETS / sizeof LEVEL_OFFSETS[0]; ++i) {
        rmgui_motion_spring_t *spring = level_spring(m, i);
        apply_constants(spring, style);
        changed |= rmgui_motion_spring_step(spring, dt_ms);
    }
    changed |= rmgui_motion_tween_retime(&m->shake, style->press_shake_duration_ms);
    changed |= rmgui_motion_tween_retime(&m->refusal, style->refusal_shake_duration_ms);
    changed |= rmgui_motion_tween_phase_step(&m->shake, &m->shake_ms, dt_ms);
    changed |= rmgui_motion_tween_phase_step(&m->refusal, &m->refusal_ms, dt_ms);
    return changed;
}

int rmgui_element_motion_is_moving(const rmgui_element_motion_t *m)
{
    if (m == NULL)
        return 0;
    return spring_moving(&m->hover) || spring_moving(&m->press) ||
           spring_moving(&m->lift) || tween_running(&m->shake) ||
           tween_running(&m->refusal);
}

int rmgui_element_motion_is_at_rest(const rmgui_element_motion_t *m)
{
    if (m == NULL)
        return 0;
    return m->levels == 0 && m->hover.target_q16 == 0 && m->press.target_q16 == 0 &&
           m->lift.target_q16 == 0 && !rmgui_element_motion_is_moving(m);
}

int32_t rmgui_element_motion_progress(const rmgui_element_motion_t *m, unsigned channel)
{
    if (m == NULL)
        return 0;
    switch (channel) {
    case RMGUI_ELEMENT_MOTION_HOVER:
        return m->hover.value_q16 / HOVER_RECIPE->value.divisor;
    case RMGUI_ELEMENT_MOTION_PRESSED:
        return m->press.value_q16 / PRESS_RECIPE->value.divisor;
    case RMGUI_ELEMENT_MOTION_LIFTED:
        return m->lift.value_q16 / LIFT_RECIPE->value.divisor;
    case RMGUI_ELEMENT_MOTION_SHAKE:
        return rmgui_motion_ease(m->shake.ease, m->shake.elapsed_ms, m->shake.duration_ms);
    case RMGUI_ELEMENT_MOTION_REFUSAL:
        return rmgui_motion_ease(m->refusal.ease, m->refusal.elapsed_ms, m->refusal.duration_ms);
    default:
        return 0;
    }
}


/* mix(ONE, pop, p_press) * mix(ONE, lift, p_lift) / ONE, rounded, in range. */
static int32_t element_scale(const rmgui_element_motion_t *m,
                             const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_map_t pop_map = PRESS_RECIPE->value, lift_map = LIFT_RECIPE->value;
    pop_map.to = style->press_pop_scale_q16;
    lift_map.to = style->lift_scale_q16;
    int64_t pop = rmgui_motion_map(&pop_map, m->press.value_q16);
    int64_t lift = rmgui_motion_map(&lift_map, m->lift.value_q16);
    int64_t product = pop * lift;
    int64_t rounded = (product >= 0 ? product + ONE / 2 : product - ONE / 2) / ONE;
    return clamp(rounded, SCALE_MIN_Q16, SCALE_MAX_Q16);
}

/* Colour endpoints stay live; the map's staged rounding stays authored. */
static uint8_t recipe_alpha(const rmgui_element_motion_recipe_t *recipe,
                             rmgui_color_t color, int32_t spring_value)
{
    rmgui_motion_map_t map = recipe->alpha;
    int32_t value;
    map.to *= color.a;
    value = rmgui_motion_map(&map, spring_value);
    return (uint8_t)clamp(value < 0 ? 0 :
        (value + recipe->alpha_divisor / 2) / recipe->alpha_divisor, 0, 255);
}

/* Fills *shadow with the casting lift shadow, else the casting hover glow,
 * else a non-casting shadow. Returns 1 when it casts. */
static int element_shadow(const rmgui_element_motion_t *m,
                          const rmgui_style_motion_resolved_t *style,
                          rmgui_corner_radii_t radii, int scale_percent,
                          rmgui_layer_shadow_t *shadow)
{
    uint8_t lift_alpha = m->lift.value_q16 > 0
        ? recipe_alpha(LIFT_RECIPE, style->lift_shadow, m->lift.value_q16) : 0;
    uint8_t glow_alpha = m->hover.value_q16 > 0 && style->hover_glow_blur_px > 0
        ? recipe_alpha(HOVER_RECIPE, style->hover_glow, m->hover.value_q16) : 0;

    *shadow = (rmgui_layer_shadow_t){0, 0, radii, 0, {0, 0, 0, 0},
                                     RMGUI_DRAW_MODE_OVER};
    if (lift_alpha > 0) {
        rmgui_motion_map_t offset = LIFT_RECIPE->shadow_offset;
        offset.from = scaled(offset.from, scale_percent);
        offset.to = scaled(offset.to, scale_percent);
        shadow->offset_y = rmgui_motion_map(&offset, m->lift.value_q16);
        shadow->blur_px = style->lift_shadow_blur_px < 0 ? 0 : style->lift_shadow_blur_px;
        shadow->color = style->lift_shadow;
        shadow->color.a = lift_alpha;
        return 1;
    }
    if (glow_alpha > 0) {
        shadow->blur_px = style->hover_glow_blur_px;
        shadow->color = style->hover_glow;
        shadow->color.a = glow_alpha;
        shadow->mode = RMGUI_DRAW_MODE_ADD;
        return 1;
    }
    return 0;
}

unsigned rmgui_element_motion_visual(const rmgui_element_motion_t *m,
                                     const rmgui_style_resolved_t *rs,
                                     rmgui_corner_radii_t radii,
                                     rmgui_layer_transform_t *t,
                                     rmgui_layer_shadow_t *shadow)
{
    static const rmgui_layer_transform_t IDENTITY = RMGUI_LAYER_IDENTITY;
    unsigned flags = 0;
    int offset_px, scale_percent;

    if (t == NULL || shadow == NULL)
        return 0;
    if (radii.top_left < 0) radii.top_left = 0;
    if (radii.top_right < 0) radii.top_right = 0;
    if (radii.bottom_right < 0) radii.bottom_right = 0;
    if (radii.bottom_left < 0) radii.bottom_left = 0;
    *t = IDENTITY;
    *shadow = (rmgui_layer_shadow_t){0, 0, radii, 0, {0, 0, 0, 0},
                                     RMGUI_DRAW_MODE_OVER};
    if (m == NULL || rs == NULL)
        return 0;
    scale_percent = clamp(rs->scale_percent, 1, 400);
    offset_px = clamp((int64_t)rmgui_motion_wave(&SHAKE_RECIPE->wave, &m->shake,
                          m->shake_ms, 0, rs->motion.press_shake_amplitude_px) +
                      rmgui_motion_wave(&REFUSAL_RECIPE->wave, &m->refusal,
                          m->refusal_ms, m->refusal_seed, rs->motion.refusal_shake_amplitude_px),
                      -OFFSET_MAX_PX, OFFSET_MAX_PX);
    t->offset_x_q16 = offset_px * ONE;
    t->scale_x_q16 = t->scale_y_q16 = element_scale(m, &rs->motion);
    if (offset_px != 0 || t->scale_x_q16 != ONE)
        flags |= RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM;
    if (element_shadow(m, &rs->motion, radii, scale_percent, shadow))
        flags |= RMGUI_ELEMENT_MOTION_VISUAL_SHADOW;
    return flags;
}

/* ------------------------------------------------------------------ sway */

/* Sampling and deadlines belong to the host-input controller; the spring,
 * normalisation, idle time and kick are defined by the sway recipe. */

void rmgui_element_sway_init(rmgui_element_sway_t *s,
                             const rmgui_style_motion_resolved_t *style)
{
    if (s == NULL || style == NULL)
        return;
    spring_rest_at_zero(&s->lean, style);
    s->travel_px = 0;
    s->sample_ms = 0;
    s->idle_ms = 0;
    s->dragging = 0;
}

/* Heads the lean upright with no sample and no deadline, dragging or not.
 * Returns 1 when *s changed. */
static int sway_settle(rmgui_element_sway_t *s, uint8_t dragging)
{
    int changed = s->lean.target_q16 != 0 || s->travel_px != 0 || s->sample_ms != 0 ||
                  s->idle_ms != 0 || s->dragging != dragging;
    s->lean.target_q16 = 0;
    s->travel_px = 0;
    s->sample_ms = 0;
    s->idle_ms = 0;
    s->dragging = dragging;
    return changed;
}

int rmgui_element_sway_grab(rmgui_element_sway_t *s)
{
    return s != NULL ? sway_settle(s, 1) : 0;
}

int rmgui_element_sway_release(rmgui_element_sway_t *s)
{
    return s != NULL ? sway_settle(s, 0) : 0;
}

int rmgui_element_sway_drag(rmgui_element_sway_t *s, int dx_px, int scale_percent)
{
    int32_t before;
    if (s == NULL || !s->dragging)
        return 0;
    before = s->lean.target_q16;
    s->travel_px = clamp((int64_t)s->travel_px + dx_px, INT32_MIN, INT32_MAX);
    if (s->sample_ms > 0) {
        int64_t speed = (int64_t)s->travel_px * 1000 / s->sample_ms;
        int64_t full = scaled(SWAY_RECIPE->full_speed_px_s, clamp(scale_percent, 1, 400));
        int32_t range = SWAY_RECIPE->value.divisor * ONE;
        s->lean.target_q16 = clamp(speed * range / full, -range, range);
        s->travel_px = 0;
        s->sample_ms = 0;
    }
    s->idle_ms = SWAY_RECIPE->idle_ms;
    return s->lean.target_q16 != before;
}


int rmgui_element_sway_impulse(rmgui_element_sway_t *s, int32_t amplitude_q16)
{
    return s != NULL
        ? rmgui_motion_spring_impulse(&s->lean, &SWAY_RECIPE->impulse, amplitude_q16) : 0;
}

int rmgui_element_sway_step(rmgui_element_sway_t *s,
                            const rmgui_style_motion_resolved_t *style, uint16_t dt_ms)
{
    int changed = 0;
    if (s == NULL || style == NULL)
        return 0;
    apply_constants(&s->lean, style);
    if (s->idle_ms != 0 && s->idle_ms <= dt_ms) {
        uint16_t first = (uint16_t)s->idle_ms;
        changed |= rmgui_motion_spring_step(&s->lean, first);
        changed |= s->lean.target_q16 != 0;
        s->lean.target_q16 = 0;
        s->idle_ms = 0;
        changed |= rmgui_motion_spring_step(&s->lean, (uint16_t)(dt_ms - first));
    } else {
        s->idle_ms -= s->idle_ms != 0 ? dt_ms : 0u;
        changed |= rmgui_motion_spring_step(&s->lean, dt_ms);
    }
    if (s->dragging)
        s->sample_ms = s->sample_ms > UINT32_MAX - dt_ms ? UINT32_MAX : s->sample_ms + dt_ms;
    return changed;
}

int rmgui_element_sway_is_moving(const rmgui_element_sway_t *s)
{
    if (s == NULL)
        return 0;
    return spring_moving(&s->lean) || (s->idle_ms != 0 && s->lean.target_q16 != 0);
}

int32_t rmgui_element_sway_turns_q16(const rmgui_element_sway_t *s, int32_t max_deg_q16)
{
    const int64_t den = (int64_t)SWAY_RECIPE->value.divisor * ONE * 360;
    int64_t num, magnitude;
    if (s == NULL)
        return 0;
    num = (int64_t)s->lean.value_q16 * max_deg_q16;
    magnitude = ((num < 0 ? -num : num) + den / 2) / den;
    return clamp(num < 0 ? -magnitude : magnitude, INT32_MIN, INT32_MAX);
}
