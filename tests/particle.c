/*
 * The particle.h contract, through the installed headers and the link
 * contract only. Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-particle            run every check; exit 1 on any failure
 *        test-particle --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                                 fixed scene of emits, steps and paints; the
 *                                 line must be equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/particle.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ONE RMGUI_MOTION_ONE
#define CAP 64
#define FB_W 96
#define FB_H 72

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

static const rmgui_particle_physics_t FALL = {0, 900, 300};
static const rmgui_particle_physics_t EMBER = {0, 1600, 768};

/* Confetti launched up from (cx, cy) across spread_w px: +-30 degrees about
 * straight up, 450..950 px/s, 1.4..2.2 s lives, spinning 4..6 x 7..10 px
 * rects in four colours, two of them translucent. */
static rmgui_particle_emitter_t confetti(int cx, int cy, int spread_w)
{
    static const rmgui_color_t colors[] = {
        {230, 60, 40, 255}, {40, 200, 90, 220},
        {60, 90, 240, 255}, {250, 220, 40, 160}};
    rmgui_particle_emitter_t e = {
        .x_q16 = cx * ONE, .y_q16 = cy * ONE,
        .spread_w = (uint16_t)spread_w, .spread_h = 4,
        .angle_turns_q16 = -16384, .angle_spread_q16 = 5461,
        .speed_min = 450, .speed_max = 950,
        .life_min_ms = 1400, .life_max_ms = 2200,
        .spin_rate_max = 90, .w_min = 4, .w_max = 6, .h_min = 7, .h_max = 10,
        .shape = RMGUI_PARTICLE_SHAPE_RECT, .color_count = 4,
        .colors = colors};
    return e;
}

/* Sparks in every direction from (cx, cy). */
static rmgui_particle_emitter_t sparks(int cx, int cy)
{
    static const rmgui_color_t colors[] = {{255, 140, 40, 255}, {255, 214, 120, 255}};
    rmgui_particle_emitter_t e = {
        .x_q16 = cx * ONE, .y_q16 = cy * ONE,
        .angle_turns_q16 = 0, .angle_spread_q16 = 32768,
        .speed_min = 700, .speed_max = 1500,
        .life_min_ms = 250, .life_max_ms = 600,
        .w_min = 1, .w_max = 1, .h_min = 1, .h_max = 1,
        .shape = RMGUI_PARTICLE_SHAPE_STREAK, .color_count = 2,
        .colors = colors};
    return e;
}

/* One motionless particle of `shape` at (x_q16, y_q16). */
static rmgui_particle_emitter_t still(int32_t x_q16, int32_t y_q16,
                                      rmgui_particle_shape_t shape,
                                      uint8_t w, uint8_t h, const rmgui_color_t *color)
{
    rmgui_particle_emitter_t e = {
        .x_q16 = x_q16, .y_q16 = y_q16, .life_min_ms = 100,
        .life_max_ms = 100, .w_min = w, .w_max = w, .h_min = h, .h_max = h,
        .shape = shape, .color_count = 1, .colors = color};
    return e;
}

static rmgui_motion_rng_t seeded(uint32_t seed)
{
    rmgui_motion_rng_t rng;
    rmgui_motion_rng_seed(&rng, seed);
    return rng;
}

static int slot_is_zero(const rmgui_particle_t *p)
{
    static const unsigned char zero[sizeof(rmgui_particle_t)];
    return memcmp(p, zero, sizeof zero) == 0;
}

/* Field-wise equality: struct padding is never compared. */
static int particles_equal(const rmgui_particle_t *a, const rmgui_particle_t *b)
{
    return a->x_q16 == b->x_q16 && a->y_q16 == b->y_q16 &&
           a->vx_q16 == b->vx_q16 && a->vy_q16 == b->vy_q16 &&
           a->spin_turns_q16 == b->spin_turns_q16 &&
           a->spin_rate == b->spin_rate && a->age_ms == b->age_ms &&
           a->life_ms == b->life_ms && a->w == b->w && a->h == b->h &&
           a->shape == b->shape && a->color.r == b->color.r &&
           a->color.g == b->color.g && a->color.b == b->color.b &&
           a->color.a == b->color.a;
}

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d refused\n", w, h);
        exit(1);
    }
}

/* A background where every pixel differs from its neighbours. */
static void pattern(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y) {
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *px = fb->pixels + ((size_t)y * fb->width + x) * 4;
            px[0] = (uint8_t)(x * 7 + y);
            px[1] = (uint8_t)(y * 5 + 3);
            px[2] = (uint8_t)(x ^ y);
            px[3] = (uint8_t)(128 + (x + y) % 100);
        }
    }
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * 4;
}

/* ------------------------------------------------------------- emit */

/* Emitting more than fits fills exactly `capacity` slots and reports it;
 * a full pool reports 0 and keeps its bytes and the generator; a partly
 * full pool fills exactly its free slots. The slot past `capacity` is a
 * zero canary, which a scan that runs one slot too far would take as free.
 * Catches an emit that returns `count`, overruns the pool, or overwrites a
 * live slot. */
