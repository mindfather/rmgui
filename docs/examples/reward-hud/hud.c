#include "hud.h"

#define Q16 65536
#define INVALID_SLOT SIZE_MAX
#define METER HUD_N
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

/* Each card chooses its own feel; all cards share the same playback path. */
const hud_item_t hud_items[HUD_N] = {
    {"Bolt drive", 0, 320, 9},
    {"Ion link", 25, 260, 5},
    {"Nova core", 35, 380, 8},
};
static const rmgui_color_t sparks[] = {
    {108, 227, 190, 255}, {255, 210, 127, 255}, {150, 199, 255, 255},
    {255, 148, 145, 255}, {235, 248, 255, 255},
};
enum { BURST_EDGES = 4 };
/* Visit interior points first, then fill in the rest of the edge. */
static const int burst_sixteenths[] = {7, 11, 3, 13, 5, 9};
static const rmgui_particle_emitter_t burst = {
    .angle_spread_q16 = 9000,
    .speed_min = 95, .speed_max = 205, .life_min_ms = 430,
    .life_max_ms = 690, .spin_rate_max = 240,
    .w_min = 3, .w_max = 6, .h_min = 3, .h_max = 5,
    .shape = RMGUI_PARTICLE_SHAPE_RECT,
    .color_count = COUNT(sparks), .colors = sparks,
};

static void damage(hud_t *h, rmgui_rect_t box)
{
    box = rmgui_rect_intersect(box, h->view);
    if (box.w <= 0 || box.h <= 0) return;
    rmgui_rect_t a = h->dirty;
    if (a.w <= 0) { h->dirty = box; return; }
    int x = a.x < box.x ? a.x : box.x;
    int y = a.y < box.y ? a.y : box.y;
    int r = a.x + a.w > box.x + box.w ? a.x + a.w : box.x + box.w;
    int b = a.y + a.h > box.y + box.h ? a.y + a.h : box.y + box.h;
    h->dirty = (rmgui_rect_t){x, y, r - x, b - y};
}

static void damage_card(hud_t *h, int item)
{
    if (item < 0) return;
    rmgui_rect_t r = hud_rect(h, h->cards[item]);
    const hud_item_t *spec = &hud_items[item];
    int x = spec->points ? r.w * spec->amplitude / 200 + 1
                         : spec->amplitude * h->scale;
    int y = spec->points ? r.h * spec->amplitude / 200 + 1 : 0;
    damage(h, (rmgui_rect_t){r.x - x, r.y - y, r.w + 2 * x, r.h + 2 * y});
}

static void damage_meter(hud_t *h)
{
    int y = hud_rect(h, h->meter).y;
    damage(h, (rmgui_rect_t){0, y, h->view.w, h->view.h - y});
}

int hud_resize(hud_t *h, int width, int height)
{
    if (width < HUD_MIN_WIDTH * h->scale || width > HUD_MAX_WIDTH * h->scale ||
        height < HUD_HEIGHT * h->scale || height > HUD_MAX_HEIGHT * h->scale)
        return -1;
    rmgui_rect_t view = {0, 0, width, height};
    if (rmgui_layout_arrange(&h->layout, h->root, view)) return -1;
    h->view = h->dirty = view;
    return 0;
}

int hud_init(hud_t *h, rmgui_layout_storage_t *storage, int scale,
             uint32_t seed)
{
    *h = (hud_t){.scale = scale, .window_focus = 1,
                 .focus = 0, .equipped = -1, .locked = -1};
    if ((scale != 1 && scale != 2) || rmgui_layout_init(&h->layout, storage) ||
        rmgui_tracks_init(&h->tracks, h->slots, COUNT(h->slots), h->events,
                          COUNT(h->events)))
        return -1;
    for (int i = 0; i <= METER; ++i) h->playing[i] = INVALID_SLOT;
    rmgui_motion_rng_seed(&h->rng, seed);

    const rmgui_layout_node_t root = {
        .id = 1, .kind = RMGUI_LAYOUT_NODE_KIND_VBOX,
        .pad_l = 26 * scale, .pad_r = 26 * scale, .pad_t = 88 * scale,
        .gap = 26 * scale, .align = RMGUI_LAYOUT_ALIGN_STRETCH,
    };
    const rmgui_layout_node_t row = {
        .id = 2, .kind = RMGUI_LAYOUT_NODE_KIND_HBOX,
        .preferred_h = 104 * scale, .gap = 12 * scale,
        .align = RMGUI_LAYOUT_ALIGN_STRETCH,
    };
    const rmgui_layout_node_t meter = {
        .id = 3, .kind = RMGUI_LAYOUT_NODE_KIND_FIXED,
        .preferred_h = 52 * scale,
    };
    if (rmgui_layout_add_root(&h->layout, &root, &h->root) ||
        rmgui_layout_add_child(&h->layout, h->root, &row, &h->row) ||
        rmgui_layout_add_child(&h->layout, h->root, &meter, &h->meter))
        return -1;
    for (int i = 0; i < HUD_N; ++i) {
        const rmgui_layout_node_t card = {
            .id = (uint64_t)(4 + i), .kind = RMGUI_LAYOUT_NODE_KIND_FIXED,
            .preferred_w = 100 * scale, .preferred_h = 104 * scale,
            .flex = 1, .focusable = 1,
        };
        if (rmgui_layout_add_child(&h->layout, h->row, &card, &h->cards[i]))
            return -1;
    }
    if (hud_resize(h, HUD_WIDTH * scale, HUD_HEIGHT * scale)) return -1;
    return rmgui_focus_set(&h->layout, h->cards[0]);
}

