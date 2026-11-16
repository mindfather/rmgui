/*
 * The motion.h contract, through the installed umbrella header and the link
 * contract only. Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-motion            run every check; exit 1 on any failure
 *        test-motion --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                               fixed scene of every motion function; the
 *                               line must be equal on every target
 */
#include "rmgui/rmgui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ONE RMGUI_MOTION_ONE
#define EASE_COUNT 5

static const rmgui_motion_ease_t EASES[EASE_COUNT] = {
    RMGUI_MOTION_EASE_LINEAR, RMGUI_MOTION_EASE_IN_QUAD,
    RMGUI_MOTION_EASE_OUT_QUAD, RMGUI_MOTION_EASE_IN_OUT_QUAD,
    RMGUI_MOTION_EASE_OUT_BACK,
};

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* Field-wise equality: struct padding is never compared. */
static int springs_equal(const rmgui_motion_spring_t *a,
                         const rmgui_motion_spring_t *b)
{
    return a->position == b->position && a->velocity == b->velocity &&
           a->damping_remainder == b->damping_remainder &&
           a->value_q16 == b->value_q16 && a->target_q16 == b->target_q16 &&
           a->stiffness == b->stiffness && a->damping == b->damping;
}

/* ------------------------------------------------------------- ease */

/* 0 at elapsed 0, exactly ONE at elapsed == duration, beyond it, and at
 * duration 0; an out-of-enum curve is ONE. Catches a curve that does not
 * saturate, or an OUT_BACK constant that misses 0 at its start. */
static void check_ease_endpoints(void)
{
    static const uint32_t DURATIONS[] = {1, 7, 1000, 65535, UINT32_MAX};
    char detail[64];
    for (int e = 0; e < EASE_COUNT; ++e) {
        for (size_t i = 0; i < sizeof DURATIONS / sizeof DURATIONS[0]; ++i) {
            uint32_t d = DURATIONS[i];
            snprintf(detail, sizeof detail, "ease %d duration %lu", e,
                     (unsigned long)d);
            expect(rmgui_motion_ease(EASES[e], 0, d) == 0,
                   "ease is 0 at elapsed 0", detail);
            expect(rmgui_motion_ease(EASES[e], d, d) == ONE,
                   "ease is ONE at elapsed == duration", detail);
        }
        snprintf(detail, sizeof detail, "ease %d", e);
        expect(rmgui_motion_ease(EASES[e], 1001, 1000) == ONE &&
                   rmgui_motion_ease(EASES[e], UINT32_MAX, 1000) == ONE,
               "ease is ONE past its duration", detail);
        expect(rmgui_motion_ease(EASES[e], 0, 0) == ONE &&
                   rmgui_motion_ease(EASES[e], 5, 0) == ONE,
               "ease is ONE at duration 0", detail);
    }
    expect(rmgui_motion_ease((rmgui_motion_ease_t)99, 3, 10) == ONE,
           "an ease outside the enum is ONE", "ease 99");
}

/* Every curve but OUT_BACK stays in [0, ONE] and never decreases at every
 * ms of d = 1000; OUT_BACK rises above ONE. Catches a sign or constant
 * error, or a floor that wraps a product. */
static void check_ease_shape(void)
{
    char detail[64];
    for (int e = 0; e < EASE_COUNT; ++e) {
        int32_t previous = 0;
        int32_t most = 0;
        int monotone = 1;
        int bounded = 1;
        for (uint32_t t = 0; t <= 1000; ++t) {
            int32_t v = rmgui_motion_ease(EASES[e], t, 1000);
            if (v < previous)
                monotone = 0;
            if (v < 0 || v > ONE)
                bounded = 0;
            if (v > most)
                most = v;
            previous = v;
        }
        snprintf(detail, sizeof detail, "ease %d max %ld", e, (long)most);
        if (EASES[e] == RMGUI_MOTION_EASE_OUT_BACK) {
            expect(most > ONE, "OUT_BACK overshoots above ONE", detail);
            continue;
        }
        expect(monotone && bounded,
               "ease is non-decreasing inside [0, ONE]", detail);
    }
    expect(rmgui_motion_ease(RMGUI_MOTION_EASE_IN_OUT_QUAD, 500, 1000) ==
               ONE / 2,
           "IN_OUT_QUAD is 1/2 at half time", "");
}

