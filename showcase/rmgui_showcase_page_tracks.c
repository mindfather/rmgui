/* Game UI state and all animation storage belong to this page. */
#include "rmgui_showcase_internal.h"
#include <rmgui/tracks.h>
#include <stdio.h>
#include <string.h>

#define TRACK_ONE RMGUI_MOTION_ONE
#define TRACK_SLOTS 64
#define TRACK_TAG 46u
#define TRACK_VIEWPORT 31
#define TRACK_TOP 30
/* User channels deliberately carry host values, not element properties. */
enum { HP = RMGUI_TRACK_USER, GHOST, SCORE, COMBO, COOLDOWN, DAMAGE_Y,
       DAMAGE_ALPHA, DAMAGE_SCALE, LEVEL, SLOT_LEVEL = RMGUI_TRACK_USER + 32 };
static const char *const controls[] = {
    "Impact / -17 HP", "Reward / +125", "Level up", "Pause / resume",
    "Scrub -250 ms", "Scrub +250 ms", "Speed 0.5 / 1 / 2",
    "Cycle radius", "Equal / mixed corners", "Shadow + glow on / off"
};
static const char *const slots_labels[] = {"EMBER", "FROST", "STORM", "VOID"};
static const char *const example_controls[] = {
    "Previous authored motion", "Next authored motion", "Example play / pause",
    "Example scrub -80 ms", "Example scrub +80 ms", "Edit custom peak", "Reduced motion / finish"
};
static const char *const feel_names[] = {
    "Shake", "Flash", "Punch", "Score ticker", "Floating rise",
    "Floating fade", "Floating pop", "Cooldown", "Ghost lag", "Combo decay"
};
static const char *const kind_names[] = {"tween", "spring", "keyframes", "shake", "wave"};
static const rmgui_track_property_t property_binding = {
    {RMGUI_TRACK_USER + 100, RMGUI_TRACK_USER + 101, RMGUI_TRACK_USER + 102, RMGUI_TRACK_USER + 103}
};
static const rmgui_style_ext_property_t example_property = {
    "radius", RMGUI_STYLE_EXT_LENGTH, 0, 64, NULL, 0
};
static const char *const telemetry_labels[] = {
    "VITALS / reactive HP", "ARC / cooldown sweep",
    "BOUNTY / score ticker", "TIMELINE / interruptible"
};
static const rmgui_color_t burst_colors[] = {{255, 215, 90, 255}, {90, 230, 220, 255}};
static const rmgui_particle_emitter_t burst = {
    120 * TRACK_ONE, 90 * TRACK_ONE, 40, 12, -16384, 12000,
    35, 110, 400, 900, 90, 2, 4, 2, 4, RMGUI_PARTICLE_SHAPE_RECT,
    2, burst_colors
};
static const rmgui_track_key_t hover_keys[] = {
    {0, TRACK_ONE, RMGUI_MOTION_EASE_LINEAR},
    {100, 72090, RMGUI_MOTION_EASE_OUT_QUAD},
    {220, 69468, RMGUI_MOTION_EASE_IN_OUT_QUAD}
};
static const named_t vocabulary[] = {
    NAMED(RMGUI_TRACK_OFFSET_X), NAMED(RMGUI_TRACK_OFFSET_Y),
    NAMED(RMGUI_TRACK_SCALE_X), NAMED(RMGUI_TRACK_SCALE_Y), NAMED(RMGUI_TRACK_ROTATION),
    NAMED(RMGUI_TRACK_OPACITY), NAMED(RMGUI_TRACK_TINT_R), NAMED(RMGUI_TRACK_TINT_G),
    NAMED(RMGUI_TRACK_TINT_B), NAMED(RMGUI_TRACK_TINT_A),
    NAMED(RMGUI_TRACK_GLOW_BLUR), NAMED(RMGUI_TRACK_GLOW_X), NAMED(RMGUI_TRACK_GLOW_Y),
    NAMED(RMGUI_TRACK_GLOW_R), NAMED(RMGUI_TRACK_GLOW_G), NAMED(RMGUI_TRACK_GLOW_B), NAMED(RMGUI_TRACK_GLOW_A),
    NAMED(RMGUI_TRACK_SHADOW_BLUR), NAMED(RMGUI_TRACK_SHADOW_X), NAMED(RMGUI_TRACK_SHADOW_Y),
    NAMED(RMGUI_TRACK_SHADOW_R), NAMED(RMGUI_TRACK_SHADOW_G), NAMED(RMGUI_TRACK_SHADOW_B), NAMED(RMGUI_TRACK_SHADOW_A),
    NAMED(RMGUI_TRACK_RADIUS_TOP_LEFT), NAMED(RMGUI_TRACK_RADIUS_TOP_RIGHT),
    NAMED(RMGUI_TRACK_RADIUS_BOTTOM_RIGHT), NAMED(RMGUI_TRACK_RADIUS_BOTTOM_LEFT),
    NAMED(RMGUI_TRACK_USER),
    NAMED(RMGUI_TRACK_HOVER_ENTER), NAMED(RMGUI_TRACK_HOVER_LEAVE), NAMED(RMGUI_TRACK_PRESS),
    NAMED(RMGUI_TRACK_RELEASE), NAMED(RMGUI_TRACK_FOCUS), NAMED(RMGUI_TRACK_APPEAR),
    NAMED(RMGUI_TRACK_DISAPPEAR), NAMED(RMGUI_TRACK_VALUE_CHANGED), NAMED(RMGUI_TRACK_IMPACT),
    NAMED(RMGUI_TRACK_REFUSE), NAMED(RMGUI_TRACK_REWARD), NAMED(RMGUI_TRACK_LEVEL_UP),
    NAMED(RMGUI_TRACK_OVERRIDE), NAMED(RMGUI_TRACK_ADD), NAMED(RMGUI_TRACK_MULTIPLY),
    NAMED(RMGUI_TRACK_TWEEN), NAMED(RMGUI_TRACK_SPRING), NAMED(RMGUI_TRACK_KEYFRAMES), NAMED(RMGUI_TRACK_SHAKE),
    NAMED(RMGUI_TRACK_PARALLEL), NAMED(RMGUI_TRACK_SEQUENCE),
    NAMED(RMGUI_TRACK_FROM_FIRST), NAMED(RMGUI_TRACK_FROM_LAST), NAMED(RMGUI_TRACK_FROM_CENTRE),
    NAMED(RMGUI_TRACK_FEEL_SHAKE), NAMED(RMGUI_TRACK_FEEL_FLASH), NAMED(RMGUI_TRACK_FEEL_PUNCH),
    NAMED(RMGUI_TRACK_FEEL_TICKER), NAMED(RMGUI_TRACK_FEEL_FLOAT_RISE),
    NAMED(RMGUI_TRACK_FEEL_FLOAT_FADE), NAMED(RMGUI_TRACK_FEEL_FLOAT_POP),
    NAMED(RMGUI_TRACK_FEEL_COOLDOWN), NAMED(RMGUI_TRACK_FEEL_LAG), NAMED(RMGUI_TRACK_FEEL_COMBO),
    NAMED(RMGUI_TRACK_WAVE), NAMED(RMGUI_MOTION_WAVE_SINE), NAMED(RMGUI_MOTION_WAVE_NOISE),
    NAMED(RMGUI_ELEMENT_MOTION_RECIPE_COUNT)
};
static struct {
    rmgui_tracks_t tracks, item[4];
    rmgui_track_t storage[TRACK_SLOTS], item_storage[4][16];
    rmgui_track_event_t events[TRACK_SLOTS], item_events[4][16];
    rmgui_button_t buttons[27];
    rmgui_layer_t layers[4];
    rmgui_particle_t particles[96];
    rmgui_motion_rng_t rng;
    size_t nodes[32];
    char vocabulary_lines[(NAMES_COUNT(vocabulary) + 5) / 6][384];
    uint32_t scroll, scrub, completions, emissions;
    int entered, rc, hp, score, combo, selected, speed;
    int radius, asymmetric, no_cast, drag_item, drag_x, drag_y, drag_dx, drag_dy;
    rmgui_tracks_t example[2];
    rmgui_track_t example_slots[2];
    rmgui_track_event_t example_events[2];
    rmgui_track_key_t custom_keys[3];
    rmgui_track_spec_t example_spec;
    rmgui_style_snapshot_t projected;
    rmgui_style_ext_t extension;
    rmgui_style_ext_class_t extension_classes[1];
    rmgui_style_ext_slot_t extension_slots[1];
    rmgui_style_ext_resolved_property_t extension_values[1];
    rmgui_style_ext_resolved_t extension_resolved;
    uint32_t example_ms;
    int example_kind, example_playing, custom_peak, example_named, example_data;
    char recipe_lines[16][256];
} game;

