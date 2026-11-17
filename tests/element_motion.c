/*
 * The element_motion.h contract, through the installed umbrella header and
 * the link contract only. Each check names the invariant it holds and, in
 * its comment, the wrong implementation that breaks it.
 *
 * usage: test-element_motion            run every check; exit 1 on any failure
 *        test-element_motion --digest   print digest=<fnv-1a 32, 8 hex digits>
 *                                       of a fixed scene; the line must be
 *                                       equal on every target
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

#define ONE RMGUI_MOTION_ONE
#define FRAME_MS 16
#define LEVELS_ALL \
    (RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED | RMGUI_ELEMENT_MOTION_LIFTED)
#define CORNER_PX 4

/* Independent pre-data implementation: test oracle only. */
/*
 * element_motion.c — the level springs, trigger shakes and composed visual
 * of element_motion.h, and its drag sway. Integer-only Q16: products that
 * can exceed 31 bits are int64_t.
 */

#include <stddef.h>

#define legacy_ONE RMGUI_MOTION_ONE

/* A level spring runs from 0 to legacy_PROGRESS_UNITS px: legacy_progress is value / units,
 * so the spring's 1/64 px rest snap is 1/1024 of full legacy_progress. */
#define legacy_PROGRESS_UNITS 16

/* The shake wave's period and the refusal noise's lattice cell. */
#define legacy_SHAKE_PERIOD_MS 72u
#define legacy_REFUSAL_CELL_MS 36u

/* The lift shadow drops from legacy_SHADOW_NEAR to legacy_SHADOW_FAR logical px. */
#define legacy_SHADOW_NEAR 2
#define legacy_SHADOW_FAR 14

/* The hover glow's alpha is this many eighths of the style's hover_glow.a. */
#define legacy_GLOW_PEAK_EIGHTHS 3

/* layer.h's transform scale range. */
#define legacy_SCALE_MIN_Q16 (legacy_ONE / 256)
#define legacy_SCALE_MAX_Q16 (64 * legacy_ONE)

/* The largest whole-pixel offset whose Q16 fits int32. */
#define legacy_OFFSET_MAX_PX 32767

#define legacy_LEVELS_ALL \
    (RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED | RMGUI_ELEMENT_MOTION_LIFTED)

static int legacy_clamp(int64_t value, int64_t lo, int64_t hi)
{
    return (int)(value < lo ? lo : value > hi ? hi : value);
}

/* value * percent / 100, rounded half away from zero. */
static int legacy_scaled(int value, int percent)
{
    int64_t magnitude = value < 0 ? -(int64_t)value : (int64_t)value;
    int64_t device = (magnitude * percent + 50) / 100;
    return (int)(value < 0 ? -device : device);
}

/* Writes style's constants, clamped into what rmgui_motion_spring_init
 * accepts, keeping position and velocity. */
static void legacy_apply_constants(rmgui_motion_spring_t *spring,
                            const rmgui_style_motion_resolved_t *style)
{
    spring->stiffness = style->spring_stiffness == 0 ? 1 : style->spring_stiffness;
    spring->damping = style->spring_damping == 0 ? 1 : style->spring_damping;
}

static void legacy_spring_rest_at_zero(rmgui_motion_spring_t *spring,
                                const rmgui_style_motion_resolved_t *style)
{
    *spring = (rmgui_motion_spring_t){.stiffness = 1, .damping = 1};
    legacy_apply_constants(spring, style);
}

/* 1 while `spring` is off its target or moving: a copy stepped by 1 ms
 * reports a change exactly then. */
static int legacy_spring_moving(const rmgui_motion_spring_t *spring)
{
    rmgui_motion_spring_t probe = *spring;
    return rmgui_motion_spring_step(&probe, 1);
}

static int legacy_tween_running(const rmgui_motion_tween_t *t)
{
    return t->elapsed_ms < t->duration_ms;
}

/* Level legacy_progress, Q16 (overshoots with the spring). */
static int32_t legacy_progress(const rmgui_motion_spring_t *spring)
{
    return spring->value_q16 / legacy_PROGRESS_UNITS;
}

static void legacy_rmgui_element_motion_init(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style)
{
    if (m == NULL || style == NULL)
        return;
    legacy_spring_rest_at_zero(&m->hover, style);
    legacy_spring_rest_at_zero(&m->press, style);
    legacy_spring_rest_at_zero(&m->lift, style);
    m->shake = (rmgui_motion_tween_t){0, 0, RMGUI_MOTION_EASE_OUT_QUAD};
    m->refusal = (rmgui_motion_tween_t){0, 0, RMGUI_MOTION_EASE_OUT_QUAD};
    m->shake_ms = 0;
    m->refusal_ms = 0;
    m->refusal_seed = 0;
    m->levels = 0;
}

static int legacy_rmgui_element_motion_set_levels(rmgui_element_motion_t *m, unsigned levels)
{
    unsigned held = levels & legacy_LEVELS_ALL;
    if (m == NULL || m->levels == held)
        return 0;
    m->levels = held;
    m->hover.target_q16 = (held & RMGUI_ELEMENT_MOTION_HOVER) ? legacy_PROGRESS_UNITS * legacy_ONE : 0;
    m->press.target_q16 = (held & RMGUI_ELEMENT_MOTION_PRESSED) ? legacy_PROGRESS_UNITS * legacy_ONE : 0;
    m->lift.target_q16 = (held & RMGUI_ELEMENT_MOTION_LIFTED) ? legacy_PROGRESS_UNITS * legacy_ONE : 0;
    return 1;
}