static void check_emit_capacity(void)
{
    rmgui_particle_t pool[CAP + 1];
    memset(pool, 0, sizeof pool);
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    rmgui_motion_rng_t rng = seeded(7);

    expect(rmgui_particle_emit(pool, CAP, &e, &rng, CAP + 10) == CAP,
           "emit into an empty pool spawns exactly capacity", "count 74");
    expect(slot_is_zero(&pool[CAP]), "emit never writes past capacity",
           "canary slot");
    int all_live = 1;
    for (int i = 0; i < CAP; ++i)
        all_live &= pool[i].life_ms != 0;
    expect(all_live, "emit fills every free slot", "after count 74");

    rmgui_particle_t before[CAP + 1];
    memcpy(before, pool, sizeof pool);
    rmgui_motion_rng_t rng_before = rng;
    expect(rmgui_particle_emit(pool, CAP, &e, &rng, 5) == 0,
           "emit into a full pool reports 0 spawned", "5 dropped");
    expect(memcmp(before, pool, sizeof pool) == 0,
           "emit into a full pool leaves it byte-identical", "full");
    expect(rng.state == rng_before.state,
           "emit into a full pool draws nothing", "rng");

    static const int FREED[3] = {5, 20, CAP - 1};
    for (int i = 0; i < 3; ++i)
        memset(&pool[FREED[i]], 0, sizeof pool[0]);
    memcpy(before, pool, sizeof pool);
    expect(rmgui_particle_emit(pool, CAP, &e, &rng, 10) == 3,
           "emit reports min(count, free slots)", "3 free, count 10");
    int others_kept = 1, freed_filled = 1;
    for (int i = 0; i < CAP; ++i) {
        int freed = i == FREED[0] || i == FREED[1] || i == FREED[2];
        if (freed)
            freed_filled &= pool[i].life_ms != 0;
        else
            others_kept &= memcmp(&before[i], &pool[i], sizeof pool[i]) == 0;
    }
    expect(freed_filled, "emit fills the free slots", "3 free");
    expect(others_kept, "emit leaves live slots untouched", "3 free");
    expect(slot_is_zero(&pool[CAP]), "emit never writes past capacity",
           "canary slot, partial");
}

/* Each broken range and each NULL returns 0 and changes neither the pool
 * nor the generator. Catches a validation that misses one field, or one
 * that runs after the pool or generator was touched. */
static void check_emit_refusals(void)
{
    enum { BROKEN = 13 };
    rmgui_particle_emitter_t bad[BROKEN];
    for (int i = 0; i < BROKEN; ++i)
        bad[i] = confetti(48, 36, 40);
    bad[0].angle_spread_q16 = -1;
    bad[1].angle_spread_q16 = 32769;
    bad[2].speed_min = -1;
    bad[3].speed_min = 900;
    bad[3].speed_max = 899;
    bad[4].speed_max = 32768;
    bad[5].life_min_ms = 0;
    bad[6].life_min_ms = 2201;
    bad[7].spin_rate_max = -1;
    bad[8].w_min = 7;
    bad[9].h_min = 11;
    bad[10].shape = (rmgui_particle_shape_t)3;
    bad[11].color_count = 0;
    bad[12].colors = NULL;

    rmgui_particle_t pool[CAP], before[CAP];
    memset(pool, 0, sizeof pool);
    rmgui_motion_rng_t rng = seeded(3);
    rmgui_motion_rng_t rng_before = rng;
    memcpy(before, pool, sizeof pool);
    char detail[32];
    for (int i = 0; i < BROKEN; ++i) {
        snprintf(detail, sizeof detail, "broken field %d", i);
        expect(rmgui_particle_emit(pool, CAP, &bad[i], &rng, 4) == 0,
               "a broken emitter spawns nothing", detail);
    }
    rmgui_particle_emitter_t ok = confetti(48, 36, 40);
    expect(rmgui_particle_emit(NULL, CAP, &ok, &rng, 4) == 0,
           "a NULL pool spawns nothing", "pool");
    expect(rmgui_particle_emit(pool, CAP, NULL, &rng, 4) == 0,
           "a NULL emitter spawns nothing", "emitter");
    expect(rmgui_particle_emit(pool, CAP, &ok, NULL, 4) == 0,
           "a NULL generator spawns nothing", "rng");
    expect(rmgui_particle_emit(pool, 0, &ok, &rng, 4) == 0,
           "capacity 0 spawns nothing", "capacity");
    expect(memcmp(before, pool, sizeof pool) == 0 &&
               rng.state == rng_before.state,
           "refusals leave the pool and generator unchanged", "all");
    rmgui_color_t colors[300];
    for (size_t i = 0; i < 300; ++i)
        colors[i] = (rmgui_color_t){(uint8_t)i, (uint8_t)(i >> 8), 0, 255};
    ok.colors = colors;
    ok.color_count = 300;
    expect(rmgui_particle_emit(pool, CAP, &ok, &rng, CAP) == CAP,
           "a borrowed palette larger than both former byte and array bounds emits", "");
    int beyond_eight = 0;
    for (size_t i = 0; i < CAP; ++i)
        beyond_eight |= pool[i].color.r > 7 || pool[i].color.g != 0;
    expect(beyond_eight, "emission selects colors beyond the former palette bound", "");
}

/* Every drawn field lies in its inclusive range, a new particle starts at
 * age 0 and spin 0, and direction 16384 launches straight down. Catches
 * sine and cosine swapped, an upward y, or a range drawn half-open. */