/* ------------------------------------------------------------- mix */

/* Exact endpoints at the int32 extremes, round-half-up in between, and
 * saturation outside [0, ONE]. Catches a 32-bit product that wraps. */
static void check_mix(void)
{
    static const int32_t ENDS[] = {INT32_MIN, -1, 0, 1, INT32_MAX};
    char detail[64];
    for (size_t i = 0; i < 5; ++i) {
        for (size_t j = 0; j < 5; ++j) {
            snprintf(detail, sizeof detail, "from %ld to %ld", (long)ENDS[i],
                     (long)ENDS[j]);
            expect(rmgui_motion_mix(ENDS[i], ENDS[j], 0) == ENDS[i] &&
                       rmgui_motion_mix(ENDS[i], ENDS[j], ONE) == ENDS[j],
                   "mix is exact at progress 0 and ONE", detail);
        }
    }
    expect(rmgui_motion_mix(INT32_MIN, INT32_MAX, 2 * ONE) == INT32_MAX &&
               rmgui_motion_mix(INT32_MAX, INT32_MIN, 2 * ONE) == INT32_MIN &&
               rmgui_motion_mix(0, INT32_MAX, INT32_MAX) == INT32_MAX,
           "mix saturates instead of wrapping", "");
    expect(rmgui_motion_mix(0, 1250, ONE / 4) == 313 &&
               rmgui_motion_mix(0, 1, ONE / 2) == 1 &&
               rmgui_motion_mix(0, -1, ONE / 2) == 0 &&
               rmgui_motion_mix(10, 0, -ONE) == 20,
           "mix rounds halves up and extrapolates", "");

    rmgui_color_t a = {0, 255, 10, 200};
    rmgui_color_t b = {255, 0, 30, 0};
    rmgui_color_t lo = rmgui_motion_mix_color(a, b, -ONE);
    rmgui_color_t hi = rmgui_motion_mix_color(a, b, 3 * ONE);
    rmgui_color_t mid = rmgui_motion_mix_color(a, b, ONE / 2);
    expect(memcmp(&lo, &a, sizeof lo) == 0 && memcmp(&hi, &b, sizeof hi) == 0,
           "mix_color clamps progress to [0, ONE]", "");
    expect(mid.r == 128 && mid.g == 128 && mid.b == 20 && mid.a == 100,
           "mix_color mixes each channel", "");
}

/* ------------------------------------------------------------- sine */

/* Exact at the quarter turns, odd, |v| <= ONE, periodic over all int32,
 * and within 2 units of libm (the oracle). Catches a bad table entry, an
 * interpolation off by a step, or a quadrant folded the wrong way. */
static void check_sine(void)
{
    int odd = 1, bounded = 1, accurate = 1;
    long worst = 0;
    expect(rmgui_motion_sine(0) == 0 && rmgui_motion_sine(16384) == ONE &&
               rmgui_motion_sine(32768) == 0 &&
               rmgui_motion_sine(49152) == -ONE,
           "sine is exact at the quarter turns", "");
    for (int32_t t = 0; t < 65536; ++t) {
        int32_t v = rmgui_motion_sine(t);
        if (rmgui_motion_sine(-t) != -v)
            odd = 0;
        if (v > ONE || v < -ONE)
            bounded = 0;
        double exact = sin(t * (6.283185307179586476925 / 65536.0)) * 65536.0;
        long error = labs((long)v - lround(exact));
        if (error > worst)
            worst = error;
        if (error > 2)
            accurate = 0;
    }
    char detail[32];
    snprintf(detail, sizeof detail, "worst %ld", worst);
    expect(odd, "sine is odd", "");
    expect(bounded, "sine stays in [-ONE, ONE]", "");
    expect(accurate, "sine is within 2 units of libm", detail);
    expect(rmgui_motion_sine(INT32_MIN) == rmgui_motion_sine(0) &&
               rmgui_motion_sine(INT32_MAX) == rmgui_motion_sine(65535) &&
               rmgui_motion_sine(-16384) == -ONE &&
               rmgui_motion_sine(65536 * 7 + 16384) == ONE,
           "sine wraps every int32 modulo one turn", "");
}

