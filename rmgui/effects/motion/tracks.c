#include "tracks.h"
#include <limits.h>
#include <string.h>

#define ONE RMGUI_MOTION_ONE

static int32_t sat(int64_t n)
{
    return n > INT32_MAX ? INT32_MAX : n < INT32_MIN ? INT32_MIN : (int32_t)n;
}

static uint64_t end_time(const rmgui_track_spec_t *s)
{
    uint64_t length;
    if (s->repeat == UINT32_MAX)
        return UINT64_MAX;
    length = (uint64_t)s->duration_ms * ((uint64_t)s->repeat + 1);
    return UINT64_MAX - length < s->delay_ms ? UINT64_MAX : length + s->delay_ms;
}

static int valid(const rmgui_track_spec_t *s)
{
    if (!s->duration_ms || s->kind < RMGUI_TRACK_TWEEN || s->kind > RMGUI_TRACK_WAVE ||
        s->blend < RMGUI_TRACK_OVERRIDE || s->blend > RMGUI_TRACK_MULTIPLY ||
        s->ease < RMGUI_MOTION_EASE_LINEAR || s->ease > RMGUI_MOTION_EASE_OUT_BACK ||
        s->yoyo > 1 || s->hold > 1)
        return 0;
    if (s->kind == RMGUI_TRACK_SPRING && (!s->stiffness || !s->damping))
        return 0;
    if (s->kind == RMGUI_TRACK_WAVE && (!s->wave.period_ms ||
        (s->wave.kind != RMGUI_MOTION_WAVE_SINE && s->wave.kind != RMGUI_MOTION_WAVE_NOISE)))
        return 0;
    if (s->kind != RMGUI_TRACK_KEYFRAMES)
        return 1;
    if (!s->keys || s->key_count < 2 || s->key_count > SIZE_MAX / sizeof *s->keys ||
        s->keys[0].time_ms != 0 || s->keys[s->key_count - 1].time_ms != s->duration_ms)
        return 0;
    for (size_t i = 1; i < s->key_count; ++i)
        if (s->keys[i].time_ms <= s->keys[i - 1].time_ms ||
            s->keys[i].ease < RMGUI_MOTION_EASE_LINEAR ||
            s->keys[i].ease > RMGUI_MOTION_EASE_OUT_BACK)
            return 0;
    return 1;
}

int rmgui_tracks_init(rmgui_tracks_t *t, rmgui_track_t *slots, size_t capacity,
                      rmgui_track_event_t *events, size_t event_capacity)
{
    if (!t || !slots || !events || capacity > SIZE_MAX / sizeof *slots ||
        event_capacity > SIZE_MAX / sizeof *events)
        return -1;
    memset(slots, 0, capacity * sizeof *slots);
    memset(events, 0, event_capacity * sizeof *events);
    *t = (rmgui_tracks_t){slots, capacity, events, event_capacity, 0, 1, ONE, 0};
    return 0;
}

static uint32_t phase(const rmgui_track_spec_t *s, uint64_t age, uint64_t *cycle)
{
    uint64_t time = age > s->delay_ms ? age - s->delay_ms : 0;
    uint64_t count = time / s->duration_ms;
    uint32_t p = (uint32_t)(time % s->duration_ms);
    if (s->repeat != UINT32_MAX && count > s->repeat) {
        count = s->repeat;
        p = s->duration_ms;
    }
    *cycle = count;
    return s->yoyo && (count & 1) ? s->duration_ms - p : p;
}

