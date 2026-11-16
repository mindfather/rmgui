/*
 * element_motion.c — the level springs, trigger shakes and composed visual
 * of element_motion.h, and its drag sway. Integer-only Q16: products that
 * can exceed 31 bits are int64_t.
 */
#include "element_motion.h"

#include <stddef.h>

#define ONE RMGUI_MOTION_ONE

/* A level spring runs from 0 to PROGRESS_UNITS px: progress is value / units,
 * so the spring's 1/64 px rest snap is 1/1024 of full progress. */
#define PROGRESS_UNITS 16

/* The shake wave's period and the refusal noise's lattice cell. */
#define SHAKE_PERIOD_MS 72u
#define REFUSAL_CELL_MS 36u

/* The lift shadow drops from SHADOW_NEAR to SHADOW_FAR logical px. */
#define SHADOW_NEAR 2
#define SHADOW_FAR 14

/* The hover glow's alpha is this many eighths of the style's hover_glow.a. */
#define GLOW_PEAK_EIGHTHS 3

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

/* Level progress, Q16 (overshoots with the spring). */
static int32_t progress(const rmgui_motion_spring_t *spring)
{
    return spring->value_q16 / PROGRESS_UNITS;
}

void rmgui_element_motion_init(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style)
{
    if (m == NULL || style == NULL)
        return;
    spring_rest_at_zero(&m->hover, style);
    spring_rest_at_zero(&m->press, style);
    spring_rest_at_zero(&m->lift, style);
    m->shake = (rmgui_motion_tween_t){0, 0, RMGUI_MOTION_EASE_OUT_QUAD};
    m->refusal = (rmgui_motion_tween_t){0, 0, RMGUI_MOTION_EASE_OUT_QUAD};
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
    m->hover.target_q16 = (held & RMGUI_ELEMENT_MOTION_HOVER) ? PROGRESS_UNITS * ONE : 0;
    m->press.target_q16 = (held & RMGUI_ELEMENT_MOTION_PRESSED) ? PROGRESS_UNITS * ONE : 0;
    m->lift.target_q16 = (held & RMGUI_ELEMENT_MOTION_LIFTED) ? PROGRESS_UNITS * ONE : 0;
    return 1;
}

int rmgui_element_motion_shake(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style)
{
    if (m == NULL || style == NULL || style->press_shake_amplitude_px == 0 ||
        style->press_shake_duration_ms == 0)
        return 0;
    m->shake = (rmgui_motion_tween_t){0, style->press_shake_duration_ms,
                                      RMGUI_MOTION_EASE_OUT_QUAD};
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
                                        RMGUI_MOTION_EASE_OUT_QUAD};
    m->refusal_ms = 0;
    m->refusal_seed = seed;
    return 1;
}

/* Gives `t` the authored duration_ms keeping a running envelope's fraction
 * (elapsed scaled by new / old, rounded); a finished envelope, or one
 * retimed to 0 ms, is finished at the new duration. Returns 1 when it
 * changed a running envelope. */
static int retime(rmgui_motion_tween_t *t, uint16_t duration_ms)
{
    int running = tween_running(t);
    if (t->duration_ms == duration_ms)
        return 0;
    if (running && duration_ms != 0)
        t->elapsed_ms = (uint32_t)(((uint64_t)t->elapsed_ms * duration_ms +
                                    t->duration_ms / 2) / t->duration_ms);
    else
        t->elapsed_ms = duration_ms;
    t->duration_ms = duration_ms;
    return running;
}

/* Advances a shake's envelope by dt_ms and its phase counter by exactly as
 * much as the envelope moved, so both are partition-invariant. Returns 1
 * when the envelope moved. */
static int shake_step(rmgui_motion_tween_t *t, uint32_t *phase_ms, uint16_t dt_ms)
{
    uint32_t before = t->elapsed_ms;
    uint32_t moved;
    if (!rmgui_motion_tween_step(t, dt_ms))
        return 0;
    moved = t->elapsed_ms - before;
    *phase_ms = *phase_ms > UINT32_MAX - moved ? UINT32_MAX : *phase_ms + moved;
    return 1;
}