static int32_t value(uint32_t channel, int32_t base)
{
    return SHOW(rmgui_tracks_value)(&game.tracks, channel, base);
}
static int clear_channel(rmgui_tracks_t *tracks, uint32_t channel)
{
    for (size_t i = 0; i < tracks->capacity; ++i)
        if (tracks->slots[i].occupied && tracks->slots[i].spec.channel == channel &&
            SHOW(rmgui_tracks_clear)(tracks, i) != 0)
            return -1;
    return 0;
}
static int feel(rmgui_track_spec_t *out, rmgui_track_feel_t kind, uint32_t channel,
                 int32_t from, int32_t to, uint32_t duration)
{
    return SHOW(rmgui_tracks_feel)(out, kind, channel, from, to, duration);
}
static void item_trigger(int item, uint32_t trigger)
{
    rmgui_track_spec_t specs[5] = {{0}};
    rmgui_tracks_t *tracks = &game.item[item];
    rmgui_track_binding_t binding = {trigger, specs, 1, RMGUI_TRACK_PARALLEL};
    if (trigger == RMGUI_TRACK_HOVER_ENTER || trigger == RMGUI_TRACK_FOCUS) {
        specs[0].channel = RMGUI_TRACK_SCALE_X;
        specs[0].kind = RMGUI_TRACK_KEYFRAMES;
        specs[0].keys = hover_keys;
        specs[0].key_count = NAMES_COUNT(hover_keys);
        specs[0].duration_ms = 220;
        specs[0].hold = 1;
    } else if (trigger == RMGUI_TRACK_IMPACT || trigger == RMGUI_TRACK_REFUSE) {
        game.rc = feel(&specs[0], RMGUI_TRACK_FEEL_SHAKE, RMGUI_TRACK_OFFSET_X,
                        8 * TRACK_ONE, 19 * TRACK_ONE, 600);
        specs[0].seed = 31u + (unsigned)item;
        game.rc |= feel(&specs[1], RMGUI_TRACK_FEEL_SHAKE, RMGUI_TRACK_ROTATION,
                         1600, 23 * TRACK_ONE, 600);
        specs[1].seed = 70u + (unsigned)item;
        binding.count = 2;
    } else {
        int32_t scale = trigger == RMGUI_TRACK_PRESS ? 60293 : TRACK_ONE;
        specs[0].channel = RMGUI_TRACK_SCALE_X;
        specs[0].duration_ms = 180;
        specs[0].kind = RMGUI_TRACK_SPRING;
        specs[0].from_q16 = rmgui_tracks_value(tracks, RMGUI_TRACK_SCALE_X, TRACK_ONE);
        specs[0].to_q16 = scale;
        specs[0].stiffness = 220;
        specs[0].damping = 18;
        specs[0].hold = 1;
    }
    if (trigger == RMGUI_TRACK_HOVER_ENTER || trigger == RMGUI_TRACK_HOVER_LEAVE ||
        trigger == RMGUI_TRACK_FOCUS) {
        specs[1].channel = RMGUI_TRACK_GLOW_A;
        specs[1].kind = RMGUI_TRACK_TWEEN;
        specs[1].from_q16 = rmgui_tracks_value(tracks, RMGUI_TRACK_GLOW_A, 0);
        specs[1].to_q16 = trigger == RMGUI_TRACK_HOVER_LEAVE ? 0 : TRACK_ONE;
        specs[1].duration_ms = 200;
        specs[1].hold = 1;
        binding.count = 2;
    }
    for (size_t i = 0; i < binding.count; ++i)
        game.rc |= clear_channel(tracks, specs[i].channel);
    if (game.rc == 0)
        game.rc = SHOW(rmgui_tracks_trigger)(tracks, &binding, 1, trigger);
}
static int play_feels(rmgui_track_spec_t *specs, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (clear_channel(&game.tracks, specs[i].channel) != 0)
            return -1;
    return SHOW(rmgui_tracks_play)(&game.tracks, specs, count, RMGUI_TRACK_PARALLEL, NULL);
}
static void impact(void)
{
    rmgui_track_spec_t s[8];
    int32_t hp = value(HP, game.hp * TRACK_ONE);
    int32_t ghost = value(GHOST, game.hp * TRACK_ONE);
    game.hp = game.hp > 17 ? game.hp - 17 : 100;
    ++game.combo;
    game.rc = feel(&s[0], RMGUI_TRACK_FEEL_LAG, GHOST, ghost, game.hp * TRACK_ONE, 1200);
    game.rc |= feel(&s[1], RMGUI_TRACK_FEEL_TICKER, HP, hp, game.hp * TRACK_ONE, 240);
    game.rc |= feel(&s[2], RMGUI_TRACK_FEEL_FLASH, RMGUI_TRACK_TINT_R, 0, TRACK_ONE, 360);
    game.rc |= feel(&s[3], RMGUI_TRACK_FEEL_FLOAT_RISE, DAMAGE_Y, 0, -52 * TRACK_ONE, 1100);
    game.rc |= feel(&s[4], RMGUI_TRACK_FEEL_FLOAT_FADE, DAMAGE_ALPHA, TRACK_ONE, 0, 1100);
    game.rc |= feel(&s[5], RMGUI_TRACK_FEEL_FLOAT_POP, DAMAGE_SCALE, TRACK_ONE, 95000, 320);
    game.rc |= feel(&s[6], RMGUI_TRACK_FEEL_COMBO, COMBO, TRACK_ONE, 0, 3000);
    game.rc |= feel(&s[7], RMGUI_TRACK_FEEL_COOLDOWN, COOLDOWN, 0, TRACK_ONE, 2200);
    if (game.rc == 0) game.rc = play_feels(s, NAMES_COUNT(s));
    item_trigger(game.selected, RMGUI_TRACK_IMPACT);
    game.scrub = 0;
}
static void reward(void)
{
    rmgui_track_spec_t s;
    int32_t start = value(SCORE, game.score * TRACK_ONE);
    game.score = game.score < 32000 ? game.score + 125 : 0;
    game.rc = feel(&s, RMGUI_TRACK_FEEL_TICKER, SCORE, start, game.score * TRACK_ONE, 1600);
    if (game.rc == 0) game.rc = play_feels(&s, 1);
    game.scrub = 0;
}
static void level_up(void)
{
    rmgui_track_spec_t s[4];
    game.rc = 0;
    for (size_t i = 0; i < 4; ++i) {
        game.rc |= feel(&s[i], RMGUI_TRACK_FEEL_PUNCH, SLOT_LEVEL + (uint32_t)i,
                         TRACK_ONE, 2 * TRACK_ONE, 1000);
        game.rc |= SHOW(rmgui_tracks_stagger)(i, 4, 100, RMGUI_TRACK_FROM_CENTRE, &s[i].delay_ms);
    }
    s[3].burst = &burst;
    s[3].burst_count = 48;
    if (game.rc == 0) game.rc = play_feels(s, 4);
    rmgui_track_spec_t sequence[2];
    game.rc |= feel(&sequence[0], RMGUI_TRACK_FEEL_TICKER, LEVEL, 0, TRACK_ONE, 350);
    game.rc |= feel(&sequence[1], RMGUI_TRACK_FEEL_TICKER, LEVEL, TRACK_ONE, 0, 900);
    sequence[1].delay_ms = 300;
    if (clear_channel(&game.tracks, LEVEL) != 0) game.rc = -1;
    if (game.rc == 0)
        game.rc = SHOW(rmgui_tracks_play)(&game.tracks, sequence, 2, RMGUI_TRACK_SEQUENCE, NULL);
    if (game.rc == 0) reward();
    game.scrub = 0;
}
static rmgui_corner_radii_t item_radii_at(int cell, int setting, int asymmetric)
{
    static const int sizes[] = {0, 8, 18, 28};
    int radius = sizes[(setting + cell) % 4];
    return asymmetric ? (rmgui_corner_radii_t){radius, radius / 8, radius * 2 / 3, 0} :
                        rmgui_corner_radii_uniform(radius);
}