static int32_t curve(const rmgui_track_spec_t *s, uint32_t p)
{
    if (s->kind == RMGUI_TRACK_KEYFRAMES) {
        for (size_t i = 1; i < s->key_count; ++i) {
            if (p <= s->keys[i].time_ms)
                return rmgui_motion_mix(s->keys[i - 1].value_q16, s->keys[i].value_q16,
                    rmgui_motion_ease(s->keys[i].ease, p - s->keys[i - 1].time_ms,
                                     s->keys[i].time_ms - s->keys[i - 1].time_ms));
        }
        return s->keys[s->key_count - 1].value_q16;
    }
    if (s->kind == RMGUI_TRACK_SHAKE) {
        int32_t decay = ONE - rmgui_motion_ease(RMGUI_MOTION_EASE_LINEAR, p, s->duration_ms);
        uint32_t bits = (uint32_t)((uint64_t)p * (uint32_t)s->to_q16 / 1000);
        int32_t x = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
        int32_t noise = rmgui_motion_noise(s->seed, x);
        return sat((int64_t)s->from_q16 * noise / ONE * decay / ONE * decay / ONE);
    }
    if (s->kind == RMGUI_TRACK_WAVE) {
        rmgui_motion_tween_t envelope = {p, s->duration_ms, s->ease};
        return rmgui_motion_wave(&s->wave, &envelope, p, s->seed, s->from_q16);
    }
    return rmgui_motion_mix(s->from_q16, s->to_q16,
                           rmgui_motion_ease(s->ease, p, s->duration_ms));
}

static void spring_start(rmgui_track_t *slot)
{
    /* Validation guarantees nonzero constants. */
    int result = rmgui_motion_spring_init(&slot->spring, slot->spec.from_q16,
                                         slot->spec.stiffness, slot->spec.damping);
    if (result == 0) {
        slot->spring.target_q16 = slot->spec.to_q16;
        slot->spring.velocity = (int64_t)slot->spec.velocity_q16 * 1024 / 1000;
    }
    slot->spring_origin = slot->spring;
}

static void evaluate(rmgui_track_t *slot, uint64_t age, int reset)
{
    uint64_t cycle, old_cycle;
    uint32_t p = phase(&slot->spec, age, &cycle);
    uint32_t old_p = phase(&slot->spec, slot->age_ms, &old_cycle);
    if (slot->spec.kind == RMGUI_TRACK_SPRING) {
        /* Reverse spring playback replays forward to the reversed phase. */
        if (reset || cycle != old_cycle || p < old_p) {
            slot->spring = slot->spring_origin;
            old_p = 0;
        }
        uint32_t remaining = p - old_p;
        while (remaining) {
            uint16_t step = remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
            (void)rmgui_motion_spring_step(&slot->spring, step);
            remaining -= step;
        }
        slot->value_q16 = slot->spring.value_q16;
        slot->velocity_q16 = sat(slot->spring.velocity * 1000 / 1024);
        if (slot->spec.yoyo && (cycle & 1))
            slot->velocity_q16 = sat(-(int64_t)slot->velocity_q16);
    } else {
        slot->value_q16 = curve(&slot->spec, p);
        slot->velocity_q16 = p < slot->spec.duration_ms ?
            sat(((int64_t)curve(&slot->spec, p + 1) - slot->value_q16) * 1000) : 0;
        if (slot->spec.yoyo && (cycle & 1))
            slot->velocity_q16 = sat(-(int64_t)slot->velocity_q16);
    }
    slot->age_ms = age;
}

int rmgui_tracks_play(rmgui_tracks_t *t, const rmgui_track_spec_t *specs,
                      size_t count, rmgui_track_group_t group, size_t *handles)
{
    size_t free_count = 0;
    uint64_t offset = 0;
    if (!t || !t->slots || !t->events || !specs || count > SIZE_MAX / sizeof *specs ||
        (group != RMGUI_TRACK_PARALLEL && group != RMGUI_TRACK_SEQUENCE) ||
        count > UINT64_MAX - t->next_order)
        return -1;
    for (size_t i = 0; i < t->capacity; ++i)
        free_count += !t->slots[i].occupied;
    if (count > free_count)
        return -1;
    for (size_t i = 0; i < count; ++i) {
        if (!valid(&specs[i]) || offset + specs[i].delay_ms > UINT32_MAX)
            return -1;
        if (group == RMGUI_TRACK_SEQUENCE) {
            if (specs[i].repeat == UINT32_MAX)
                return -1;
            offset += end_time(&specs[i]);
            if (offset > UINT32_MAX)
                return -1;
        }
    }
    offset = 0;
    size_t cursor = 0;
    for (size_t i = 0; i < count; ++i) {
        while (t->slots[cursor].occupied)
            ++cursor;
        rmgui_track_t slot;
        memset(&slot, 0, sizeof slot);
        slot.spec = specs[i];
        slot.spec.delay_ms += (uint32_t)offset;
        slot.order = t->next_order++;
        slot.occupied = 1;
        if (slot.spec.kind == RMGUI_TRACK_SPRING)
            spring_start(&slot);
        evaluate(&slot, 0, 1);
        t->slots[cursor] = slot;
        if (handles)
            handles[i] = cursor;
        ++cursor;
        if (group == RMGUI_TRACK_SEQUENCE)
            offset += end_time(&specs[i]);
    }
    return 0;
}