static void check_emit_ranges(void)
{
    rmgui_particle_t pool[CAP];
    memset(pool, 0, sizeof pool);
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    rmgui_motion_rng_t rng = seeded(11);
    expect(rmgui_particle_emit(pool, CAP, &e, &rng, CAP) == CAP,
           "the range scene spawns", "confetti");
    int in_range = 1;
    for (int i = 0; i < CAP; ++i) {
        const rmgui_particle_t *p = &pool[i];
        int color = 0;
        for (uint32_t c = 0; c < e.color_count; ++c)
            color |= memcmp(&p->color, &e.colors[c], sizeof p->color) == 0;
        in_range &= p->life_ms >= e.life_min_ms && p->life_ms <= e.life_max_ms &&
                    p->w >= e.w_min && p->w <= e.w_max && p->h >= e.h_min &&
                    p->h <= e.h_max && p->age_ms == 0 &&
                    p->spin_turns_q16 == 0 && p->spin_rate >= -90 &&
                    p->spin_rate <= 90 && color &&
                    p->x_q16 >= 28 * ONE && p->x_q16 <= 68 * ONE &&
                    p->y_q16 >= 34 * ONE && p->y_q16 <= 38 * ONE &&
                    p->vy_q16 < 0 && p->shape == RMGUI_PARTICLE_SHAPE_RECT;
    }
    expect(in_range, "every emitted field lies in its range", "confetti");

    rmgui_particle_emitter_t down = still(0, 0, RMGUI_PARTICLE_SHAPE_DOT, 1, 1,
                                          &(rmgui_color_t){1, 2, 3, 255});
    down.angle_turns_q16 = 16384;
    down.speed_min = down.speed_max = 500;
    rmgui_particle_t one;
    memset(&one, 0, sizeof one);
    expect(rmgui_particle_emit(&one, 1, &down, &rng, 1) == 1 &&
               one.vx_q16 == 0 && one.vy_q16 == 500 * ONE,
           "direction 16384 launches straight down at the drawn speed",
           "speed 500");
}

/* The same seed and emitter give byte-equal pools; two emits of n equal one
 * emit of 2n, pool and generator; another seed differs. Catches a
 * consumption order that depends on the call split or on hidden state. */
static void check_emit_order(void)
{
    rmgui_particle_t a[CAP], b[CAP];
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    rmgui_motion_rng_t ra = seeded(99), rb = seeded(99);
    size_t na = rmgui_particle_emit(a, CAP, &e, &ra, 20);
    na += rmgui_particle_emit(a, CAP, &e, &ra, 20);
    size_t nb = rmgui_particle_emit(b, CAP, &e, &rb, 40);
    expect(na == 40 && nb == 40, "the order scene spawns 40", "counts");
    expect(memcmp(a, b, sizeof a) == 0 && ra.state == rb.state,
           "two emits of n equal one emit of 2n", "seed 99");

    memset(b, 0, sizeof b);
    rb = seeded(100);
    expect(rmgui_particle_emit(b, CAP, &e, &rb, 40) == 40 &&
               memcmp(a, b, sizeof a) != 0,
           "another seed gives another pool", "seed 100");
}

/* ------------------------------------------------------------- step */

/* A particle of life L is live with age L-1 after L-1 ms, and all-zero
 * after L ms, however the time is split; once all are dead, step returns
 * 0. Catches death one ms early or late (> instead of >=), or a slot left
 * with stale fields. */
static void check_lifetime(void)
{
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    e.life_min_ms = e.life_max_ms = 50;
    rmgui_particle_t pool[8], whole[8];
    memset(pool, 0, sizeof pool);
    rmgui_motion_rng_t rng = seeded(5);
    expect(rmgui_particle_emit(pool, 8, &e, &rng, 8) == 8,
           "the lifetime scene spawns", "8");
    memcpy(whole, pool, sizeof pool);

    int moved = rmgui_particle_step(pool, 8, &FALL, 16);
    moved &= rmgui_particle_step(pool, 8, &FALL, 16);
    moved &= rmgui_particle_step(pool, 8, &FALL, 17);
    int live = 1;
    for (int i = 0; i < 8; ++i)
        live &= pool[i].life_ms == 50 && pool[i].age_ms == 49;
    expect(moved && live, "a particle is live at age life - 1", "49 ms");

    expect(rmgui_particle_step(pool, 8, &FALL, 1) == 1,
           "the step in which particles die reports a change", "50th ms");
    int dead = 1;
    for (int i = 0; i < 8; ++i)
        dead &= slot_is_zero(&pool[i]);
    expect(dead, "a particle dies exactly when age reaches life", "50 ms");
    expect(rmgui_particle_step(pool, 8, &FALL, 16) == 0,
           "step returns 0 once every particle is dead", "after death");

    expect(rmgui_particle_step(whole, 8, &FALL, 50) == 1, "one 50 ms step",
           "moved");
    dead = 1;
    for (int i = 0; i < 8; ++i)
        dead &= slot_is_zero(&whole[i]);
    expect(dead, "a particle dies exactly when age reaches life",
           "one 50 ms step");
    expect(rmgui_particle_step(whole, 8, &FALL, 0) == 0 &&
               rmgui_particle_step(NULL, 8, &FALL, 16) == 0 &&
               rmgui_particle_step(whole, 8, NULL, 16) == 0,
           "dt 0 and NULL change nothing", "step");
}

/* One 100 ms step, 100 steps of 1 ms, alternating 16/17 ms steps and
 * 37 + 63 ms leave byte-identical pools, with particles dying inside the
 * interval. Catches an integrator scaled by dt or rounded once per call. */