static rmgui_corner_radii_t item_radii(int cell)
{
    return item_radii_at(cell, game.radius, game.asymmetric);
}

static void retarget_corners(int old_radius, int old_asymmetric)
{
    const uint32_t channels[] = {RMGUI_TRACK_RADIUS_TOP_LEFT, RMGUI_TRACK_RADIUS_TOP_RIGHT,
        RMGUI_TRACK_RADIUS_BOTTOM_RIGHT, RMGUI_TRACK_RADIUS_BOTTOM_LEFT};
    for (int cell = 0; cell < 4; ++cell) {
        rmgui_corner_radii_t radii = item_radii(cell);
        int corners[] = {radii.top_left, radii.top_right, radii.bottom_right, radii.bottom_left};
        rmgui_corner_radii_t before = item_radii_at(cell, old_radius, old_asymmetric);
        int old_corners[] = {before.top_left, before.top_right, before.bottom_right, before.bottom_left};
        rmgui_track_spec_t specs[4] = {{0}};
        for (int i = 0; i < 4; ++i) {
            specs[i].channel = channels[i];
            specs[i].kind = RMGUI_TRACK_TWEEN;
            specs[i].from_q16 = rmgui_tracks_value(&game.item[cell], channels[i], old_corners[i] * TRACK_ONE);
            specs[i].to_q16 = corners[i] * TRACK_ONE;
            specs[i].duration_ms = 400;
            specs[i].ease = RMGUI_MOTION_EASE_IN_OUT_QUAD;
            specs[i].hold = 1;
            game.rc |= clear_channel(&game.item[cell], channels[i]);
        }
        game.rc |= SHOW(rmgui_tracks_play)(&game.item[cell], specs, 4, RMGUI_TRACK_PARALLEL, NULL);
    }
}

static const char *example_name(void)
{
    return game.example_kind < 10 ? feel_names[game.example_kind] :
           game.example_kind < 16 ? rmgui_element_motion_recipes[game.example_kind - 10].name :
           "User-authored keyframes / editable peak";
}

static void example_project(void)
{
    if (game.example_kind != 16) return;
    game.projected = g.style;
    const rmgui_style_field_t *field = rmgui_style_schema_find("progress", "radius");
    game.rc |= SHOW(rmgui_tracks_style_field)(&game.example[0], &property_binding, &game.projected, field);
    game.rc |= rmgui_style_resolve_class(&game.projected, &game.extension,
        game.extension_resolved.class_id, 0, 16, 100, &game.extension_resolved);
    game.rc |= SHOW(rmgui_tracks_ext_property)(&game.example[0], &property_binding,
        &game.extension, &game.extension_resolved, 0, 100);
}

static void example_evaluate(void)
{
    uint32_t ms = game.example_ms;
    if (game.example_kind >= 10 && game.example_kind < 16 && ms > 2000) ms = 2000;
    for (size_t i = 0; i < 2; ++i)
        game.rc |= SHOW(rmgui_tracks_seek)(&game.example[i], 0, ms);
    game.example_data = game.example_slots[0].value_q16;
    game.example_named = game.example_slots[1].value_q16;
    if (game.example_kind >= 10 && game.example_kind < 16) {
        int recipe_index = game.example_kind - 10;
        const rmgui_element_motion_recipe_t *recipe = &rmgui_element_motion_recipes[recipe_index];
        rmgui_style_motion_resolved_t style = {0};
        style.spring_stiffness = 240; style.spring_damping = 26;
        style.press_pop_scale_q16 = style.lift_scale_q16 = TRACK_ONE;
        style.press_shake_amplitude_px = style.refusal_shake_amplitude_px = 12;
        style.press_shake_duration_ms = style.refusal_shake_duration_ms = 800;
        if (recipe_index < 3) {
            rmgui_element_motion_t motion;
            rmgui_element_motion_init(&motion, &style);
            (void)rmgui_element_motion_set_levels(&motion, recipe->channel);
            (void)rmgui_element_motion_step(&motion, &style, (uint16_t)ms);
            game.example_named = rmgui_element_motion_progress(&motion, recipe->channel);
            rmgui_motion_map_t map = {0, TRACK_ONE, recipe->value.divisor};
            game.example_data = SHOW(rmgui_motion_map)(&map, game.example_data);
        } else if (recipe_index < 5) {
            rmgui_element_motion_t motion;
            rmgui_element_motion_init(&motion, &style);
            if (recipe_index == 3) (void)rmgui_element_motion_shake(&motion, &style);
            else (void)rmgui_element_motion_refuse(&motion, &style, 37);
            (void)rmgui_element_motion_step(&motion, &style, (uint16_t)ms);
            rmgui_style_resolved_t resolved = {0};
            resolved.motion = style; resolved.scale_percent = 100;
            rmgui_layer_transform_t transform;
            rmgui_layer_shadow_t shadow;
            (void)rmgui_element_motion_visual(&motion, &resolved,
                rmgui_corner_radii_uniform(0), &transform, &shadow);
            game.example_named = transform.offset_x_q16 / TRACK_ONE;
            rmgui_motion_tween_t envelope = {0, 1, recipe->ease};
            (void)SHOW(rmgui_motion_tween_retime)(&envelope, 800);
            uint32_t phase = 0;
            (void)SHOW(rmgui_motion_tween_phase_step)(&envelope, &phase, (uint16_t)ms);
            game.example_data = SHOW(rmgui_motion_wave)(&recipe->wave, &envelope, phase, 37, 12);
        } else {
            rmgui_element_sway_t sway;
            rmgui_element_sway_init(&sway, &style);
            (void)rmgui_element_sway_impulse(&sway, TRACK_ONE);
            (void)rmgui_element_sway_step(&sway, &style, (uint16_t)ms);
            rmgui_motion_spring_t spring;
            game.rc |= rmgui_motion_spring_init(&spring, 0, 240, 26);
            (void)SHOW(rmgui_motion_spring_impulse)(&spring, &recipe->impulse, TRACK_ONE);
            (void)rmgui_motion_spring_step(&spring, (uint16_t)ms);
            game.example_data = SHOW(rmgui_motion_map)(&recipe->value, spring.value_q16);
            rmgui_motion_map_t map = {0, TRACK_ONE, recipe->value.divisor};
            game.example_named = SHOW(rmgui_motion_map)(&map, sway.lean.value_q16);
        }
    }
    example_project();
}