int rmgui_tracks_trigger(rmgui_tracks_t *t, const rmgui_track_binding_t *bindings,
                         size_t count, uint32_t trigger)
{
    if (!bindings || count > SIZE_MAX / sizeof *bindings)
        return -1;
    for (size_t i = 0; i < count; ++i)
        if (bindings[i].trigger == trigger)
            return rmgui_tracks_play(t, bindings[i].specs, bindings[i].count, bindings[i].group, NULL);
    return -1;
}

static uint64_t next_age(const rmgui_tracks_t *t, const rmgui_track_t *s, uint16_t dt)
{
    uint64_t delta = ((uint64_t)dt * t->time_scale_q16 + s->fraction_q16) / ONE;
    return UINT64_MAX - s->age_ms < delta ? UINT64_MAX : s->age_ms + delta;
}

int rmgui_tracks_step(rmgui_tracks_t *t, uint16_t dt)
{
    size_t needed = 0;
    if (!t || !t->slots || !t->events || t->event_count > t->event_capacity)
        return -1;
    if (t->paused || !dt)
        return 0;
    for (size_t i = 0; i < t->capacity; ++i) {
        rmgui_track_t *s = &t->slots[i];
        if (s->occupied && !s->completed && !s->paused &&
            s->spec.repeat != UINT32_MAX && next_age(t, s, dt) >= end_time(&s->spec))
            ++needed;
    }
    if (needed > t->event_capacity - t->event_count)
        return -1;
    for (size_t i = 0; i < t->capacity; ++i) {
        rmgui_track_t *s = &t->slots[i];
        if (!s->occupied || s->completed || s->paused)
            continue;
        uint64_t age = next_age(t, s, dt);
        s->fraction_q16 = (uint32_t)(((uint64_t)dt * t->time_scale_q16 + s->fraction_q16) % ONE);
        evaluate(s, age, 0);
        if (s->spec.repeat != UINT32_MAX && age >= end_time(&s->spec)) {
            s->completed = 1;
            t->events[t->event_count++] = (rmgui_track_event_t){i, s->spec.event_id,
                                                               s->spec.burst, s->spec.burst_count};
            if (!s->spec.hold)
                s->occupied = 0;
        }
    }
    return 0;
}

int32_t rmgui_tracks_value(const rmgui_tracks_t *t, uint32_t channel, int32_t base)
{
    uint64_t after = 0;
    if (!t || !t->slots)
        return base;
    /* Stable order across slot reuse, without scratch storage or allocation. */
    for (size_t n = 0; n < t->capacity; ++n) {
        const rmgui_track_t *next = NULL;
        for (size_t i = 0; i < t->capacity; ++i) {
            const rmgui_track_t *s = &t->slots[i];
            if (s->occupied && (!s->completed || s->spec.hold) &&
                s->spec.channel == channel && s->age_ms >= s->spec.delay_ms &&
                s->order > after && (!next || s->order < next->order))
                next = s;
        }
        if (!next)
            break;
        if (next->spec.blend == RMGUI_TRACK_OVERRIDE)
            base = next->value_q16;
        else if (next->spec.blend == RMGUI_TRACK_ADD)
            base = sat((int64_t)base + next->value_q16);
        else
            base = sat((int64_t)base * next->value_q16 / ONE);
        after = next->order;
    }
    return base;
}