static void check_partition(void)
{
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    e.life_min_ms = 30;
    e.life_max_ms = 150;
    rmgui_particle_t ref[CAP + 1], alt[CAP + 1];
    memset(ref, 0, sizeof ref);
    memset(&ref[CAP], 0xA5, sizeof ref[CAP]);
    rmgui_motion_rng_t rng = seeded(21);
    expect(rmgui_particle_emit(ref, CAP, &e, &rng, CAP) == CAP,
           "the partition scene spawns", "confetti");
    rmgui_particle_t start[CAP + 1];
    memcpy(start, ref, sizeof ref);
    rmgui_particle_physics_t wind = {-250, 900, 300};
    expect(rmgui_particle_step(ref, CAP, &wind, 100) == 1, "one 100 ms step",
           "moved");

    memcpy(alt, start, sizeof alt);
    for (int i = 0; i < 100; ++i)
        rmgui_particle_step(alt, CAP, &wind, 1);
    expect(memcmp(ref, alt, sizeof ref) == 0,
           "step(1) x 100 equals step(100), byte for byte", "1 ms");

    memcpy(alt, start, sizeof alt);
    int total = 0;
    for (int i = 0; total < 100; ++i) {
        int dt = i % 2 == 0 ? 16 : 17;
        if (total + dt > 100)
            dt = 100 - total;
        rmgui_particle_step(alt, CAP, &wind, (uint16_t)dt);
        total += dt;
    }
    expect(memcmp(ref, alt, sizeof ref) == 0,
           "alternating 16/17 ms steps equal step(100)", "16/17");

    memcpy(alt, start, sizeof alt);
    rmgui_particle_step(alt, CAP, &wind, 37);
    rmgui_particle_step(alt, CAP, &wind, 63);
    expect(memcmp(ref, alt, sizeof ref) == 0,
           "step(37) + step(63) equals step(100)", "37 + 63");
    int died = 0, lived = 0;
    for (int i = 0; i < CAP; ++i) {
        died += ref[i].life_ms == 0;
        lived += ref[i].life_ms != 0;
    }
    expect(died > 0 && lived > 0,
           "the partition scene has deaths and survivors", "scene");
    expect(memcmp(&ref[CAP], &start[CAP], sizeof ref[CAP]) == 0,
           "step never touches a slot past capacity", "canary");
}

/*
 * The oracle: every 1 ms substep of a live particle, nothing skipped. The
 * Q16 velocity gains gravity * 65536 / 1000 and saturates to int32, then
 * loses velocity * drag / 256000; the Q16 position gains velocity / 1000
 * and saturates; spin gains spin_rate modulo 65536; age gains 1 and the
 * slot zeroes when age reaches life. Every division rounds half away from
 * zero.
 */
static int64_t ref_div(int64_t a, int64_t d)
{
    return a >= 0 ? (a + d / 2) / d : -((-a + d / 2) / d);
}

static int64_t ref_sat(int64_t v)
{
    return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : v;
}

static void ref_step(rmgui_particle_t *p, const rmgui_particle_physics_t *ph,
                     unsigned dt_ms)
{
    int64_t gx = ref_div((int64_t)ph->gravity_x * ONE, 1000);
    int64_t gy = ref_div((int64_t)ph->gravity_y * ONE, 1000);
    for (unsigned ms = 0; ms < dt_ms && p->life_ms != 0; ++ms) {
        int64_t vx = ref_sat(p->vx_q16 + gx), vy = ref_sat(p->vy_q16 + gy);
        vx -= ref_div(vx * ph->drag, 256000);
        vy -= ref_div(vy * ph->drag, 256000);
        p->vx_q16 = (int32_t)vx;
        p->vy_q16 = (int32_t)vy;
        p->x_q16 = (int32_t)ref_sat(p->x_q16 + ref_div(vx, 1000));
        p->y_q16 = (int32_t)ref_sat(p->y_q16 + ref_div(vy, 1000));
        int64_t spin = ((int64_t)p->spin_turns_q16 + p->spin_rate) % 65536;
        p->spin_turns_q16 = (int32_t)(spin < 0 ? spin + 65536 : spin);
        if (++p->age_ms >= p->life_ms)
            memset(p, 0, sizeof *p);
    }
}

/* Step agrees field for field with the per-substep oracle over 40 frames,
 * sideways gravity, drag and spin included. Catches drag with the wrong
 * sign or scale, gravity scaled per second instead of per ms, floor
 * instead of round-half-away, or a spin that wraps differently. */
static void check_reference(void)
{
    rmgui_particle_emitter_t e = confetti(48, 36, 40);
    e.spin_rate_max = 3000;
    e.life_min_ms = 200;
    e.life_max_ms = 700;
    rmgui_particle_t pool[CAP], ref[CAP];
    memset(pool, 0, sizeof pool);
    rmgui_motion_rng_t rng = seeded(1234);
    expect(rmgui_particle_emit(pool, CAP, &e, &rng, CAP) == CAP,
           "the reference scene spawns", "confetti");
    memcpy(ref, pool, sizeof pool);
    rmgui_particle_physics_t ph = {-333, 1777, 900};
    int agree = 1;
    for (int frame = 0; frame < 40; ++frame) {
        uint16_t dt = (uint16_t)(frame % 3 == 0 ? 17 : 16);
        rmgui_particle_step(pool, CAP, &ph, dt);
        for (int i = 0; i < CAP; ++i) {
            ref_step(&ref[i], &ph, dt);
            agree &= particles_equal(&pool[i], &ref[i]);
        }
    }
    expect(agree, "step equals the per-substep oracle", "40 frames");
}

