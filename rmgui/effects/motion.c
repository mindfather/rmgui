/*
 * motion.c — the easing curves, tween, spring, sine table, value noise and
 * xorshift generator of motion.h. Integer-only: every intermediate that can
 * exceed 31 bits is int64_t, and negative values are divided through
 * floor_div or div_round, never shifted.
 */
#include "motion.h"

#include <stddef.h>

#include "draw_math.h"

/* OUT_BACK's c1 in Q16 (about 1.70158); c3 = c1 + ONE. */
#define EASE_BACK_C1 111514
#define EASE_BACK_C3 (EASE_BACK_C1 + RMGUI_MOTION_ONE)

/* The spring's position unit: 2^-26 px, so a Q16 value is state / 1024.
 * Velocity is in position units per 1 ms substep, so a substep moves the
 * position by exactly the velocity. */
#define SPRING_Q16_TO_STATE 1024
/* Rest thresholds: 1/64 px in position units; 1/4 px/s in position units
 * per second. */
#define SPRING_REST_OFFSET (1 << 20)
#define SPRING_REST_SPEED_PER_S (1 << 24)
/* Substeps per second: each substep is 1 ms. */
#define SPRING_SUBSTEPS_PER_S 1000

/* Seed 0 maps to this state (the 32-bit golden-ratio constant). */
#define RNG_SEED_ZERO_STATE 0x9E3779B9u

/* round(sin(i*pi/512) * 65536) for i in [0, 256]: a quarter wave. */
static const int32_t SINE_QUARTER[257] = {
    0, 402, 804, 1206, 1608, 2010, 2412, 2814,
    3216, 3617, 4019, 4420, 4821, 5222, 5623, 6023,
    6424, 6824, 7224, 7623, 8022, 8421, 8820, 9218,
    9616, 10014, 10411, 10808, 11204, 11600, 11996, 12391,
    12785, 13180, 13573, 13966, 14359, 14751, 15143, 15534,
    15924, 16314, 16703, 17091, 17479, 17867, 18253, 18639,
    19024, 19409, 19792, 20175, 20557, 20939, 21320, 21699,
    22078, 22457, 22834, 23210, 23586, 23961, 24335, 24708,
    25080, 25451, 25821, 26190, 26558, 26925, 27291, 27656,
    28020, 28383, 28745, 29106, 29466, 29824, 30182, 30538,
    30893, 31248, 31600, 31952, 32303, 32652, 33000, 33347,
    33692, 34037, 34380, 34721, 35062, 35401, 35738, 36075,
    36410, 36744, 37076, 37407, 37736, 38064, 38391, 38716,
    39040, 39362, 39683, 40002, 40320, 40636, 40951, 41264,
    41576, 41886, 42194, 42501, 42806, 43110, 43412, 43713,
    44011, 44308, 44604, 44898, 45190, 45480, 45769, 46056,
    46341, 46624, 46906, 47186, 47464, 47741, 48015, 48288,
    48559, 48828, 49095, 49361, 49624, 49886, 50146, 50404,
    50660, 50914, 51166, 51417, 51665, 51911, 52156, 52398,
    52639, 52878, 53114, 53349, 53581, 53812, 54040, 54267,
    54491, 54714, 54934, 55152, 55368, 55582, 55794, 56004,
    56212, 56418, 56621, 56823, 57022, 57219, 57414, 57607,
    57798, 57986, 58172, 58356, 58538, 58718, 58896, 59071,
    59244, 59415, 59583, 59750, 59914, 60075, 60235, 60392,
    60547, 60700, 60851, 60999, 61145, 61288, 61429, 61568,
    61705, 61839, 61971, 62101, 62228, 62353, 62476, 62596,
    62714, 62830, 62943, 63054, 63162, 63268, 63372, 63473,
    63572, 63668, 63763, 63854, 63944, 64031, 64115, 64197,
    64277, 64354, 64429, 64501, 64571, 64639, 64704, 64766,
    64827, 64884, 64940, 64993, 65043, 65091, 65137, 65180,
    65220, 65259, 65294, 65328, 65358, 65387, 65413, 65436,
    65457, 65476, 65492, 65505, 65516, 65525, 65531, 65535,
    65536,
};

static int32_t saturate_int32(int64_t value)
{
    if (value > INT32_MAX)
        return INT32_MAX;
    if (value < INT32_MIN)
        return INT32_MIN;
    return (int32_t)value;
}