static void example_restart(void)
{
    rmgui_track_spec_t specs[2] = {{0}};
    game.example_ms = 0;
    if (game.example_kind < 10) {
        const rmgui_track_feel_recipe_t *recipe = SHOW(rmgui_tracks_feel_recipe)(
            (rmgui_track_feel_t)game.example_kind);
        specs[0] = recipe->spec;
        specs[0].duration_ms = 1000 / recipe->duration_divisor;
        specs[0].delay_ms = recipe->delay_divisor ? 1000 / recipe->delay_divisor : 0;
        specs[0].from_q16 = 0;
        specs[0].to_q16 = recipe->return_to_from ? 0 : TRACK_ONE;
        specs[0].velocity_q16 = TRACK_ONE * recipe->velocity_factor;
        game.rc |= SHOW(rmgui_tracks_feel)(&specs[1], (rmgui_track_feel_t)game.example_kind,
            property_binding.channel[0], 0, TRACK_ONE, 1000);
        if (game.example_kind == RMGUI_TRACK_FEEL_SHAKE) {
            specs[0].from_q16 = specs[1].from_q16 = TRACK_ONE;
            specs[0].to_q16 = specs[1].to_q16 = 18 * TRACK_ONE;
        }
    } else if (game.example_kind < 16) {
        const rmgui_element_motion_recipe_t *recipe = &rmgui_element_motion_recipes[game.example_kind - 10];
        specs[0].kind = game.example_kind < 13 || game.example_kind == 15 ?
            RMGUI_TRACK_SPRING : RMGUI_TRACK_WAVE;
        specs[0].duration_ms = specs[0].kind == RMGUI_TRACK_WAVE ? 800 : 2000;
        specs[0].to_q16 = game.example_kind == 15 ? 0 : 16 * TRACK_ONE;
        specs[0].from_q16 = specs[0].kind == RMGUI_TRACK_WAVE ? 12 : 0;
        specs[0].stiffness = 240; specs[0].damping = 26;
        specs[0].wave = recipe->wave;
        specs[0].ease = recipe->ease;
        specs[0].seed = 37;
        specs[0].hold = 1;
        specs[1] = specs[0];
    } else {
        game.custom_keys[0] = (rmgui_track_key_t){0, 0, RMGUI_MOTION_EASE_LINEAR};
        game.custom_keys[1] = (rmgui_track_key_t){400, game.custom_peak * TRACK_ONE, RMGUI_MOTION_EASE_OUT_BACK};
        game.custom_keys[2] = (rmgui_track_key_t){1000, 0, RMGUI_MOTION_EASE_IN_OUT_QUAD};
        specs[0].kind = RMGUI_TRACK_KEYFRAMES; specs[0].duration_ms = 1000;
        specs[0].keys = game.custom_keys; specs[0].key_count = 3; specs[0].hold = 1;
        specs[1] = specs[0];
    }
    for (size_t i = 0; i < 2; ++i) {
        specs[i].channel = property_binding.channel[0];
        game.rc |= SHOW(rmgui_tracks_init)(&game.example[i], &game.example_slots[i], 1, &game.example_events[i], 1);
        game.rc |= SHOW(rmgui_tracks_play)(&game.example[i], &specs[i], 1, RMGUI_TRACK_PARALLEL, NULL);
    }
    game.example_spec = specs[0];
    example_evaluate();
}

static int build(int parent)
{
    if (!game.entered) {
        game.hp = 100;
        game.selected = 0;
        game.speed = 1;
        game.radius = 2;
        game.asymmetric = 0;
        game.drag_item = -1;
        game.rc = SHOW(rmgui_tracks_init)(&game.tracks, game.storage, TRACK_SLOTS, game.events, TRACK_SLOTS);
        for (int i = 0; i < 4; ++i)
            game.rc |= SHOW(rmgui_tracks_init)(&game.item[i], game.item_storage[i], 16, game.item_events[i], 16);
        rmgui_motion_rng_seed(&game.rng, 91);
        game.custom_peak = 12;
        rmgui_style_ext_value_t value = {.kind = RMGUI_STYLE_EXT_LENGTH, .integer = 4};
        size_t class_id;
        game.rc |= rmgui_style_ext_init(&game.extension, game.extension_classes, 1, game.extension_slots, 1);
        game.rc |= rmgui_style_ext_register(&game.extension, "motion-example", &example_property, &value, 1, &class_id);
        game.extension_resolved = (rmgui_style_ext_resolved_t){game.extension_values, 0, 1, class_id};
        for (game.example_kind = 0; game.example_kind < 17; ++game.example_kind)
            example_restart();
        for (size_t i = 0; i < 2; ++i)
            game.rc |= SHOW(rmgui_tracks_finish)(&game.example[i]);
        game.example_kind = 16;
        example_restart();
        game.entered = 1;
    }
    if (game.rc != 0) return -1;
    for (int i = 0; i < 4; ++i) {
        rmgui_layer_free(&game.layers[i]);
        if (rmgui_layer_alloc(&game.layers[i], dpx(160), dpx(160), dpx(12)) != 0)
            return -1;
    }
    rmgui_layout_node_t viewport = node_new(node_id(TRACK_TAG, TRACK_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &game.scroll) != 0) return -1;
    viewport.scroll = game.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (add_paragraph(parent, "Hover / drag cards; cycle corners; play HUD tracks.", -1, 1, 0, 0) != 0 ||
        exhibit_node(&viewport, parent, TRACK_VIEWPORT, &game.nodes[TRACK_VIEWPORT]) != 0)
        return -1;
    rmgui_layout_node_t content = node_new(node_id(TRACK_TAG, 41), RMGUI_LAYOUT_NODE_KIND_VBOX);
    content.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    content.gap = dpx(12);
    size_t content_index;
    if (node_append(&content, (int)game.nodes[TRACK_VIEWPORT], &content_index) != 0) return -1;
    static const int order[] = {0, 1, 2, 3, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 4, 5, 6, 7};
    size_t row_index = 0;
    for (size_t n = 0; n < NAMES_COUNT(order); ++n) {
        int i = order[n];
        if (n == 0 || n == 4 || n == 14) {
            rmgui_layout_node_t row = node_new(node_id(TRACK_TAG, 80u + (unsigned)n),
                RMGUI_LAYOUT_NODE_KIND_HBOX);
            row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
            row.gap = dpx(12);
            if (node_append(&row, (int)content_index, &row_index) != 0) return -1;
        }
        rmgui_layout_node_t cell = node_new(node_id(TRACK_TAG, (unsigned)i), RMGUI_LAYOUT_NODE_KIND_FIXED);
        cell.preferred_w = dpx(i < 4 ? 160 : i < 8 ? 280 : 205);
        cell.preferred_h = dpx(i < 4 ? 160 : i < 8 ? 210 : 34);
        cell.focusable = 1;
        if (exhibit_node(&cell, (int)row_index, i, &game.nodes[i]) != 0) return -1;
    }
    if (add_paragraph((int)content_index, "Authored motion data / named preset versus track primitives", -1, 1, 0, 0) != 0)
        return -1;
    for (int cell_id = 18; cell_id <= 26; ++cell_id) {
        rmgui_layout_node_t cell = node_new(node_id(TRACK_TAG, (unsigned)cell_id), RMGUI_LAYOUT_NODE_KIND_FIXED);
        cell.preferred_w = dpx(cell_id == 18 || cell_id == 26 ? 850 : 225);
        cell.preferred_h = dpx(cell_id == 18 ? 230 : cell_id == 26 ? 160 : 34);
        cell.focusable = cell_id >= 19 && cell_id <= 25;
        if (exhibit_node(&cell, (int)content_index, cell_id, &game.nodes[cell_id]) != 0) return -1;
    }
    for (int i = 0; i < 16; ++i) {
        char *line = game.recipe_lines[i];
        if (i < 10) {
            const rmgui_track_feel_recipe_t *recipe = SHOW(rmgui_tracks_feel_recipe)((rmgui_track_feel_t)i);
            (void)snprintf(line, sizeof game.recipe_lines[i],
                "%s: %s ease=%d hold=%u repeat=%lu yoyo=%u k=%u d=%u time/=%u delay/=%u velocity*=%u",
                feel_names[i], kind_names[recipe->spec.kind], recipe->spec.ease, recipe->spec.hold,
                (unsigned long)recipe->spec.repeat, recipe->spec.yoyo, recipe->spec.stiffness,
                recipe->spec.damping, recipe->duration_divisor, recipe->delay_divisor, recipe->velocity_factor);
        } else {
            const rmgui_element_motion_recipe_t *recipe = &rmgui_element_motion_recipes[i - 10];
            (void)snprintf(line, sizeof game.recipe_lines[i],
                "%s: map=(%ld,%ld)/%u alpha=(%ld,%ld)/%u /%u shadow=(%ld,%ld) wave=%d/%lums kick=%u/%ld speed=%u idle=%u",
                recipe->name, (long)recipe->value.from, (long)recipe->value.to, recipe->value.divisor,
                (long)recipe->alpha.from, (long)recipe->alpha.to, recipe->alpha.divisor,
                recipe->alpha_divisor, (long)recipe->shadow_offset.from, (long)recipe->shadow_offset.to,
                recipe->wave.kind, (unsigned long)recipe->wave.period_ms, recipe->impulse.units,
                (long)recipe->impulse.limit_q16, recipe->full_speed_px_s, recipe->idle_ms);
        }
        if (add_paragraph((int)content_index, line, -1, 0, 0, 0) != 0) return -1;
    }
    /* The channel browser displays the actual API vocabulary, including host
     * trigger ids and composition/blend modes, rather than a hidden census. */
    for (size_t first = 0; first < NAMES_COUNT(vocabulary); first += 6) {
        char *line = game.vocabulary_lines[first / 6];
        size_t capacity = sizeof game.vocabulary_lines[0];
        line[0] = '\0';
        size_t used = 0;
        for (size_t i = first; i < first + 6 && i < NAMES_COUNT(vocabulary); ++i) {
            const char *name = exhibit(vocabulary[i].name);
            int n = snprintf(line + used, capacity - used, "%s%s", i == first ? "" : " / ", name + 12);
            if (n < 0 || (size_t)n >= capacity - used) return -1;
            used += (size_t)n;
        }
        if (add_paragraph((int)content_index, line, -1, 0, 0, 0) != 0) return -1;
    }
    rmgui_layout_node_t top = node_new(node_id(TRACK_TAG, TRACK_TOP), RMGUI_LAYOUT_NODE_KIND_FIXED);
    top.preferred_w = top.preferred_h = 1;
    return exhibit_node(&top, parent, TRACK_TOP, &game.nodes[TRACK_TOP]);
}
static void label(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip,
                   int x, int y, const char *text, rmgui_color_t color, int size)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip, x, y, text, strlen(text), dpx(size), color);
}
static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip, rmgui_color_t color)
{
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(rect, clip), color);
}
static rmgui_corner_radii_t scaled_radii(rmgui_corner_radii_t radii)
{
    return (rmgui_corner_radii_t){dpx(radii.top_left), dpx(radii.top_right),
        dpx(radii.bottom_right), dpx(radii.bottom_left)};
}