static int legacy_rmgui_element_motion_shake(rmgui_element_motion_t *m,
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

static int legacy_rmgui_element_motion_refuse(rmgui_element_motion_t *m,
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
 * (elapsed legacy_scaled by new / old, rounded); a finished envelope, or one
 * retimed to 0 ms, is finished at the new duration. Returns 1 when it
 * changed a running envelope. */
static int legacy_retime(rmgui_motion_tween_t *t, uint16_t duration_ms)
{
    int running = legacy_tween_running(t);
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
static int legacy_shake_step(rmgui_motion_tween_t *t, uint32_t *phase_ms, uint16_t dt_ms)
{
    uint32_t before = t->elapsed_ms;
    uint32_t moved;
    if (!rmgui_motion_tween_step(t, dt_ms))
        return 0;
    moved = t->elapsed_ms - before;
    *phase_ms = *phase_ms > UINT32_MAX - moved ? UINT32_MAX : *phase_ms + moved;
    return 1;
}

static int legacy_rmgui_element_motion_step(rmgui_element_motion_t *m,
                              const rmgui_style_motion_resolved_t *style,
                              uint16_t dt_ms)
{
    int changed = 0;
    if (m == NULL || style == NULL)
        return 0;
    legacy_apply_constants(&m->hover, style);
    legacy_apply_constants(&m->press, style);
    legacy_apply_constants(&m->lift, style);
    changed |= legacy_retime(&m->shake, style->press_shake_duration_ms);
    changed |= legacy_retime(&m->refusal, style->refusal_shake_duration_ms);
    changed |= rmgui_motion_spring_step(&m->hover, dt_ms);
    changed |= rmgui_motion_spring_step(&m->press, dt_ms);
    changed |= rmgui_motion_spring_step(&m->lift, dt_ms);
    changed |= legacy_shake_step(&m->shake, &m->shake_ms, dt_ms);
    changed |= legacy_shake_step(&m->refusal, &m->refusal_ms, dt_ms);
    return changed;
}

static int legacy_rmgui_element_motion_is_moving(const rmgui_element_motion_t *m)
{
    if (m == NULL)
        return 0;
    return legacy_spring_moving(&m->hover) || legacy_spring_moving(&m->press) ||
           legacy_spring_moving(&m->lift) || legacy_tween_running(&m->shake) ||
           legacy_tween_running(&m->refusal);
}

static int legacy_rmgui_element_motion_is_at_rest(const rmgui_element_motion_t *m)
{
    if (m == NULL)
        return 0;
    return m->levels == 0 && m->hover.target_q16 == 0 && m->press.target_q16 == 0 &&
           m->lift.target_q16 == 0 && !legacy_rmgui_element_motion_is_moving(m);
}

static int32_t legacy_rmgui_element_motion_progress(const rmgui_element_motion_t *m, unsigned channel)
{
    if (m == NULL)
        return 0;
    switch (channel) {
    case RMGUI_ELEMENT_MOTION_HOVER:
        return legacy_progress(&m->hover);
    case RMGUI_ELEMENT_MOTION_PRESSED:
        return legacy_progress(&m->press);
    case RMGUI_ELEMENT_MOTION_LIFTED:
        return legacy_progress(&m->lift);
    case RMGUI_ELEMENT_MOTION_SHAKE:
        return rmgui_motion_ease(m->shake.ease, m->shake.elapsed_ms, m->shake.duration_ms);
    case RMGUI_ELEMENT_MOTION_REFUSAL:
        return rmgui_motion_ease(m->refusal.ease, m->refusal.elapsed_ms, m->refusal.duration_ms);
    default:
        return 0;
    }
}

/* A wave of `amplitude` device px decaying with `t` (1 - its curve). */
static int legacy_decaying_px(const rmgui_motion_tween_t *t, int amplitude, int32_t wave)
{
    int32_t decay = legacy_ONE - rmgui_motion_ease(t->ease, t->elapsed_ms, t->duration_ms);
    return rmgui_motion_mix(0, rmgui_motion_mix(0, amplitude, wave), decay);
}

static int legacy_shake_px(const rmgui_element_motion_t *m,
                    const rmgui_style_motion_resolved_t *style)
{
    int32_t turns;
    if (!legacy_tween_running(&m->shake))
        return 0;
    turns = (int32_t)((m->shake_ms % legacy_SHAKE_PERIOD_MS) * legacy_ONE / legacy_SHAKE_PERIOD_MS);
    return legacy_decaying_px(&m->shake, style->press_shake_amplitude_px, rmgui_motion_sine(turns));
}

static int legacy_refusal_px(const rmgui_element_motion_t *m,
                      const rmgui_style_motion_resolved_t *style)
{
    int32_t x;
    if (!legacy_tween_running(&m->refusal))
        return 0;
    x = legacy_clamp((int64_t)m->refusal_ms * legacy_ONE / legacy_REFUSAL_CELL_MS, 0, INT32_MAX);
    return legacy_decaying_px(&m->refusal, style->refusal_shake_amplitude_px,
                       rmgui_motion_noise(m->refusal_seed, x));
}

/* mix(legacy_ONE, pop, p_press) * mix(legacy_ONE, lift, p_lift) / legacy_ONE, rounded, in range. */
static int32_t legacy_element_scale(const rmgui_element_motion_t *m,
                             const rmgui_style_motion_resolved_t *style)
{
    int64_t pop = rmgui_motion_mix(legacy_ONE, style->press_pop_scale_q16, legacy_progress(&m->press));
    int64_t lift = rmgui_motion_mix(legacy_ONE, style->lift_scale_q16, legacy_progress(&m->lift));
    int64_t product = pop * lift;
    int64_t rounded = (product >= 0 ? product + legacy_ONE / 2 : product - legacy_ONE / 2) / legacy_ONE;
    return legacy_clamp(rounded, legacy_SCALE_MIN_Q16, legacy_SCALE_MAX_Q16);
}

/* color.a mixed from 0 by `p`, clamped to a byte. */
static uint8_t legacy_mixed_alpha(rmgui_color_t color, int32_t p)
{
    return (uint8_t)legacy_clamp(rmgui_motion_mix(0, color.a, p), 0, 255);
}

/* legacy_GLOW_PEAK_EIGHTHS / 8 of color.a, mixed from 0 by `p`, rounded, clamped
 * to a byte. */
static uint8_t legacy_glow_peak_alpha(rmgui_color_t color, int32_t p)
{
    int32_t eighths = rmgui_motion_mix(0, color.a * legacy_GLOW_PEAK_EIGHTHS, p);
    return (uint8_t)legacy_clamp(eighths < 0 ? 0 : (eighths + 4) / 8, 0, 255);
}

/* Fills *shadow with the casting lift shadow, else the casting hover glow,
 * else a non-casting shadow. Returns 1 when it casts. */
static int legacy_element_shadow(const rmgui_element_motion_t *m,
                          const rmgui_style_motion_resolved_t *style,
                          rmgui_corner_radii_t radii, int scale_percent,
                          rmgui_layer_shadow_t *shadow)
{
    int32_t lift = legacy_progress(&m->lift);
    int32_t hover = legacy_progress(&m->hover);
    uint8_t lift_alpha = lift > 0 ? legacy_mixed_alpha(style->lift_shadow, lift) : 0;
    uint8_t glow_alpha = hover > 0 && style->hover_glow_blur_px > 0
                             ? legacy_glow_peak_alpha(style->hover_glow, hover) : 0;

    *shadow = (rmgui_layer_shadow_t){0, 0, radii, 0, {0, 0, 0, 0},
                                     RMGUI_DRAW_MODE_OVER};
    if (lift_alpha > 0) {
        shadow->offset_y = rmgui_motion_mix(legacy_scaled(legacy_SHADOW_NEAR, scale_percent),
                                            legacy_scaled(legacy_SHADOW_FAR, scale_percent), lift);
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

static unsigned legacy_rmgui_element_motion_visual(const rmgui_element_motion_t *m,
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
    scale_percent = legacy_clamp(rs->scale_percent, 1, 400);
    offset_px = legacy_clamp((int64_t)legacy_shake_px(m, &rs->motion) + legacy_refusal_px(m, &rs->motion),
                      -legacy_OFFSET_MAX_PX, legacy_OFFSET_MAX_PX);
    t->offset_x_q16 = offset_px * legacy_ONE;
    t->scale_x_q16 = t->scale_y_q16 = legacy_element_scale(m, &rs->motion);
    if (offset_px != 0 || t->scale_x_q16 != legacy_ONE)
        flags |= RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM;
    if (legacy_element_shadow(m, &rs->motion, radii, scale_percent, shadow))
        flags |= RMGUI_ELEMENT_MOTION_VISUAL_SHADOW;
    return flags;
}

/* ------------------------------------------------------------------ sway */

/* The pointer speed of a full lean, logical px/s. */
#define legacy_SWAY_FULL_PX_S 1000
/* A dragged pointer at rest this long sends the lean upright. */
#define legacy_SWAY_IDLE_MS 50u
/* A full lean's spring target: legacy_PROGRESS_UNITS px, as a level's. */
#define legacy_SWAY_FULL_Q16 (legacy_PROGRESS_UNITS * legacy_ONE)
/* The largest impulse, and the largest lean velocity impulses build, in
 * full leans of undamped swing. */
#define legacy_SWAY_KICK_MAX_Q16 (16 * legacy_ONE)
/* motion.h's spring state: 2^-26 px, so 2^10 units per Q16 px, and
 * velocity per 1 ms substep. */
#define legacy_SPRING_STATE_PER_Q16 1024
#define legacy_SPRING_SUBSTEPS_PER_S 1000

static void legacy_rmgui_element_sway_init(rmgui_element_sway_t *s,
                             const rmgui_style_motion_resolved_t *style)
{
    if (s == NULL || style == NULL)
        return;
    legacy_spring_rest_at_zero(&s->lean, style);
    s->travel_px = 0;
    s->sample_ms = 0;
    s->idle_ms = 0;
    s->dragging = 0;
}

/* Heads the lean upright with no sample and no deadline, dragging or not.
 * Returns 1 when *s changed. */
static int legacy_sway_settle(rmgui_element_sway_t *s, uint8_t dragging)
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

static int legacy_rmgui_element_sway_grab(rmgui_element_sway_t *s)
{
    return s != NULL ? legacy_sway_settle(s, 1) : 0;
}

static int legacy_rmgui_element_sway_release(rmgui_element_sway_t *s)
{
    return s != NULL ? legacy_sway_settle(s, 0) : 0;
}

static int legacy_rmgui_element_sway_drag(rmgui_element_sway_t *s, int dx_px, int scale_percent)
{
    int32_t before;
    if (s == NULL || !s->dragging)
        return 0;
    before = s->lean.target_q16;
    s->travel_px = legacy_clamp((int64_t)s->travel_px + dx_px, INT32_MIN, INT32_MAX);
    if (s->sample_ms > 0) {
        int64_t speed = (int64_t)s->travel_px * 1000 / s->sample_ms;
        int64_t full = legacy_scaled(legacy_SWAY_FULL_PX_S, legacy_clamp(scale_percent, 1, 400));
        s->lean.target_q16 = legacy_clamp(speed * legacy_SWAY_FULL_Q16 / full, -legacy_SWAY_FULL_Q16, legacy_SWAY_FULL_Q16);
        s->travel_px = 0;
        s->sample_ms = 0;
    }
    s->idle_ms = legacy_SWAY_IDLE_MS;
    return s->lean.target_q16 != before;
}

/* floor(sqrt(n)). */
static uint32_t legacy_isqrt64(uint64_t n)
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
 * rounded half away from zero. |amplitude_q16| <= legacy_SWAY_KICK_MAX_Q16. */
static int64_t legacy_sway_kick(int32_t amplitude_q16, uint16_t stiffness)
{
    const int64_t den =
        (int64_t)legacy_ONE * legacy_SPRING_SUBSTEPS_PER_S / (legacy_PROGRESS_UNITS * legacy_SPRING_STATE_PER_Q16);
    int64_t root_q16 = legacy_isqrt64((uint64_t)stiffness << 32);
    int64_t num = (int64_t)amplitude_q16 * root_q16;
    int64_t magnitude = ((num < 0 ? -num : num) + den / 2) / den;
    return num < 0 ? -magnitude : magnitude;
}

static int legacy_rmgui_element_sway_impulse(rmgui_element_sway_t *s, int32_t amplitude_q16)
{
    int64_t limit, velocity;
    if (s == NULL)
        return 0;
    limit = legacy_sway_kick(legacy_SWAY_KICK_MAX_Q16, s->lean.stiffness);
    velocity = s->lean.velocity +
               legacy_sway_kick(legacy_clamp(amplitude_q16, -legacy_SWAY_KICK_MAX_Q16, legacy_SWAY_KICK_MAX_Q16),
                         s->lean.stiffness);
    velocity = velocity < -limit ? -limit : velocity > limit ? limit : velocity;
    if (velocity == s->lean.velocity)
        return 0;
    s->lean.velocity = velocity;
    return 1;
}

static int legacy_rmgui_element_sway_step(rmgui_element_sway_t *s,
                            const rmgui_style_motion_resolved_t *style, uint16_t dt_ms)
{
    int changed = 0;
    if (s == NULL || style == NULL)
        return 0;
    legacy_apply_constants(&s->lean, style);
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

static int legacy_rmgui_element_sway_is_moving(const rmgui_element_sway_t *s)
{
    if (s == NULL)
        return 0;
    return legacy_spring_moving(&s->lean) || (s->idle_ms != 0 && s->lean.target_q16 != 0);
}

static int32_t legacy_rmgui_element_sway_turns_q16(const rmgui_element_sway_t *s, int32_t max_deg_q16)
{
    const int64_t den = (int64_t)legacy_SWAY_FULL_Q16 * 360;
    int64_t num, magnitude;
    if (s == NULL)
        return 0;
    num = (int64_t)s->lean.value_q16 * max_deg_q16;
    magnitude = ((num < 0 ? -num : num) + den / 2) / den;
    return legacy_clamp(num < 0 ? -magnitude : magnitude, INT32_MIN, INT32_MAX);
}


static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* The resolved motion record of builtin `class_id` at scale_percent. */
static int builtin_motion(rmgui_style_class_t class_id, int scale_percent,
                          rmgui_style_motion_resolved_t *out)
{
    rmgui_style_resolved_t rs;
    if (rmgui_style_resolve(rmgui_style_builtin(), class_id, RMGUI_STYLE_STATE_NORMAL,
                            13, scale_percent, &rs) != 0)
        return -1;
    *out = rs.motion;
    return 0;
}

/* A visual as read back: flags plus every field of both records. */
typedef struct {
    unsigned flags;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
} visual_t;

static visual_t visual_of(const rmgui_element_motion_t *m,
                          const rmgui_style_motion_resolved_t *style, int scale_percent)
{
    rmgui_style_resolved_t rs;
    visual_t v;
    memset(&rs, 0, sizeof rs);
    rs.motion = *style;
    rs.scale_percent = scale_percent;
    rs.corner_radius = CORNER_PX;
    memset(&v, 0, sizeof v);
    v.flags = rmgui_element_motion_visual(m, &rs, rmgui_corner_radii_uniform(rs.corner_radius),
                                        &v.t, &v.shadow);
    return v;
}

/* Field-wise equality: struct padding is never compared. */
static int visuals_equal(const visual_t *a, const visual_t *b)
{
    return a->flags == b->flags && a->t.offset_x_q16 == b->t.offset_x_q16 &&
           a->t.offset_y_q16 == b->t.offset_y_q16 && a->t.scale_x_q16 == b->t.scale_x_q16 &&
           a->t.scale_y_q16 == b->t.scale_y_q16 &&
           a->t.rotation_turns_q16 == b->t.rotation_turns_q16 &&
           a->t.pivot_x_q16 == b->t.pivot_x_q16 && a->t.pivot_y_q16 == b->t.pivot_y_q16 &&
           a->t.opacity == b->t.opacity && a->t.filter == b->t.filter &&
           a->shadow.offset_x == b->shadow.offset_x && a->shadow.offset_y == b->shadow.offset_y &&
           a->shadow.radii.top_left == b->shadow.radii.top_left &&
           a->shadow.radii.top_right == b->shadow.radii.top_right &&
           a->shadow.radii.bottom_right == b->shadow.radii.bottom_right &&
           a->shadow.radii.bottom_left == b->shadow.radii.bottom_left &&
           a->shadow.blur_px == b->shadow.blur_px && a->shadow.color.r == b->shadow.color.r &&
           a->shadow.color.g == b->shadow.color.g && a->shadow.color.b == b->shadow.color.b &&
           a->shadow.color.a == b->shadow.color.a && a->shadow.mode == b->shadow.mode;
}

static int springs_equal(const rmgui_motion_spring_t *a, const rmgui_motion_spring_t *b)
{
    return a->position == b->position && a->velocity == b->velocity &&
           a->damping_remainder == b->damping_remainder &&
           a->value_q16 == b->value_q16 && a->target_q16 == b->target_q16 &&
           a->stiffness == b->stiffness && a->damping == b->damping;
}

static int tweens_equal(const rmgui_motion_tween_t *a, const rmgui_motion_tween_t *b)
{
    return a->elapsed_ms == b->elapsed_ms && a->duration_ms == b->duration_ms &&
           a->ease == b->ease;
}

static int states_equal(const rmgui_element_motion_t *a, const rmgui_element_motion_t *b)
{
    return springs_equal(&a->hover, &b->hover) && springs_equal(&a->press, &b->press) &&
           springs_equal(&a->lift, &b->lift) && tweens_equal(&a->shake, &b->shake) &&
           tweens_equal(&a->refusal, &b->refusal) && a->shake_ms == b->shake_ms &&
           a->refusal_ms == b->refusal_ms && a->refusal_seed == b->refusal_seed &&
           a->levels == b->levels;
}

/* Steps `m` by total_ms in FRAME_MS calls. */
static void run(rmgui_element_motion_t *m, const rmgui_style_motion_resolved_t *style,
                unsigned total_ms)
{
    while (total_ms > 0) {
        unsigned dt = total_ms < FRAME_MS ? total_ms : FRAME_MS;
        (void)rmgui_element_motion_step(m, style, (uint16_t)dt);
        total_ms -= dt;
    }
}

/* ------------------------------------------------------------- splits */

/*
 * From every level and both shakes started at once, one step of T ms and
 * 64 deterministic random partitions of T (parts 1..97 ms) leave equal state
 * and equal visuals, while moving and across coming to rest, and again after
 * the levels are released. Catches a shake phase or decay read from a call
 * count, per-call rounding, or constants re-applied in a way that depends on
 * the partition.
 */
static void check_split_invariance(void)
{
    static const uint16_t TOTALS[] = {1, 50, 333, 1200, 4000};
    rmgui_style_motion_resolved_t style;
    rmgui_motion_rng_t rng;
    char detail[64];
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 150, &style) != 0) {
        expect(0, "split invariance: builtin BUTTON resolves", "");
        return;
    }
    rmgui_motion_rng_seed(&rng, 0x5117u);
    for (int phase = 0; phase < 2; ++phase) {
        for (size_t i = 0; i < sizeof TOTALS / sizeof TOTALS[0]; ++i) {
            rmgui_element_motion_t start, whole;
            int ok = 1;
            rmgui_element_motion_init(&start, &style);
            rmgui_element_motion_set_levels(&start, LEVELS_ALL);
            rmgui_element_motion_shake(&start, &style);
            rmgui_element_motion_refuse(&start, &style, 0xABCDu);
            if (phase == 1) {
                run(&start, &style, 180);
                rmgui_element_motion_set_levels(&start, 0);
            }
            whole = start;
            (void)rmgui_element_motion_step(&whole, &style, TOTALS[i]);
            visual_t want = visual_of(&whole, &style, 150);
            for (int split = 0; split < 64; ++split) {
                rmgui_element_motion_t parts = start;
                unsigned left = TOTALS[i];
                while (left > 0) {
                    unsigned dt = 1 + rmgui_motion_rng_next(&rng) % 97u;
                    if (dt > left)
                        dt = left;
                    (void)rmgui_element_motion_step(&parts, &style, (uint16_t)dt);
                    left -= dt;
                }
                visual_t got = visual_of(&parts, &style, 150);
                if (!states_equal(&whole, &parts) || !visuals_equal(&want, &got))
                    ok = 0;
            }
            snprintf(detail, sizeof detail, "phase %d, total %u ms", phase,
                     (unsigned)TOTALS[i]);
            expect(ok, "random dt partitions equal one step (state and visual)", detail);
        }
    }
}

/* ------------------------------------------------------------- rest */

/*
 * Every frame: step returns 1 exactly while moving was 1 before it, and a
 * frame that starts not moving leaves the visual unchanged. With every
 * level held and both shakes running the motion settles (moving 0) within
 * 3 s but is not at rest; after release it reaches at_rest with visual 0
 * and the identity. Catches a moving that ignores a spring or a shake, an
 * at_rest that ignores held levels, or a spring that never settles.
 */
static void check_rest(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_motion_t m;
    rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "rest: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_motion_init(&m, &style);
    expect(rmgui_element_motion_is_at_rest(&m) && !rmgui_element_motion_is_moving(&m) &&
               visual_of(&m, &style, 100).flags == 0,
           "a fresh state is at rest, still and plain", "");
    expect(rmgui_element_motion_set_levels(&m, LEVELS_ALL) == 1 &&
               rmgui_element_motion_set_levels(&m, LEVELS_ALL | 0x80u) == 0 &&
               rmgui_element_motion_shake(&m, &style) == 1 &&
               rmgui_element_motion_refuse(&m, &style, 7u) == 1,
           "set_levels reports a change only; authored shakes report they started", "");
    expect(!rmgui_element_motion_is_at_rest(&m) && rmgui_element_motion_is_moving(&m),
           "held levels and running shakes are neither at rest nor still", "");
    for (int phase = 0; phase < 2; ++phase) {
        int consistent = 1, settled_ms = -1;
        for (int ms = 0; ms < 3000; ms += FRAME_MS) {
            int moving = rmgui_element_motion_is_moving(&m);
            visual_t before = visual_of(&m, &style, 100);
            int stepped = rmgui_element_motion_step(&m, &style, FRAME_MS);
            visual_t after = visual_of(&m, &style, 100);
            if (stepped != moving || (!moving && !visuals_equal(&before, &after)))
                consistent = 0;
            if (!rmgui_element_motion_is_moving(&m) && settled_ms < 0)
                settled_ms = ms;
        }
        expect(consistent, "step changes exactly while moving; still means an unchanged visual",
               phase == 0 ? "held" : "released");
        expect(settled_ms >= 0, "the motion settles within 3 s",
               phase == 0 ? "held" : "released");
        if (phase == 0) {
            visual_t held = visual_of(&m, &style, 100);
            expect(!rmgui_element_motion_is_at_rest(&m) && held.t.offset_x_q16 == 0 &&
                       held.t.scale_x_q16 > ONE && (held.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW),
                   "settled while held: not at rest, shakes over, pop and lift shown", "");
            rmgui_element_motion_set_levels(&m, 0);
            expect(rmgui_element_motion_is_moving(&m) && !rmgui_element_motion_is_at_rest(&m),
                   "releasing held levels starts motion", "");
        }
    }
    visual_t rest = visual_of(&m, &style, 100);
    expect(rmgui_element_motion_is_at_rest(&m) && rest.flags == 0 &&
               rest.t.offset_x_q16 == identity.offset_x_q16 &&
               rest.t.scale_x_q16 == identity.scale_x_q16 &&
               rest.t.scale_y_q16 == identity.scale_y_q16 && rest.shadow.color.a == 0,
           "released motion reaches rest: visual 0, identity, no shadow", "");
}

/* ------------------------------------------------------------- zero */

/*
 * A MOTION_DEFAULT-shaped style (builtin TAB: pop and lift 100%, everything
 * else 0) gives visual 0, identity and no shadow for every level set and
 * trigger at every frame and scale, and its shakes never start, even with
 * nonzero durations. Catches a pop or lift applied as a fixed factor, a
 * glow cast from a zero colour, or a shake that runs (and wakes the host)
 * at zero amplitude.
 */
static void check_zero_motion(void)
{
    static const int SCALES[] = {100, 175, 400};
    int ok = 1, shape = 1, still = 1;
    for (size_t s = 0; s < sizeof SCALES / sizeof SCALES[0]; ++s) {
        rmgui_style_motion_resolved_t style;
        if (builtin_motion(RMGUI_STYLE_CLASS_TAB, SCALES[s], &style) != 0) {
            expect(0, "zero motion: builtin TAB resolves", "");
            return;
        }
        if (style.press_pop_scale_q16 != ONE || style.lift_scale_q16 != ONE ||
            style.press_shake_amplitude_px != 0 || style.refusal_shake_amplitude_px != 0 ||
            style.hover_glow.a != 0 || style.lift_shadow.a != 0)
            shape = 0;
        style.press_shake_duration_ms = 360;
        style.refusal_shake_duration_ms = 420;
        for (unsigned levels = 0; levels <= LEVELS_ALL; ++levels) {
            for (int trigger = 0; trigger < 4; ++trigger) {
                rmgui_element_motion_t m;
                rmgui_element_motion_init(&m, &style);
                if ((trigger & 1) && rmgui_element_motion_shake(&m, &style) != 0)
                    still = 0;
                if ((trigger & 2) && rmgui_element_motion_refuse(&m, &style, 99u) != 0)
                    still = 0;
                if (levels == 0 && rmgui_element_motion_is_moving(&m))
                    still = 0;
                rmgui_element_motion_set_levels(&m, levels);
                for (int ms = 0; ms <= 1500; ms += FRAME_MS) {
                    visual_t v = visual_of(&m, &style, SCALES[s]);
                    if (v.flags != 0 || v.t.offset_x_q16 != 0 || v.t.scale_x_q16 != ONE ||
                        v.t.scale_y_q16 != ONE || v.shadow.color.a != 0)
                        ok = 0;
                    (void)rmgui_element_motion_step(&m, &style, FRAME_MS);
                }
            }
        }
    }
    expect(shape, "builtin TAB motion is MOTION_DEFAULT-shaped", "");
    expect(ok, "a zero-motion style yields visual 0 for every input", "");
    expect(still, "zero-amplitude shakes never start", "");
}

/* ------------------------------------------------------------- shake */

/*
 * A shake or refusal alone: every frame's visual is a whole-pixel x offset
 * at scale ONE, opacity 255, rotation 0 and no shadow, and an all-zero
 * layer (direct path only) accepts it; some frame is off 0 and the offset
 * returns to 0 once the duration ends; moving is 1 exactly while a step
 * still advances the shake. Catches a sub-pixel (surface path) offset, a
 * shake that also pops, a decay that never reaches 0, or a moving that
 * ignores a running shake (the host stops waking mid-shake).
 */
static void check_shake_direct(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_fb_t fb;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 150, &style) != 0 ||
        rmgui_fb_alloc(&fb, 64, 32) != 0) {
        expect(0, "shake: builtin BUTTON resolves and a fb allocates", "");
        return;
    }
    for (int kind = 0; kind < 2; ++kind) {
        rmgui_element_motion_t m;
        int whole = 1, direct = 1, moved = 0, wakes = 1;
        rmgui_element_motion_init(&m, &style);
        if (kind == 0)
            rmgui_element_motion_shake(&m, &style);
        else
            rmgui_element_motion_refuse(&m, &style, 0x1234u);
        for (int ms = 0; ms <= 600; ++ms) {
            visual_t v = visual_of(&m, &style, 150);
            rmgui_layer_t layer;
            rmgui_layer_target_t target;
            memset(&layer, 0, sizeof layer);
            if ((v.flags & ~RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM) != 0 ||
                v.t.offset_x_q16 % ONE != 0 || v.t.offset_y_q16 != 0 ||
                v.t.scale_x_q16 != ONE || v.t.scale_y_q16 != ONE ||
                v.t.rotation_turns_q16 != 0 || v.t.opacity != 255 || v.shadow.color.a != 0 ||
                (v.flags != 0) != (v.t.offset_x_q16 != 0))
                whole = 0;
            if (rmgui_layer_begin(&layer, &fb, (rmgui_rect_t){16, 8, 24, 12},
                                  (rmgui_rect_t){0, 0, 64, 32}, &v.t, NULL, &target) != 0 ||
                target.fb != &fb)
                direct = 0;
            else
                rmgui_layer_end(&layer);
            if (v.t.offset_x_q16 != 0)
                moved = 1;
            int moving = rmgui_element_motion_is_moving(&m);
            if (rmgui_element_motion_step(&m, &style, 1) != moving)
                wakes = 0;
        }
        const char *name = kind == 0 ? "shake" : "refusal";
        expect(whole, "a shake alone is a whole-pixel x offset, scale ONE, no shadow", name);
        expect(direct, "a shake alone stays on the layer's direct path", name);
        expect(wakes, "moving is 1 exactly while the shake advances", name);
        expect(moved && visual_of(&m, &style, 150).flags == 0 &&
                   !rmgui_element_motion_is_moving(&m),
               "a shake moves, then ends at offset 0", name);
    }
    rmgui_fb_free(&fb);
}

/*
 * At every crest of the 72 ms wave (elapsed 18 + 72k ms, where the sine is
 * exactly ONE) the shake's offset is its amplitude times 1 - OUT_QUAD of
 * elapsed over the duration. Catches a linear decay, a wave of another
 * period or phase, or an amplitude left in logical px.
 */
static void check_shake_envelope(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_motion_t m;
    unsigned elapsed = 0;
    int ok = 1, crests = 0;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 150, &style) != 0) {
        expect(0, "envelope: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_motion_init(&m, &style);
    rmgui_element_motion_shake(&m, &style);
    for (unsigned crest = 18; crest < style.press_shake_duration_ms; crest += 72) {
        (void)rmgui_element_motion_step(&m, &style, (uint16_t)(crest - elapsed));
        elapsed = crest;
        int32_t decay = ONE - rmgui_motion_ease(RMGUI_MOTION_EASE_OUT_QUAD, crest,
                                                style.press_shake_duration_ms);
        int32_t want = rmgui_motion_mix(0, style.press_shake_amplitude_px, decay);
        if (visual_of(&m, &style, 150).t.offset_x_q16 != want * ONE)
            ok = 0;
        ++crests;
    }
    expect(ok && crests >= 3, "shake crests follow amplitude * (1 - OUT_QUAD)", "");
}

/* A shake of amplitude 40 px and duration_ms under builtin BUTTON at 100%,
 * started and stepped to since_ms. */
static int shake_until(rmgui_element_motion_t *m, rmgui_style_motion_resolved_t *style,
                       uint16_t duration_ms, uint16_t since_ms)
{
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, style) != 0)
        return -1;
    style->press_shake_amplitude_px = 40;
    style->press_shake_duration_ms = duration_ms;
    rmgui_element_motion_init(m, style);
    if (rmgui_element_motion_shake(m, style) != 1)
        return -1;
    (void)rmgui_element_motion_step(m, style, since_ms);
    return 0;
}