int rmgui_element_motion_step(rmgui_element_motion_t *m,
                              const rmgui_style_motion_resolved_t *style,
                              uint16_t dt_ms)
{
    int changed = 0;
    if (m == NULL || style == NULL)
        return 0;
    apply_constants(&m->hover, style);
    apply_constants(&m->press, style);
    apply_constants(&m->lift, style);
    changed |= retime(&m->shake, style->press_shake_duration_ms);
    changed |= retime(&m->refusal, style->refusal_shake_duration_ms);
    changed |= rmgui_motion_spring_step(&m->hover, dt_ms);
    changed |= rmgui_motion_spring_step(&m->press, dt_ms);
    changed |= rmgui_motion_spring_step(&m->lift, dt_ms);
    changed |= shake_step(&m->shake, &m->shake_ms, dt_ms);
    changed |= shake_step(&m->refusal, &m->refusal_ms, dt_ms);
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
        return progress(&m->hover);
    case RMGUI_ELEMENT_MOTION_PRESSED:
        return progress(&m->press);
    case RMGUI_ELEMENT_MOTION_LIFTED:
        return progress(&m->lift);
    case RMGUI_ELEMENT_MOTION_SHAKE:
        return rmgui_motion_ease(m->shake.ease, m->shake.elapsed_ms, m->shake.duration_ms);
    case RMGUI_ELEMENT_MOTION_REFUSAL:
        return rmgui_motion_ease(m->refusal.ease, m->refusal.elapsed_ms, m->refusal.duration_ms);
    default:
        return 0;
    }
}

/* A wave of `amplitude` device px decaying with `t` (1 - its curve). */
static int decaying_px(const rmgui_motion_tween_t *t, int amplitude, int32_t wave)
{
    int32_t decay = ONE - rmgui_motion_ease(t->ease, t->elapsed_ms, t->duration_ms);
    return rmgui_motion_mix(0, rmgui_motion_mix(0, amplitude, wave), decay);
}

static int shake_px(const rmgui_element_motion_t *m,
                    const rmgui_style_motion_resolved_t *style)
{
    int32_t turns;
    if (!tween_running(&m->shake))
        return 0;
    turns = (int32_t)((m->shake_ms % SHAKE_PERIOD_MS) * ONE / SHAKE_PERIOD_MS);
    return decaying_px(&m->shake, style->press_shake_amplitude_px, rmgui_motion_sine(turns));
}

static int refusal_px(const rmgui_element_motion_t *m,
                      const rmgui_style_motion_resolved_t *style)
{
    int32_t x;
    if (!tween_running(&m->refusal))
        return 0;
    x = clamp((int64_t)m->refusal_ms * ONE / REFUSAL_CELL_MS, 0, INT32_MAX);
    return decaying_px(&m->refusal, style->refusal_shake_amplitude_px,
                       rmgui_motion_noise(m->refusal_seed, x));
}

/* mix(ONE, pop, p_press) * mix(ONE, lift, p_lift) / ONE, rounded, in range. */
static int32_t element_scale(const rmgui_element_motion_t *m,
                             const rmgui_style_motion_resolved_t *style)
{
    int64_t pop = rmgui_motion_mix(ONE, style->press_pop_scale_q16, progress(&m->press));
    int64_t lift = rmgui_motion_mix(ONE, style->lift_scale_q16, progress(&m->lift));
    int64_t product = pop * lift;
    int64_t rounded = (product >= 0 ? product + ONE / 2 : product - ONE / 2) / ONE;
    return clamp(rounded, SCALE_MIN_Q16, SCALE_MAX_Q16);
}

/* color.a mixed from 0 by `p`, clamped to a byte. */
static uint8_t mixed_alpha(rmgui_color_t color, int32_t p)
{
    return (uint8_t)clamp(rmgui_motion_mix(0, color.a, p), 0, 255);
}

/* GLOW_PEAK_EIGHTHS / 8 of color.a, mixed from 0 by `p`, rounded, clamped
 * to a byte. */
static uint8_t glow_peak_alpha(rmgui_color_t color, int32_t p)
{
    int32_t eighths = rmgui_motion_mix(0, color.a * GLOW_PEAK_EIGHTHS, p);
    return (uint8_t)clamp(eighths < 0 ? 0 : (eighths + 4) / 8, 0, 255);
}

/* Fills *shadow with the casting lift shadow, else the casting hover glow,
 * else a non-casting shadow. Returns 1 when it casts. */