static void inventory_face(rmgui_target_t *target, int prepare, rmgui_rect_t card,
                           rmgui_rect_t clip, rmgui_corner_radii_t radii,
                           const rmgui_style_resolved_t *rs, int cell)
{
    if (radii.top_left == radii.top_right && radii.top_left == radii.bottom_right &&
        radii.top_left == radii.bottom_left)
        showcase_rmgui_draw_fill_rounded(target, prepare, card, radii.top_left, rs->background);
    else if (!prepare)
        (void)SHOW(rmgui_draw_fill_rounded_corners_to)(target,
            show_scope_clip(target, clip), show_local_rect(target, card),
            radii, rs->background, RMGUI_DRAW_MODE_OVER);
    (void)showcase_rmgui_draw_stroke_rounded(target, prepare, clip, card, radii,
        dpx_q16(65536), g.style.colors.accent, RMGUI_DRAW_MODE_OVER);
    int width = rmgui_font_measure(&g.font, slots_labels[cell], strlen(slots_labels[cell]), dpx(14));
    label(target, prepare, card, clip, card.x + (card.w - width) / 2,
        card.y + dpx(40), slots_labels[cell], rs->text, 14);
}

static void inventory(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t r = node->rect, clip = node->clip;
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_corner_radii_t radii = item_radii(cell);
    rmgui_layer_shadow_t shadow = {0, 5, radii, 4, {0, 0, 0, 150}, RMGUI_DRAW_MODE_OVER};
    rmgui_layer_shadow_t glow = {0, 0, radii, 8, {80, 220, 245, 0}, RMGUI_DRAW_MODE_ADD};
    rmgui_color_t tint = {255, 255, 255, 255};
    if (SHOW(rmgui_tracks_layer)(&game.item[cell], &transform, &shadow, &glow, &tint) != 0) return;
    shadow.radii = scaled_radii(shadow.radii);
    glow.radii = shadow.radii;
    shadow.blur_px = dpx(shadow.blur_px);
    shadow.offset_x = dpx(shadow.offset_x);
    shadow.offset_y = dpx(shadow.offset_y);
    glow.blur_px = dpx(glow.blur_px);
    glow.offset_x = dpx(glow.offset_x);
    glow.offset_y = dpx(glow.offset_y);
    int32_t level = value(SLOT_LEVEL + (uint32_t)cell, TRACK_ONE);
    transform.scale_x_q16 = (int32_t)((int64_t)transform.scale_x_q16 * level / TRACK_ONE);
    transform.scale_y_q16 = transform.scale_x_q16;
    transform.offset_x_q16 = dpx_q16(transform.offset_x_q16);
    transform.offset_y_q16 = dpx_q16(transform.offset_y_q16);
    if (game.drag_item == cell) {
        transform.offset_x_q16 += game.drag_dx * TRACK_ONE;
        transform.offset_y_q16 += (game.drag_dy - dpx(6)) * TRACK_ONE;
        transform.scale_x_q16 = transform.scale_y_q16 = 72090;
        shadow.offset_y = dpx(14);
        shadow.blur_px = dpx(10);
    }
    const rmgui_layer_shadow_t *cast = game.no_cast ? NULL :
        game.drag_item == cell || glow.color.a == 0 ? &shadow : &glow;
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, game.buttons[cell].states, &rs) != 0) return;
    rs.background = (rmgui_color_t){(uint8_t)(48 + cell * 18), (uint8_t)(48 + cell * 9), (uint8_t)(95 + cell * 25), 255};
    rmgui_rect_t card = {r.x + dpx(15), r.y + dpx(16), r.w - dpx(30), dpx(100)};
    if (prepare) {
        inventory_face(target, prepare, card, clip, shadow.radii, &rs, cell);
    } else if (target->kind == RMGUI_TARGET_RECORD) {
        if (show_scope_begin(target, card, clip, &transform, cast) == 0) {
            inventory_face(target, 0, card, clip, shadow.radii, &rs, cell);
            show_scope_end(target);
        }
    } else {
        rmgui_layer_target_t out;
        if (rmgui_layer_begin(&game.layers[cell], target->destination.cpu, card, clip, &transform, cast, &out) == 0) {
            rmgui_target_t local = rmgui_target_cpu(out.fb);
            inventory_face(&local, 0, out.rect, out.clip, shadow.radii, &rs, cell);
            rmgui_layer_end(&game.layers[cell]);
        }
    }
    char line[64];
    (void)snprintf(line, sizeof line, "%s / drag", cell == game.selected ? "equipped" : "ready");
    label(target, prepare, r, clip, r.x + dpx(12), r.y + dpx(132), line, g.style.colors.text, 12);
}
static void paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!node->visible) return;
    if (cell == TRACK_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, game.scroll), node->clip, &g.style);
        return;
    }
    if (cell == TRACK_TOP) {
        if (game.drag_item >= 0) {
            const rmgui_layout_snapshot_node_t *card = rmgui_layout_snapshot_node(
                &g.kernel, game.nodes[game.drag_item]);
            if (card) inventory(target, prepare, card, game.drag_item);
        }
        return;
    }
    if (cell < 0 || cell >= 27) return;
    if (cell < 4) {
        if (cell != game.drag_item) inventory(target, prepare, node, cell);
        return;
    }
    rmgui_rect_t r = node->rect, clip = rmgui_rect_intersect(r, node->clip);
    if (cell == 18 || cell == 26) {
        fill(target, prepare, r, clip, (rmgui_color_t){24, 30, 48, 255});
        rmgui_color_t white = {232, 240, 255, 255}, gold = {255, 209, 95, 255};
        char line[256];
        int x = r.x + dpx(16), y = r.y + dpx(14);
        if (cell == 18) {
            label(target, prepare, r, clip, x, y, example_name(), gold, 16);
            (void)snprintf(line, sizeof line, "%s / %lu ms / preset=%ld / data=%ld / %s",
                game.example_playing ? "PLAYING" : "SCRUB", (unsigned long)game.example_ms,
                (long)game.example_named, (long)game.example_data,
                game.example_named == game.example_data ? "BIT IDENTICAL" : "MISMATCH");
            label(target, prepare, r, clip, x, y + dpx(32), line, white, 12);
            const rmgui_track_spec_t *s = &game.example_spec;
            (void)snprintf(line, sizeof line, "{kind=%s, from=%ld, to=%ld, duration=%lums, ease=%d, k=%u, d=%u}",
                kind_names[s->kind], (long)s->from_q16, (long)s->to_q16,
                (unsigned long)s->duration_ms, s->ease, s->stiffness, s->damping);
            label(target, prepare, r, clip, x, y + dpx(58), line, white, 12);
            (void)snprintf(line, sizeof line, "Custom keys: {0,0}, {400,%d*ONE,OUT_BACK}, {1000,0,IN_OUT_QUAD}", game.custom_peak);
            label(target, prepare, r, clip, x, y + dpx(84), line, white, 12);
            int displacement = game.example_kind == 13 || game.example_kind == 14 ?
                game.example_data : (int)((int64_t)game.example_data * 48 / TRACK_ONE);
            if (displacement < -250) displacement = -250;
            if (displacement > 250) displacement = 250;
            fill(target, prepare, (rmgui_rect_t){x + dpx(300 + displacement), y + dpx(128), dpx(64), dpx(42)},
                clip, (rmgui_color_t){80, 201, 220, 255});
            label(target, prepare, r, clip, x, y + dpx(190), "Select any of the 16 presets, or edit your own keyframe peak.", white, 12);
        } else {
            label(target, prepare, r, clip, x, y, "Any schema / extension property: one channel, two authoring models", gold, 14);
            if (game.example_kind == 16) {
                const rmgui_style_field_t *field = rmgui_style_schema_find("progress", "radius");
                int radius = rmgui_style_field_int(&game.projected, field);
                showcase_rmgui_draw_fill_rounded(target, prepare,
                    rmgui_rect_intersect((rmgui_rect_t){x, y + dpx(44), dpx(250), dpx(58)}, clip),
                    dpx(radius), (rmgui_color_t){80, 201, 220, 255});
                showcase_rmgui_draw_fill_rounded(target, prepare,
                    rmgui_rect_intersect((rmgui_rect_t){x + dpx(280), y + dpx(44), dpx(250), dpx(58)}, clip),
                    dpx(game.extension_values[0].integer), (rmgui_color_t){255, 209, 95, 255});
                (void)snprintf(line, sizeof line, "progress.radius=%d / extension radius=%d / result=%d",
                    radius, game.extension_values[0].integer, game.rc);
                label(target, prepare, r, clip, x, y + dpx(116), line, white, 12);
            } else label(target, prepare, r, clip, x, y + dpx(56), "Edit custom peak to apply your authored track to both properties live.", white, 12);
        }
        return;
    }
    if (cell >= 8) {
        rmgui_style_resolved_t rs;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, game.buttons[cell].states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, r, clip,
                cell < 18 ? controls[cell - 8] : example_controls[cell - 19]);
        return;
    }
    fill(target, prepare, r, clip, (rmgui_color_t){24, 30, 48, 255});
    char line[160];
    int x = r.x + dpx(18), y = r.y + dpx(16), width = r.w - dpx(36);
    rmgui_color_t white = {232, 240, 255, 255}, gold = {255, 209, 95, 255};
    if (cell == 4) {
        label(target, prepare, r, clip, x, y, telemetry_labels[cell - 4], white, 16);
        int hp = (int)((int64_t)value(HP, game.hp * TRACK_ONE) * width / (100 * TRACK_ONE));
        int ghost = (int)((int64_t)value(GHOST, game.hp * TRACK_ONE) * width / (100 * TRACK_ONE));
        int flash = value(RMGUI_TRACK_TINT_R, 0);
        fill(target, prepare, (rmgui_rect_t){x, y + dpx(42), width, dpx(24)}, clip, (rmgui_color_t){48, 48, 68, 255});
        fill(target, prepare, (rmgui_rect_t){x, y + dpx(42), ghost, dpx(24)}, clip, gold);
        rmgui_color_t health = rmgui_motion_mix_color((rmgui_color_t){55, 207, 150, 255}, white, flash);
        fill(target, prepare, (rmgui_rect_t){x, y + dpx(42), hp, dpx(24)}, clip, health);
        (void)snprintf(line, sizeof line, "%d / 100    ghost trail + hit flash", game.hp);
        label(target, prepare, r, clip, x, y + dpx(82), line, white, 12);
        int alpha = value(DAMAGE_ALPHA, 0) * 255 / TRACK_ONE;
        int rise = value(DAMAGE_Y, 0) / TRACK_ONE;
        int pop = value(DAMAGE_SCALE, TRACK_ONE);
        label(target, prepare, r, clip, x + width / 2, y + dpx(124 + rise), "-17", (rmgui_color_t){255, 125, 122, (uint8_t)alpha}, (int)((int64_t)24 * pop / TRACK_ONE));
        int combo = value(COMBO, 0);
        fill(target, prepare, (rmgui_rect_t){x, r.y + r.h - dpx(30), (int)((int64_t)width * combo / TRACK_ONE), dpx(7)}, clip, gold);
        (void)snprintf(line, sizeof line, "COMBO x%d", game.combo);
        label(target, prepare, r, clip, x, r.y + r.h - dpx(53), line, gold, 12);
    } else if (cell == 5) {
        label(target, prepare, r, clip, x, y, telemetry_labels[cell - 4], white, 16);
        int32_t angle = value(COOLDOWN, TRACK_ONE);
        int cx = x + dpx(60), cy = y + dpx(105), radius = dpx(43);
        for (int i = 0; i < 64; ++i) {
            int32_t phase = i * TRACK_ONE / 64;
            int px = cx + (int)((int64_t)rmgui_motion_sine(phase) * radius / TRACK_ONE);
            int py = cy - (int)((int64_t)rmgui_motion_sine(phase + TRACK_ONE / 4) * radius / TRACK_ONE);
            fill(target, prepare, (rmgui_rect_t){px, py, dpx(5), dpx(5)}, clip,
                 phase < angle ? (rmgui_color_t){93, 216, 240, 255} : (rmgui_color_t){58, 67, 86, 255});
        }
        (void)snprintf(line, sizeof line, "%d%% READY", angle * 100 / TRACK_ONE);
        label(target, prepare, r, clip, x + dpx(125), y + dpx(88), line, white, 12);
        label(target, prepare, r, clip, x, r.y + r.h - dpx(29), "Q16 turns feed a radial wipe", white, 12);
    } else if (cell == 6) {
        int32_t roll = 0, ticker = value(SCORE, game.score * TRACK_ONE);
        label(target, prepare, r, clip, x, y, telemetry_labels[cell - 4], white, 16);
        for (int digit = 0, place = 1; digit < 6; ++digit, place *= 10) {
            int32_t integer = SHOW(rmgui_tracks_number)(ticker / place, &roll);
            int dx = x + dpx((5 - digit) * 28);
            rmgui_rect_t window = {dx, y + dpx(52), dpx(27), dpx(44)};
            int offset = (int)((int64_t)dpx(44) * roll / TRACK_ONE);
            (void)snprintf(line, sizeof line, "%ld", (long)(integer % 10));
            label(target, prepare, r, rmgui_rect_intersect(clip, window), dx,
                  window.y - offset, line, gold, 36);
            (void)snprintf(line, sizeof line, "%ld", (long)((integer + 1) % 10));
            label(target, prepare, r, rmgui_rect_intersect(clip, window), dx,
                  window.y + dpx(44) - offset, line, gold, 36);
        }
        (void)snprintf(line, sizeof line, "Target %d / independent digit rolls", game.score);
        label(target, prepare, r, clip, x, y + dpx(123), line, white, 12);
        int level = value(LEVEL, 0);
        label(target, prepare, r, clip, x, y + dpx(155), "LEVEL UP!", (rmgui_color_t){255, 220, 100, (uint8_t)(level * 255 / TRACK_ONE)}, 20);
        for (size_t i = 0; i < NAMES_COUNT(game.particles); ++i) {
            rmgui_particle_t *p = &game.particles[i];
            if (p->life_ms)
                fill(target, prepare, (rmgui_rect_t){x + dpx(p->x_q16 / TRACK_ONE), y + dpx(p->y_q16 / TRACK_ONE), dpx(p->w), dpx(p->h)}, clip, p->color);
        }
    } else {
        label(target, prepare, r, clip, x, y, telemetry_labels[cell - 4], white, 16);
        (void)snprintf(line, sizeof line, "%s / speed %s / scrub %lu ms", game.tracks.paused ? "PAUSED" : "PLAYING",
                       game.speed == 0 ? "0.5x" : game.speed == 1 ? "1x" : "2x", (unsigned long)game.scrub);
        label(target, prepare, r, clip, x, y + dpx(42), line, gold, 12);
        (void)snprintf(line, sizeof line, "Polled completions %lu / bursts %lu", (unsigned long)game.completions, (unsigned long)game.emissions);
        label(target, prepare, r, clip, x, y + dpx(75), line, white, 12);
        label(target, prepare, r, clip, x, y + dpx(106), "Sequence + centre stagger", white, 12);
        label(target, prepare, r, clip, x, y + dpx(133), "No clock, heap, callbacks or diff", white, 12);
        (void)snprintf(line, sizeof line, "Last API result %d", game.rc);
        label(target, prepare, r, clip, x, y + dpx(166), line, white, 12);
    }
}
static void scrub(int direction)
{
    game.scrub = direction < 0 ? (game.scrub < 250 ? 0 : game.scrub - 250) : game.scrub + 250;
    for (int pool = 0; pool < 5; ++pool) {
        rmgui_tracks_t *tracks = pool == 0 ? &game.tracks : &game.item[pool - 1];
        tracks->paused = 1;
        for (size_t i = 0; i < tracks->capacity; ++i)
            if (tracks->slots[i].occupied)
                game.rc |= SHOW(rmgui_tracks_seek)(tracks, i, game.scrub);
    }
}
static int event(size_t index, int cell, const rmgui_input_t *in)
{
    if (!in) return 0;
    if (cell == TRACK_VIEWPORT || in->kind == RMGUI_INPUT_KIND_WHEEL) {
        rmgui_input_result_t result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, game.scroll), in);
        note_result("tracks-scroll", result);
        return result.consumed;
    }
    if (cell < 0 || cell >= 27 || cell == 18 || cell == 26) return 0;
    if (cell < 4) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            game.drag_item = cell;
            game.drag_x = in->u.pointer.x;
            game.drag_y = in->u.pointer.y;
            game.drag_dx = game.drag_dy = 0;
            game.rc |= clear_channel(&game.item[cell], RMGUI_TRACK_OFFSET_X);
            game.rc |= clear_channel(&game.item[cell], RMGUI_TRACK_OFFSET_Y);
        } else if (game.drag_item == cell && in->kind == RMGUI_INPUT_KIND_POINTER_MOVE) {
            game.drag_dx = in->u.pointer.x - game.drag_x;
            game.drag_dy = in->u.pointer.y - game.drag_y;
            damage_full();
        } else if (game.drag_item == cell &&
                   (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE ||
                    in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE ||
                    in->kind == RMGUI_INPUT_KIND_FOCUS_OUT)) {
            rmgui_track_spec_t specs[2] = {{0}};
            for (int axis = 0; axis < 2; ++axis) {
                specs[axis].channel = axis ? RMGUI_TRACK_OFFSET_Y : RMGUI_TRACK_OFFSET_X;
                specs[axis].kind = RMGUI_TRACK_SPRING;
                specs[axis].from_q16 = (int32_t)((int64_t)(axis ?
                    game.drag_dy - dpx(6) : game.drag_dx) * TRACK_ONE * 100 / g.scale_percent);
                specs[axis].duration_ms = 1000;
                specs[axis].stiffness = 220;
                specs[axis].damping = 18;
            }
            game.rc |= SHOW(rmgui_tracks_play)(&game.item[cell], specs, 2, RMGUI_TRACK_PARALLEL, NULL);
            game.drag_item = -1;
        }
    }
    unsigned before = game.buttons[cell].states;
    rmgui_input_result_t result = rmgui_button_input(&game.buttons[cell], node_rect(index), in);
    if (cell < 4) {
        unsigned after = game.buttons[cell].states;
        if ((before ^ after) & RMGUI_STYLE_STATE_HOVER)
            item_trigger(cell, after & RMGUI_STYLE_STATE_HOVER ? RMGUI_TRACK_HOVER_ENTER : RMGUI_TRACK_HOVER_LEAVE);
        if ((before ^ after) & RMGUI_STYLE_STATE_PRESSED)
            item_trigger(cell, after & RMGUI_STYLE_STATE_PRESSED ? RMGUI_TRACK_PRESS : RMGUI_TRACK_RELEASE);
        if ((before ^ after) & RMGUI_STYLE_STATE_FOCUSED)
            item_trigger(cell, RMGUI_TRACK_FOCUS);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            game.selected = cell;
            rmgui_tracks_t *tracks = &game.item[cell];
            for (size_t i = 0; i < tracks->capacity; ++i)
                if (tracks->slots[i].occupied && tracks->slots[i].spec.channel == RMGUI_TRACK_SCALE_X)
                    game.rc |= SHOW(rmgui_tracks_retarget)(tracks, i, TRACK_ONE, 1000);
        }
    } else if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        int old_radius = game.radius, old_asymmetric = game.asymmetric;
        switch (cell) {
        case 8: impact(); break;
        case 9: reward(); break;
        case 10: level_up(); break;
        case 11:
            game.tracks.paused = !game.tracks.paused;
            for (int i = 0; i < 4; ++i) game.item[i].paused = game.tracks.paused;
            break;
        case 12: scrub(-1); break;
        case 13: scrub(1); break;
        case 14:
            game.speed = (game.speed + 1) % 3;
            game.tracks.time_scale_q16 = game.speed == 0 ? TRACK_ONE / 2 : game.speed == 1 ? TRACK_ONE : 2 * TRACK_ONE;
            for (int i = 0; i < 4; ++i) game.item[i].time_scale_q16 = game.tracks.time_scale_q16;
            break;
        case 15:
            game.radius = (game.radius + 1) % 4;
            retarget_corners(old_radius, old_asymmetric);
            break;
        case 16:
            game.asymmetric = !game.asymmetric;
            retarget_corners(old_radius, old_asymmetric);
            break;
        case 17:
            game.no_cast = !game.no_cast;
            break;
        case 19:
        case 20:
            game.example_kind = (game.example_kind + (cell == 19 ? 16 : 1)) % 17;
            example_restart();
            break;
        case 21: game.example_playing = !game.example_playing; break;
        case 22:
        case 23:
            game.example_playing = 0;
            game.example_ms = cell == 22 ? (game.example_ms < 80 ? 0 : game.example_ms - 80) :
                game.example_ms > 1920 ? 2000 : game.example_ms + 80;
            example_evaluate();
            break;
        case 24:
            game.example_kind = 16;
            game.custom_peak = game.custom_peak == 24 ? 4 : game.custom_peak + 4;
            example_restart();
            game.example_playing = 1;
            break;
        case 25:
            game.example_playing = 0;
            for (size_t i = 0; i < 2; ++i) {
                game.example[i].event_count = 0;
                game.rc |= SHOW(rmgui_tracks_finish)(&game.example[i]);
            }
            game.example_ms = 2000;
            game.example_named = game.example_slots[1].value_q16;
            game.example_data = game.example_slots[0].value_q16;
            if (game.example_kind >= 10 && game.example_kind < 16) {
                const rmgui_element_motion_recipe_t *recipe = &rmgui_element_motion_recipes[game.example_kind - 10];
                rmgui_motion_map_t map = {0, TRACK_ONE, recipe->value.divisor};
                if (game.example_kind < 13 || game.example_kind == 15) {
                    game.example_named = rmgui_motion_map(&map, game.example_named);
                    game.example_data = rmgui_motion_map(&map, game.example_data);
                }
            }
            example_project();
            break;
        default: break;
        }
        emit_value("tracks", "hp=%d score=%d combo=%d scrub=%lu paused=%u rc=%d", game.hp, game.score, game.combo,
                   (unsigned long)game.scrub, game.tracks.paused, game.rc);
        if (cell >= 15)
            emit_value("tracks-corners", "radius=%d mixed=%d casts=%d",
                game.radius, game.asymmetric, !game.no_cast);
        if (cell >= 19)
            emit_value("tracks-example", "kind=%d time=%lu named=%d data=%d match=%d peak=%d radius=%d ext=%d rc=%d",
                game.example_kind, (unsigned long)game.example_ms, game.example_named,
                game.example_data, game.example_named == game.example_data, game.custom_peak,
                rmgui_style_field_int(&game.projected, rmgui_style_schema_find("progress", "radius")),
                game.extension_values[0].integer, game.rc);
    }
    note_result("motion-tracks", result);
    if (result.repaint || result.consumed) damage_full();
    return result.consumed;
}
static int hotspots(void)
{
    for (int cell = 0; cell < 18; ++cell) {
        const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, game.nodes[cell]);
        if (node && node->visible && push_hotspot("tracks", cell < 4 ? slots_labels[cell] : cell < 8 ? telemetry_labels[cell - 4] : controls[cell - 8],
                                                 g.page, rmgui_rect_intersect(node->rect, node->clip)) != 0)
            return -1;
        if (cell >= 8 && node && node->visible) {
            static const char *const names[] = {"tracks-impact", "tracks-reward", "tracks-level",
                "tracks-pause", "tracks-scrub-back", "tracks-scrub-forward", "tracks-speed",
                "tracks-radius", "tracks-corners", "tracks-cast"};
            if (push_hotspot(names[cell - 8], controls[cell - 8], g.page,
                rmgui_rect_intersect(node->rect, node->clip)) != 0) return -1;
        }
    }
    for (int cell = 19; cell <= 25; ++cell) {
        const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, game.nodes[cell]);
        if (node && node->visible && push_hotspot("tracks-example", example_controls[cell - 19],
            g.page, rmgui_rect_intersect(node->rect, node->clip)) != 0) return -1;
    }
    const rmgui_layout_snapshot_node_t *viewport = rmgui_layout_snapshot_node(&g.kernel, game.nodes[TRACK_VIEWPORT]);
    if (viewport && push_hotspot("tracks-scroll", "Scroll inventory and HUD", g.page,
        rmgui_rect_intersect(viewport->rect, viewport->clip)) != 0) return -1;
    return 0;
}
static unsigned advance(uint16_t dt)
{
    unsigned wake = 0;
    if (!game.entered) return 0;
    for (int pool = 0; pool < 5; ++pool) {
        rmgui_tracks_t *tracks = pool == 0 ? &game.tracks : &game.item[pool - 1];
        if (dt) {
            game.rc |= SHOW(rmgui_tracks_step)(tracks, dt);
            for (size_t i = 0; i < tracks->event_count; ++i) {
                rmgui_track_event_t *e = &tracks->events[i];
                ++game.completions;
                if (e->burst) {
                    size_t emitted = rmgui_particle_emit(game.particles, NAMES_COUNT(game.particles), e->burst, &game.rng, e->burst_count);
                    game.emissions += (uint32_t)emitted;
                }
            }
            tracks->event_count = 0;
        }
        if (!tracks->paused)
            for (size_t i = 0; i < tracks->capacity; ++i)
                if (tracks->slots[i].occupied && !tracks->slots[i].completed) wake = 1;
    }
    if (!game.tracks.paused) {
        rmgui_particle_physics_t physics = {0, 80, 20};
        if (dt && rmgui_particle_step(game.particles, NAMES_COUNT(game.particles), &physics, dt)) wake = 1;
        for (size_t i = 0; i < NAMES_COUNT(game.particles); ++i)
            if (game.particles[i].life_ms) wake = 1;
    }
    if (game.example_playing) {
        wake = 1;
        if (dt) {
            game.example_ms = (game.example_ms + dt) % 2001;
            example_evaluate();
        }
    }
    if (dt && wake) damage_full();
    return wake;
}
static void leave(void)
{
    for (int i = 0; i < 4; ++i) rmgui_layer_free(&game.layers[i]);
    memset(&game, 0, sizeof game);
}
const page_hooks_t TRACKS_PAGE = {build, paint, event, hotspots, leave, advance, NULL, NULL};