/* a / d rounded to nearest, halves away from zero. Precondition: d > 0 and
 * |a| + d/2 fits in int64. */
static int64_t div_round(int64_t a, int64_t d)
{
    return a >= 0 ? (a + d / 2) / d : -((-a + d / 2) / d);
}

/* 1 + c3(p-1)^3 + c1(p-1)^2 with p in [0, ONE], each product floored. */
static int32_t ease_out_back(int64_t p)
{
    int64_t q = p - RMGUI_MOTION_ONE;
    int64_t q2 = q * q / RMGUI_MOTION_ONE;
    int64_t q3 = floor_div(q2 * q, RMGUI_MOTION_ONE);
    return (int32_t)(RMGUI_MOTION_ONE +
                     floor_div(EASE_BACK_C3 * q3, RMGUI_MOTION_ONE) +
                     EASE_BACK_C1 * q2 / RMGUI_MOTION_ONE);
}

int32_t rmgui_motion_ease(rmgui_motion_ease_t ease, uint32_t elapsed_ms,
                          uint32_t duration_ms)
{
    if (elapsed_ms >= duration_ms)
        return RMGUI_MOTION_ONE;
    int64_t p = (int64_t)((uint64_t)elapsed_ms * RMGUI_MOTION_ONE / duration_ms);
    int64_t q = RMGUI_MOTION_ONE - p;
    switch (ease) {
    case RMGUI_MOTION_EASE_LINEAR:
        return (int32_t)p;
    case RMGUI_MOTION_EASE_IN_QUAD:
        return (int32_t)(p * p / RMGUI_MOTION_ONE);
    case RMGUI_MOTION_EASE_OUT_QUAD:
        return (int32_t)(RMGUI_MOTION_ONE - q * q / RMGUI_MOTION_ONE);
    case RMGUI_MOTION_EASE_IN_OUT_QUAD:
        if (p < RMGUI_MOTION_ONE / 2)
            return (int32_t)(2 * p * p / RMGUI_MOTION_ONE);
        return (int32_t)(RMGUI_MOTION_ONE - 2 * q * q / RMGUI_MOTION_ONE);
    case RMGUI_MOTION_EASE_OUT_BACK:
        return ease_out_back(p);
    }
    return RMGUI_MOTION_ONE;
}

int32_t rmgui_motion_mix(int32_t from, int32_t to, int32_t progress_q16)
{
    int64_t delta = (int64_t)to - from;
    int64_t step = floor_div(delta * progress_q16 + RMGUI_MOTION_ONE / 2,
                             RMGUI_MOTION_ONE);
    return saturate_int32((int64_t)from + step);
}

rmgui_color_t rmgui_motion_mix_color(rmgui_color_t from, rmgui_color_t to,
                                     int32_t progress_q16)
{
    int32_t p = progress_q16 < 0 ? 0
              : progress_q16 > RMGUI_MOTION_ONE ? RMGUI_MOTION_ONE
                                                : progress_q16;
    rmgui_color_t out;
    out.r = (uint8_t)rmgui_motion_mix(from.r, to.r, p);
    out.g = (uint8_t)rmgui_motion_mix(from.g, to.g, p);
    out.b = (uint8_t)rmgui_motion_mix(from.b, to.b, p);
    out.a = (uint8_t)rmgui_motion_mix(from.a, to.a, p);
    return out;
}

int rmgui_motion_tween_step(rmgui_motion_tween_t *tween, uint16_t dt_ms)
{
    if (tween == NULL || dt_ms == 0 || tween->elapsed_ms >= tween->duration_ms)
        return 0;
    uint32_t remaining_ms = tween->duration_ms - tween->elapsed_ms;
    tween->elapsed_ms = dt_ms >= remaining_ms ? tween->duration_ms
                                              : tween->elapsed_ms + dt_ms;
    return 1;
}

int rmgui_motion_tween_retime(rmgui_motion_tween_t *t, uint32_t duration_ms)
{
    int running;
    if (t == NULL || t->duration_ms == duration_ms)
        return 0;
    running = t->elapsed_ms < t->duration_ms;
    if (running && duration_ms != 0)
        t->elapsed_ms = (uint32_t)(((uint64_t)t->elapsed_ms * duration_ms +
                                    t->duration_ms / 2) / t->duration_ms);
    else
        t->elapsed_ms = duration_ms;
    t->duration_ms = duration_ms;
    return running;
}

