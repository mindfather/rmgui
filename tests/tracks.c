#include "rmgui/tracks.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#define ONE RMGUI_MOTION_ONE
static uint32_t digest = 2166136261u;
static void hash(int32_t n)
{
    for (unsigned i = 0; i < 4; ++i) {
        digest = (digest ^ ((uint32_t)n >> (i * 8) & 255)) * 16777619u;
    }
}
static rmgui_track_spec_t tween(uint32_t channel)
{
    rmgui_track_spec_t s = {0};
    s.channel = channel;
    s.duration_ms = 100;
    s.to_q16 = ONE;
    s.hold = 1;
    return s;
}
static void curves(void)
{
    rmgui_track_t slots[8];
    rmgui_track_event_t events[8];
    rmgui_tracks_t t;
    size_t id;
    assert(rmgui_tracks_init(&t, slots, 8, events, 8) == 0);
    for (int ease = 0; ease <= RMGUI_MOTION_EASE_OUT_BACK; ++ease) {
        rmgui_track_spec_t s = tween(0);
        s.ease = (rmgui_motion_ease_t)ease;
        assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, &id) == 0);
        for (uint32_t ms = 0; ms <= 100; ++ms) {
            assert(rmgui_tracks_seek(&t, id, ms) == 0);
            assert(slots[id].value_q16 == rmgui_motion_ease(s.ease, ms, 100));
            hash(slots[id].value_q16);
        }
        assert(rmgui_tracks_clear(&t, id) == 0);
    }
    const rmgui_track_key_t keys[] = {{0, 0, 0}, {40, ONE, RMGUI_MOTION_EASE_IN_QUAD},
                                      {100, -ONE, RMGUI_MOTION_EASE_OUT_QUAD}};
    rmgui_track_spec_t s = tween(0);
    s.kind = RMGUI_TRACK_KEYFRAMES;
    s.keys = keys;
    s.key_count = 3;
    s.repeat = 1;
    s.yoyo = 1;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, &id) == 0);
    assert(rmgui_tracks_seek(&t, id, 20) == 0 && slots[id].value_q16 == ONE / 4);
    assert(rmgui_tracks_seek(&t, id, 40) == 0 && slots[id].value_q16 == ONE);
    assert(rmgui_tracks_seek(&t, id, 160) == 0 && slots[id].value_q16 == ONE);
    for (uint32_t ms = 0; ms <= 200; ++ms) {
        assert(rmgui_tracks_seek(&t, id, ms) == 0);
        hash(slots[id].value_q16);
    }
    s.key_count = 1;
    rmgui_tracks_t before = t;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == -1);
    assert(memcmp(&before, &t, sizeof t) == 0);
}
static void timing(void)
{
    rmgui_track_t slots[4], saved[4];
    rmgui_track_event_t events[4];
    rmgui_tracks_t t;
    size_t ids[2];
    rmgui_track_spec_t specs[2] = {tween(0), tween(1)};
    specs[0].delay_ms = 20;
    specs[1].delay_ms = 30;
    specs[1].event_id = 42;
    assert(rmgui_tracks_init(&t, slots, 4, events, 4) == 0);
    assert(rmgui_tracks_play(&t, specs, 2, RMGUI_TRACK_SEQUENCE, ids) == 0);
    assert(slots[ids[1]].spec.delay_ms == 150);
    assert(rmgui_tracks_step(&t, 100) == 0);
    assert(rmgui_tracks_value(&t, 0, 0) == 52428);
    assert(rmgui_tracks_value(&t, 1, -1) == -1);
    t.paused = 1;
    assert(rmgui_tracks_step(&t, 200) == 0 && slots[0].age_ms == 100);
    t.paused = 0;
    t.time_scale_q16 = ONE / 2;
    assert(rmgui_tracks_step(&t, 1) == 0 && slots[0].age_ms == 100);
    assert(rmgui_tracks_step(&t, 1) == 0 && slots[0].age_ms == 101);
    t.time_scale_q16 = ONE;
    slots[1].paused = 1;
    assert(rmgui_tracks_step(&t, 20) == 0 && t.event_count == 1 && slots[1].age_ms == 101);
    slots[1].paused = 0;
    assert(rmgui_tracks_step(&t, 149) == 0 && t.event_count == 2 && events[1].event_id == 42);
    assert(rmgui_tracks_clear(&t, ids[0]) == 0);
    assert(rmgui_tracks_clear(&t, ids[1]) == 0);
    t.event_count = 4;
    assert(rmgui_tracks_play(&t, specs, 2, RMGUI_TRACK_PARALLEL, ids) == 0);
    memcpy(saved, slots, sizeof slots);
    assert(rmgui_tracks_step(&t, 200) == -1);
    assert(memcmp(saved, slots, sizeof slots) == 0);
    t.event_count = 0;
    assert(rmgui_tracks_step(&t, 200) == 0 && t.event_count == 2);
    assert(rmgui_tracks_play(&t, specs, 2, RMGUI_TRACK_PARALLEL, NULL) == 0);
    memcpy(saved, slots, sizeof slots);
    ids[0] = 999;
    assert(rmgui_tracks_play(&t, specs, 1, RMGUI_TRACK_PARALLEL, ids) == -1 && ids[0] == 999);
    assert(memcmp(saved, slots, sizeof slots) == 0);
    for (size_t i = 0; i < 7; ++i) {
        uint32_t delay = UINT32_MAX;
        assert(rmgui_tracks_stagger(i, 7, 20, RMGUI_TRACK_FROM_FIRST, &delay) == 0 && delay == i * 20);
        assert(rmgui_tracks_stagger(i, 7, 20, RMGUI_TRACK_FROM_LAST, &delay) == 0 && delay == (6 - i) * 20);
        assert(rmgui_tracks_stagger(i, 7, 20, RMGUI_TRACK_FROM_CENTRE, &delay) == 0);
        assert(delay == (i < 3 ? 3 - i : i - 3) * 20);
        hash((int32_t)delay);
    }
    uint32_t unchanged = 99;
    assert(rmgui_tracks_stagger(2, 3, UINT32_MAX, RMGUI_TRACK_FROM_FIRST, &unchanged) == -1 && unchanged == 99);
}
static void springs_and_retarget(void)
{
    rmgui_track_t slots[2];
    rmgui_track_event_t events[2];
    rmgui_tracks_t t;
    rmgui_track_spec_t s = tween(0);
    size_t id;
    assert(rmgui_tracks_init(&t, slots, 2, events, 2) == 0);
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, &id) == 0);
    assert(rmgui_tracks_step(&t, 40) == 0);
    int32_t position = slots[id].value_q16, velocity = slots[id].velocity_q16;
    assert(rmgui_tracks_retarget(&t, id, -ONE, 2000) == 0);
    assert(slots[id].value_q16 == position && slots[id].velocity_q16 == velocity);
    assert(slots[id].spring.velocity == (int64_t)velocity * 1024 / 1000);
    rmgui_motion_spring_t reference = slots[id].spring;
    for (int i = 0; i < 1000; ++i) {
        assert(rmgui_tracks_step(&t, 1) == 0);
        (void)rmgui_motion_spring_step(&reference, 1);
        assert(slots[id].value_q16 == reference.value_q16);
        hash(slots[id].value_q16);
    }
    assert(rmgui_tracks_seek(&t, id, 1000) == 0 && slots[id].value_q16 == reference.value_q16);
    position = slots[id].value_q16;
    velocity = slots[id].velocity_q16;
    assert(rmgui_tracks_retarget(&t, id, ONE, 2000) == 0);
    assert(slots[id].value_q16 == position && slots[id].velocity_q16 == velocity);
    assert(rmgui_tracks_step(&t, 37) == 0);
    int64_t exact_position = slots[id].spring.position;
    int64_t exact_velocity = slots[id].spring.velocity;
    assert(rmgui_tracks_retarget(&t, id, -2 * ONE, 2000) == 0);
    assert(slots[id].spring.position == exact_position && slots[id].spring.velocity == exact_velocity);
    assert(rmgui_tracks_step(&t, 73) == 0);
    exact_position = slots[id].spring.position;
    exact_velocity = slots[id].spring.velocity;
    assert(rmgui_tracks_seek(&t, id, 73) == 0);
    assert(slots[id].spring.position == exact_position && slots[id].spring.velocity == exact_velocity);
}
static void helpers_and_mix(void)
{
    rmgui_track_t slots[32];
    rmgui_track_event_t events[32];
    rmgui_tracks_t t;
    rmgui_track_spec_t specs[10];
    size_t ids[10];
    assert(rmgui_tracks_init(&t, slots, 32, events, 32) == 0);
    for (int i = 0; i < 10; ++i) {
        assert(rmgui_tracks_feel(&specs[i], (rmgui_track_feel_t)i,
                                 RMGUI_TRACK_USER + (uint32_t)i, ONE, 3 * ONE, 1000) == 0);
    }
    rmgui_track_binding_t binding = {RMGUI_TRACK_IMPACT, specs, 10, RMGUI_TRACK_PARALLEL};
    assert(rmgui_tracks_trigger(&t, &binding, 1, RMGUI_TRACK_REWARD) == -1);
    assert(rmgui_tracks_trigger(&t, &binding, 1, RMGUI_TRACK_IMPACT) == 0);
    for (int ms = 0; ms < 1500; ++ms) {
        assert(rmgui_tracks_step(&t, 1) == 0);
        for (uint32_t channel = RMGUI_TRACK_USER; channel < RMGUI_TRACK_USER + 10; ++channel)
            hash(rmgui_tracks_value(&t, channel, 0));
    }
    assert(t.event_count == 10);
    rmgui_track_spec_t s = tween(0);
    s.from_q16 = s.to_q16 = 2 * ONE;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, ids) == 0);
    s.blend = RMGUI_TRACK_ADD;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, ids + 1) == 0);
    s.blend = RMGUI_TRACK_MULTIPLY;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, ids + 2) == 0);
    assert(rmgui_tracks_value(&t, 0, 0) == 8 * ONE);
    assert(rmgui_tracks_clear(&t, ids[0]) == 0);
    s.blend = RMGUI_TRACK_OVERRIDE;
    s.from_q16 = s.to_q16 = 3 * ONE;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    assert(rmgui_tracks_value(&t, 0, 0) == 3 * ONE);
    int32_t roll;
    assert(rmgui_tracks_number(-ONE / 4, &roll) == -1 && roll == 3 * ONE / 4);
    assert(rmgui_tracks_number(INT32_MAX, NULL) == 32767);
    hash(roll);
}
static void edges_and_layer(void)
{
    rmgui_track_t slots[32], other_slots[32];
    rmgui_track_event_t events[32], other_events[32];
    rmgui_tracks_t t, other;
    rmgui_track_spec_t s = tween(0);
    assert(rmgui_tracks_init(&t, slots, 32, events, 32) == 0);
    assert(rmgui_tracks_init(&other, other_slots, 32, other_events, 32) == 0);
    rmgui_tracks_t saved = t;
    assert(rmgui_tracks_init(&t, NULL, 1, events, 32) == -1 && memcmp(&t, &saved, sizeof t) == 0);
    assert(rmgui_tracks_init(&t, slots, SIZE_MAX, events, 32) == -1 && memcmp(&t, &saved, sizeof t) == 0);
    assert(rmgui_tracks_play(NULL, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == -1);
    assert(rmgui_tracks_step(NULL, 1) == -1);
    assert(rmgui_tracks_value(NULL, 0, 123) == 123);
    assert(rmgui_tracks_seek(&t, 32, 0) == -1);
    assert(rmgui_tracks_retarget(&t, 0, ONE, 0) == -1);
    s.repeat = UINT32_MAX;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_SEQUENCE, NULL) == -1);
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    assert(rmgui_tracks_step(&t, 200) == 0 && t.event_count == 0);
    assert(rmgui_tracks_clear(&t, 0) == 0);
    s = tween(0);
    s.kind = RMGUI_TRACK_SPRING;
    s.stiffness = 180;
    s.damping = 20;
    s.duration_ms = 2000;
    s.repeat = 1;
    s.yoyo = 1;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    assert(rmgui_tracks_play(&other, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    t.time_scale_q16 = other.time_scale_q16 = ONE / 3;
    assert(rmgui_tracks_step(&t, 5500) == 0);
    for (int i = 0; i < 5500; ++i) assert(rmgui_tracks_step(&other, 1) == 0);
    assert(slots[0].value_q16 == other_slots[0].value_q16 &&
           slots[0].spring.velocity == other_slots[0].spring.velocity &&
           slots[0].age_ms == other_slots[0].age_ms);
    assert(rmgui_tracks_seek(&t, 0, 2400) == 0);
    assert(rmgui_tracks_seek(&other, 0, 2400) == 0);
    assert(rmgui_tracks_step(&t, 1500) == 0);
    for (int i = 0; i < 1500; ++i) assert(rmgui_tracks_step(&other, 1) == 0);
    assert(slots[0].value_q16 == other_slots[0].value_q16);
    assert(rmgui_tracks_clear(&t, 0) == 0);
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_layer_shadow_t shadow = {3, -5, {7, 7, 7, 7}, 4, {128, 45, 200, 90}, RMGUI_DRAW_MODE_OVER};
    rmgui_layer_shadow_t glow = shadow;
    rmgui_color_t tint = {123, 45, 67, 89};
    assert(rmgui_tracks_layer(&t, &transform, &shadow, &glow, &tint) == 0);
    assert(transform.scale_x_q16 == ONE && transform.opacity == 255);
    assert(shadow.color.r == 128 && shadow.color.g == 45 && tint.r == 123 && tint.a == 89);
    rmgui_track_spec_t specs[RMGUI_TRACK_RADIUS_BOTTOM_LEFT + 1];
    for (uint32_t channel = 0; channel <= RMGUI_TRACK_RADIUS_BOTTOM_LEFT; ++channel) {
        specs[channel] = tween(channel);
        specs[channel].from_q16 = specs[channel].to_q16 = channel < 5 ? -ONE : ONE / 2;
    }
    assert(rmgui_tracks_play(&t, specs, RMGUI_TRACK_RADIUS_BOTTOM_LEFT + 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    assert(rmgui_tracks_layer(&t, &transform, &shadow, &glow, &tint) == 0);
    assert(transform.scale_x_q16 == 1 && transform.scale_y_q16 == 1 && transform.offset_x_q16 == -ONE);
    assert(transform.opacity == 128 && tint.r == 128 && shadow.color.a == 128 && glow.color.a == 128);
    assert(shadow.radii.top_left == 0 && shadow.radii.top_right == 0 &&
           shadow.radii.bottom_right == 0 && shadow.radii.bottom_left == 0);
    assert(glow.radii.top_left == 0 && glow.radii.top_right == 0 &&
           glow.radii.bottom_right == 0 && glow.radii.bottom_left == 0);
    hash(transform.opacity);
    hash(shadow.color.a);
    assert(rmgui_tracks_clear(&t, 0) == 0);
    static const rmgui_particle_emitter_t emitter = {0};
    s = tween(0);
    s.hold = 0;
    s.burst = &emitter;
    s.burst_count = 33;
    assert(rmgui_tracks_play(&t, &s, 1, RMGUI_TRACK_PARALLEL, NULL) == 0);
    t.time_scale_q16 = ONE;
    assert(rmgui_tracks_step(&t, 100) == 0 && !slots[0].occupied);
    assert(events[0].burst == &emitter && events[0].burst_count == 33);
}
static void corner_channels(void)
{
    rmgui_track_t slots[4];
    rmgui_track_event_t events[4];
    rmgui_tracks_t t;
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_layer_shadow_t shadow = {0, 0, {7, 8, 9, 10}, 0, {0, 0, 0, 100}, RMGUI_DRAW_MODE_OVER};
    rmgui_layer_shadow_t glow = {0, 0, {1, 2, 3, 4}, 0, {0, 0, 0, 100}, RMGUI_DRAW_MODE_ADD};
    rmgui_color_t tint = {255, 255, 255, 255};
    const uint32_t channels[] = {
        RMGUI_TRACK_RADIUS_TOP_LEFT, RMGUI_TRACK_RADIUS_TOP_RIGHT,
        RMGUI_TRACK_RADIUS_BOTTOM_RIGHT, RMGUI_TRACK_RADIUS_BOTTOM_LEFT
    };
    const int32_t values[] = {2 * ONE, -9 * ONE, 4 * ONE + ONE / 2, 6 * ONE};
    rmgui_track_spec_t specs[4];
    assert(rmgui_tracks_init(&t, slots, 4, events, 4) == 0);
    assert(rmgui_tracks_layer(&t, &transform, &shadow, &glow, &tint) == 0);
    assert(shadow.radii.top_left == 7 && shadow.radii.top_right == 8 &&
           shadow.radii.bottom_right == 9 && shadow.radii.bottom_left == 10);
    assert(glow.radii.top_left == 1 && glow.radii.top_right == 2 &&
           glow.radii.bottom_right == 3 && glow.radii.bottom_left == 4);
    for (size_t i = 0; i < 4; ++i) {
        specs[i] = tween(channels[i]);
        specs[i].blend = RMGUI_TRACK_ADD;
        specs[i].from_q16 = specs[i].to_q16 = values[i];
    }
    assert(rmgui_tracks_play(&t, specs, 4, RMGUI_TRACK_PARALLEL, NULL) == 0);
    assert(rmgui_tracks_layer(&t, &transform, &shadow, &glow, &tint) == 0);
    assert(shadow.radii.top_left == 9 && shadow.radii.top_right == 0 &&
           shadow.radii.bottom_right == 13 && shadow.radii.bottom_left == 16);
    assert(glow.radii.top_left == 3 && glow.radii.top_right == 0 &&
           glow.radii.bottom_right == 7 && glow.radii.bottom_left == 10);
}
int main(int argc, char **argv)
{
    curves();
    timing();
    springs_and_retarget();
    helpers_and_mix();
    edges_and_layer();
    corner_channels();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        printf("digest=%08x\n", digest);
    else
        puts("tracks: PASS");
    return 0;
}