/*
 * A duration edit mid-shake (360 -> 720 ms) retimes the envelope to the
 * same fraction while the wave phase keeps counting from the trigger: at
 * each crest just after the edit the offset is 40 * (1 - OUT_QUAD(2e + 1 of
 * 720)) for the pre-edit elapsed e. The retimed shake then ends exactly
 * when its remaining envelope runs out; 1 ms partitions after the edit
 * leave the state one step does; a shake cut to 0 ms, or one already
 * finished, stays finished. Catches a phase read from the retimed elapsed
 * (the crest lands mid-wave), a duration edit that is ignored (ends at 360)
 * or restarts the shake (ends at 881), and a finished shake revived.
 */
static void check_shake_retime(void)
{
    static const uint16_t CRESTS[] = {90, 162, 234};
    rmgui_style_motion_resolved_t style, longer;
    rmgui_element_motion_t m;
    int crest_ok = 1;
    for (size_t i = 0; i < sizeof CRESTS / sizeof CRESTS[0]; ++i) {
        if (shake_until(&m, &style, 360, (uint16_t)(CRESTS[i] - 1)) != 0) {
            expect(0, "retime: builtin BUTTON shakes", "");
            return;
        }
        longer = style;
        longer.press_shake_duration_ms = 720;
        (void)rmgui_element_motion_step(&m, &longer, 1);
        int32_t decay = ONE - rmgui_motion_ease(RMGUI_MOTION_EASE_OUT_QUAD,
                                                2u * (CRESTS[i] - 1u) + 1u, 720);
        if (visual_of(&m, &longer, 100).t.offset_x_q16 != rmgui_motion_mix(0, 40, decay) * ONE)
            crest_ok = 0;
    }
    expect(crest_ok, "a retimed shake keeps its envelope fraction and wave phase", "");

    rmgui_element_motion_t whole, ones;
    int ends_ok = 1, parts_ok = 1;
    (void)shake_until(&m, &style, 360, 161);
    longer = style;
    longer.press_shake_duration_ms = 720;
    whole = ones = m;
    (void)rmgui_element_motion_step(&whole, &longer, 300);
    for (int ms = 0; ms < 300; ++ms)
        (void)rmgui_element_motion_step(&ones, &longer, 1);
    if (!states_equal(&whole, &ones))
        parts_ok = 0;
    /* Envelope 161 -> 322 at the edit; it ends 398 ms later, 559 ms after
     * the trigger. */
    (void)rmgui_element_motion_step(&m, &longer, 558 - 161);
    if (!rmgui_element_motion_is_moving(&m))
        ends_ok = 0;
    (void)rmgui_element_motion_step(&m, &longer, 1);
    if (rmgui_element_motion_is_moving(&m) || visual_of(&m, &longer, 100).flags != 0)
        ends_ok = 0;
    expect(parts_ok, "steps after a retime are partition-invariant", "");
    expect(ends_ok, "a retimed shake ends when its retimed envelope does", "");

    rmgui_style_motion_resolved_t cut;
    int finished_ok = 1;
    (void)shake_until(&m, &style, 360, 100);
    cut = style;
    cut.press_shake_duration_ms = 0;
    if (rmgui_element_motion_step(&m, &cut, 1) != 1 || rmgui_element_motion_is_moving(&m) ||
        visual_of(&m, &cut, 100).flags != 0)
        finished_ok = 0;
    (void)shake_until(&m, &style, 360, 400);
    longer = style;
    longer.press_shake_duration_ms = 720;
    if (rmgui_element_motion_step(&m, &longer, 16) != 0 || rmgui_element_motion_is_moving(&m))
        finished_ok = 0;
    expect(finished_ok, "a shake cut to 0 ms or already over stays finished", "");
}