/* The strongest gravity for 65534 ms saturates velocity and position at
 * the int32 range rather than wrapping (UBSan makes a signed overflow
 * fatal in the sanitizer run). Catches 32-bit arithmetic in the
 * integrator. */
static void check_saturation(void)
{
    rmgui_particle_emitter_t e = still(0, 0, RMGUI_PARTICLE_SHAPE_DOT, 1, 1,
                                       &(rmgui_color_t){9, 9, 9, 255});
    e.life_min_ms = e.life_max_ms = 65535;
    e.spin_rate_max = 32767;
    rmgui_particle_t p;
    memset(&p, 0, sizeof p);
    rmgui_motion_rng_t rng = seeded(1);
    expect(rmgui_particle_emit(&p, 1, &e, &rng, 1) == 1,
           "the saturation scene spawns", "1");
    rmgui_particle_physics_t ph = {INT32_MIN, INT32_MAX, 0};
    expect(rmgui_particle_step(&p, 1, &ph, 65534) == 1, "a 65534 ms step",
           "moved");
    expect(p.vx_q16 == INT32_MIN && p.vy_q16 == INT32_MAX &&
               p.x_q16 == INT32_MIN && p.y_q16 == INT32_MAX &&
               p.age_ms == 65534 && p.spin_turns_q16 >= 0 &&
               p.spin_turns_q16 < 65536,
           "velocity and position saturate at the int32 range", "65534 ms");
}

/* ------------------------------------------------------------- paint */

/* A pool spread over and beyond a 96x72 fb: confetti, sparks and dots,
 * stepped 30 ms so spins and streaks vary. */
static void busy_pool(rmgui_particle_t *pool, size_t cap)
{
    memset(pool, 0, cap * sizeof *pool);
    rmgui_motion_rng_t rng = seeded(77);
    rmgui_particle_emitter_t c = confetti(48, 36, 150);
    c.spread_h = 120;
    rmgui_particle_emitter_t s = sparks(48, 36);
    s.spread_w = 150;
    s.spread_h = 120;
    rmgui_particle_emitter_t d = confetti(48, 36, 150);
    d.spread_h = 120;
    d.shape = RMGUI_PARTICLE_SHAPE_DOT;
    size_t n = rmgui_particle_emit(pool, cap, &c, &rng, cap / 3);
    n += rmgui_particle_emit(pool, cap, &s, &rng, cap / 3);
    n += rmgui_particle_emit(pool, cap, &d, &rng, cap);
    expect(n == cap, "the busy pool fills", "paint scene");
    rmgui_particle_step(pool, cap, &FALL, 30);
}

/* For OVER and ADD and clips inside, straddling and beyond the fb, every
 * pixel outside clip is byte-identical and some pixel inside changed.
 * Catches a rect or streak clipped to the fb only, or to one clip edge. */
static void check_paint_clip(void)
{
    static const rmgui_rect_t CLIPS[3] = {
        {20, 15, 40, 30}, {-10, -10, 30, 30}, {80, 60, 100, 100}};
    static const rmgui_draw_mode_t MODES[2] = {RMGUI_DRAW_MODE_OVER,
                                               RMGUI_DRAW_MODE_ADD};
    rmgui_particle_t pool[3 * CAP];
    busy_pool(pool, 3 * CAP);
    rmgui_fb_t bg = {0}, fb = {0};
    alloc_fb(&bg, FB_W, FB_H);
    alloc_fb(&fb, FB_W, FB_H);
    pattern(&bg);
    char detail[48];
    for (int m = 0; m < 2; ++m) {
        for (int c = 0; c < 3; ++c) {
            rmgui_rect_t clip = CLIPS[c];
            memcpy(fb.pixels, bg.pixels, fb_bytes(&bg));
            rmgui_particle_paint(&fb, clip, pool, 3 * CAP, MODES[m],
                                 RMGUI_MOTION_EASE_LINEAR, 40);
            int outside_kept = 1, inside_changed = 0;
            for (int y = 0; y < FB_H; ++y) {
                for (int x = 0; x < FB_W; ++x) {
                    size_t at = ((size_t)y * FB_W + x) * 4;
                    int same = memcmp(fb.pixels + at, bg.pixels + at, 4) == 0;
                    int inside = x >= clip.x && x < clip.x + clip.w &&
                                 y >= clip.y && y < clip.y + clip.h;
                    if (inside)
                        inside_changed |= !same;
                    else
                        outside_kept &= same;
                }
            }
            snprintf(detail, sizeof detail, "mode %d clip %d", m, c);
            expect(outside_kept, "paint writes nothing outside clip", detail);
            expect(inside_changed, "paint changes pixels inside clip", detail);
        }
    }
    rmgui_fb_free(&fb);
    rmgui_fb_free(&bg);
}

/* An all-free pool, NULLs, an empty fb, an empty clip and an unknown mode
 * paint nothing and never crash. Catches a painter that reads free slots
 * as live, or dereferences before checking. */