int rmgui_motion_tween_phase_step(rmgui_motion_tween_t *t, uint32_t *phase_ms,
                                  uint16_t dt_ms)
{
    uint32_t before, moved;
    if (t == NULL || phase_ms == NULL)
        return 0;
    before = t->elapsed_ms;
    if (!rmgui_motion_tween_step(t, dt_ms))
        return 0;
    moved = t->elapsed_ms - before;
    *phase_ms = *phase_ms > UINT32_MAX - moved ? UINT32_MAX : *phase_ms + moved;
    return 1;
}

int32_t rmgui_motion_map(const rmgui_motion_map_t *map, int32_t input)
{
    return map != NULL && map->divisor != 0
               ? rmgui_motion_mix(map->from, map->to, input / map->divisor) : 0;
}

int32_t rmgui_motion_wave(const rmgui_motion_wave_t *wave,
                          const rmgui_motion_tween_t *envelope,
                          uint32_t phase_ms, uint32_t seed, int32_t amplitude)
{
    int32_t sample, decay;
    if (wave == NULL || envelope == NULL || wave->period_ms == 0 ||
        envelope->elapsed_ms >= envelope->duration_ms)
        return 0;
    if (wave->kind == RMGUI_MOTION_WAVE_SINE) {
        int32_t turns = (int32_t)((uint64_t)(phase_ms % wave->period_ms) *
                                  RMGUI_MOTION_ONE / wave->period_ms);
        sample = rmgui_motion_sine(turns);
    } else if (wave->kind == RMGUI_MOTION_WAVE_NOISE) {
        uint64_t x = (uint64_t)phase_ms * RMGUI_MOTION_ONE / wave->period_ms;
        sample = rmgui_motion_noise(seed, x > INT32_MAX ? INT32_MAX : (int32_t)x);
    } else {
        return 0;
    }
    decay = RMGUI_MOTION_ONE - rmgui_motion_ease(envelope->ease,
                                                envelope->elapsed_ms, envelope->duration_ms);
    return rmgui_motion_mix(0, rmgui_motion_mix(0, amplitude, sample), decay);
}

/* floor(sqrt(n)); each iteration consumes two bits of the 64-bit input. */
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

static int64_t impulse_velocity(int32_t amplitude, uint16_t stiffness, uint16_t units)
{
    int64_t denominator = (int64_t)RMGUI_MOTION_ONE * SPRING_SUBSTEPS_PER_S /
                          ((int64_t)units * SPRING_Q16_TO_STATE);
    int64_t root = isqrt64((uint64_t)stiffness << 32);
    return div_round((int64_t)amplitude * root, denominator);
}

int rmgui_motion_spring_impulse(rmgui_motion_spring_t *spring,
                                const rmgui_motion_impulse_t *impulse,
                                int32_t amplitude_q16)
{
    int64_t limit, kick, velocity;
    if (spring == NULL || impulse == NULL || spring->stiffness == 0 ||
        impulse->units == 0 || impulse->units > 64000 ||
        64000 % impulse->units != 0 || impulse->limit_q16 <= 0)
        return 0;
    if (amplitude_q16 > impulse->limit_q16) amplitude_q16 = impulse->limit_q16;
    if (amplitude_q16 < -impulse->limit_q16) amplitude_q16 = -impulse->limit_q16;
    limit = impulse_velocity(impulse->limit_q16, spring->stiffness, impulse->units);
    kick = impulse_velocity(amplitude_q16, spring->stiffness, impulse->units);
    velocity = spring->velocity > limit - kick ? limit :
               spring->velocity < -limit - kick ? -limit : spring->velocity + kick;
    if (velocity == spring->velocity)
        return 0;
    spring->velocity = velocity;
    return 1;
}

int rmgui_motion_spring_init(rmgui_motion_spring_t *spring, int32_t value_q16,
                             uint16_t stiffness, uint16_t damping)
{
    if (spring == NULL || stiffness == 0 || damping == 0)
        return -1;
    spring->position = (int64_t)value_q16 * SPRING_Q16_TO_STATE;
    spring->velocity = 0;
    spring->damping_remainder = 0;
    spring->value_q16 = value_q16;
    spring->target_q16 = value_q16;
    spring->stiffness = stiffness;
    spring->damping = damping;
    return 0;
}