/* ------------------------------------------------------------- shadow */

/*
 * Hover alone casts the ADD glow in the hover colour with no offset, and at
 * rest-on its alpha is 3/8 of hover_glow.a; lift held with hover casts the
 * OVER lift shadow in the shadow colour, dropped below the element; a zero
 * glow blur casts nothing. Catches the glow winning over the lift, the
 * modes swapped, a glow cast without blur, or a glow at the full authored
 * alpha.
 */
static void check_shadow_precedence(void)
{
    rmgui_style_motion_resolved_t style, no_blur;
    rmgui_element_motion_t m;
    visual_t v;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "shadow: builtin BUTTON resolves", "");
        return;
    }
    expect(style.hover_glow.a > 0 && style.hover_glow_blur_px > 0 && style.lift_shadow.a > 0,
           "builtin BUTTON authors both a glow and a lift shadow", "");
    rmgui_element_motion_init(&m, &style);
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER);
    run(&m, &style, 3000);
    v = visual_of(&m, &style, 100);
    expect((v.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) && v.shadow.mode == RMGUI_DRAW_MODE_ADD &&
               v.shadow.color.r == style.hover_glow.r && v.shadow.offset_y == 0 &&
               v.shadow.blur_px == style.hover_glow_blur_px &&
               v.shadow.radii.top_left == CORNER_PX && v.shadow.radii.top_right == CORNER_PX &&
               v.shadow.radii.bottom_right == CORNER_PX && v.shadow.radii.bottom_left == CORNER_PX,
           "hover alone casts the ADD glow", "");
    expect(rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_HOVER) == ONE &&
               v.shadow.color.a == (3 * style.hover_glow.a + 4) / 8,
           "the glow at rest-on is 3/8 of hover_glow.a", "");
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_LIFTED);
    run(&m, &style, 400);
    v = visual_of(&m, &style, 100);
    expect((v.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) && v.shadow.mode == RMGUI_DRAW_MODE_OVER &&
               v.shadow.color.r == style.lift_shadow.r &&
               v.shadow.color.g == style.lift_shadow.g && v.shadow.color.a > 0 &&
               v.shadow.offset_y >= 2 && v.shadow.blur_px == style.lift_shadow_blur_px,
           "lift beats hover for the shadow", "");
    no_blur = style;
    no_blur.hover_glow_blur_px = 0;
    rmgui_element_motion_init(&m, &no_blur);
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER);
    run(&m, &no_blur, 400);
    v = visual_of(&m, &no_blur, 100);
    expect(!(v.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) && v.shadow.color.a == 0,
           "a zero glow blur casts no glow", "");
    style.hover_glow_blur_px = 80;
    style.spring_damping = UINT16_MAX;
    rmgui_element_motion_init(&m, &style);
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER);
    (void)rmgui_element_motion_step(&m, &style, 10000);
    v = visual_of(&m, &style, 100);
    expect(m.hover.damping == UINT16_MAX && v.shadow.blur_px == 80 &&
               (v.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0,
           "element motion preserves full damping and authored blur ranges", "");
}

/* Device-pixel radii are independent of both the resolved style radius and
 * its scale percent. A sharp silhouette probe checks that the returned
 * transform scales each result's shadow exactly like the painted fill. */
static void check_asymmetric_shadow_radii(void)
{
    enum { W = 96, H = 80, EW = 48, EH = 40 };
    const rmgui_corner_radii_t radii = {1, 4, 9, 13};
    const rmgui_rect_t rect = {24, 20, EW, EH}, clip = {0, 0, W, H};
    const rmgui_color_t white = {255, 255, 255, 255};
    uint8_t actual_pixels[W * H * 4], expected_pixels[W * H * 4], source_pixels[EW * EH * 4];
    rmgui_fb_t actual = {W, H, actual_pixels}, expected = {W, H, expected_pixels};
    rmgui_fb_t source = {EW, EH, source_pixels};
    rmgui_layer_t layer = {0};
    rmgui_style_resolved_t rs;
    if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_BUTTON,
                            RMGUI_STYLE_STATE_NORMAL, 13, 200, &rs) != 0) {
        expect(0, "asymmetric radii: builtin BUTTON resolves at 200%", "");
        return;
    }
    rs.corner_radius = 19;
    rs.motion.press_pop_scale_q16 = rs.motion.lift_scale_q16 = 3 * ONE / 2;
    rs.motion.hover_glow = rs.motion.lift_shadow = white;
    rs.motion.hover_glow_blur_px = 4;
    if (rmgui_layer_alloc(&layer, EW, EH, 0) != 0) {
        expect(0, "asymmetric radii: layer allocates", "");
        return;
    }
    for (int lift = 0; lift < 2; ++lift) {
        rmgui_element_motion_t motion;
        visual_t v;
        rmgui_element_motion_init(&motion, &rs.motion);
        (void)rmgui_element_motion_set_levels(&motion, lift ? RMGUI_ELEMENT_MOTION_LIFTED :
            RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED);
        run(&motion, &rs.motion, 3000);
        v.flags = rmgui_element_motion_visual(&motion, &rs, radii, &v.t, &v.shadow);
        expect((v.flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0 &&
                   v.shadow.mode == (lift ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD) &&
                   v.shadow.radii.top_left == radii.top_left &&
                   v.shadow.radii.top_right == radii.top_right &&
                   v.shadow.radii.bottom_right == radii.bottom_right &&
                   v.shadow.radii.bottom_left == radii.bottom_left,
               "glow and lift preserve all four device-pixel radii at 200%", lift ? "lift" : "glow");
        expect((v.flags & RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM) != 0 &&
                   v.t.scale_x_q16 == 3 * ONE / 2 && v.t.scale_y_q16 == 3 * ONE / 2,
               "the visual returns its layer scale without scaling corner radii", lift ? "lift" : "glow");
        rmgui_layer_shadow_t probe = v.shadow;
        probe.offset_x = probe.offset_y = probe.blur_px = 0;
        probe.color = white;
        probe.mode = RMGUI_DRAW_MODE_OVER;
        memset(actual_pixels, 0, sizeof actual_pixels);
        memset(expected_pixels, 0, sizeof expected_pixels);
        memset(source_pixels, 0, sizeof source_pixels);
        int ok = rmgui_layer_composite(&layer, &actual, &source, rect, clip, &v.t, &probe) == 0;
        ok &= rmgui_draw_fill_rounded_corners(&source, (rmgui_rect_t){0, 0, EW, EH},
            (rmgui_rect_t){0, 0, EW, EH}, radii, white, RMGUI_DRAW_MODE_OVER) == 0;
        ok &= rmgui_layer_composite(&layer, &expected, &source, rect, clip, &v.t, NULL) == 0;
        expect(ok && memcmp(actual_pixels, expected_pixels, sizeof actual_pixels) == 0,
               "one layer transform scales the asymmetric shadow and fill identically", lift ? "lift" : "glow");
    }
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------- constants */

/*
 * Mid-rise, one 1 ms step under stiffer, less damped constants moves the
 * hover spring by nearly what the old constants would (velocity kept) and
 * the new constants are in force. Catches a re-init that zeroes velocity
 * (the step barely moves) or snaps the position (a jump), and constants
 * that are never re-applied.
 */
static void check_live_constants(void)
{
    rmgui_style_motion_resolved_t style, springy;
    rmgui_element_motion_t m, old_step, new_step;
    if (builtin_motion(RMGUI_STYLE_CLASS_TAB, 100, &style) != 0) {
        expect(0, "constants: builtin TAB resolves", "");
        return;
    }
    springy = style;
    springy.spring_stiffness = (uint16_t)(style.spring_stiffness * 2);
    springy.spring_damping = (uint16_t)(style.spring_damping / 2);
    rmgui_element_motion_init(&m, &style);
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER);
    run(&m, &style, 48);
    old_step = m;
    new_step = m;
    (void)rmgui_element_motion_step(&old_step, &style, 1);
    (void)rmgui_element_motion_step(&new_step, &springy, 1);
    int32_t old_move = old_step.hover.value_q16 - m.hover.value_q16;
    int32_t new_move = new_step.hover.value_q16 - m.hover.value_q16;
    int32_t gap = new_move - old_move;
    char detail[80];
    snprintf(detail, sizeof detail, "old move %ld, new move %ld", (long)old_move,
             (long)new_move);
    expect(old_move > 2000 && gap < 1000 && gap > -1000,
           "a live constant change keeps position and velocity", detail);
    expect(new_step.hover.stiffness == springy.spring_stiffness &&
               new_step.hover.damping == springy.spring_damping,
           "step applies the style's current spring constants", "");
}

