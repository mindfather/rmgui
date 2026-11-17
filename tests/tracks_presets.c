#include "rmgui/tracks.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#define ONE RMGUI_MOTION_ONE
static uint32_t digest = 2166136261u;
static void hash(int32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        digest = (digest ^ ((uint32_t)value >> (8 * i) & 255u)) * 16777619u;
}
static int32_t sat(int64_t n)
{
    return n > INT32_MAX ? INT32_MAX : n < INT32_MIN ? INT32_MIN : (int32_t)n;
}
/* Independent reference for the pre-data recipe builder. */
static rmgui_track_spec_t reference(rmgui_track_feel_t feel, int32_t from, int32_t to, uint32_t duration)
{
    rmgui_track_spec_t s = {0};
    s.channel = RMGUI_TRACK_USER;
    s.duration_ms = duration;
    s.from_q16 = from;
    s.to_q16 = to;
    s.ease = RMGUI_MOTION_EASE_OUT_QUAD;
    s.hold = 1;
    if (feel == RMGUI_TRACK_FEEL_SHAKE) {
        s.kind = RMGUI_TRACK_SHAKE; s.blend = RMGUI_TRACK_ADD; s.seed = 1;
    } else if (feel == RMGUI_TRACK_FEEL_PUNCH) {
        s.kind = RMGUI_TRACK_SPRING; s.stiffness = 240; s.damping = 14;
        s.velocity_q16 = sat(((int64_t)to - from) * 12); s.to_q16 = from;
    } else if (feel == RMGUI_TRACK_FEEL_FLASH || feel == RMGUI_TRACK_FEEL_FLOAT_POP) {
        s.duration_ms = duration / 2; s.repeat = 1; s.yoyo = 1;
    } else if (feel == RMGUI_TRACK_FEEL_COOLDOWN || feel == RMGUI_TRACK_FEEL_COMBO) {
        s.ease = RMGUI_MOTION_EASE_LINEAR;
    } else if (feel == RMGUI_TRACK_FEEL_LAG) {
        s.delay_ms = duration / 4;
    } else if (feel == RMGUI_TRACK_FEEL_FLOAT_FADE) {
        s.ease = RMGUI_MOTION_EASE_IN_QUAD;
    }
    return s;
}
static void differential(void)
{
    static const uint32_t durations[] = {2,3,41,127,1000};
    static const int32_t endpoints[][2] = {{-2*ONE,3*ONE},{0,ONE},{2*ONE,-ONE}};
    assert(!rmgui_tracks_feel_recipe((rmgui_track_feel_t)-1));
    assert(!rmgui_tracks_feel_recipe((rmgui_track_feel_t)10));
    for (int kind = 0; kind <= RMGUI_TRACK_FEEL_COMBO; ++kind) {
        const rmgui_track_feel_recipe_t *recipe = rmgui_tracks_feel_recipe((rmgui_track_feel_t)kind);
        assert(recipe && recipe->duration_divisor);
        for (size_t d = 0; d < sizeof durations / sizeof durations[0]; ++d)
            for (size_t e = 0; e < sizeof endpoints / sizeof endpoints[0]; ++e)
            for (int interrupted = 0; interrupted < 2; ++interrupted) {
                rmgui_track_t slots[2];
                rmgui_track_event_t events[2];
                rmgui_tracks_t pools[2];
                rmgui_track_spec_t specs[2];
                specs[0] = reference((rmgui_track_feel_t)kind,endpoints[e][0],endpoints[e][1],durations[d]);
                assert(rmgui_tracks_feel(&specs[1],(rmgui_track_feel_t)kind,RMGUI_TRACK_USER,
                    endpoints[e][0],endpoints[e][1],durations[d]) == 0);
                for (size_t i = 0; i < 2; ++i) {
                    assert(rmgui_tracks_init(&pools[i],&slots[i],1,&events[i],1) == 0);
                    assert(rmgui_tracks_play(&pools[i],&specs[i],1,RMGUI_TRACK_PARALLEL,NULL) == 0);
                }
                for (uint32_t ms = 0; ms <= durations[d] * 2; ++ms) {
                    assert(slots[0].value_q16 == slots[1].value_q16);
                    assert(slots[0].velocity_q16 == slots[1].velocity_q16);
                    assert(slots[0].completed == slots[1].completed);
                    assert(slots[0].spring.position == slots[1].spring.position);
                    assert(slots[0].spring.velocity == slots[1].spring.velocity);
                    hash(slots[1].value_q16); hash(slots[1].velocity_q16);
                    if (interrupted && ms == durations[d] / 3) {
                        for (size_t i = 0; i < 2; ++i)
                            assert(rmgui_tracks_retarget(&pools[i],0,-ONE,durations[d]*2) == 0);
                    }
                    for (size_t i = 0; i < 2; ++i) {
                        pools[i].event_count = 0;
                        assert(rmgui_tracks_step(&pools[i],1) == 0);
                    }
                }
            }
    }
}
static void reduced(void)
{
    rmgui_track_t slots[4], saved[4];
    rmgui_track_event_t events[4];
    rmgui_tracks_t t;
    rmgui_track_spec_t specs[4] = {{0}};
    assert(rmgui_tracks_init(&t,slots,4,events,4) == 0);
    for (unsigned i = 0; i < 4; ++i) {
        specs[i].channel = i; specs[i].duration_ms = 100;
        specs[i].delay_ms = 500; specs[i].to_q16 = ONE; specs[i].hold = 1;
    }
    specs[0].kind = RMGUI_TRACK_SPRING; specs[0].stiffness = 240; specs[0].damping = 26;
    specs[1].repeat = UINT32_MAX;
    specs[2].yoyo = 1; specs[2].repeat = 1;
    specs[3].kind = RMGUI_TRACK_SHAKE;
    assert(rmgui_tracks_play(&t,specs,4,RMGUI_TRACK_PARALLEL,NULL) == 0);
    t.paused = 1; slots[0].paused = 1;
    t.event_count = 1;
    memcpy(saved,slots,sizeof slots);
    assert(rmgui_tracks_finish(&t) == -1);
    assert(t.event_count == 1 && memcmp(saved,slots,sizeof slots) == 0);
    t.event_count = 0;
    assert(rmgui_tracks_finish(&t) == 0 && t.event_count == 4);
    assert(rmgui_tracks_value(&t,0,0) == ONE);
    assert(rmgui_tracks_value(&t,1,0) == ONE);
    assert(rmgui_tracks_value(&t,2,ONE) == 0);
    assert(rmgui_tracks_value(&t,3,ONE) == 0);
    assert(slots[0].spring.target_q16 == ONE && slots[0].spring.velocity == 0);
    assert(rmgui_tracks_finish(&t) == 0 && t.event_count == 4);
    assert(rmgui_tracks_finish(NULL) == -1);
}
static void waves(void)
{
    rmgui_track_t slot;
    rmgui_track_event_t event;
    rmgui_tracks_t t;
    rmgui_track_spec_t s = {.channel=RMGUI_TRACK_OFFSET_X,.duration_ms=360,
        .kind=RMGUI_TRACK_WAVE,.ease=RMGUI_MOTION_EASE_OUT_QUAD,.from_q16=12,
        .hold=1,.seed=37,.wave={RMGUI_MOTION_WAVE_SINE,72}};
    assert(rmgui_tracks_init(&t,&slot,1,&event,1) == 0);
    for (int noise = 0; noise < 2; ++noise) {
        s.wave.kind = noise ? RMGUI_MOTION_WAVE_NOISE : RMGUI_MOTION_WAVE_SINE;
        s.wave.period_ms = noise ? 36 : 72;
        assert(rmgui_tracks_play(&t,&s,1,RMGUI_TRACK_PARALLEL,NULL) == 0);
        for (uint32_t ms = 0; ms <= 360; ++ms) {
            int32_t phase = noise ? (int32_t)(ms*ONE/36) : (int32_t)((ms%72)*ONE/72);
            int32_t wave = noise ? rmgui_motion_noise(37,phase) : rmgui_motion_sine(phase);
            int32_t decay = ONE-rmgui_motion_ease(RMGUI_MOTION_EASE_OUT_QUAD,ms,360);
            int32_t expected = rmgui_motion_mix(0,rmgui_motion_mix(0,12,wave),decay);
            assert(rmgui_tracks_seek(&t,0,ms) == 0 && slot.value_q16 == expected);
            hash(expected);
        }
        assert(rmgui_tracks_clear(&t,0) == 0);
    }
    s.wave.period_ms = 0;
    assert(rmgui_tracks_play(&t,&s,1,RMGUI_TRACK_PARALLEL,NULL) == -1);
}
int main(int argc, char **argv)
{
    differential(); reduced(); waves();
    if (argc == 2 && strcmp(argv[1],"--digest") == 0) printf("digest=%08x\n",digest);
    else puts("tracks_presets: PASS");
    return 0;
}