static int card_index(const hud_t *h, size_t node)
{
    for (int i = 0; i < HUD_N; ++i)
        if (h->cards[i] == node) return i;
    return -1;
}

static void sync_focus(hud_t *h, size_t node)
{
    int next = card_index(h, node);
    if (next == h->focus) return;
    damage_card(h, h->focus);
    h->focus = next;
    damage_card(h, next);
}

static int emit_card_burst(hud_t *h, int item, const rmgui_track_event_t *event)
{
    rmgui_particle_emitter_t emitter = *event->burst;
    emitter.speed_min *= h->scale;
    emitter.speed_max *= h->scale;
    emitter.w_min *= h->scale;
    emitter.w_max *= h->scale;
    emitter.h_min *= h->scale;
    emitter.h_max *= h->scale;

    const rmgui_rect_t rect = hud_rect(h, h->cards[item]);
    const int inset = 3 * h->scale;
    size_t spawned = 0;
    for (size_t slot = 0; slot < HUD_PARTICLES && spawned < event->burst_count;
         ++slot) {
        if (h->particles[slot].life_ms) continue;
        unsigned edge = h->next_burst_edge[item];
        int along = burst_sixteenths[spawned / BURST_EDGES];
        int x, y;
        /* The quarter turns start at the top and proceed clockwise. */
        if (edge & 1) {
            x = edge == 1 ? rect.w - inset : inset;
            y = rect.h * along / 16;
        } else {
            x = rect.w * along / 16;
            y = edge == 0 ? inset : rect.h - inset;
        }
        emitter.x_q16 = (rect.x + x) * Q16;
        emitter.y_q16 = (rect.y + y) * Q16;
        emitter.angle_turns_q16 = ((int)edge - 1) * (Q16 / BURST_EDGES);
        if (!rmgui_particle_emit(&h->particles[slot], 1, &emitter, &h->rng, 1))
            break;
        ++spawned;
        /* Carry the next edge forward if the pool fills partway around. */
        h->next_burst_edge[item] = (edge + 1) % BURST_EDGES;
    }
    return spawned != 0;
}

static void drain_events(hud_t *h)
{
    for (size_t i = 0; i < h->tracks.event_count; ++i) {
        const rmgui_track_event_t *event = &h->tracks.events[i];
        int owner = (int)event->event_id;
        h->playing[owner] = INVALID_SLOT;
        if (h->reduced || !event->burst) continue;
        if (emit_card_burst(h, owner, event)) {
            damage(h, hud_burst_rect(h));
            h->particles_live = 1;
        }
    }
    h->tracks.event_count = 0;
}

static int finish_motion(hud_t *h)
{
    if (rmgui_tracks_finish(&h->tracks)) return -1;
    drain_events(h);
    for (int i = 0; i < HUD_PARTICLES; ++i)
        h->particles[i] = (rmgui_particle_t){0};
    h->particles_live = 0;
    h->dirty = h->view;
    return 0;
}

int hud_options(hud_t *h, int theme, int reduced)
{
    if (theme == h->theme && reduced == h->reduced) return 0;
    int finish = reduced && !h->reduced;
    h->theme = theme;
    h->reduced = reduced;
    h->dirty = h->view;
    return finish ? finish_motion(h) : 0;
}

static int equip(hud_t *h, int item)
{
    const int points = hud_items[item].points;
    const int ms = hud_items[item].ms;
    const int amplitude = hud_items[item].amplitude;
    if (h->playing[item] != INVALID_SLOT &&
        rmgui_tracks_clear(&h->tracks, h->playing[item])) return -1;
    rmgui_track_spec_t cue;
    if (points ? rmgui_tracks_feel(&cue, RMGUI_TRACK_FEEL_FLOAT_POP,
                                  HUD_ZOOM(item), Q16,
                                  Q16 + amplitude * Q16 / 100, ms)
               : rmgui_tracks_feel(&cue, RMGUI_TRACK_FEEL_SHAKE,
                                  HUD_SHIFT(item), amplitude * h->scale * Q16,
                                  19 * Q16, ms)) return -1;
    cue.hold = 0;
    cue.event_id = (uint32_t)item;
    cue.burst = points ? &burst : NULL;
    cue.burst_count = points ? BURST_EDGES * COUNT(burst_sixteenths) : 0;
    if (rmgui_tracks_play(&h->tracks, &cue, 1, RMGUI_TRACK_PARALLEL,
                          &h->playing[item])) return -1;
    damage_card(h, item);
    damage_meter(h);

    h->locked = points ? -1 : item;
    if (points) {
        const int next = h->score + points < 100 ? h->score + points : 100;
        if (h->playing[METER] != INVALID_SLOT) {
            if (rmgui_tracks_retarget(&h->tracks, h->playing[METER],
                                      next * Q16, 680)) return -1;
        } else {
            const rmgui_track_spec_t meter = {
                .channel = HUD_CHARGE, .event_id = METER,
                .kind = RMGUI_TRACK_SPRING, .duration_ms = 680,
                .from_q16 = h->score * Q16, .to_q16 = next * Q16,
                .stiffness = 175, .damping = 19,
            };
            if (rmgui_tracks_play(&h->tracks, &meter, 1, RMGUI_TRACK_PARALLEL,
                                  &h->playing[METER])) return -1;
        }
        damage_card(h, h->equipped);
        h->score = next;
        h->equipped = item;
    }
    return h->reduced ? finish_motion(h) : 0;
}