/* ------------------------------------------------------------- levels */

/*
 * Every level set, held for 1 s under a style with both shakes authored,
 * never offsets the element, and holding nothing stays still. Catches a
 * PRESSED level that implies the attention shake.
 */
static void check_levels_never_shake(void)
{
    rmgui_style_motion_resolved_t style;
    int ok = 1;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "levels: builtin BUTTON resolves", "");
        return;
    }
    expect(style.press_shake_amplitude_px > 0 && style.press_shake_duration_ms > 0,
           "builtin BUTTON authors a press shake", "");
    for (unsigned levels = 0; levels <= LEVELS_ALL; ++levels) {
        rmgui_element_motion_t m;
        rmgui_element_motion_init(&m, &style);
        if (rmgui_element_motion_set_levels(&m, levels) != (levels != 0))
            ok = 0;
        if (levels == 0 && rmgui_element_motion_is_moving(&m))
            ok = 0;
        for (int ms = 0; ms <= 1000; ms += FRAME_MS) {
            if (visual_of(&m, &style, 100).t.offset_x_q16 != 0)
                ok = 0;
            (void)rmgui_element_motion_step(&m, &style, FRAME_MS);
        }
    }
    expect(ok, "set_levels alone never starts a shake", "");
}

/* ------------------------------------------------------------- progress */

/*
 * The channel query: NULL, zero, several bits or an unknown bit read 0;
 * the envelopes read ONE until triggered, then OUT_QUAD of their elapsed
 * time, ONE again once finished; the SHAKE and REFUSAL bits never act as
 * levels. Each level's progress is the one its visual is mixed by, and it
 * runs 0 -> ONE -> 0 through intermediate values even under a style that
 * shows nothing. Catches a query that answers for the wrong spring, a
 * progress read back from the visual (0 under a zero-motion style), a
 * level that jumps when its style shows nothing, and set_levels taking
 * the query bits as levels.
 */
static void check_progress(void)
{
    rmgui_style_motion_resolved_t style, still;
    rmgui_element_motion_t m;
    visual_t v;
    int32_t p;
    int ok = 1;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0 ||
        builtin_motion(RMGUI_STYLE_CLASS_TAB, 100, &still) != 0) {
        expect(0, "progress: builtin BUTTON and TAB resolve", "");
        return;
    }
    rmgui_element_motion_init(&m, &style);
    expect(rmgui_element_motion_progress(NULL, RMGUI_ELEMENT_MOTION_SHAKE) == 0 &&
               rmgui_element_motion_progress(&m, 0) == 0 &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE |
                                                     RMGUI_ELEMENT_MOTION_REFUSAL) == 0 &&
               rmgui_element_motion_progress(&m, 0x20u) == 0,
           "NULL, no channel, two channels or an unknown bit read 0", "");
    expect(rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_HOVER) == 0 &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_PRESSED) == 0 &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_LIFTED) == 0 &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE) == ONE &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_REFUSAL) == ONE,
           "at init the levels read 0 and the untriggered envelopes ONE", "");
    expect(rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_SHAKE |
                                                   RMGUI_ELEMENT_MOTION_REFUSAL) == 0 &&
               !rmgui_element_motion_is_moving(&m) &&
               rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE) == ONE,
           "the SHAKE and REFUSAL bits are never levels", "");

    rmgui_element_motion_shake(&m, &style);
    rmgui_element_motion_refuse(&m, &style, 5u);
    if (rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE) != 0 ||
        rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_REFUSAL) != 0)
        ok = 0;
    run(&m, &style, 96);
    if (rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE) !=
            rmgui_motion_ease(RMGUI_MOTION_EASE_OUT_QUAD, 96, style.press_shake_duration_ms) ||
        rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_REFUSAL) !=
            rmgui_motion_ease(RMGUI_MOTION_EASE_OUT_QUAD, 96, style.refusal_shake_duration_ms))
        ok = 0;
    run(&m, &style, 2000);
    if (rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_SHAKE) != ONE ||
        rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_REFUSAL) != ONE)
        ok = 0;
    expect(ok, "an envelope reads 0 when triggered, OUT_QUAD while running, ONE when done", "");

    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_HOVER);
    run(&m, &style, 48);
    v = visual_of(&m, &style, 100);
    p = rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_HOVER);
    expect(p > 0 && p < ONE &&
               v.shadow.color.a == (rmgui_motion_mix(0, 3 * style.hover_glow.a, p) + 4) / 8,
           "HOVER reads the progress the glow alpha (3/8 of hover_glow.a) is mixed by", "");
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_PRESSED);
    style.lift_scale_q16 = ONE;
    run(&m, &style, 48);
    v = visual_of(&m, &style, 100);
    p = rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_PRESSED);
    expect(p > 0 && p < ONE && v.t.scale_x_q16 == rmgui_motion_mix(ONE, style.press_pop_scale_q16, p),
           "PRESSED reads the progress the pop scale is mixed by", "");
    rmgui_element_motion_set_levels(&m, RMGUI_ELEMENT_MOTION_LIFTED);
    run(&m, &style, 48);
    v = visual_of(&m, &style, 100);
    p = rmgui_element_motion_progress(&m, RMGUI_ELEMENT_MOTION_LIFTED);
    expect(p > 0 && p < ONE && v.shadow.color.a == rmgui_motion_mix(0, style.lift_shadow.a, p),
           "LIFTED reads the progress the lift shadow alpha is mixed by", "");

    ok = 1;
    rmgui_element_motion_init(&m, &still);
    rmgui_element_motion_set_levels(&m, LEVELS_ALL);
    run(&m, &still, 48);
    for (unsigned bit = RMGUI_ELEMENT_MOTION_HOVER; bit <= RMGUI_ELEMENT_MOTION_LIFTED; bit <<= 1) {
        p = rmgui_element_motion_progress(&m, bit);
        if (p <= 0 || p >= ONE)
            ok = 0;
    }
    run(&m, &still, 2000);
    for (unsigned bit = RMGUI_ELEMENT_MOTION_HOVER; bit <= RMGUI_ELEMENT_MOTION_LIFTED; bit <<= 1)
        if (rmgui_element_motion_progress(&m, bit) != ONE)
            ok = 0;
    rmgui_element_motion_set_levels(&m, 0);
    run(&m, &still, 2000);
    for (unsigned bit = RMGUI_ELEMENT_MOTION_HOVER; bit <= RMGUI_ELEMENT_MOTION_LIFTED; bit <<= 1)
        if (rmgui_element_motion_progress(&m, bit) != 0)
            ok = 0;
    expect(ok && visual_of(&m, &still, 100).flags == 0,
           "levels progress smoothly under a style that shows nothing", "");
}

/* ------------------------------------------------------------------ sway */

/* Degrees of the tests' largest sway angle. */
#define SWAY_DEG 8

static int sways_equal(const rmgui_element_sway_t *a, const rmgui_element_sway_t *b)
{
    return springs_equal(&a->lean, &b->lean) && a->travel_px == b->travel_px &&
           a->sample_ms == b->sample_ms && a->idle_ms == b->idle_ms &&
           a->dragging == b->dragging;
}

/* The rotation of a full lean at SWAY_DEG, rounded. */
static int32_t full_lean_turns(void)
{
    return (SWAY_DEG * ONE + 180) / 360;
}

/* Drags `s` at speed_px_s (device px/s) for total_ms, one FRAME_MS step
 * and one move per frame, the moves summing to the travel exactly. */
static void sway_drag_for(rmgui_element_sway_t *s, const rmgui_style_motion_resolved_t *style,
                          int speed_px_s, int scale_percent, unsigned total_ms)
{
    int64_t travelled = 0;
    for (unsigned t = FRAME_MS; t <= total_ms; t += FRAME_MS) {
        int64_t due = (int64_t)speed_px_s * t / 1000;
        (void)rmgui_element_sway_step(s, style, FRAME_MS);
        (void)rmgui_element_sway_drag(s, (int)(due - travelled), scale_percent);
        travelled = due;
    }
}

/*
 * A steady drag leans toward its direction by its speed over the full-lean
 * speed (1000 logical px/s scaled): 2000 px/s settles at exactly the full
 * lean, 500 px/s at half of it, -2000 px/s at the full lean the other way,
 * and at scale 200 twice the device speed leans exactly as far. Catches a
 * lean not clamped to max_deg, a speed left in 1x px/s, the wrong full-lean
 * speed, and a sign flipped (moving right must lean clockwise).
 */
static void check_sway_lean(void)
{
    rmgui_style_motion_resolved_t style, style2;
    rmgui_element_sway_t s;
    int32_t full = full_lean_turns(), half, left, at200;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0 ||
        builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 200, &style2) != 0) {
        expect(0, "sway: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &style);
    expect(rmgui_element_sway_grab(&s) == 1, "a first grab changes the sway", "");
    sway_drag_for(&s, &style, 2000, 100, 2000);
    expect(rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) == full,
           "a steady drag past the full-lean speed settles at exactly max_deg", "2000 px/s");
    rmgui_element_sway_init(&s, &style);
    rmgui_element_sway_grab(&s);
    sway_drag_for(&s, &style, 500, 100, 2000);
    half = rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE);
    expect(half == (full + 1) / 2 || half == full / 2,
           "half the full-lean speed settles at half of max_deg", "500 px/s");
    rmgui_element_sway_init(&s, &style);
    rmgui_element_sway_grab(&s);
    sway_drag_for(&s, &style, -2000, 100, 2000);
    left = rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE);
    expect(left == -full, "a leftward drag leans counter-clockwise", "-2000 px/s");
    rmgui_element_sway_init(&s, &style2);
    rmgui_element_sway_grab(&s);
    sway_drag_for(&s, &style2, 1000, 200, 2000);
    at200 = rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE);
    expect(at200 == half, "at scale 200 twice the device speed leans the same", "1000 px/s at 200");
    expect(rmgui_element_sway_turns_q16(&s, 0) == 0 &&
               rmgui_element_sway_turns_q16(&s, 2 * SWAY_DEG * ONE) == 2 * half,
           "the rotation scales with max_deg", "0 and 2x");
}

/*
 * A pointer at rest sends the lean upright exactly 50 ms of stepped clock
 * after the last move, whatever the partition: 49 ms keeps the target, the
 * 50th sends it upright, and a step straddling the deadline equals the same
 * time in two steps. Moves at one clock time accumulate into one sample,
 * and a drag outside a grab changes nothing. Catches a deadline counted in
 * calls, a deadline applied at the end of the straddling step, and
 * same-time moves dropped (the second sample reads no travel).
 */
