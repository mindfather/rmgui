/*
 * The motion_store.h contract, through the installed umbrella header and the
 * link contract only. Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-motion_store            run every check; exit 1 on any failure
 *        test-motion_store --digest   print digest=<fnv-1a 32, 8 hex digits>
 *                                     of a fixed scene; the line must be
 *                                     equal on every target
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

#define FRAME_MS 16
#define CORNER_PX 4
#define LEVELS_ALL \
    (RMGUI_ELEMENT_MOTION_HOVER | RMGUI_ELEMENT_MOTION_PRESSED | RMGUI_ELEMENT_MOTION_LIFTED)

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* The resolved motion record of builtin `class_id` at scale 100. */
static int builtin_motion(rmgui_style_class_t class_id, rmgui_style_motion_resolved_t *out)
{
    rmgui_style_resolved_t rs;
    if (rmgui_style_resolve(rmgui_style_builtin(), class_id, RMGUI_STYLE_STATE_NORMAL, 13, 100,
                            &rs) != 0)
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

/* The visual of the element keyed `id` under `style`: its slot's, or the
 * plain one of an element with no slot. */
static visual_t visual_of(const rmgui_motion_store_t *s, uint64_t id,
                          const rmgui_style_motion_resolved_t *style)
{
    const rmgui_element_motion_t *m = rmgui_motion_store_motion(s, rmgui_motion_store_find(s, id));
    rmgui_element_motion_t plain;
    rmgui_style_resolved_t rs;
    visual_t v;
    if (m == NULL) {
        rmgui_element_motion_init(&plain, style);
        m = &plain;
    }
    memset(&rs, 0, sizeof rs);
    rs.motion = *style;
    rs.scale_percent = 100;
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
           a->shadow.offset_x == b->shadow.offset_x && a->shadow.offset_y == b->shadow.offset_y &&
           a->shadow.radii.top_left == b->shadow.radii.top_left &&
           a->shadow.radii.top_right == b->shadow.radii.top_right &&
           a->shadow.radii.bottom_right == b->shadow.radii.bottom_right &&
           a->shadow.radii.bottom_left == b->shadow.radii.bottom_left &&
           a->shadow.blur_px == b->shadow.blur_px && a->shadow.color.a == b->shadow.color.a &&
           a->shadow.mode == b->shadow.mode;
}

static int springs_equal(const rmgui_motion_spring_t *a, const rmgui_motion_spring_t *b)
{
    return a->position == b->position && a->velocity == b->velocity &&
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

/* Steps `s` by total_ms in FRAME_MS steps under the one style of key 0. */
static void run(rmgui_motion_store_t *s, const rmgui_style_motion_resolved_t *style,
                unsigned total_ms)
{
    while (total_ms > 0) {
        unsigned dt = total_ms < FRAME_MS ? total_ms : FRAME_MS;
        (void)rmgui_motion_store_step(s, style, 1, (uint16_t)dt);
        total_ms -= dt;
    }
}

/* Claims `id` and holds `levels` on it; its index. */
static int hold(rmgui_motion_store_t *s, uint64_t id, unsigned levels,
                const rmgui_style_motion_resolved_t *style)
{
    int index = rmgui_motion_store_claim(s, id, 0, style);
    (void)rmgui_motion_store_set_levels(s, index, levels);
    return index;
}

/* ------------------------------------------------------------ claim/find */

/*
 * A claim takes the lowest free slot at rest and keys it; find and a second
 * claim return that slot with its motion untouched; id 0, an unknown id and
 * an out of range index read as absent; a released slot is free and reused
 * first. Catches a claim that re-initialises a live slot, one that takes
 * any slot but the lowest free, or a find that matches a free slot.
 */
static void check_claim_find(const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_slot_t slots[4];
    rmgui_motion_store_t s;
    int a, b;
    rmgui_motion_store_init(&s, slots, 4);
    a = rmgui_motion_store_claim(&s, 11, 0, style);
    b = rmgui_motion_store_claim(&s, 22, 3, style);
    expect(a == 0 && b == 1, "claims take the lowest free slots in order", "");
    expect(rmgui_element_motion_is_at_rest(rmgui_motion_store_motion(&s, a)),
           "a claimed slot starts at rest", "");
    expect(rmgui_motion_store_find(&s, 11) == a && rmgui_motion_store_find(&s, 22) == b &&
               rmgui_motion_store_id(&s, b) == 22 && rmgui_motion_store_style_key(&s, b) == 3,
           "find returns the claimed slot, keyed and with its style key", "");
    (void)rmgui_motion_store_set_levels(&s, a, RMGUI_ELEMENT_MOTION_HOVER);
    run(&s, style, 48);
    expect(rmgui_motion_store_claim(&s, 11, 0, style) == a &&
               rmgui_element_motion_progress(rmgui_motion_store_motion(&s, a),
                                             RMGUI_ELEMENT_MOTION_HOVER) > 0,
           "a second claim returns the live slot with its motion kept", "");
    expect(rmgui_motion_store_find(&s, 0) == -1 && rmgui_motion_store_find(&s, 33) == -1 &&
               rmgui_motion_store_claim(&s, 0, 0, style) == -1 &&
               rmgui_motion_store_motion(&s, 2) == NULL && rmgui_motion_store_motion(&s, 9) == NULL &&
               rmgui_motion_store_id(&s, -1) == 0,
           "id 0, unknown ids, free and out of range slots read as absent", "");
    rmgui_motion_store_release(&s, a);
    expect(rmgui_motion_store_find(&s, 11) == -1 && rmgui_motion_store_claim(&s, 44, 0, style) == a,
           "a released slot is free and reused lowest first", "");
    expect(rmgui_motion_store_find(NULL, 11) == -1 && rmgui_motion_store_claim(NULL, 1, 0, style) == -1 &&
               rmgui_motion_store_claim(&s, 55, 0, NULL) == -1,
           "NULL store or style claims nothing", "");
}

/* ------------------------------------------------------------ eviction */

/*
 * A full store's claim frees the resting slot painted least recently, lowest
 * index among equals, and never a moving or held one. After one sweep,
 * slots are marked painted in the order 2, 0, 3 across three more sweeps
 * (1 never), slot 3 staying held: claims evict 1, then 2, then 0, then
 * (three fresh claims tied) 0 again, and slot 3 survives. Catches
 * newest-first or index-only order, and an eviction that ignores rest.
 */
static void check_eviction_order(const rmgui_style_motion_resolved_t *style)
{
    static const uint64_t IDS[] = {101, 102, 103, 104};
    rmgui_motion_slot_t slots[4];
    rmgui_motion_store_t s;
    int i;
    rmgui_motion_store_init(&s, slots, 4);
    for (i = 0; i < 4; ++i)
        (void)hold(&s, IDS[i], RMGUI_ELEMENT_MOTION_HOVER, style);
    (void)rmgui_motion_store_sweep(&s);
    rmgui_motion_store_mark_painted(&s, 2);
    (void)rmgui_motion_store_sweep(&s);
    rmgui_motion_store_mark_painted(&s, 0);
    (void)rmgui_motion_store_sweep(&s);
    rmgui_motion_store_mark_painted(&s, 3);
    (void)rmgui_motion_store_sweep(&s);
    for (i = 0; i < 3; ++i)
        (void)rmgui_motion_store_set_levels(&s, i, 0);
    run(&s, style, 3000);
    expect(rmgui_motion_store_claim(&s, 201, 0, style) == 1 &&
               rmgui_motion_store_find(&s, IDS[1]) == -1,
           "the never-painted resting slot goes first", "");
    expect(rmgui_motion_store_claim(&s, 202, 0, style) == 2 &&
               rmgui_motion_store_find(&s, IDS[2]) == -1,
           "then the resting slot painted longest ago", "");
    expect(rmgui_motion_store_claim(&s, 203, 0, style) == 0 &&
               rmgui_motion_store_find(&s, IDS[0]) == -1 &&
               rmgui_motion_store_find(&s, IDS[3]) == 3,
           "then the next oldest; a held slot is never evicted", "");
    expect(rmgui_motion_store_claim(&s, 204, 0, style) == 0 &&
               rmgui_motion_store_find(&s, 203) == -1 && rmgui_motion_store_find(&s, 201) == 1,
           "among equally old resting slots, the lowest index goes", "");
}

/* ------------------------------------------------------------ refusal */

/*
 * With every slot live and none at rest (held, or released but still
 * springing back), a claim returns -1 and changes nothing: every id keeps
 * its slot and the generation stands. Catches an eviction of a moving slot
 * or a claim that overwrites past the capacity.
 */
static void check_refusal_when_full(const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_slot_t slots[3];
    rmgui_motion_store_t s;
    uint32_t generation;
    rmgui_motion_store_init(&s, slots, 3);
    (void)hold(&s, 1, RMGUI_ELEMENT_MOTION_PRESSED, style);
    (void)hold(&s, 2, RMGUI_ELEMENT_MOTION_HOVER, style);
    (void)hold(&s, 3, RMGUI_ELEMENT_MOTION_HOVER, style);
    run(&s, style, 3000);
    (void)rmgui_motion_store_set_levels(&s, 2, 0);
    run(&s, style, FRAME_MS);
    generation = rmgui_motion_store_generation(&s);
    expect(!rmgui_element_motion_is_at_rest(rmgui_motion_store_motion(&s, 2)),
           "refusal: a released slot still springing is not at rest", "");
    expect(rmgui_motion_store_claim(&s, 4, 0, style) == -1 &&
               rmgui_motion_store_find(&s, 1) == 0 && rmgui_motion_store_find(&s, 2) == 1 &&
               rmgui_motion_store_find(&s, 3) == 2 && rmgui_motion_store_find(&s, 4) == -1 &&
               rmgui_motion_store_generation(&s) == generation,
           "a full store with no resting slot refuses and changes nothing", "");
    run(&s, style, 3000);
    expect(rmgui_motion_store_claim(&s, 4, 0, style) == 2,
           "once that slot rests, the claim takes it", "");
}

/* ------------------------------------------------------------ sweep */

/*
 * A sweep frees exactly the live slots at rest and unpainted since the last
 * sweep, and clears the marks: a held unpainted slot stays, a resting
 * painted slot stays one sweep and goes the next, a resting unpainted slot
 * goes now; the sweep counts what it freed. Catches a sweep that ignores
 * rest, ignores marks, or never clears them.
 */
static void check_sweep(const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_slot_t slots[4];
    rmgui_motion_store_t s;
    int held, painted;
    rmgui_motion_store_init(&s, slots, 4);
    held = hold(&s, 7, RMGUI_ELEMENT_MOTION_HOVER, style);
    painted = rmgui_motion_store_claim(&s, 8, 0, style);
    (void)rmgui_motion_store_claim(&s, 9, 0, style);
    rmgui_motion_store_mark_painted(&s, painted);
    expect(rmgui_motion_store_sweep(&s) == 1 && rmgui_motion_store_find(&s, 9) == -1 &&
               rmgui_motion_store_find(&s, 8) == painted && rmgui_motion_store_find(&s, 7) == held,
           "the first sweep frees only the resting unpainted slot", "");
    expect(rmgui_motion_store_sweep(&s) == 1 && rmgui_motion_store_find(&s, 8) == -1 &&
               rmgui_motion_store_find(&s, 7) == held,
           "the next sweep frees the slot no longer painted; held stays", "");
    run(&s, style, 200);
    (void)rmgui_motion_store_set_levels(&s, held, 0);
    run(&s, style, FRAME_MS);
    expect(rmgui_motion_store_sweep(&s) == 0 && rmgui_motion_store_find(&s, 7) == held,
           "a released slot still moving survives the sweep", "");
    run(&s, style, 3000);
    expect(rmgui_motion_store_sweep(&s) == 1 && rmgui_motion_store_find(&s, 7) == -1,
           "once at rest and unpainted it goes", "");
    expect(rmgui_motion_store_sweep(NULL) == 0, "a NULL sweep frees nothing", "");
}

/* ------------------------------------------------------------ generation */

/* Visuals of every id in IDS, in order. */
#define GEN_IDS 3
static const uint64_t GEN_ID[GEN_IDS] = {31, 32, 33};

static void visuals_all(const rmgui_motion_store_t *s, const rmgui_style_motion_resolved_t *style,
                        visual_t *out)
{
    int i;
    for (i = 0; i < GEN_IDS; ++i)
        out[i] = visual_of(s, GEN_ID[i], style);
}

static int visuals_all_equal(const visual_t *a, const visual_t *b)
{
    int i;
    for (i = 0; i < GEN_IDS; ++i) {
        if (!visuals_equal(&a[i], &b[i]))
            return 0;
    }
    return 1;
}

/*
 * Across a fixed script (claims, levels, a refusal, frames of steps, marks,
 * sweeps, a release mid-motion), every operation that changes some id's
 * visual changes the generation; and the operations that change no motion
 * state (a find, a claim, a repeated set_levels, a mark, a sweep, a step at
 * rest, a release at rest, a refusal the style cannot start) leave it
 * equal. Catches a generation bumped only by steps, one bumped on every
 * call, or one that misses a release of a moving slot.
 */
static void check_generation(const rmgui_style_motion_resolved_t *style)
{
    rmgui_style_motion_resolved_t still = *style;
    rmgui_motion_slot_t slots[GEN_IDS];
    rmgui_motion_store_t s;
    visual_t before[GEN_IDS], after[GEN_IDS];
    uint32_t g;
    int tracked = 1, op;
    int a, b;

    rmgui_motion_store_init(&s, slots, GEN_IDS);
    expect(rmgui_motion_store_generation(&s) == 0, "a fresh store's generation is 0", "");
    for (op = 0; op < 120; ++op) {
        visuals_all(&s, style, before);
        g = rmgui_motion_store_generation(&s);
        switch (op) {
        case 0: a = rmgui_motion_store_claim(&s, GEN_ID[0], 0, style); (void)a; break;
        case 1: (void)rmgui_motion_store_set_levels(&s, 0, RMGUI_ELEMENT_MOTION_HOVER); break;
        case 10: b = rmgui_motion_store_claim(&s, GEN_ID[1], 0, style);
                 (void)rmgui_motion_store_refuse(&s, b, style, 0x1234u); break;
        case 20: (void)rmgui_motion_store_set_levels(&s, 0, LEVELS_ALL); break;
        case 40: rmgui_motion_store_release(&s, 0); break;
        case 41: (void)hold(&s, GEN_ID[2], RMGUI_ELEMENT_MOTION_PRESSED, style); break;
        case 60: (void)rmgui_motion_store_set_levels(&s, rmgui_motion_store_find(&s, GEN_ID[2]), 0);
                 break;
        default:
            if (op % 3 == 0) {
                rmgui_motion_store_mark_painted(&s, op % GEN_IDS);
                (void)rmgui_motion_store_sweep(&s);
            }
            (void)rmgui_motion_store_step(&s, style, 1, FRAME_MS);
            break;
        }
        visuals_all(&s, style, after);
        if (!visuals_all_equal(before, after) && rmgui_motion_store_generation(&s) == g)
            tracked = 0;
    }
    expect(tracked, "every visual change moves the generation", "");

    /* Everything now rests; none of these changes a motion state. */
    run(&s, style, 3000);
    (void)rmgui_motion_store_sweep(&s);
    a = rmgui_motion_store_claim(&s, GEN_ID[0], 0, style);
    g = rmgui_motion_store_generation(&s);
    still.refusal_shake_amplitude_px = 0;
    (void)rmgui_motion_store_find(&s, GEN_ID[0]);
    (void)rmgui_motion_store_claim(&s, GEN_ID[0], 0, style);
    (void)rmgui_motion_store_set_levels(&s, a, 0);
    (void)rmgui_motion_store_refuse(&s, a, &still, 9u);
    rmgui_motion_store_mark_painted(&s, a);
    (void)rmgui_motion_store_sweep(&s);
    (void)rmgui_motion_store_step(&s, style, 1, FRAME_MS);
    rmgui_motion_store_release(&s, rmgui_motion_store_claim(&s, GEN_ID[1], 0, style));
    expect(rmgui_motion_store_generation(&s) == g,
           "operations that change no motion state keep the generation", "");
    expect(rmgui_motion_store_set_levels(&s, a, RMGUI_ELEMENT_MOTION_HOVER) == 1 &&
               rmgui_motion_store_generation(&s) != g,
           "a level change moves it", "");
    g = rmgui_motion_store_generation(&s);
    (void)rmgui_motion_store_step(&s, style, 1, FRAME_MS);
    expect(rmgui_motion_store_generation(&s) != g, "a step that advances moves it", "");
    g = rmgui_motion_store_generation(&s);
    rmgui_motion_store_release(&s, a);
    expect(rmgui_motion_store_generation(&s) != g, "releasing a moving slot moves it", "");
}

/* ------------------------------------------------------------ splits */

/*
 * Two stores given the same claims, levels and refusal, one stepped by T ms
 * in one call and one by 64 deterministic random partitions of T (parts
 * 1..97 ms), hold equal motion in every slot, while moving and after the
 * levels are released; a slot whose style key has no style is left as it
 * was. Catches a store that caps or rounds each call's dt, steps a slot
 * twice or skips one.
 */
static void check_split_invariance(const rmgui_style_motion_resolved_t *styles)
{
    static const uint16_t TOTALS[] = {1, 50, 333, 1200, 4000};
    rmgui_motion_rng_t rng;
    char detail[64];
    rmgui_motion_rng_seed(&rng, 0x5117u);
    for (int phase = 0; phase < 2; ++phase) {
        for (size_t t = 0; t < sizeof TOTALS / sizeof TOTALS[0]; ++t) {
            rmgui_motion_slot_t start_slots[3], whole_slots[3], part_slots[3];
            rmgui_motion_store_t start, whole, parts;
            int ok = 1;
            rmgui_motion_store_init(&start, start_slots, 3);
            (void)rmgui_motion_store_claim(&start, 1, 0, &styles[0]);
            (void)rmgui_motion_store_claim(&start, 2, 1, &styles[1]);
            (void)rmgui_motion_store_claim(&start, 3, 7, &styles[0]);
            (void)rmgui_motion_store_set_levels(&start, 0, LEVELS_ALL);
            (void)rmgui_motion_store_set_levels(&start, 1, RMGUI_ELEMENT_MOTION_HOVER);
            (void)rmgui_motion_store_set_levels(&start, 2, RMGUI_ELEMENT_MOTION_HOVER);
            (void)rmgui_motion_store_refuse(&start, 1, &styles[1], 0xABCDu);
            if (phase == 1) {
                (void)rmgui_motion_store_step(&start, styles, 2, 180);
                (void)rmgui_motion_store_set_levels(&start, 0, 0);
                (void)rmgui_motion_store_set_levels(&start, 1, 0);
            }
            whole = start;
            memcpy(whole_slots, start_slots, sizeof whole_slots);
            whole.slots = whole_slots;
            (void)rmgui_motion_store_step(&whole, styles, 2, TOTALS[t]);
            for (int split = 0; split < 64; ++split) {
                unsigned left = TOTALS[t];
                parts = start;
                memcpy(part_slots, start_slots, sizeof part_slots);
                parts.slots = part_slots;
                while (left > 0) {
                    unsigned dt = 1 + rmgui_motion_rng_next(&rng) % 97u;
                    if (dt > left)
                        dt = left;
                    (void)rmgui_motion_store_step(&parts, styles, 2, (uint16_t)dt);
                    left -= dt;
                }
                for (int i = 0; i < 3; ++i) {
                    if (!states_equal(rmgui_motion_store_motion(&whole, i),
                                      rmgui_motion_store_motion(&parts, i)))
                        ok = 0;
                }
            }
            if (!states_equal(rmgui_motion_store_motion(&whole, 2),
                              rmgui_motion_store_motion(&start, 2)))
                ok = 0;
            snprintf(detail, sizeof detail, "phase %d, total %u ms", phase, (unsigned)TOTALS[t]);
            expect(ok, "random dt partitions of a store equal one step", detail);
        }
    }
}

/* ------------------------------------------------------------ is_moving */

/*
 * is_moving is 1 exactly while some live slot's motion moves: 0 for an
 * empty store and a store at rest, 1 from a level change until it settles.
 * Catches a query that reads only the first slot or ignores the live set.
 */
static void check_is_moving(const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_slot_t slots[3];
    rmgui_motion_store_t s;
    rmgui_motion_store_init(&s, slots, 3);
    (void)rmgui_motion_store_claim(&s, 1, 0, style);
    expect(!rmgui_motion_store_is_moving(&s) && !rmgui_motion_store_is_moving(NULL),
           "a resting store does not move", "");
    (void)hold(&s, 2, RMGUI_ELEMENT_MOTION_HOVER, style);
    expect(rmgui_motion_store_is_moving(&s), "a level change on the second slot moves", "");
    run(&s, style, 3000);
    expect(!rmgui_motion_store_is_moving(&s), "a settled held level no longer moves", "");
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

/* A fixed immediate-mode session over a 4-slot store of 6 ids: each frame
 * claims and marks the painted ids, holds scripted levels, refuses once,
 * steps and sweeps; every index, count, generation, is_moving and slot
 * visual is hashed. */
static int print_digest(void)
{
    rmgui_style_motion_resolved_t style;
    rmgui_motion_slot_t slots[4];
    rmgui_motion_store_t s;
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, &style) != 0) {
        printf("FAIL the digest scene's style did not resolve\n");
        return 1;
    }
    fnv = 2166136261u;
    rmgui_motion_store_init(&s, slots, 4);
    for (int frame = 0; frame < 240; ++frame) {
        for (uint64_t id = 1; id <= 6; ++id) {
            int index;
            if ((frame / 20 + (int)id) % 3 == 0)
                continue;
            index = rmgui_motion_store_claim(&s, id, 0, &style);
            hash_bytes((uint64_t)(index + 1), 1);
            hash_bytes((uint64_t)rmgui_motion_store_set_levels(
                           &s, index, (frame / 30 + (unsigned)id) % 5 == 0 ? LEVELS_ALL : 0u),
                       1);
            if (frame == 77 && id == 2)
                hash_bytes((uint64_t)rmgui_motion_store_refuse(&s, index, &style, 0xC0FFEEu), 1);
            rmgui_motion_store_mark_painted(&s, index);
        }
        hash_bytes((uint64_t)rmgui_motion_store_step(&s, &style, 1, (uint16_t)(7 + frame % 13)),
                   1);
        hash_bytes((uint64_t)rmgui_motion_store_sweep(&s), 1);
        hash_bytes(rmgui_motion_store_generation(&s), 4);
        hash_bytes((uint64_t)rmgui_motion_store_is_moving(&s), 1);
        for (uint64_t id = 1; id <= 6; ++id) {
            visual_t v = visual_of(&s, id, &style);
            hash_bytes(v.flags, 1);
            hash_bytes((uint32_t)v.t.offset_x_q16, 4);
            hash_bytes((uint32_t)v.t.scale_x_q16, 4);
            hash_bytes(v.shadow.color.a, 1);
        }
    }
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    rmgui_style_motion_resolved_t styles[2];
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-motion_store [--digest]\n");
        return 2;
    }
    if (builtin_motion(RMGUI_STYLE_CLASS_BUTTON, &styles[0]) != 0 ||
        builtin_motion(RMGUI_STYLE_CLASS_TAB, &styles[1]) != 0) {
        printf("FAIL builtin BUTTON and TAB resolve\n");
        return 1;
    }
    check_claim_find(&styles[0]);
    check_eviction_order(&styles[0]);
    check_refusal_when_full(&styles[0]);
    check_sweep(&styles[0]);
    check_generation(&styles[0]);
    check_split_invariance(styles);
    check_is_moving(&styles[0]);
    if (failures != 0)
        return 1;
    printf("motion_store: claim and find, eviction order, refusal when full, sweep, "
           "generation, split invariance and is_moving PASS\n");
    return 0;
}