int rmgui_tracks_retarget(rmgui_tracks_t *t, size_t index, int32_t target, uint32_t duration)
{
    if (!t || !t->slots || index >= t->capacity || !t->slots[index].occupied || !duration)
        return -1;
    rmgui_track_t *s = &t->slots[index];
    int was_spring = s->spec.kind == RMGUI_TRACK_SPRING;
    uint64_t cycle;
    (void)phase(&s->spec, s->age_ms, &cycle);
    if (was_spring && s->spec.yoyo && (cycle & 1)) {
        s->spring.velocity = -s->spring.velocity;
        s->spring.damping_remainder = -s->spring.damping_remainder;
    }
    s->spec.kind = RMGUI_TRACK_SPRING;
    s->spec.from_q16 = s->value_q16;
    s->spec.to_q16 = target;
    s->spec.velocity_q16 = s->velocity_q16;
    s->spec.stiffness = s->spec.stiffness ? s->spec.stiffness : 180;
    s->spec.damping = s->spec.damping ? s->spec.damping : 20;
    s->spec.duration_ms = duration;
    s->spec.delay_ms = s->spec.repeat = s->spec.yoyo = 0;
    s->age_ms = s->fraction_q16 = s->completed = 0;
    if (was_spring) {
        s->spring.target_q16 = target;
        s->spring_origin = s->spring;
    } else {
        spring_start(s);
    }
    return 0;
}

int rmgui_tracks_seek(rmgui_tracks_t *t, size_t index, uint32_t age)
{
    if (!t || !t->slots || index >= t->capacity || !t->slots[index].occupied)
        return -1;
    rmgui_track_t *s = &t->slots[index];
    evaluate(s, age, 1);
    s->fraction_q16 = 0;
    s->completed = s->spec.repeat != UINT32_MAX && age >= end_time(&s->spec);
    return 0;
}

int rmgui_tracks_clear(rmgui_tracks_t *t, size_t index)
{
    if (!t || !t->slots || index >= t->capacity || !t->slots[index].occupied)
        return -1;
    memset(&t->slots[index], 0, sizeof t->slots[index]);
    return 0;
}

int rmgui_tracks_finish(rmgui_tracks_t *t)
{
    size_t needed = 0;
    if (!t || !t->slots || !t->events || t->event_count > t->event_capacity)
        return -1;
    for (size_t i = 0; i < t->capacity; ++i)
        needed += t->slots[i].occupied && !t->slots[i].completed;
    if (needed > t->event_capacity - t->event_count)
        return -1;
    for (size_t i = 0; i < t->capacity; ++i) {
        rmgui_track_t *s = &t->slots[i];
        if (!s->occupied || s->completed)
            continue;
        uint32_t p = s->spec.yoyo && s->spec.repeat != UINT32_MAX &&
                     (s->spec.repeat & 1) ? 0 : s->spec.duration_ms;
        s->value_q16 = s->spec.kind == RMGUI_TRACK_SPRING ? s->spec.to_q16 :
                       (s->spec.kind == RMGUI_TRACK_SHAKE || s->spec.kind == RMGUI_TRACK_WAVE) ?
                       0 : curve(&s->spec, p);
        if (s->spec.kind == RMGUI_TRACK_SPRING) {
            (void)rmgui_motion_spring_init(&s->spring, s->value_q16,
                                          s->spec.stiffness, s->spec.damping);
        }
        s->velocity_q16 = 0;
        s->completed = 1;
        s->age_ms = s->spec.repeat == UINT32_MAX ?
            (uint64_t)s->spec.delay_ms + s->spec.duration_ms : end_time(&s->spec);
        s->fraction_q16 = 0;
        t->events[t->event_count++] = (rmgui_track_event_t){
            i, s->spec.event_id, s->spec.burst, s->spec.burst_count};
        if (!s->spec.hold)
            s->occupied = 0;
    }
    return 0;
}

