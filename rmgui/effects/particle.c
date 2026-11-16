/*
 * particle.c — emit, step and paint of particle.h. Integer-only: every
 * intermediate that can exceed 31 bits is int64_t, divisions round half
 * away from zero, negative values are floored through floor_div, and
 * angles wrap through unsigned arithmetic, never a signed overflow.
 */
#include "particle.h"

#include <string.h>

#include "draw_math.h"

#define ONE RMGUI_MOTION_ONE
#define QUARTER_TURN 16384
#define TURN_MASK 0xFFFFu
/* Substeps per second: each substep is 1 ms. */
#define SUBSTEPS_PER_S 1000
/* drag counts 1/256 of the velocity per second, so one substep takes
 * v * drag / (256 * 1000). */
#define DRAG_DIVISOR (256 * SUBSTEPS_PER_S)
#define ANGLE_SPREAD_MAX 32768
#define SPEED_MAX 32767

/* a / d rounded half away from zero. Precondition: d > 0, |a| + d/2 fits. */
static int64_t div_round(int64_t a, int64_t d)
{
    return a >= 0 ? (a + d / 2) / d : -((-a + d / 2) / d);
}

static int32_t saturate32(int64_t v)
{
    if (v > INT32_MAX)
        return INT32_MAX;
    if (v < INT32_MIN)
        return INT32_MIN;
    return (int32_t)v;
}

/* `turns` reduced modulo 65536 into [0, 65536). */
static int32_t wrap_turns(int64_t turns)
{
    return (int32_t)((uint64_t)turns & TURN_MASK);
}

/* Uniform in [lo, hi] from one generator draw. Precondition: lo <= hi. */
static int32_t draw_range(rmgui_motion_rng_t *rng, int32_t lo, int32_t hi)
{
    uint64_t span = (uint64_t)((int64_t)hi - lo + 1);
    uint64_t pick = ((uint64_t)rmgui_motion_rng_next(rng) * span) >> 32;
    return (int32_t)(lo + (int64_t)pick);
}

static int shape_is_valid(unsigned shape)
{
    return shape == RMGUI_PARTICLE_SHAPE_RECT ||
           shape == RMGUI_PARTICLE_SHAPE_STREAK ||
           shape == RMGUI_PARTICLE_SHAPE_DOT;
}

static int emitter_is_valid(const rmgui_particle_emitter_t *e)
{
#if SIZE_MAX < UINT64_MAX
    if ((uint64_t)e->color_count * sizeof e->colors[0] > SIZE_MAX)
        return 0;
#endif
    return e->angle_spread_q16 >= 0 &&
           e->angle_spread_q16 <= ANGLE_SPREAD_MAX && e->speed_min >= 0 &&
           e->speed_min <= e->speed_max && e->speed_max <= SPEED_MAX &&
           e->life_min_ms >= 1 && e->life_min_ms <= e->life_max_ms &&
           e->spin_rate_max >= 0 && e->w_min <= e->w_max &&
           e->h_min <= e->h_max && shape_is_valid((unsigned)e->shape) &&
           e->color_count >= 1 && e->colors != NULL;
}

/* Fills the free slot `p` from `e`, drawing from `rng` in the header's
 * order, one draw per field. Padding bytes are zero. */