/* ------------------------------------------------------------- noise */

/* In [-ONE, ONE); continuous across every lattice point; each 1/256 step
 * moves at most 1.5 * 2 ONE / 256 plus rounding; the same seed repeats and
 * another seed differs. Catches a lattice indexed off by one cell (a jump at
 * integers), a smoothstep with a wrong coefficient (a steeper slope), or a
 * seed that is ignored. */
static void check_noise(void)
{
    int in_range = 1, continuous = 1, smooth = 1, seeded = 0;
    long steepest = 0;
    int32_t previous = rmgui_motion_noise(7, -64 * ONE);
    for (int32_t x = -64 * ONE; x <= 64 * ONE; x += 256) {
        int32_t v = rmgui_motion_noise(7, x);
        if (v < -ONE || v >= ONE)
            in_range = 0;
        long delta = labs((long)v - previous);
        if (delta > steepest)
            steepest = delta;
        if (delta > 770)
            smooth = 0;
        if (v != rmgui_motion_noise(7, x))
            in_range = 0;
        if (v != rmgui_motion_noise(8, x))
            seeded = 1;
        previous = v;
    }
    for (int32_t k = -64; k <= 64; ++k) {
        int32_t at = rmgui_motion_noise(7, k * ONE);
        int32_t below = rmgui_motion_noise(7, k * ONE - 1);
        if (labs((long)at - below) > 8)
            continuous = 0;
    }
    char detail[32];
    snprintf(detail, sizeof detail, "steepest %ld", steepest);
    expect(in_range, "noise is repeatable and inside [-ONE, ONE)", "");
    expect(continuous, "noise is continuous at every lattice point", "");
    expect(smooth, "noise moves at most 770 per 1/256 step", detail);
    expect(seeded, "another seed gives other noise", "");
    expect(rmgui_motion_noise(7, INT32_MIN) >= -ONE &&
               rmgui_motion_noise(7, INT32_MAX) < ONE,
           "noise holds its range at the int32 extremes", "");
}

/* ------------------------------------------------------------- spring */

/* Every refusal leaves the struct byte-identical. Catches a half-applied
 * init that writes fields before validating. */
static void check_spring_init(void)
{
    static const uint16_t BAD[][2] = {
        {0, 10}, {10, 0},
    };
    rmgui_motion_spring_t s, sentinel;
    memset(&sentinel, 0x5a, sizeof sentinel);
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; ++i) {
        s = sentinel;
        expect(rmgui_motion_spring_init(&s, ONE, BAD[i][0], BAD[i][1]) == -1 &&
                   memcmp(&s, &sentinel, sizeof s) == 0,
               "a refused spring init leaves the spring unchanged", "");
    }
    expect(rmgui_motion_spring_init(NULL, 0, 10, 10) == -1,
           "spring init refuses NULL", "");
    expect(rmgui_motion_spring_step(NULL, 10) == 0,
           "spring step ignores NULL", "");
    expect(rmgui_motion_spring_init(&s, -3 * ONE, 1,
                                    UINT16_MAX) == 0 &&
               s.value_q16 == -3 * ONE && s.target_q16 == -3 * ONE &&
               s.stiffness == 1 &&
               s.damping == UINT16_MAX &&
               rmgui_motion_spring_step(&s, 100) == 0,
           "an initialised spring rests at its value", "");
    expect(rmgui_motion_spring_init(&s, 0, UINT16_MAX, UINT16_MAX) == 0,
           "spring accepts both uint16_t coefficient ceilings", "");
    s.target_q16 = ONE;
    int monotone = 1;
    for (int ms = 0; ms < 1000; ++ms) {
        int32_t before = s.value_q16;
        (void)rmgui_motion_spring_step(&s, 1);
        monotone &= s.value_q16 >= before && s.value_q16 <= ONE;
    }
    expect(monotone && s.value_q16 > 0,
           "maximum damping advances stably without overshoot", "");
    rmgui_motion_spring_t whole, split;
    expect(rmgui_motion_spring_init(&whole, 0, 1, UINT16_MAX) == 0,
           "slow heavily damped spring initializes", "");
    whole.target_q16 = ONE / 32;
    split = whole;
    (void)rmgui_motion_spring_step(&whole, UINT16_MAX);
    for (unsigned ms = 0; ms < UINT16_MAX; ++ms)
        (void)rmgui_motion_spring_step(&split, 1);
    expect(whole.position > 0 && springs_equal(&whole, &split),
           "implicit damping carries sub-unit motion and preserves step partitioning", "");
}