int rmgui_tracks_stagger(size_t index, size_t count, uint32_t step,
                         rmgui_track_origin_t origin, uint32_t *out)
{
    size_t distance;
    if (!out || index >= count || origin < RMGUI_TRACK_FROM_FIRST || origin > RMGUI_TRACK_FROM_CENTRE)
        return -1;
    distance = origin == RMGUI_TRACK_FROM_LAST ? count - 1 - index : index;
    if (origin == RMGUI_TRACK_FROM_CENTRE) {
        size_t left = (count - 1) / 2, right = count / 2;
        distance = index <= left ? left - index : index - right;
    }
    if (step && distance > UINT32_MAX / step)
        return -1;
    *out = (uint32_t)distance * step;
    return 0;
}

#define FEEL_TWEEN(curve) {.ease = curve, .hold = 1}
static const rmgui_track_feel_recipe_t FEELS[] = {
    [RMGUI_TRACK_FEEL_SHAKE] = {
        {.kind = RMGUI_TRACK_SHAKE, .blend = RMGUI_TRACK_ADD,
         .ease = RMGUI_MOTION_EASE_OUT_QUAD, .hold = 1, .seed = 1}, 1, 0, 0, 0},
    [RMGUI_TRACK_FEEL_FLASH] = {
        {.ease = RMGUI_MOTION_EASE_OUT_QUAD, .hold = 1, .repeat = 1, .yoyo = 1}, 2, 0, 0, 0},
    [RMGUI_TRACK_FEEL_PUNCH] = {
        {.kind = RMGUI_TRACK_SPRING, .ease = RMGUI_MOTION_EASE_OUT_QUAD,
         .hold = 1, .stiffness = 240, .damping = 14}, 1, 0, 12, 1},
    [RMGUI_TRACK_FEEL_TICKER] = {FEEL_TWEEN(RMGUI_MOTION_EASE_OUT_QUAD), 1, 0, 0, 0},
    [RMGUI_TRACK_FEEL_FLOAT_RISE] = {FEEL_TWEEN(RMGUI_MOTION_EASE_OUT_QUAD), 1, 0, 0, 0},
    [RMGUI_TRACK_FEEL_FLOAT_FADE] = {FEEL_TWEEN(RMGUI_MOTION_EASE_IN_QUAD), 1, 0, 0, 0},
    [RMGUI_TRACK_FEEL_FLOAT_POP] = {
        {.ease = RMGUI_MOTION_EASE_OUT_QUAD, .hold = 1, .repeat = 1, .yoyo = 1}, 2, 0, 0, 0},
    [RMGUI_TRACK_FEEL_COOLDOWN] = {FEEL_TWEEN(RMGUI_MOTION_EASE_LINEAR), 1, 0, 0, 0},
    [RMGUI_TRACK_FEEL_LAG] = {FEEL_TWEEN(RMGUI_MOTION_EASE_OUT_QUAD), 1, 4, 0, 0},
    [RMGUI_TRACK_FEEL_COMBO] = {FEEL_TWEEN(RMGUI_MOTION_EASE_LINEAR), 1, 0, 0, 0}
};
#undef FEEL_TWEEN

const rmgui_track_feel_recipe_t *rmgui_tracks_feel_recipe(rmgui_track_feel_t feel)
{
    return (unsigned)feel < sizeof FEELS / sizeof FEELS[0] ? &FEELS[feel] : NULL;
}

int rmgui_tracks_feel(rmgui_track_spec_t *out, rmgui_track_feel_t feel,
                      uint32_t channel, int32_t from, int32_t to, uint32_t duration)
{
    const rmgui_track_feel_recipe_t *recipe = rmgui_tracks_feel_recipe(feel);
    if (!out || !recipe || duration < recipe->duration_divisor)
        return -1;
    rmgui_track_spec_t s = recipe->spec;
    s.channel = channel;
    s.duration_ms = duration / recipe->duration_divisor;
    s.delay_ms = recipe->delay_divisor ? duration / recipe->delay_divisor : 0;
    s.from_q16 = from;
    s.to_q16 = recipe->return_to_from ? from : to;
    s.velocity_q16 = sat(((int64_t)to - from) * recipe->velocity_factor);
    *out = s;
    return 0;
}

int32_t rmgui_tracks_number(int32_t value, int32_t *roll)
{
    int32_t integer = value / ONE;
    int32_t fraction = value % ONE;
    if (fraction < 0) {
        --integer;
        fraction += ONE;
    }
    if (roll)
        *roll = fraction;
    return integer;
}