static void spawn(rmgui_particle_t *p, const rmgui_particle_emitter_t *e,
                  rmgui_motion_rng_t *rng)
{
    int32_t half_w = (int32_t)e->spread_w * (ONE / 2);
    int32_t half_h = (int32_t)e->spread_h * (ONE / 2);
    int32_t dx = draw_range(rng, -half_w, half_w);
    int32_t dy = draw_range(rng, -half_h, half_h);
    int32_t turn = draw_range(rng, -e->angle_spread_q16, e->angle_spread_q16);
    int32_t speed = draw_range(rng, e->speed_min, e->speed_max);
    int32_t life = draw_range(rng, e->life_min_ms, e->life_max_ms);
    int32_t spin_rate = draw_range(rng, -e->spin_rate_max, e->spin_rate_max);
    int32_t w = draw_range(rng, e->w_min, e->w_max);
    int32_t h = draw_range(rng, e->h_min, e->h_max);
    uint32_t color = (uint32_t)(((uint64_t)rmgui_motion_rng_next(rng) *
                                 e->color_count) >> 32);
    int32_t angle = wrap_turns((int64_t)e->angle_turns_q16 + turn);

    memset(p, 0, sizeof *p);
    p->x_q16 = saturate32((int64_t)e->x_q16 + dx);
    p->y_q16 = saturate32((int64_t)e->y_q16 + dy);
    /* |speed * sine| <= 32767 * 65536 < 2^31 */
    p->vx_q16 = speed * rmgui_motion_sine(angle + QUARTER_TURN);
    p->vy_q16 = speed * rmgui_motion_sine(angle);
    p->spin_rate = (int16_t)spin_rate;
    p->life_ms = (uint16_t)life;
    p->w = (uint8_t)w;
    p->h = (uint8_t)h;
    p->shape = (uint8_t)e->shape;
    p->color = e->colors[color];
}

size_t rmgui_particle_emit(rmgui_particle_t *pool, size_t capacity,
                           const rmgui_particle_emitter_t *emitter,
                           rmgui_motion_rng_t *rng, size_t count)
{
    if (pool == NULL || emitter == NULL || rng == NULL ||
        !emitter_is_valid(emitter))
        return 0;
    size_t spawned = 0;
    for (size_t i = 0; i < capacity && spawned < count; ++i) {
        if (pool[i].life_ms != 0)
            continue;
        spawn(&pool[i], emitter, rng);
        ++spawned;
    }
    return spawned;
}

/* One velocity component after one substep: gravity share, then drag. */
static int64_t accelerate(int64_t v, int64_t gravity_share, int64_t drag)
{
    v = saturate32(v + gravity_share);
    return v - div_round(v * drag, DRAG_DIVISOR);
}

/*
 * Advances the live slot `p` by dt_ms substeps. A particle that reaches
 * its life within them becomes all-zero; the substeps it would have run
 * first are skipped, since zeroing discards their result.
 */
static void advance(rmgui_particle_t *p, int64_t gx, int64_t gy,
                    int64_t drag, unsigned dt_ms)
{
    if (p->age_ms >= p->life_ms || (unsigned)(p->life_ms - p->age_ms) <= dt_ms) {
        memset(p, 0, sizeof *p);
        return;
    }
    int64_t vx = p->vx_q16, vy = p->vy_q16;
    int64_t x = p->x_q16, y = p->y_q16;
    for (unsigned ms = 0; ms < dt_ms; ++ms) {
        vx = accelerate(vx, gx, drag);
        vy = accelerate(vy, gy, drag);
        x = saturate32(x + div_round(vx, SUBSTEPS_PER_S));
        y = saturate32(y + div_round(vy, SUBSTEPS_PER_S));
    }
    p->vx_q16 = (int32_t)vx;
    p->vy_q16 = (int32_t)vy;
    p->x_q16 = (int32_t)x;
    p->y_q16 = (int32_t)y;
    /* dt substeps of spin_rate, modulo 2^16: exact through uint32 wrap */
    uint32_t spin = (uint32_t)p->spin_turns_q16 +
                    (uint32_t)(int32_t)p->spin_rate * dt_ms;
    p->spin_turns_q16 = (int32_t)(spin & TURN_MASK);
    p->age_ms = (uint16_t)(p->age_ms + dt_ms);
}

int rmgui_particle_step(rmgui_particle_t *pool, size_t capacity,
                        const rmgui_particle_physics_t *physics, uint16_t dt_ms)
{
    if (pool == NULL || physics == NULL || dt_ms == 0)
        return 0;
    int64_t gx = div_round((int64_t)physics->gravity_x * ONE, SUBSTEPS_PER_S);
    int64_t gy = div_round((int64_t)physics->gravity_y * ONE, SUBSTEPS_PER_S);
    int changed = 0;
    for (size_t i = 0; i < capacity; ++i) {
        if (pool[i].life_ms == 0)
            continue;
        changed = 1;
        advance(&pool[i], gx, gy, physics->drag, dt_ms);
    }
    return changed;
}