int hud_input(hud_t *h, rmgui_input_t event)
{
    if (event.kind == RMGUI_INPUT_KIND_FOCUS_IN) {
        h->window_focus = 1;
        damage_card(h, h->focus);
        return 0;
    }
    if (event.kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
        h->window_focus = 0;
        damage_card(h, h->focus);
        event.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    }
    if (event.kind == RMGUI_INPUT_KIND_KEY) {
        if (!h->window_focus) return 0;
        rmgui_input_key_t key = event.u.key.key;
        if (key == RMGUI_INPUT_KEY_LEFT || key == RMGUI_INPUT_KEY_RIGHT ||
            key == RMGUI_INPUT_KEY_TAB) {
            size_t node;
            int back = key == RMGUI_INPUT_KEY_LEFT ||
                (key == RMGUI_INPUT_KEY_TAB &&
                 (event.u.key.mods & RMGUI_INPUT_MOD_SHIFT));
            rmgui_focus_direction_t direction = back ?
                RMGUI_FOCUS_DIRECTION_PREVIOUS : RMGUI_FOCUS_DIRECTION_NEXT;
            if (rmgui_focus_traverse(&h->layout, h->root, direction, &node))
                return -1;
            sync_focus(h, node);
        } else if (key == RMGUI_INPUT_KEY_CHAR && event.u.key.codepoint == 't') {
            return hud_options(h, !h->theme, h->reduced);
        } else if (key == RMGUI_INPUT_KEY_CHAR && event.u.key.codepoint == 'm') {
            return hud_options(h, h->theme, !h->reduced);
        } else if (h->focus >= 0) {
            int i = h->focus;
            if (rmgui_button_input(&h->buttons[i], hud_rect(h, h->cards[i]),
                                   &event).kind == RMGUI_INPUT_RESULT_ACTIVATE)
                return equip(h, i);
        }
        return 0;
    }
    if (event.kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        size_t node;
        if (!h->window_focus || rmgui_layout_hit_test(&h->layout,
                event.u.pointer.x, event.u.pointer.y, &node)) return 0;
        int item = card_index(h, node);
        if (item < 0) return 0;
        if (rmgui_focus_set(&h->layout, node)) return -1;
        sync_focus(h, node);
    }
    for (int i = 0; i < HUD_N; ++i) {
        unsigned state = h->buttons[i].states;
        rmgui_input_result_t result = rmgui_button_input(&h->buttons[i],
                                        hud_rect(h, h->cards[i]), &event);
        if (h->buttons[i].states != state) damage_card(h, i);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE && equip(h, i)) return -1;
    }
    return 0;
}

int hud_running(const hud_t *h)
{
    if (h->particles_live) return 1;
    for (int i = 0; i <= METER; ++i)
        if (h->playing[i] != INVALID_SLOT) return 1;
    return 0;
}

int hud_advance(hud_t *h, uint32_t ms)
{
    while (ms && hud_running(h)) {
        /* Bound when a completion can spawn a burst between display frames. */
        uint16_t step = ms < 8 ? (uint16_t)ms : 8;
        ms -= step;
        if (h->particles_live) {
            const rmgui_particle_physics_t physics = {0, 260 * h->scale, 54};
            rmgui_particle_step(h->particles, HUD_PARTICLES, &physics, step);
            /* Repaint the whole effect band, including newly vacated pixels. */
            damage(h, hud_burst_rect(h));
            h->particles_live = 0;
            for (int i = 0; i < HUD_PARTICLES; ++i)
                if (h->particles[i].life_ms) { h->particles_live = 1; break; }
        }
        for (int i = 0; i < HUD_N; ++i)
            if (h->playing[i] != INVALID_SLOT) damage_card(h, i);
        if (h->playing[METER] != INVALID_SLOT) damage_meter(h);
        if (rmgui_tracks_step(&h->tracks, step)) return -1;
        drain_events(h);
    }
    return 0;
}