static uint8_t component(const rmgui_tracks_t *t, uint32_t channel, uint8_t base)
{
    int32_t value = rmgui_tracks_value(t, channel, (int32_t)base * ONE / 255);
    return value <= 0 ? 0 : value >= ONE ? 255 : (uint8_t)(((int64_t)value * 255 + ONE / 2) / ONE);
}

static int radius_channel(const rmgui_tracks_t *t, uint32_t channel, int base)
{
    int radius = rmgui_tracks_number(rmgui_tracks_value(t, channel, sat((int64_t)base * ONE)), NULL);
    return radius < 0 ? 0 : radius;
}

static void cast_channels(const rmgui_tracks_t *t, uint32_t first, rmgui_layer_shadow_t *cast)
{
    cast->blur_px = rmgui_tracks_number(rmgui_tracks_value(t, first, sat((int64_t)cast->blur_px * ONE)), NULL);
    cast->offset_x = rmgui_tracks_number(rmgui_tracks_value(t, first + 1, sat((int64_t)cast->offset_x * ONE)), NULL);
    cast->offset_y = rmgui_tracks_number(rmgui_tracks_value(t, first + 2, sat((int64_t)cast->offset_y * ONE)), NULL);
    if (cast->blur_px < 0)
        cast->blur_px = 0;
    cast->color.r = component(t, first + 3, cast->color.r);
    cast->color.g = component(t, first + 4, cast->color.g);
    cast->color.b = component(t, first + 5, cast->color.b);
    cast->color.a = component(t, first + 6, cast->color.a);
    cast->radii.top_left = radius_channel(t, RMGUI_TRACK_RADIUS_TOP_LEFT, cast->radii.top_left);
    cast->radii.top_right = radius_channel(t, RMGUI_TRACK_RADIUS_TOP_RIGHT, cast->radii.top_right);
    cast->radii.bottom_right = radius_channel(t, RMGUI_TRACK_RADIUS_BOTTOM_RIGHT, cast->radii.bottom_right);
    cast->radii.bottom_left = radius_channel(t, RMGUI_TRACK_RADIUS_BOTTOM_LEFT, cast->radii.bottom_left);
}

int rmgui_tracks_layer(const rmgui_tracks_t *t, rmgui_layer_transform_t *transform,
                       rmgui_layer_shadow_t *shadow, rmgui_layer_shadow_t *glow,
                       rmgui_color_t *tint)
{
    if (!t || !transform || !shadow || !glow || !tint)
        return -1;
    transform->offset_x_q16 = rmgui_tracks_value(t, RMGUI_TRACK_OFFSET_X, transform->offset_x_q16);
    transform->offset_y_q16 = rmgui_tracks_value(t, RMGUI_TRACK_OFFSET_Y, transform->offset_y_q16);
    transform->scale_x_q16 = rmgui_tracks_value(t, RMGUI_TRACK_SCALE_X, transform->scale_x_q16);
    transform->scale_y_q16 = rmgui_tracks_value(t, RMGUI_TRACK_SCALE_Y, transform->scale_y_q16);
    if (transform->scale_x_q16 < 1)
        transform->scale_x_q16 = 1;
    if (transform->scale_y_q16 < 1)
        transform->scale_y_q16 = 1;
    transform->rotation_turns_q16 = rmgui_tracks_value(t, RMGUI_TRACK_ROTATION, transform->rotation_turns_q16);
    transform->opacity = component(t, RMGUI_TRACK_OPACITY, transform->opacity);
    cast_channels(t, RMGUI_TRACK_SHADOW_BLUR, shadow);
    cast_channels(t, RMGUI_TRACK_GLOW_BLUR, glow);
    tint->r = component(t, RMGUI_TRACK_TINT_R, tint->r);
    tint->g = component(t, RMGUI_TRACK_TINT_G, tint->g);
    tint->b = component(t, RMGUI_TRACK_TINT_B, tint->b);
    tint->a = component(t, RMGUI_TRACK_TINT_A, tint->a);
    return 0;
}