/* One 1 ms semi-implicit Euler substep toward `target` (state units).
 * Returns 1 when the spring came to rest on the target. */
static int spring_substep(rmgui_motion_spring_t *spring, int64_t target)
{
    int64_t force = (int64_t)spring->stiffness * (target - spring->position);
    int64_t rate_squared = (int64_t)SPRING_SUBSTEPS_PER_S * SPRING_SUBSTEPS_PER_S;
    if (spring->damping <= SPRING_SUBSTEPS_PER_S) {
        int64_t accel = force - (int64_t)SPRING_SUBSTEPS_PER_S *
                                   spring->damping * spring->velocity;
        spring->velocity += div_round(accel, rate_squared);
        spring->damping_remainder = 0;
    } else {
        int64_t divisor = rate_squared + (int64_t)SPRING_SUBSTEPS_PER_S * spring->damping;
        int64_t numerator = spring->velocity * rate_squared + force +
                            spring->damping_remainder;
        spring->velocity = div_round(numerator, divisor);
        spring->damping_remainder = numerator - spring->velocity * divisor;
    }
    spring->position += spring->velocity;
    int64_t offset = target - spring->position;
    int64_t speed = spring->velocity;
    if (offset < 0)
        offset = -offset;
    if (speed < 0)
        speed = -speed;
    if (offset > SPRING_REST_OFFSET ||
        speed * SPRING_SUBSTEPS_PER_S >= SPRING_REST_SPEED_PER_S)
        return 0;
    spring->position = target;
    spring->velocity = 0;
    spring->damping_remainder = 0;
    return 1;
}

int rmgui_motion_spring_step(rmgui_motion_spring_t *spring, uint16_t dt_ms)
{
    if (spring == NULL || dt_ms == 0)
        return 0;
    int64_t target = (int64_t)spring->target_q16 * SPRING_Q16_TO_STATE;
    if (spring->position == target && spring->velocity == 0)
        return 0;
    for (unsigned ms = 0; ms < dt_ms; ++ms) {
        if (spring_substep(spring, target))
            break;
    }
    spring->value_q16 =
        saturate_int32(div_round(spring->position, SPRING_Q16_TO_STATE));
    return 1;
}

int32_t rmgui_motion_sine(int32_t turns_q16)
{
    uint32_t angle = (uint32_t)turns_q16 & 0xFFFFu;
    uint32_t quadrant = angle >> 14;
    uint32_t within = angle & 0x3FFFu;
    if (quadrant & 1u)
        within = 0x4000u - within;
    uint32_t index = within >> 6;
    uint32_t fraction = within & 63u;
    int32_t value = SINE_QUARTER[index];
    if (fraction != 0)
        value += (int32_t)(((SINE_QUARTER[index + 1] - SINE_QUARTER[index]) *
                                (int32_t)fraction + 32) / 64);
    return quadrant >= 2 ? -value : value;
}

/* The lattice value at integer `cell` for `seed`, Q16 in [-ONE, ONE). */
static int32_t noise_lattice(uint32_t seed, int64_t cell)
{
    uint32_t h = seed ^ ((uint32_t)cell * 0x27d4eb2du);
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return (int32_t)(h >> 15) - RMGUI_MOTION_ONE;
}

int32_t rmgui_motion_noise(uint32_t seed, int32_t x_q16)
{
    int64_t cell = floor_div(x_q16, RMGUI_MOTION_ONE);
    int64_t f = (int64_t)x_q16 - cell * RMGUI_MOTION_ONE;
    int64_t f2 = f * f / RMGUI_MOTION_ONE;
    int64_t f3 = f2 * f / RMGUI_MOTION_ONE;
    int64_t smooth = 3 * f2 - 2 * f3;
    int64_t a = noise_lattice(seed, cell);
    int64_t b = noise_lattice(seed, cell + 1);
    return (int32_t)(a + floor_div((b - a) * smooth, RMGUI_MOTION_ONE));
}

void rmgui_motion_rng_seed(rmgui_motion_rng_t *rng, uint32_t seed)
{
    if (rng == NULL)
        return;
    rng->state = seed != 0 ? seed : RNG_SEED_ZERO_STATE;
}

uint32_t rmgui_motion_rng_next(rmgui_motion_rng_t *rng)
{
    if (rng == NULL)
        return 0;
    uint32_t x = rng->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng->state = x;
    return x;
}