static int element_shadow(const rmgui_element_motion_t *m,
                          const rmgui_style_motion_resolved_t *style,
                          rmgui_corner_radii_t radii, int scale_percent,
                          rmgui_layer_shadow_t *shadow)
{
    int32_t lift = progress(&m->lift);
    int32_t hover = progress(&m->hover);
    uint8_t lift_alpha = lift > 0 ? mixed_alpha(style->lift_shadow, lift) : 0;
    uint8_t glow_alpha = hover > 0 && style->hover_glow_blur_px > 0
                             ? glow_peak_alpha(style->hover_glow, hover) : 0;

    *shadow = (rmgui_layer_shadow_t){0, 0, radii, 0, {0, 0, 0, 0},
                                     RMGUI_DRAW_MODE_OVER};
    if (lift_alpha > 0) {
        shadow->offset_y = rmgui_motion_mix(scaled(SHADOW_NEAR, scale_percent),
                                            scaled(SHADOW_FAR, scale_percent), lift);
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
    offset_px = clamp((int64_t)shake_px(m, &rs->motion) + refusal_px(m, &rs->motion),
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

/* The pointer speed of a full lean, logical px/s. */
#define SWAY_FULL_PX_S 1000
/* A dragged pointer at rest this long sends the lean upright. */
#define SWAY_IDLE_MS 50u
/* A full lean's spring target: PROGRESS_UNITS px, as a level's. */
#define SWAY_FULL_Q16 (PROGRESS_UNITS * ONE)
/* The largest impulse, and the largest lean velocity impulses build, in
 * full leans of undamped swing. */
#define SWAY_KICK_MAX_Q16 (16 * ONE)
/* motion.h's spring state: 2^-26 px, so 2^10 units per Q16 px, and
 * velocity per 1 ms substep. */
#define SPRING_STATE_PER_Q16 1024
#define SPRING_SUBSTEPS_PER_S 1000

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
        int64_t full = scaled(SWAY_FULL_PX_S, clamp(scale_percent, 1, 400));
        s->lean.target_q16 = clamp(speed * SWAY_FULL_Q16 / full, -SWAY_FULL_Q16, SWAY_FULL_Q16);
        s->travel_px = 0;
        s->sample_ms = 0;
    }
    s->idle_ms = SWAY_IDLE_MS;
    return s->lean.target_q16 != before;
}

/* floor(sqrt(n)). */
static uint32_t isqrt64(uint64_t n)
{
    uint64_t root = 0, bit = (uint64_t)1 << 62;
    while (bit > n)
        bit >>= 2;
    while (bit != 0) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)root;
}

/* The lean velocity, spring state per substep, that swings an undamped
 * spring of `stiffness` amplitude_q16 full leans: amplitude * sqrt(k),
 * rounded half away from zero. |amplitude_q16| <= SWAY_KICK_MAX_Q16. */
static int64_t sway_kick(int32_t amplitude_q16, uint16_t stiffness)
{
    const int64_t den =
        (int64_t)ONE * SPRING_SUBSTEPS_PER_S / (PROGRESS_UNITS * SPRING_STATE_PER_Q16);
    int64_t root_q16 = isqrt64((uint64_t)stiffness << 32);
    int64_t num = (int64_t)amplitude_q16 * root_q16;
    int64_t magnitude = ((num < 0 ? -num : num) + den / 2) / den;
    return num < 0 ? -magnitude : magnitude;
}

int rmgui_element_sway_impulse(rmgui_element_sway_t *s, int32_t amplitude_q16)
{
    int64_t limit, velocity;
    if (s == NULL)
        return 0;
    limit = sway_kick(SWAY_KICK_MAX_Q16, s->lean.stiffness);
    velocity = s->lean.velocity +
               sway_kick(clamp(amplitude_q16, -SWAY_KICK_MAX_Q16, SWAY_KICK_MAX_Q16),
                         s->lean.stiffness);
    velocity = velocity < -limit ? -limit : velocity > limit ? limit : velocity;
    if (velocity == s->lean.velocity)
        return 0;
    s->lean.velocity = velocity;
    return 1;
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
    const int64_t den = (int64_t)SWAY_FULL_Q16 * 360;
    int64_t num, magnitude;
    if (s == NULL)
        return 0;
    num = (int64_t)s->lean.value_q16 * max_deg_q16;
    magnitude = ((num < 0 ? -num : num) + den / 2) / den;
    return clamp(num < 0 ? -magnitude : magnitude, INT32_MIN, INT32_MAX);
}