/*
 * Steps `s` in 1000 ms calls until one returns 0, at most max_s calls.
 * Returns the number of calls that moved it, or -1 if it never rested.
 */
static int settle(rmgui_motion_spring_t *s, int max_s)
{
    for (int i = 0; i < max_s; ++i) {
        if (rmgui_motion_spring_step(s, 1000) == 0)
            return i;
    }
    return -1;
}

/*
 * Whole 1000 ms calls within which a spring at stiffness k and damping c
 * rests after a jump of distance_px: 1.5 times the time its continuous
 * envelope needs to shrink by 256 * distance_px * (1 + sqrt k) at its
 * slowest decay rate (c / 2 underdamped, (c - sqrt(c^2 - 4k)) / 2
 * otherwise), plus 2. The factor covers both rest thresholds: 1/64 px, and
 * 1/4 px/s where speed reaches sqrt k times the offset.
 */
static int settle_bound_s(uint16_t k, uint16_t c, double distance_px)
{
    double disc = (double)c * c - 4.0 * k;
    double rate = disc < 0 ? c / 2.0 : (c - sqrt(disc)) / 2.0;
    return (int)ceil(1.5 * log(256.0 * distance_px * (1.0 + sqrt(k))) / rate) +
           2;
}

/* Every constant pair of the grid comes to rest exactly on target, and then
 * stays put. Catches a dead zone that never rests or a limit cycle around
 * the target. */
static void check_spring_grid(void)
{
    static const uint16_t K[] = {1, 50, 300, 1000, 4000, 20000, 65535};
    static const uint16_t C[] = {1, 5, 20, 60, 200, 1000};
    char detail[64];
    for (size_t i = 0; i < sizeof K / sizeof K[0]; ++i) {
        for (size_t j = 0; j < sizeof C / sizeof C[0]; ++j) {
            rmgui_motion_spring_t s;
            int rc = rmgui_motion_spring_init(&s, 0, K[i], C[j]);
            s.target_q16 = 1000 * ONE;
            int calls = settle(&s, settle_bound_s(K[i], C[j], 1000));
            snprintf(detail, sizeof detail, "k=%u c=%u calls=%d",
                     (unsigned)K[i], (unsigned)C[j], calls);
            expect(rc == 0 && calls > 0 && s.value_q16 == s.target_q16 &&
                       rmgui_motion_spring_step(&s, 1) == 0,
                   "the spring comes to rest on its target", detail);
        }
    }
}

/*
 * Across the accepted constants (both stiffness edges and every power of
 * two between, damping at both edges and around 525), a 1 px jump and the
 * full -32767 to +32767 px travel both rest on target within
 * settle_bound_s, and the full travel never overflows (UBSan in the
 * native-san run). Catches a position update that drops the sub-unit part
 * of velocity * 1 ms (at k=1 and c >= 526 such a spring stops about
 * 0.03 px short and reports motion forever), and a 32-bit velocity or a
 * Q16 position.
 */
static void check_spring_range(void)
{
    static const uint16_t C[] = {1, 2, 3, 10, 60, 200, 525, 526,
                                 1000};
    static const int32_t FROM_PX[] = {0, -32767};
    static const int32_t TO_PX[] = {1, 32767};
    char detail[64];
    for (uint32_t k = 1; k <= 65535; k = k < 32768 ? k * 2 : k + 32767) {
        for (size_t j = 0; j < sizeof C / sizeof C[0]; ++j) {
            for (size_t t = 0; t < 2; ++t) {
                rmgui_motion_spring_t s;
                int rc = rmgui_motion_spring_init(&s, FROM_PX[t] * ONE,
                                                  (uint16_t)k, C[j]);
                s.target_q16 = TO_PX[t] * ONE;
                int calls = settle(&s, settle_bound_s((uint16_t)k, C[j],
                                                      TO_PX[t] - FROM_PX[t]));
                snprintf(detail, sizeof detail, "k=%u c=%u to=%d calls=%d",
                         (unsigned)k, (unsigned)C[j], (int)TO_PX[t], calls);
                expect(rc == 0 && calls > 0 && s.value_q16 == TO_PX[t] * ONE,
                       "every accepted spring rests in bounded time", detail);
            }
        }
    }
}