static void check_sway_timing(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_sway_t s, split, before, ref;
    int32_t leaning, upright;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "sway timing: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &style);
    before = s;
    expect(rmgui_element_sway_drag(&s, 50, 100) == 0 && sways_equal(&s, &before) &&
               rmgui_element_sway_release(&s) == 0,
           "outside a grab a drag and a release change nothing", "");
    rmgui_element_sway_grab(&s);
    (void)rmgui_element_sway_step(&s, &style, 20);
    expect(rmgui_element_sway_drag(&s, 10, 100) == 1, "a sampled move sets the lean", "500 px/s");
    split = s;
    (void)rmgui_element_sway_step(&split, &style, 49);
    leaning = split.lean.target_q16;
    (void)rmgui_element_sway_step(&split, &style, 1);
    upright = split.lean.target_q16;
    (void)rmgui_element_sway_step(&s, &style, 2000);
    expect(leaning != 0 && upright == 0 && rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) == 0,
           "the lean holds 49 ms after the last move, heads upright at 50 and settles", "");
    rmgui_element_sway_init(&ref, &style);
    rmgui_element_sway_grab(&ref);
    (void)rmgui_element_sway_step(&ref, &style, 10);
    (void)rmgui_element_sway_drag(&ref, 10, 100);
    rmgui_element_sway_init(&s, &style);
    rmgui_element_sway_grab(&s);
    (void)rmgui_element_sway_step(&s, &style, 20);
    (void)rmgui_element_sway_drag(&s, 10, 100);
    (void)rmgui_element_sway_drag(&s, 10, 100);
    (void)rmgui_element_sway_step(&s, &style, 10);
    (void)rmgui_element_sway_drag(&s, 0, 100);
    expect(ref.lean.target_q16 != 0 && s.lean.target_q16 == ref.lean.target_q16,
           "moves at one clock time accumulate into one sample",
           "10 px + 10 px at 20 ms, then 0 px at 30 ms leans as 10 px in 10 ms");
    for (uint16_t first = 1; first < 90; first += 7) {
        s = split = before;
        rmgui_element_sway_grab(&s);
        sway_drag_for(&s, &style, 1500, 100, 160);
        split = s;
        (void)rmgui_element_sway_step(&s, &style, 90);
        (void)rmgui_element_sway_step(&split, &style, first);
        (void)rmgui_element_sway_step(&split, &style, (uint16_t)(90 - first));
        if (!sways_equal(&s, &split)) {
            expect(0, "a step straddling the rest deadline equals the same time split", "");
            break;
        }
    }
}

/*
 * After a release the lean springs upright and the sway comes to rest:
 * is_moving reads 1 until then and 0 after, with the rotation 0. While a
 * lean is held at its target, the armed deadline alone keeps is_moving 1.
 * NULL arguments read 0 and change nothing. Catches a host told to sleep
 * with a deadline pending (the lean would stay tilted), and a release that
 * leaves the lean where it was.
 */
static void check_sway_rest(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_sway_t s;
    int moving_while_held;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "sway rest: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &style);
    expect(!rmgui_element_sway_is_moving(&s) && rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) == 0,
           "an initialised sway is upright at rest", "");
    rmgui_element_sway_grab(&s);
    sway_drag_for(&s, &style, 2000, 100, 2000);
    (void)rmgui_element_sway_drag(&s, 0, 100);
    (void)rmgui_element_sway_drag(&s, 0, 100);
    moving_while_held = rmgui_element_sway_is_moving(&s);
    expect(rmgui_element_sway_release(&s) == 1 && rmgui_element_sway_is_moving(&s),
           "a release moves a leaning sway", "");
    for (int i = 0; i < 200 && rmgui_element_sway_is_moving(&s); ++i)
        (void)rmgui_element_sway_step(&s, &style, FRAME_MS);
    expect(!rmgui_element_sway_is_moving(&s) && rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) == 0 &&
               rmgui_element_sway_step(&s, &style, FRAME_MS) == 0,
           "a released sway comes to rest upright", "");
    expect(moving_while_held, "an armed deadline under a held lean keeps the host waking", "");
    rmgui_element_sway_init(NULL, &style);
    expect(rmgui_element_sway_grab(NULL) == 0 && rmgui_element_sway_drag(NULL, 5, 100) == 0 &&
               rmgui_element_sway_release(NULL) == 0 &&
               rmgui_element_sway_step(NULL, &style, 5) == 0 &&
               rmgui_element_sway_step(&s, NULL, 5) == 0 && !rmgui_element_sway_is_moving(NULL) &&
               rmgui_element_sway_turns_q16(NULL, ONE) == 0,
           "NULL arguments read 0", "");
}

/* The builtin spring presets' constants (stiffness, damping). */
static const uint16_t SWAY_PRESETS[][2] = {{240, 26}, {360, 20}, {120, 24}};
#define SWAY_PRESET_COUNT (sizeof SWAY_PRESETS / sizeof SWAY_PRESETS[0])

/* `base` with spring constants (stiffness, damping). */
static rmgui_style_motion_resolved_t with_spring(const rmgui_style_motion_resolved_t *base,
                                                 uint16_t stiffness, uint16_t damping)
{
    rmgui_style_motion_resolved_t style = *base;
    style.spring_stiffness = stiffness;
    style.spring_damping = damping;
    return style;
}

/* The lean's furthest swing each way over total_ms of 1 ms steps, Q16
 * full leans. */
static void sway_swings(rmgui_element_sway_t s, const rmgui_style_motion_resolved_t *style,
                        unsigned total_ms, int32_t *most, int32_t *least)
{
    *most = *least = 0;
    for (unsigned t = 0; t < total_ms; ++t) {
        int32_t lean;
        (void)rmgui_element_sway_step(&s, style, 1);
        lean = s.lean.value_q16 / 16;
        *most = lean > *most ? lean : *most;
        *least = lean < *least ? lean : *least;
    }
}

/*
 * An impulse kicks an upright sway at rest off rest: it returns 1, the
 * sway reads moving, and the lean swings first the impulse's way. Its
 * amplitude is in full leans of undamped swing: under damping 1 at
 * stiffness 400, 1000 and 3000 the first swing reaches within 5% under the
 * amplitude and the swing back within 15%; the damped builtin presets
 * swing less. Amplitude 0 and NULL change nothing.
 * Catches an impulse that writes position (the lean jumps instead of
 * swinging), a velocity not scaled by sqrt(stiffness) (the swing changes
 * with stiffness), a unit off by the lean's PROGRESS_UNITS or the 1 ms
 * substep, and a flipped sign.
 */
static void check_sway_impulse_swing(void)
{
    static const uint16_t STIFF[] = {400, 1000, 3000};
    rmgui_style_motion_resolved_t base, style;
    rmgui_element_sway_t s, before;
    int32_t most, least;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &base) != 0) {
        expect(0, "sway impulse: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &base);
    before = s;
    expect(rmgui_element_sway_impulse(&s, 0) == 0 && sways_equal(&s, &before) &&
               rmgui_element_sway_impulse(NULL, ONE) == 0,
           "an impulse of 0, or of NULL, changes nothing", "");
    expect(rmgui_element_sway_impulse(&s, ONE) == 1 && rmgui_element_sway_is_moving(&s) &&
               s.lean.value_q16 == 0 && s.lean.target_q16 == 0,
           "an impulse sets an upright sway moving without moving the lean yet", "");
    expect(rmgui_element_sway_step(&s, &base, FRAME_MS) == 1 &&
               rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) > 0,
           "a positive impulse swings clockwise first", "");
    rmgui_element_sway_init(&s, &base);
    (void)rmgui_element_sway_impulse(&s, -ONE);
    (void)rmgui_element_sway_step(&s, &base, FRAME_MS);
    expect(rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) < 0,
           "a negative impulse swings counter-clockwise first", "");
    for (size_t i = 0; i < sizeof STIFF / sizeof STIFF[0]; ++i) {
        style = with_spring(&base, STIFF[i], 1);
        rmgui_element_sway_init(&s, &style);
        (void)rmgui_element_sway_impulse(&s, ONE / 2);
        sway_swings(s, &style, 400, &most, &least);
        if (most > ONE / 2 || most < ONE / 2 * 95 / 100 || -least > ONE / 2 ||
            -least < ONE / 2 * 85 / 100) {
            char detail[80];
            (void)snprintf(detail, sizeof detail, "stiffness %u: +%ld -%ld of %d",
                           STIFF[i], (long)most, (long)-least, ONE / 2);
            expect(0, "a nearly undamped lean swings the impulse's amplitude each way", detail);
        }
    }
    for (size_t i = 0; i < SWAY_PRESET_COUNT; ++i) {
        style = with_spring(&base, SWAY_PRESETS[i][0], SWAY_PRESETS[i][1]);
        rmgui_element_sway_init(&s, &style);
        (void)rmgui_element_sway_impulse(&s, ONE);
        sway_swings(s, &style, 1000, &most, &least);
        expect(most > ONE / 4 && most < ONE, "a builtin preset damps the first swing",
               "between a quarter and one full lean");
    }
}

/*
 * Under every builtin preset an impulsed sway comes to rest upright within
 * 1024 ms after an impulse of one full lean and within 1500 ms after the
 * largest impulse. Along the way is_moving reads 1 while a step moves the
 * lean, and once it reads 0 the rotation is 0 and a step changes nothing.
 * Catches a sway that never settles, a host told to sleep while the lean
 * still rings, and a host woken by a sway at rest.
 */
static void check_sway_impulse_rest(void)
{
    rmgui_style_motion_resolved_t base, style;
    rmgui_element_sway_t s, probe;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &base) != 0) {
        expect(0, "sway impulse rest: builtin BUTTON resolves", "");
        return;
    }
    for (size_t i = 0; i < 2 * SWAY_PRESET_COUNT; ++i) {
        int largest = i >= SWAY_PRESET_COUNT;
        int32_t amplitude = largest ? 16 * ONE : ONE;
        unsigned bound_ms = largest ? 1500 : 1024, t = 0;
        int consistent = 1;
        char detail[64];
        style = with_spring(&base, SWAY_PRESETS[i % SWAY_PRESET_COUNT][0],
                            SWAY_PRESETS[i % SWAY_PRESET_COUNT][1]);
        rmgui_element_sway_init(&s, &style);
        (void)rmgui_element_sway_impulse(&s, amplitude);
        for (; t < 4000 && rmgui_element_sway_is_moving(&s); t += FRAME_MS) {
            probe = s;
            consistent &= rmgui_element_sway_step(&probe, &style, 1) == 1;
            consistent &= rmgui_element_sway_step(&s, &style, FRAME_MS) == 1;
        }
        (void)snprintf(detail, sizeof detail, "stiffness %u damping %u amplitude %ld: %u ms",
                       style.spring_stiffness, style.spring_damping, (long)amplitude, t);
        expect(t <= bound_ms && !rmgui_element_sway_is_moving(&s) && s.lean.value_q16 == 0 &&
                   rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) == 0 &&
                   rmgui_element_sway_step(&s, &style, FRAME_MS) == 0,
               "an impulsed sway comes to rest upright within its bound", detail);
        expect(consistent, "is_moving reads 1 while a step moves the rung lean", detail);
    }
}

/*
 * Stepping an impulsed sway by one call equals stepping it by frames or by
 * uneven pieces of the same time, with a second impulse fired between two
 * steps at the same clock time in each split. Catches an impulse that
 * depends on the step split (spread over a step, or applied per call).
 */