static void check_paint_nothing(void)
{
    rmgui_particle_t free_pool[CAP], pool[CAP];
    memset(free_pool, 0, sizeof free_pool);
    busy_pool(pool, CAP);
    rmgui_fb_t bg = {0}, fb = {0}, empty = {0};
    alloc_fb(&bg, FB_W, FB_H);
    alloc_fb(&fb, FB_W, FB_H);
    pattern(&bg);
    memcpy(fb.pixels, bg.pixels, fb_bytes(&bg));
    rmgui_rect_t all = {0, 0, FB_W, FB_H};
    rmgui_particle_paint(&fb, all, free_pool, CAP, RMGUI_DRAW_MODE_OVER,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(&fb, all, free_pool, CAP, RMGUI_DRAW_MODE_ADD,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(&fb, all, NULL, CAP, RMGUI_DRAW_MODE_OVER,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(&fb, (rmgui_rect_t){10, 10, 0, 40}, pool, CAP,
                         RMGUI_DRAW_MODE_OVER, RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(&fb, all, pool, CAP, (rmgui_draw_mode_t)7,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(NULL, all, pool, CAP, RMGUI_DRAW_MODE_OVER,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    rmgui_particle_paint(&empty, all, pool, CAP, RMGUI_DRAW_MODE_ADD,
                         RMGUI_MOTION_EASE_LINEAR, 20);
    expect(memcmp(fb.pixels, bg.pixels, fb_bytes(&bg)) == 0,
           "free pools, NULLs, empty clips and unknown modes paint nothing",
           "fb unchanged");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&bg);
}

/* ADD never lowers a channel. Catches an ADD that blends (OVER) or wraps
 * a channel past 255. */
static void check_paint_add(void)
{
    rmgui_particle_t pool[3 * CAP];
    busy_pool(pool, 3 * CAP);
    rmgui_fb_t bg = {0}, fb = {0};
    alloc_fb(&bg, FB_W, FB_H);
    alloc_fb(&fb, FB_W, FB_H);
    pattern(&bg);
    memcpy(fb.pixels, bg.pixels, fb_bytes(&bg));
    for (int pass = 0; pass < 4; ++pass)
        rmgui_particle_paint(&fb, (rmgui_rect_t){0, 0, FB_W, FB_H}, pool,
                             3 * CAP, RMGUI_DRAW_MODE_ADD,
                             RMGUI_MOTION_EASE_OUT_QUAD, 30);
    int brighter = 1, changed = 0;
    for (size_t i = 0; i < fb_bytes(&bg); ++i) {
        brighter &= fb.pixels[i] >= bg.pixels[i];
        changed |= fb.pixels[i] != bg.pixels[i];
    }
    expect(brighter && changed, "ADD never darkens a channel", "4 passes");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&bg);
}

/* Paints one particle emitted from `e` onto a copy of `bg`, into `out`. */
static void paint_single(rmgui_fb_t *out, const rmgui_fb_t *bg,
                         const rmgui_particle_emitter_t *e, rmgui_rect_t clip,
                         uint16_t age_ms, uint16_t streak_ms)
{
    rmgui_particle_t p;
    memset(&p, 0, sizeof p);
    rmgui_motion_rng_t rng = seeded(8);
    expect(rmgui_particle_emit(&p, 1, e, &rng, 1) == 1, "a single particle",
           "spawned");
    rmgui_particle_physics_t none = {0, 0, 0};
    if (age_ms > 0)
        rmgui_particle_step(&p, 1, &none, age_ms);
    memcpy(out->pixels, bg->pixels, fb_bytes(bg));
    rmgui_particle_paint(out, clip, &p, 1, RMGUI_DRAW_MODE_OVER,
                         RMGUI_MOTION_EASE_LINEAR, streak_ms);
}

static int64_t floor_px(int64_t q16)
{
    return q16 >= 0 ? q16 / ONE : -((-q16 + ONE - 1) / ONE);
}

/* An opaque DOT and an unspun RECT under OVER equal rmgui_draw_fill_rect of
 * the rect centred on (floor x, floor y); a quarter-turn RECT is 1 px wide;
 * a STREAK equals rmgui_draw_line's point set, whole and clipped; LINEAR
 * fade at a quarter of the life keeps 3/4 of the alpha. Catches a rect off
 * by the centring, a flutter using sin for cos, a streak with its own line
 * rasteriser or a wrong first step after clipping, or a fade reversed. */
static void check_paint_shapes(void)
{
    rmgui_fb_t bg = {0}, got = {0}, want = {0};
    alloc_fb(&bg, FB_W, FB_H);
    alloc_fb(&got, FB_W, FB_H);
    alloc_fb(&want, FB_W, FB_H);
    pattern(&bg);
    rmgui_rect_t all = {0, 0, FB_W, FB_H};
    rmgui_color_t ink = {200, 40, 90, 255};

    rmgui_particle_emitter_t dot = still(10 * ONE + ONE / 2, 20 * ONE + ONE / 4,
                                         RMGUI_PARTICLE_SHAPE_DOT, 5, 3, &ink);
    paint_single(&got, &bg, &dot, all, 0, 0);
    memcpy(want.pixels, bg.pixels, fb_bytes(&bg));
    rmgui_draw_fill_rect(&want, (rmgui_rect_t){8, 19, 5, 3}, ink);
    expect(memcmp(got.pixels, want.pixels, fb_bytes(&bg)) == 0,
           "an opaque OVER dot equals rmgui_draw_fill_rect", "5x3 at 10,20");

    rmgui_particle_emitter_t rect = still(40 * ONE - ONE / 2, 30 * ONE,
                                          RMGUI_PARTICLE_SHAPE_RECT, 6, 9, &ink);
    paint_single(&got, &bg, &rect, all, 0, 0);
    memcpy(want.pixels, bg.pixels, fb_bytes(&bg));
    rmgui_draw_fill_rect(&want, (rmgui_rect_t){36, 26, 6, 9}, ink);
    expect(memcmp(got.pixels, want.pixels, fb_bytes(&bg)) == 0,
           "an unspun OVER rect equals rmgui_draw_fill_rect", "6x9 at 39,30");

    rmgui_motion_rng_t rng;
    rmgui_particle_t turned;
    memset(&turned, 0, sizeof turned);
    rng = seeded(8);
    expect(rmgui_particle_emit(&turned, 1, &rect, &rng, 1) == 1,
           "the flutter particle", "spawned");
    turned.spin_turns_q16 = 16384;
    memcpy(got.pixels, bg.pixels, fb_bytes(&bg));
    rmgui_particle_paint(&got, all, &turned, 1, RMGUI_DRAW_MODE_OVER,
                         RMGUI_MOTION_EASE_LINEAR, 0);
    memcpy(want.pixels, bg.pixels, fb_bytes(&bg));
    rmgui_draw_fill_rect(&want, (rmgui_rect_t){39, 26, 1, 9}, ink);
    expect(memcmp(got.pixels, want.pixels, fb_bytes(&bg)) == 0,
           "a quarter-turn RECT is 1 px wide", "spin 16384");

    rmgui_particle_emitter_t streak = still(70 * ONE + 1234, 60 * ONE + 999,
                                            RMGUI_PARTICLE_SHAPE_STREAK, 1, 1,
                                            &ink);
    streak.angle_turns_q16 = 5000;
    streak.speed_min = streak.speed_max = 600;
    rmgui_particle_t s;
    memset(&s, 0, sizeof s);
    rng = seeded(8);
    expect(rmgui_particle_emit(&s, 1, &streak, &rng, 1) == 1,
           "the streak particle", "spawned");
    int64_t tail_x = floor_px(s.x_q16 - ref_div((int64_t)s.vx_q16 * 90, 1000));
    int64_t tail_y = floor_px(s.y_q16 - ref_div((int64_t)s.vy_q16 * 90, 1000));
    rmgui_rect_t clips[2] = {all, {30, 20, 25, 30}};
    for (int c = 0; c < 2; ++c) {
        paint_single(&got, &bg, &streak, clips[c], 0, 90);
        memcpy(want.pixels, bg.pixels, fb_bytes(&bg));
        rmgui_draw_line(&want, (int)floor_px(s.x_q16), (int)floor_px(s.y_q16),
                        (int)tail_x, (int)tail_y, ink);
        int equal = 1, drawn = 0;
        for (int y = 0; y < FB_H; ++y) {
            for (int x = 0; x < FB_W; ++x) {
                rmgui_rect_t k = clips[c];
                int inside = x >= k.x && x < k.x + k.w && y >= k.y &&
                             y < k.y + k.h;
                size_t at = ((size_t)y * FB_W + x) * 4;
                const uint8_t *expected = inside ? want.pixels + at
                                                 : bg.pixels + at;
                equal &= memcmp(got.pixels + at, expected, 4) == 0;
                drawn += memcmp(got.pixels + at, bg.pixels + at, 4) != 0;
            }
        }
        expect(equal && drawn > 10,
               "a STREAK is rmgui_draw_line's point set within clip",
               c == 0 ? "whole fb" : "clipped");
    }

    rmgui_fb_t clear = {0};
    alloc_fb(&clear, 8, 8);
    rmgui_particle_emitter_t faint = still(4 * ONE, 4 * ONE,
                                           RMGUI_PARTICLE_SHAPE_DOT, 1, 1,
                                           &(rmgui_color_t){255, 255, 255, 200});
    rmgui_fb_t blank = {0};
    alloc_fb(&blank, 8, 8);
    paint_single(&clear, &blank, &faint, (rmgui_rect_t){0, 0, 8, 8}, 25, 0);
    expect(clear.pixels[(4 * 8 + 4) * 4 + 3] == 150,
           "LINEAR fade at a quarter of the life keeps 3/4 of the alpha",
           "200 -> 150");
    rmgui_fb_free(&blank);
    rmgui_fb_free(&clear);
    rmgui_fb_free(&want);
    rmgui_fb_free(&got);
    rmgui_fb_free(&bg);
}

/* The same seed replays the same frames, byte for byte; another seed
 * differs. Catches hidden state in emit, step or paint. */
static void run_scene(rmgui_fb_t *fb, uint32_t seed)
{
    rmgui_particle_t pool[3 * CAP];
    memset(pool, 0, sizeof pool);
    rmgui_motion_rng_t rng = seeded(seed);
    rmgui_particle_emitter_t c = confetti(48, 60, 60), s = sparks(48, 30);
    pattern(fb);
    rmgui_rect_t all = {0, 0, fb->width, fb->height};
    for (int frame = 0; frame < 12; ++frame) {
        if (frame % 4 == 0) {
            rmgui_particle_emit(pool, 3 * CAP, &c, &rng, 30);
            rmgui_particle_emit(pool, 3 * CAP, &s, &rng, 20);
        }
        rmgui_particle_step(pool, 3 * CAP, &FALL, 16);
        rmgui_particle_paint(fb, all, pool, 3 * CAP, RMGUI_DRAW_MODE_OVER,
                             RMGUI_MOTION_EASE_IN_QUAD, 18);
    }
}

static void check_same_seed(void)
{
    rmgui_fb_t a = {0}, b = {0};
    alloc_fb(&a, FB_W, FB_H);
    alloc_fb(&b, FB_W, FB_H);
    run_scene(&a, 42);
    run_scene(&b, 42);
    expect(memcmp(a.pixels, b.pixels, fb_bytes(&a)) == 0,
           "the same seed gives the same frame", "seed 42");
    run_scene(&b, 43);
    expect(memcmp(a.pixels, b.pixels, fb_bytes(&a)) != 0,
           "another seed gives another frame", "seed 43");
    rmgui_fb_free(&b);
    rmgui_fb_free(&a);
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

static void hash_pool(const rmgui_particle_t *pool, size_t cap)
{
    for (size_t i = 0; i < cap; ++i) {
        const rmgui_particle_t *p = &pool[i];
        hash_bytes((uint32_t)p->x_q16, 4);
        hash_bytes((uint32_t)p->y_q16, 4);
        hash_bytes((uint32_t)p->vx_q16, 4);
        hash_bytes((uint32_t)p->vy_q16, 4);
        hash_bytes((uint32_t)p->spin_turns_q16, 4);
        hash_bytes((uint16_t)p->spin_rate, 2);
        hash_bytes(p->age_ms, 2);
        hash_bytes(p->life_ms, 2);
        hash_bytes(p->w, 1);
        hash_bytes(p->h, 1);
        hash_bytes(p->shape, 1);
        hash_bytes(p->color.r, 1);
        hash_bytes(p->color.g, 1);
        hash_bytes(p->color.b, 1);
        hash_bytes(p->color.a, 1);
    }
}

static void hash_fb(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        hash_bytes(fb->pixels[i], 1);
}

/* 48 frames over a 320x200 pattern: confetti OVER, sparks ADD as streaks,
 * a dot trail ADD, emitted in bursts and every frame; every pool field
 * each frame and the fb every 8 frames, serialised field by field. */
static int print_digest(void)
{
    enum { DCAP = 256 };
    static rmgui_particle_t fall[DCAP], ember[DCAP / 2], trail[DCAP / 4];
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, 320, 200);
    pattern(&fb);
    rmgui_motion_rng_t rng = seeded(0x5EED);
    rmgui_particle_emitter_t c = confetti(160, 150, 200);
    rmgui_particle_emitter_t s = sparks(200, 80);
    rmgui_particle_emitter_t d = still(40 * ONE, 100 * ONE,
                                       RMGUI_PARTICLE_SHAPE_DOT, 3, 5,
                                       &(rmgui_color_t){80, 160, 255, 200});
    d.angle_spread_q16 = 32768;
    d.speed_max = 30;
    d.life_min_ms = 350;
    d.life_max_ms = 450;
    d.w_max = 5;
    rmgui_particle_physics_t still_air = {0, 0, 1024};
    rmgui_rect_t stage = {4, 4, 312, 192};
    for (int frame = 0; frame < 48; ++frame) {
        uint16_t dt = (uint16_t)(frame % 3 == 2 ? 17 : 16);
        if (frame % 16 == 0) {
            hash_bytes(rmgui_particle_emit(fall, DCAP, &c, &rng, 160), 2);
            hash_bytes(rmgui_particle_emit(ember, DCAP / 2, &s, &rng, 96), 2);
        }
        d.x_q16 += 5 * ONE;
        hash_bytes(rmgui_particle_emit(trail, DCAP / 4, &d, &rng, 1), 2);
        hash_bytes((uint32_t)rmgui_particle_step(fall, DCAP, &FALL, dt), 1);
        hash_bytes((uint32_t)rmgui_particle_step(ember, DCAP / 2, &EMBER, dt), 1);
        hash_bytes((uint32_t)rmgui_particle_step(trail, DCAP / 4, &still_air, dt),
                   1);
        rmgui_particle_paint(&fb, stage, fall, DCAP, RMGUI_DRAW_MODE_OVER,
                             RMGUI_MOTION_EASE_IN_QUAD, 0);
        rmgui_particle_paint(&fb, stage, ember, DCAP / 2, RMGUI_DRAW_MODE_ADD,
                             RMGUI_MOTION_EASE_OUT_QUAD, 18);
        rmgui_particle_paint(&fb, stage, trail, DCAP / 4, RMGUI_DRAW_MODE_ADD,
                             RMGUI_MOTION_EASE_LINEAR, 0);
        hash_pool(fall, DCAP);
        hash_pool(ember, DCAP / 2);
        hash_pool(trail, DCAP / 4);
        if (frame % 8 == 7)
            hash_fb(&fb);
    }
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    fnv = 2166136261u;
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-particle [--digest]\n");
        return 2;
    }
    check_emit_capacity();
    check_emit_refusals();
    check_emit_ranges();
    check_emit_order();
    check_lifetime();
    check_partition();
    check_reference();
    check_saturation();
    check_paint_clip();
    check_paint_nothing();
    check_paint_add();
    check_paint_shapes();
    check_same_seed();
    if (failures != 0)
        return 1;
    printf("particle: emit, step and paint contract PASS\n");
    return 0;
}