/* Critically damped (c = 2 sqrt k) and overdamped springs approach
 * without passing the target at any ms. Catches a damping term with the
 * wrong sign or scale. */
static void check_spring_no_overshoot(void)
{
    static const uint16_t KC[][2] = {{900, 60}, {10000, 200}, {100, 60}};
    char detail[64];
    for (size_t i = 0; i < sizeof KC / sizeof KC[0]; ++i) {
        rmgui_motion_spring_t s;
        int rc = rmgui_motion_spring_init(&s, 0, KC[i][0], KC[i][1]);
        int passed = 0;
        int moving = 1;
        s.target_q16 = 500 * ONE;
        for (int ms = 0; ms < 60000 && moving; ++ms) {
            moving = rmgui_motion_spring_step(&s, 1);
            if (s.value_q16 > s.target_q16)
                passed = 1;
        }
        snprintf(detail, sizeof detail, "k=%u c=%u", (unsigned)KC[i][0],
                 (unsigned)KC[i][1]);
        expect(rc == 0 && !passed && !moving && s.value_q16 == s.target_q16,
               "a critically damped spring never overshoots", detail);
    }
}

/* One 1000 ms call, 1000 calls of 1 ms and alternating 16/17 ms calls
 * leave equal state, both while moving and across coming to rest. Catches
 * per-call rounding or an integrator scaled by dt. */
static void check_spring_partition(void)
{
    static const uint16_t TOTALS[] = {1000, 2000};
    char detail[32];
    for (size_t i = 0; i < 2; ++i) {
        rmgui_motion_spring_t whole, ones, mixed;
        int rc = rmgui_motion_spring_init(&whole, -40 * ONE, 4000, 20);
        whole.target_q16 = 960 * ONE;
        ones = whole;
        mixed = whole;
        int moved = rmgui_motion_spring_step(&whole, TOTALS[i]);
        for (unsigned ms = 0; ms < TOTALS[i]; ++ms)
            (void)rmgui_motion_spring_step(&ones, 1);
        unsigned left = TOTALS[i];
        for (unsigned turn = 0; left > 0; ++turn) {
            unsigned dt = turn % 2 == 0 ? 16u : 17u;
            if (dt > left)
                dt = left;
            (void)rmgui_motion_spring_step(&mixed, (uint16_t)dt);
            left -= dt;
        }
        snprintf(detail, sizeof detail, "total %u ms", (unsigned)TOTALS[i]);
        expect(rc == 0 && moved == 1 && springs_equal(&whole, &ones) &&
                   springs_equal(&whole, &mixed),
               "spring steps are partition-invariant", detail);
    }
}

/* ------------------------------------------------------------- tween */

/* 1 while elapsed moves, 0 once it reaches duration; saturates. Catches a
 * tween that runs past its duration or reports motion after it ended. */
static void check_tween(void)
{
    rmgui_motion_tween_t t = {0, 100, RMGUI_MOTION_EASE_LINEAR};
    int ones = 0;
    for (int i = 0; i < 20; ++i)
        ones += rmgui_motion_tween_step(&t, 7);
    expect(ones == 15 && t.elapsed_ms == 100,
           "tween steps return 1 until duration, then 0", "");
    t = (rmgui_motion_tween_t){90, 100, RMGUI_MOTION_EASE_LINEAR};
    expect(rmgui_motion_tween_step(&t, UINT16_MAX) == 1 &&
               t.elapsed_ms == 100 && rmgui_motion_tween_step(&t, 1) == 0,
           "a tween saturates at its duration", "");
    t = (rmgui_motion_tween_t){UINT32_MAX - 3, UINT32_MAX, RMGUI_MOTION_EASE_LINEAR};
    expect(rmgui_motion_tween_step(&t, 10) == 1 && t.elapsed_ms == UINT32_MAX,
           "a tween near UINT32_MAX saturates without wrapping", "");
    t = (rmgui_motion_tween_t){5, 100, RMGUI_MOTION_EASE_LINEAR};
    expect(rmgui_motion_tween_step(&t, 0) == 0 && t.elapsed_ms == 5 &&
               rmgui_motion_tween_step(NULL, 5) == 0,
           "a tween ignores dt 0 and NULL", "");
}