static void check_sway_impulse_split(void)
{
    static const uint16_t PIECES[] = {1, 7, 16, 33, 3, 90, 50};
    rmgui_style_motion_resolved_t style;
    rmgui_element_sway_t whole, framed, pieces;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "sway impulse split: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&whole, &style);
    (void)rmgui_element_sway_impulse(&whole, ONE);
    framed = pieces = whole;
    (void)rmgui_element_sway_step(&whole, &style, 200);
    for (int i = 0; i < 200 / 8; ++i)
        (void)rmgui_element_sway_step(&framed, &style, 8);
    for (size_t i = 0; i < 4; ++i)
        (void)rmgui_element_sway_step(&pieces, &style, PIECES[i]);
    (void)rmgui_element_sway_step(&pieces, &style, (uint16_t)(200 - 1 - 7 - 16 - 33));
    (void)rmgui_element_sway_impulse(&whole, -ONE / 3);
    (void)rmgui_element_sway_impulse(&framed, -ONE / 3);
    (void)rmgui_element_sway_impulse(&pieces, -ONE / 3);
    (void)rmgui_element_sway_step(&whole, &style, 143);
    for (int i = 0; i < 143; ++i)
        (void)rmgui_element_sway_step(&framed, &style, 1);
    for (size_t i = 4; i < 7; ++i)
        (void)rmgui_element_sway_step(&pieces, &style, PIECES[i]);
    expect(whole.lean.value_q16 != 0 && sways_equal(&whole, &framed) &&
               sways_equal(&whole, &pieces),
           "an impulsed sway stepped whole equals the same time split", "200 ms, impulse, 143 ms");
}

/*
 * Impulses add: kicking by a then b leaves the velocity the two kicks give
 * from rest summed, equal and opposite kicks at one clock time leave the
 * sway at rest, and the velocity saturates at the largest impulse's (an
 * amplitude past +-16 full leans kicks as +-16). Catches an impulse that
 * replaces the velocity, one that adds position, and an unbounded
 * velocity.
 */
static void check_sway_impulse_add(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_sway_t s, a, b, max;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "sway impulse add: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &style);
    a = b = max = s;
    (void)rmgui_element_sway_impulse(&a, ONE / 3);
    (void)rmgui_element_sway_impulse(&b, 5 * ONE / 7);
    (void)rmgui_element_sway_impulse(&s, ONE / 3);
    expect(rmgui_element_sway_impulse(&s, 5 * ONE / 7) == 1 && s.lean.velocity != 0 &&
               s.lean.velocity == a.lean.velocity + b.lean.velocity &&
               s.lean.value_q16 == 0,
           "two impulses add their velocities", "");
    (void)rmgui_element_sway_step(&s, &style, 37);
    a = s;
    expect(rmgui_element_sway_impulse(&s, ONE) == 1 && rmgui_element_sway_impulse(&s, -ONE) == 1 &&
               sways_equal(&s, &a),
           "equal and opposite impulses mid-swing cancel", "");
    rmgui_element_sway_init(&s, &style);
    (void)rmgui_element_sway_impulse(&s, 3);
    expect(rmgui_element_sway_impulse(&s, -3) == 1 && !rmgui_element_sway_is_moving(&s),
           "equal and opposite impulses at rest leave the sway at rest", "");
    (void)rmgui_element_sway_impulse(&max, 16 * ONE);
    rmgui_element_sway_init(&s, &style);
    (void)rmgui_element_sway_impulse(&s, INT32_MAX);
    a = s;
    expect(sways_equal(&s, &max) && rmgui_element_sway_impulse(&s, ONE) == 0 &&
               sways_equal(&s, &a) && rmgui_element_sway_impulse(&s, -ONE) == 1,
           "an impulse past 16 full leans kicks as 16, and the velocity saturates there", "");
}

/*
 * During a drag an impulse rings the lean about the drag's lean: it
 * changes neither the target, the speed sample nor the rest deadline; the
 * rotation departs from an unkicked twin's, and after the same moves the
 * two sways are equal again. Kicked before a grab, the ringing survives
 * the grab. Kicked with no drag, a move still changes nothing. Catches an
 * impulse that sends the lean upright, restarts or ends the drag, or is
 * dropped by a grab.
 */
static void check_sway_impulse_drag(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_element_sway_t s, twin, before;
    int departed = 0;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, 100, &style) != 0) {
        expect(0, "sway impulse drag: builtin BUTTON resolves", "");
        return;
    }
    rmgui_element_sway_init(&s, &style);
    (void)rmgui_element_sway_grab(&s);
    sway_drag_for(&s, &style, 500, 100, 2000);
    twin = before = s;
    expect(rmgui_element_sway_impulse(&s, -ONE) == 1 && s.lean.target_q16 == before.lean.target_q16 &&
               s.lean.target_q16 != 0 && s.travel_px == before.travel_px &&
               s.sample_ms == before.sample_ms && s.idle_ms == before.idle_ms && s.dragging == 1,
           "an impulse during a drag changes only the lean's velocity", "");
    for (unsigned t = FRAME_MS; t <= 1000; t += FRAME_MS) {
        (void)rmgui_element_sway_step(&s, &style, FRAME_MS);
        (void)rmgui_element_sway_step(&twin, &style, FRAME_MS);
        (void)rmgui_element_sway_drag(&s, 8, 100);
        (void)rmgui_element_sway_drag(&twin, 8, 100);
        departed |= rmgui_element_sway_turns_q16(&s, SWAY_DEG * ONE) !=
                    rmgui_element_sway_turns_q16(&twin, SWAY_DEG * ONE);
    }
    expect(departed && sways_equal(&s, &twin),
           "a kicked drag rings about the drag's lean and settles back onto it", "");
    rmgui_element_sway_init(&s, &style);
    (void)rmgui_element_sway_impulse(&s, ONE);
    (void)rmgui_element_sway_step(&s, &style, 30);
    before = s;
    expect(rmgui_element_sway_drag(&s, 40, 100) == 0 && sways_equal(&s, &before),
           "an impulse starts no drag", "");
    expect(rmgui_element_sway_grab(&s) == 1 && s.lean.velocity == before.lean.velocity &&
               s.lean.velocity != 0 && rmgui_element_sway_is_moving(&s),
           "a grab keeps an impulse's ringing", "");
}

/* ------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_bytes(uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i) {
        fnv ^= (uint8_t)(value >> (8 * i));
        fnv *= 16777619u;
    }
}

static void hash32(int32_t value)
{
    hash_bytes((uint32_t)value, 4);
}

static void hash_visual(const visual_t *v)
{
    hash32((int32_t)v->flags);
    hash32(v->t.offset_x_q16);
    hash32(v->t.scale_x_q16);
    hash32(v->t.scale_y_q16);
    hash32(v->shadow.offset_y);
    hash32(v->shadow.blur_px);
    hash_bytes(v->shadow.color.a, 1);
    hash_bytes((uint64_t)v->shadow.mode, 1);
}

/* A fixed drag of a sway: grab, a zig-zag of moves of uneven size and
 * spacing, an impulse mid-drag, a pause past the rest deadline, a release,
 * an impulse after it, each step's result, each impulse's result,
 * is_moving and rotation hashed. */
static void hash_sway(const rmgui_style_motion_resolved_t *style, int scale_percent)
{
    static const int MOVES[] = {3, 17, 40, 40, -5, -60, -61, 0, 22, 9};
    rmgui_element_sway_t sw;
    rmgui_element_sway_init(&sw, style);
    hash_bytes((uint64_t)rmgui_element_sway_grab(&sw), 1);
    for (int frame = 0; frame < 60; ++frame) {
        uint16_t dt = (uint16_t)(7 + frame % 13);
        hash_bytes((uint64_t)rmgui_element_sway_step(&sw, style, dt), 1);
        if (frame < 30 || frame >= 40)
            hash_bytes((uint64_t)rmgui_element_sway_drag(&sw, MOVES[frame % 10],
                                                         scale_percent), 1);
        if (frame == 20)
            hash_bytes((uint64_t)rmgui_element_sway_impulse(&sw, -3 * ONE / 4), 1);
        if (frame == 50)
            hash_bytes((uint64_t)rmgui_element_sway_release(&sw), 1);
        if (frame == 52)
            hash_bytes((uint64_t)rmgui_element_sway_impulse(&sw, 5 * ONE / 4), 1);
        hash_bytes((uint64_t)rmgui_element_sway_is_moving(&sw), 1);
        hash32(rmgui_element_sway_turns_q16(&sw, 8 * ONE));
    }
}

/* A fixed script of levels and triggers over BUTTON at two scales, then a
 * fixed sway drag at each, serialised field by field, so the digest is
 * independent of layout. */
static int print_digest(void)
{
    static const int SCALES[] = {100, 250};
    static const unsigned SCRIPT[] = {
        RMGUI_ELEMENT_MOTION_HOVER, RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED,
        RMGUI_ELEMENT_MOTION_HOVER, LEVELS_ALL, RMGUI_ELEMENT_MOTION_LIFTED, 0,
    };
    fnv = 2166136261u;
    for (size_t s = 0; s < sizeof SCALES / sizeof SCALES[0]; ++s) {
        rmgui_style_motion_resolved_t style;
        rmgui_element_motion_t m;
        if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, SCALES[s], &style) != 0) {
            printf("FAIL the digest scene's style did not resolve\n");
            return 1;
        }
        rmgui_element_motion_init(&m, &style);
        for (size_t i = 0; i < sizeof SCRIPT / sizeof SCRIPT[0]; ++i) {
            rmgui_element_motion_set_levels(&m, SCRIPT[i]);
            if (i == 1)
                rmgui_element_motion_shake(&m, &style);
            if (i == 4)
                rmgui_element_motion_refuse(&m, &style, 0xC0FFEEu);
            for (int frame = 0; frame < 40; ++frame) {
                visual_t v;
                hash_bytes((uint64_t)rmgui_element_motion_step(&m, &style, 13), 1);
                hash_bytes((uint64_t)rmgui_element_motion_is_moving(&m), 1);
                hash_bytes((uint64_t)rmgui_element_motion_is_at_rest(&m), 1);
                v = visual_of(&m, &style, SCALES[s]);
                hash_visual(&v);
                for (unsigned bit = 1; bit <= RMGUI_ELEMENT_MOTION_REFUSAL; bit <<= 1)
                    hash32(rmgui_element_motion_progress(&m, bit));
            }
        }
        hash_sway(&style, SCALES[s]);
    }
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

/* The oracle above retains the old controller and visual arithmetic.
 * Only the original engine primitives are shared with the data path. */
static const uint16_t DIFF_CONSTANTS[][2] = {
    {0, 0}, {1, 1}, {120, 24}, {240, 26}, {360, 20},
    {65535, 1000}, {65535, 1001}, {65535, 65535},
};
static const int DIFF_SCALES[] = {-7, 1, 33, 100, 175, 250, 400, 701};
static const uint16_t DIFF_TIMES[] = {0, 1, 2, 17, 35, 36, 49, 50, 51, 72, 257, 1024};
static const uint16_t DIFF_DURATIONS[] = {0, 1, 35, 72, 359, 720, 65535};
static const int DIFF_AMPLITUDES[] = {-32768, -19, -1, 0, 1, 2, 31, 32767};
#define DIFF_COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void differential_style(rmgui_style_motion_resolved_t *style,
                                unsigned constants, unsigned tick)
{
    size_t c = (constants + tick / 97) % DIFF_COUNT(DIFF_CONSTANTS);
    style->spring_stiffness = DIFF_CONSTANTS[c][0];
    style->spring_damping = DIFF_CONSTANTS[c][1];
    style->press_shake_duration_ms = DIFF_DURATIONS[(tick / 37) % DIFF_COUNT(DIFF_DURATIONS)];
    style->refusal_shake_duration_ms = DIFF_DURATIONS[(tick / 23 + 3) % DIFF_COUNT(DIFF_DURATIONS)];
    style->press_shake_amplitude_px = DIFF_AMPLITUDES[(tick / 11) % DIFF_COUNT(DIFF_AMPLITUDES)];
    style->refusal_shake_amplitude_px = DIFF_AMPLITUDES[(tick / 13 + 4) % DIFF_COUNT(DIFF_AMPLITUDES)];
    style->press_pop_scale_q16 = (int32_t)(tick % 7) * ONE / 3;
    style->lift_scale_q16 = (int32_t)(tick % 11) * ONE / 5;
    style->hover_glow = (rmgui_color_t){17, 91, 255, (uint8_t)tick};
    style->lift_shadow = (rmgui_color_t){201, 7, 43, (uint8_t)(tick * 13)};
    style->hover_glow_blur_px = (int)(tick % 19) - 2;
    style->lift_shadow_blur_px = (int)(tick % 31) - 5;
}