/* The half-open pixel box [x0, x1) x [y0, y1) paint may touch. */
typedef struct {
    int64_t x0, y0, x1, y1;
} box_t;

/* One particle's colour in the paint mode: straight for OVER, the
 * premultiplied pixel for ADD. */
typedef struct {
    rmgui_draw_mode_t mode;
    rmgui_color_t color;
    uint32_t premul;
} ink_t;

static void plot(uint8_t *px, const ink_t *ink)
{
    if (ink->mode == RMGUI_DRAW_MODE_OVER) {
        blend_over(px, ink->color.r, ink->color.g, ink->color.b, ink->color.a);
        return;
    }
    uint32_t d;
    memcpy(&d, px, sizeof d);
    d = premul_add(d, ink->premul);
    memcpy(px, &d, sizeof d);
}

static uint8_t *pixel_at(rmgui_fb_t *fb, int64_t x, int64_t y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) *
                            RMGUI_FB_BYTES_PER_PIXEL;
}

/* [x0, x1) x [y0, y1) inside `box`, every pixel once. */
static void fill_box(rmgui_fb_t *fb, const box_t *box, int64_t x0, int64_t y0,
                     int64_t x1, int64_t y1, const ink_t *ink)
{
    if (x0 < box->x0)
        x0 = box->x0;
    if (y0 < box->y0)
        y0 = box->y0;
    if (x1 > box->x1)
        x1 = box->x1;
    if (y1 > box->y1)
        y1 = box->y1;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (ink->mode == RMGUI_DRAW_MODE_OVER) {
        blend_rect(fb, x0, y0, x1, y1, ink->color.r, ink->color.g,
                   ink->color.b, ink->color.a);
        return;
    }
    for (int64_t y = y0; y < y1; ++y) {
        uint8_t *px = pixel_at(fb, x0, y);
        for (int64_t x = x0; x < x1; ++x, px += RMGUI_FB_BYTES_PER_PIXEL)
            plot(px, ink);
    }
}

/* One axis of a line: start, unit step toward the end, |end - start| and
 * the box's half-open range along it. */
typedef struct {
    int64_t start;
    int sign;
    int64_t span;
    int64_t lo, hi;
} axis_t;

/*
 * rmgui_draw_line's point set from (x0, y0) to (x1, y1), restricted to
 * `box`. Only the steps whose major coordinate lies in the box are
 * visited, so the work is bounded by the box, not the line.
 */
static void paint_line(rmgui_fb_t *fb, const box_t *box, int64_t x0,
                       int64_t y0, int64_t x1, int64_t y1, const ink_t *ink)
{
    axis_t ax = {x0, x1 > x0 ? 1 : -1, x1 > x0 ? x1 - x0 : x0 - x1,
                 box->x0, box->x1};
    axis_t ay = {y0, y1 > y0 ? 1 : -1, y1 > y0 ? y1 - y0 : y0 - y1,
                 box->y0, box->y1};
    const axis_t *major = ax.span >= ay.span ? &ax : &ay;
    const axis_t *minor = major == &ax ? &ay : &ax;
    int64_t first, last;
    if (major->sign > 0) {
        first = major->lo - major->start;
        last = major->hi - 1 - major->start;
    } else {
        first = major->start - (major->hi - 1);
        last = major->start - major->lo;
    }
    if (first < 0)
        first = 0;
    if (last > major->span)
        last = major->span;
    if (first > last)
        return;
    /* minor offset at step i: floor((inc*i + bias) / den) */
    int64_t den = major->span > 0 ? 2 * major->span : 1;
    int64_t inc = 2 * minor->span;
    int64_t bias = major->span > 0 ? major->span - 1 : 0;
    int64_t offset = (inc * first + bias) / den;
    int64_t remainder = (inc * first + bias) % den;
    for (int64_t i = first; i <= last; ++i) {
        int64_t m = major->start + major->sign * i;
        int64_t n = minor->start + minor->sign * offset;
        if (n >= minor->lo && n < minor->hi)
            plot(major == &ax ? pixel_at(fb, m, n) : pixel_at(fb, n, m), ink);
        remainder += inc;
        if (remainder >= den) {
            remainder -= den;
            ++offset;
        }
    }
}