/* ------------------------------------------------------------- rng */

/* Seed 0 is nonzero, one seed repeats its sequence, and the shifts are
 * 13, 17, 5. Catches an unseeded zero state (all zeros forever) or a
 * generator that reads hidden global state. */
static void check_rng(void)
{
    rmgui_motion_rng_t a, b;
    rmgui_motion_rng_seed(&a, 0);
    expect(a.state != 0 && rmgui_motion_rng_next(&a) != 0,
           "seed 0 maps to a nonzero state", "");
    rmgui_motion_rng_seed(&a, 1);
    expect(rmgui_motion_rng_next(&a) == 270369u,
           "xorshift32 (13, 17, 5) from state 1", "");
    rmgui_motion_rng_seed(&a, 0xC0FFEEu);
    rmgui_motion_rng_seed(&b, 0xC0FFEEu);
    int same = 1;
    for (int i = 0; i < 1000; ++i) {
        if (rmgui_motion_rng_next(&a) != rmgui_motion_rng_next(&b))
            same = 0;
    }
    expect(same, "the same seed gives the same 1000 values", "");
    rmgui_motion_rng_seed(NULL, 3);
    expect(rmgui_motion_rng_next(NULL) == 0, "rng next of NULL is 0", "");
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

static void hash_spring(const rmgui_motion_spring_t *s)
{
    hash_bytes((uint64_t)s->position, 8);
    hash_bytes((uint64_t)s->velocity, 8);
    hash32(s->value_q16);
}

/* A fixed scene of every function, serialised little-endian field by
 * field, so the digest is independent of struct layout. */
static int print_digest(void)
{
    fnv = 2166136261u;
    for (int e = 0; e < EASE_COUNT; ++e) {
        for (uint32_t t = 0; t <= 1000; ++t)
            hash32(rmgui_motion_ease(EASES[e], t, 1000));
    }
    for (int32_t p = -ONE; p <= 2 * ONE; p += 997)
        hash32(rmgui_motion_mix(-123456, 987654, p));
    for (int32_t t = 0; t < 65536; ++t)
        hash32(rmgui_motion_sine(t));
    for (int32_t x = -16 * ONE; x <= 16 * ONE; x += 97)
        hash32(rmgui_motion_noise(0x5EED, x));
    static const uint16_t KC[][2] = {{900, 40}, {600, 8}, {65535, 1}, {50, 1000}};
    for (size_t i = 0; i < sizeof KC / sizeof KC[0]; ++i) {
        rmgui_motion_spring_t s;
        if (rmgui_motion_spring_init(&s, -300 * ONE, KC[i][0], KC[i][1]) != 0) {
            printf("FAIL the digest scene's spring init was refused\n");
            return 1;
        }
        s.target_q16 = 700 * ONE;
        for (int frame = 0; frame < 150; ++frame) {
            hash_bytes((uint64_t)rmgui_motion_spring_step(&s, 16), 1);
            hash_spring(&s);
        }
    }
    rmgui_motion_rng_t rng;
    rmgui_motion_rng_seed(&rng, 0);
    for (int i = 0; i < 1000; ++i)
        hash_bytes(rmgui_motion_rng_next(&rng), 4);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-motion [--digest]\n");
        return 2;
    }
    check_ease_endpoints();
    check_ease_shape();
    check_mix();
    check_sine();
    check_noise();
    check_spring_init();
    check_spring_grid();
    check_spring_no_overshoot();
    check_spring_partition();
    check_spring_range();
    check_tween();
    check_rng();
    if (failures != 0)
        return 1;
    printf("motion: ease, mix, sine, noise, spring, tween and rng contract "
           "PASS\n");
    return 0;
}