static int differential_visual(const rmgui_element_motion_t *data,
                                const rmgui_element_motion_t *old,
                                const rmgui_style_motion_resolved_t *style,
                                int scale, unsigned tick)
{
    rmgui_style_resolved_t rs;
    rmgui_corner_radii_t radii = {(int)(tick % 7) - 2, 3, 17, (int)(tick % 29)};
    visual_t a, b;
    memset(&rs, 0, sizeof rs);
    rs.motion = *style;
    rs.scale_percent = scale;
    a.flags = rmgui_element_motion_visual(data, &rs, radii, &a.t, &a.shadow);
    b.flags = legacy_rmgui_element_motion_visual(old, &rs, radii, &b.t, &b.shadow);
    return visuals_equal(&a, &b);
}

static int differential_motion_case(unsigned constants, int scale)
{
    rmgui_style_motion_resolved_t style = {0};
    rmgui_element_motion_t data, old;
    differential_style(&style, constants, 0);
    rmgui_element_motion_init(&data, &style);
    legacy_rmgui_element_motion_init(&old, &style);
    for (unsigned tick = 0; tick < 768; ++tick) {
        unsigned levels = (tick / 17) & 31u;
        uint16_t dt = tick == 767 ? UINT16_MAX : DIFF_TIMES[tick % DIFF_COUNT(DIFF_TIMES)];
        uint32_t seed = tick % 3 == 0 ? 0 : tick % 3 == 1 ? UINT32_MAX : tick * 0x9e3779b9u;
        int equal = 1;
        differential_style(&style, constants, tick);
        equal &= rmgui_element_motion_set_levels(&data, levels) ==
                 legacy_rmgui_element_motion_set_levels(&old, levels);
        if (tick % 59 == 0)
            equal &= rmgui_element_motion_shake(&data, &style) ==
                     legacy_rmgui_element_motion_shake(&old, &style);
        if (tick % 83 == 0)
            equal &= rmgui_element_motion_refuse(&data, &style, seed) ==
                     legacy_rmgui_element_motion_refuse(&old, &style, seed);
        if (tick == 384) {
            data.shake_ms = old.shake_ms = UINT32_MAX - 100;
            data.refusal_ms = old.refusal_ms = UINT32_MAX - 100;
        }
        equal &= differential_visual(&data, &old, &style, scale, tick);
        equal &= rmgui_element_motion_step(&data, &style, dt) ==
                 legacy_rmgui_element_motion_step(&old, &style, dt);
        equal &= states_equal(&data, &old);
        equal &= rmgui_element_motion_is_moving(&data) ==
                 legacy_rmgui_element_motion_is_moving(&old);
        equal &= rmgui_element_motion_is_at_rest(&data) ==
                 legacy_rmgui_element_motion_is_at_rest(&old);
        for (unsigned channel = 0; channel <= 33; ++channel)
            equal &= rmgui_element_motion_progress(&data, channel) ==
                     legacy_rmgui_element_motion_progress(&old, channel);
        equal &= differential_visual(&data, &old, &style, scale, tick);
        if (!equal) {
            printf("FAIL motion differential (constants=%u scale=%d tick=%u)\n",
                   constants, scale, tick);
            return 0;
        }
    }
    return 1;
}

static int differential_sway_case(unsigned constants, int scale)
{
    static const int MOVES[] = {0, 1, -1, 17, -127, 3000, INT32_MAX, INT32_MIN};
    static const int32_t KICKS[] = {0, 1, -1, ONE / 3, -ONE, 16 * ONE, INT32_MAX, INT32_MIN};
    rmgui_style_motion_resolved_t style = {0};
    rmgui_element_sway_t data, old;
    differential_style(&style, constants, 0);
    rmgui_element_sway_init(&data, &style);
    legacy_rmgui_element_sway_init(&old, &style);
    for (unsigned tick = 0; tick < 768; ++tick) {
        uint16_t dt = tick == 767 ? UINT16_MAX : DIFF_TIMES[tick % DIFF_COUNT(DIFF_TIMES)];
        int equal = 1;
        differential_style(&style, constants, tick);
        if (tick % 71 == 0)
            equal &= rmgui_element_sway_grab(&data) == legacy_rmgui_element_sway_grab(&old);
        if (tick % 89 == 0)
            equal &= rmgui_element_sway_release(&data) == legacy_rmgui_element_sway_release(&old);
        if (tick % 5 != 0)
            equal &= rmgui_element_sway_drag(&data, MOVES[tick % DIFF_COUNT(MOVES)], scale) ==
                     legacy_rmgui_element_sway_drag(&old, MOVES[tick % DIFF_COUNT(MOVES)], scale);
        if (tick % 7 == 0)
            equal &= rmgui_element_sway_impulse(&data, KICKS[(tick / 7) % DIFF_COUNT(KICKS)]) ==
                     legacy_rmgui_element_sway_impulse(&old, KICKS[(tick / 7) % DIFF_COUNT(KICKS)]);
        equal &= rmgui_element_sway_step(&data, &style, dt) ==
                 legacy_rmgui_element_sway_step(&old, &style, dt);
        equal &= sways_equal(&data, &old);
        equal &= rmgui_element_sway_is_moving(&data) == legacy_rmgui_element_sway_is_moving(&old);
        equal &= rmgui_element_sway_turns_q16(&data, (int32_t)tick * ONE - 64 * ONE) ==
                 legacy_rmgui_element_sway_turns_q16(&old, (int32_t)tick * ONE - 64 * ONE);
        if (!equal) {
            printf("FAIL sway differential (constants=%u scale=%d tick=%u)\n",
                   constants, scale, tick);
            return 0;
        }
    }
    return 1;
}

static void check_data_differential(void)
{
    for (unsigned c = 0; c < DIFF_COUNT(DIFF_CONSTANTS); ++c)
        for (size_t s = 0; s < DIFF_COUNT(DIFF_SCALES); ++s) {
            if (!differential_motion_case(c, DIFF_SCALES[s])) ++failures;
            if (!differential_sway_case(c, DIFF_SCALES[s])) ++failures;
        }
}

static void check_wave_differential(void)
{
    static const uint32_t SEEDS[] = {0, 1, 0xc0ffeeu, 0x80000000u, UINT32_MAX};
    rmgui_style_motion_resolved_t style = {0};
    rmgui_element_motion_t old;
    int equal = 1;
    legacy_rmgui_element_motion_init(&old, &style);
    for (size_t d = 0; d < DIFF_COUNT(DIFF_DURATIONS); ++d)
        for (size_t a = 0; a < DIFF_COUNT(DIFF_AMPLITUDES); ++a)
            for (size_t s = 0; s < DIFF_COUNT(SEEDS); ++s) {
                old.shake.duration_ms = old.refusal.duration_ms = DIFF_DURATIONS[d];
                old.refusal_seed = SEEDS[s];
                style.press_shake_amplitude_px = style.refusal_shake_amplitude_px =
                    DIFF_AMPLITUDES[a];
                for (uint32_t t = 0; t <= 1024; ++t) {
                    old.shake.elapsed_ms = old.refusal.elapsed_ms = t;
                    old.shake_ms = t;
                    old.refusal_ms = s & 1u ? UINT32_MAX - t : t;
                    equal &= legacy_shake_px(&old, &style) ==
                        rmgui_motion_wave(&rmgui_element_motion_recipes[3].wave,
                            &old.shake, old.shake_ms, 0, style.press_shake_amplitude_px);
                    equal &= legacy_refusal_px(&old, &style) ==
                        rmgui_motion_wave(&rmgui_element_motion_recipes[4].wave,
                            &old.refusal, old.refusal_ms, old.refusal_seed,
                            style.refusal_shake_amplitude_px);
                }
            }
    expect(equal, "data waves equal legacy at every millisecond", "");
}

static void check_data_primitives(void)
{
    rmgui_motion_map_t map = {0, ONE, 16};
    rmgui_motion_wave_t wave = {RMGUI_MOTION_WAVE_SINE, 72};
    rmgui_motion_impulse_t impulse = {16, 16 * ONE};
    rmgui_motion_tween_t tween = {1, 3, RMGUI_MOTION_EASE_OUT_QUAD};
    rmgui_motion_spring_t spring = {.stiffness = 240, .damping = 26};
    uint32_t phase = UINT32_MAX - 1;
    expect(rmgui_motion_map(&map, -17) == -1 &&
           rmgui_motion_map(&map, 16 * ONE + 17) == ONE + 1,
           "data map normalises before mixing and extrapolates", "");
    map.divisor = 0;
    expect(rmgui_motion_map(NULL, 1) == 0 && rmgui_motion_map(&map, 1) == 0,
           "invalid data maps return zero", "");
    expect(rmgui_motion_tween_retime(&tween, 6) == 1 && tween.elapsed_ms == 2 &&
           rmgui_motion_tween_phase_step(&tween, &phase, 3) == 1 &&
           tween.elapsed_ms == 5 && phase == UINT32_MAX,
           "data envelope retimes independently of saturated wave phase", "");
    expect(rmgui_motion_tween_retime(&tween, 0) == 1 &&
           tween.elapsed_ms == 0 && tween.duration_ms == 0 &&
           rmgui_motion_tween_retime(&tween, UINT32_MAX) == 0 &&
           tween.elapsed_ms == UINT32_MAX,
           "zero and finished envelopes remain finished after retiming", "");
    expect(rmgui_motion_wave(&wave, &tween, 18, 0, ONE) == 0 &&
           rmgui_motion_tween_retime(NULL, 1) == 0 &&
           rmgui_motion_tween_phase_step(NULL, &phase, 1) == 0 &&
           rmgui_motion_tween_phase_step(&tween, NULL, 1) == 0,
           "finished and null data envelopes do not move", "");
    tween = (rmgui_motion_tween_t){0, 72, RMGUI_MOTION_EASE_OUT_QUAD};
    wave.period_ms = 0;
    expect(rmgui_motion_wave(&wave, &tween, 18, 0, ONE) == 0 &&
           rmgui_motion_wave(NULL, &tween, 18, 0, ONE) == 0,
           "invalid wave definitions return zero", "");
    expect(rmgui_motion_spring_impulse(NULL, &impulse, ONE) == 0 &&
           rmgui_motion_spring_impulse(&spring, NULL, ONE) == 0,
           "null spring impulse arguments do not move", "");
    impulse.units = 3;
    expect(rmgui_motion_spring_impulse(&spring, &impulse, ONE) == 0 &&
           spring.velocity == 0, "invalid spring normalisation is unchanged", "");
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-element_motion [--digest]\n");
        return 2;
    }
    check_split_invariance();
    check_rest();
    check_zero_motion();
    check_shake_direct();
    check_shake_envelope();
    check_shake_retime();
    check_shadow_precedence();
    check_asymmetric_shadow_radii();
    check_live_constants();
    check_levels_never_shake();
    check_progress();
    check_sway_lean();
    check_sway_timing();
    check_sway_rest();
    check_sway_impulse_swing();
    check_sway_impulse_rest();
    check_sway_impulse_split();
    check_sway_impulse_add();
    check_sway_impulse_drag();
    check_data_differential();
    check_wave_differential();
    check_data_primitives();
    if (failures != 0)
        return 1;
    printf("element_motion: split invariance, rest, zero motion, direct shake, "
           "shake envelope, shake retime, shadow precedence, asymmetric radii, live constants, level "
           "contract, progress, sway lean, sway timing, sway rest, sway impulse "
           "swing, rest, split, add, drag, legacy differential and data primitives PASS\n");
    return 0;
}