/* color.a * (ONE - ease) rounded to 8 bits, the eased share clamped to
 * [0, ONE] so an overshooting curve fades to 0, not below. */
static uint8_t faded_alpha(const rmgui_particle_t *p, rmgui_motion_ease_t fade)
{
    int64_t keep = ONE - (int64_t)rmgui_motion_ease(fade, p->age_ms, p->life_ms);
    if (keep < 0)
        keep = 0;
    if (keep > ONE)
        keep = ONE;
    return (uint8_t)((p->color.a * keep + ONE / 2) / ONE);
}

/* A RECT's painted width: max(1, round(w * |cos(spin)|)). */
static int64_t flutter_width(const rmgui_particle_t *p)
{
    int32_t c = rmgui_motion_sine(
        wrap_turns((int64_t)p->spin_turns_q16 + QUARTER_TURN));
    int64_t w = (p->w * (int64_t)(c < 0 ? -c : c) + ONE / 2) / ONE;
    return w < 1 ? 1 : w;
}

/* A w x h rect centred on (cx, cy): its origin is (cx - w/2, cy - h/2). */
static void fill_centred(rmgui_fb_t *fb, const box_t *box, int64_t cx,
                         int64_t cy, int64_t w, int64_t h, const ink_t *ink)
{
    fill_box(fb, box, cx - w / 2, cy - h / 2, cx - w / 2 + w, cy - h / 2 + h,
             ink);
}

static void paint_one(rmgui_fb_t *fb, const box_t *box,
                      const rmgui_particle_t *p, ink_t *ink,
                      rmgui_motion_ease_t fade, uint16_t streak_ms)
{
    ink->color = p->color;
    ink->color.a = faded_alpha(p, fade);
    if (ink->color.a == 0)
        return;
    const uint8_t opaque[4] = {p->color.r, p->color.g, p->color.b, 255};
    uint32_t straight;
    memcpy(&straight, opaque, sizeof straight);
    ink->premul = premul_scale(straight, ink->color.a);

    int64_t cx = floor_div(p->x_q16, ONE), cy = floor_div(p->y_q16, ONE);
    switch (p->shape) {
    case RMGUI_PARTICLE_SHAPE_RECT:
        fill_centred(fb, box, cx, cy, flutter_width(p), p->h, ink);
        return;
    case RMGUI_PARTICLE_SHAPE_DOT:
        fill_centred(fb, box, cx, cy, p->w, p->h, ink);
        return;
    case RMGUI_PARTICLE_SHAPE_STREAK: {
        int64_t back_x = div_round((int64_t)p->vx_q16 * streak_ms, SUBSTEPS_PER_S);
        int64_t back_y = div_round((int64_t)p->vy_q16 * streak_ms, SUBSTEPS_PER_S);
        paint_line(fb, box, cx, cy, floor_div(p->x_q16 - back_x, ONE),
                   floor_div(p->y_q16 - back_y, ONE), ink);
        return;
    }
    default:
        return;
    }
}

void rmgui_particle_paint(rmgui_fb_t *fb, rmgui_rect_t clip,
                          const rmgui_particle_t *pool, size_t capacity,
                          rmgui_draw_mode_t mode, rmgui_motion_ease_t fade,
                          uint16_t streak_ms)
{
    if (fb == NULL || fb->pixels == NULL || pool == NULL ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return;
    box_t box = {clip.x, clip.y, (int64_t)clip.x + clip.w,
                 (int64_t)clip.y + clip.h};
    if (box.x0 < 0)
        box.x0 = 0;
    if (box.y0 < 0)
        box.y0 = 0;
    if (box.x1 > fb->width)
        box.x1 = fb->width;
    if (box.y1 > fb->height)
        box.y1 = fb->height;
    if (box.x0 >= box.x1 || box.y0 >= box.y1)
        return;
    ink_t ink = {mode, {0, 0, 0, 0}, 0};
    for (size_t i = 0; i < capacity; ++i) {
        if (pool[i].life_ms != 0)
            paint_one(fb, &box, &pool[i], &ink, fade, streak_ms);
    }
}
