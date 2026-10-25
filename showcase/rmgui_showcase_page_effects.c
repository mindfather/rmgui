/*
 * rmgui_showcase_page_effects.c — EFFECTS topics: particles, relief and targeting.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * The page body is the scheme's plain surface. One burst is active; its
 * button shows SELECTED. Every primary click on the page body, the buttons
 * included, emits the active burst where it is released, after the click
 * has applied what it pressed (a burst button selects its burst, a knob
 * cycles the active burst's parameter), so a click on a knob both applies
 * it and emits. A press held on the body sprays the active burst at the
 * pointer while it moves, when that burst is a spray. Each burst is one
 * emitter over its own pool with its own physics; Fireworks adds a second
 * emission: a shell that dies bursts into stars at the place it died. Trail
 * drops fading dots behind the pointer. Every length, speed and
 * acceleration is logical and goes through dpx() where it is used, so a
 * burst has one physical size at every scale.
 *
 * Everything that moves is a function of the input sequence and the showcase
 * clock. The pointer emitters (trail, spray) fire at every clock multiple of
 * TICK_MS within POINTER_WINDOW_MS of the pointer's last move, a shell bursts
 * at the instant its life ends, and the advance hook splits its step at those
 * instants, so any split of an advance paints the same bytes. The generator
 * is seeded from rmgui_showcase_seed plus the Seed button's presses.
 * Particles paint only inside the page body. The pools are fixed storage
 * (POOL_SLOTS slots) in the page state, which is allocated when the page is
 * entered and freed when it is left.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The bursts, in button order. A burst's pool has its index. */
enum {
    BURST_CONFETTI,
    BURST_SPARKS,
    BURST_FIREWORKS,
    BURST_EMBERS,
    BURST_SMOKE,
    BURST_SHOCKWAVE,
    BURST_GLITTER,
    BURST_SNOW,
    BURST_COINS,
    BURSTS
};

/* The pools: one per burst, the fireworks' stars, the trail. */
enum { POOL_STARS = BURSTS, POOL_TRAIL, POOLS };

/* The active burst's parameters, each cycled by its knob button. */
enum { KNOB_COUNT, KNOB_GRAVITY, KNOB_DRAG, KNOB_SPREAD, KNOB_SHAPE, KNOB_BLEND, KNOBS };

/* The exhibit cells. The buttons come first, in hotspot order: one per
 * burst (its index), Trail, Seed, then one per knob (CELL_KNOB + knob). */
enum {
    CELL_TRAIL = BURSTS,
    CELL_SEED,
    CELL_KNOB,
    CELL_BUTTON_COUNT = CELL_KNOB + KNOBS,
    CELL_STAGE = CELL_BUTTON_COUNT,
    CELL_READOUT,
    /* The page body's root. */
    CELL_BODY,
    /* Paints last in the page body: the particles. */
    CELL_TOP,
    CELL_COUNT,
    /* Container ids start here: node_id(TAG_EXHIBIT, CONTAINER_BASE + n). */
    CONTAINER_BASE = 64
};

static const char *const CELL_NAMES[CELL_COUNT] = {
    "confetti", "sparks", "fireworks", "embers", "smoke",  "shockwave", "glitter",
    "snow",     "coins",  "trail",     "seed",   "count",  "gravity",   "drag",
    "spread",   "shape",  "blend",     "stage",  "readout", "body",     "top"};

static const char *const POOL_NAMES[POOLS] = {"confetti", "sparks", "fireworks", "embers",
                                              "smoke",    "shockwave", "glitter", "snow",
                                              "coins",    "stars",  "trail"};

/* Knob values. Gravities are logical px/s^2, drags 1/256 of the velocity
 * per second, spreads +- degrees around the launch direction. */
static const size_t COUNTS[] = {3, 12, 24, 48, 96, 160};
static const int32_t GRAVITIES[] = {-300, -120, 0, 120, 400, 900, 1600};
static const uint16_t DRAGS[] = {0, 150, 300, 768, 1200};
static const int SPREADS_DEG[] = {10, 30, 45, 90, 180};
static const rmgui_particle_shape_t SHAPES[] = {
    RMGUI_PARTICLE_SHAPE_RECT, RMGUI_PARTICLE_SHAPE_STREAK, RMGUI_PARTICLE_SHAPE_DOT};
/* Blend 0 is the ink of the surface: ADD on a dark one, OVER on a light. */
static const int KNOB_SIZES[KNOBS] = {6, 7, 5, 5, 3, 3};

#define SHAPE_PREFIX (sizeof "RMGUI_PARTICLE_SHAPE_" - 1u)
#define MODE_PREFIX (sizeof "RMGUI_DRAW_MODE_" - 1u)
#define EASE_PREFIX (sizeof "RMGUI_MOTION_EASE_" - 1u)

/* Pools, slots. */
#define CONFETTI_CAP 256
#define SPARKS_CAP 256
#define FIREWORKS_CAP 32
#define EMBERS_CAP 256
#define SMOKE_CAP 64
#define SHOCKWAVE_CAP 256
#define GLITTER_CAP 256
#define SNOW_CAP 256
#define COINS_CAP 128
#define STARS_CAP 512
#define TRAIL_CAP 96
#define POOL_SLOTS                                                                          \
    (CONFETTI_CAP + SPARKS_CAP + FIREWORKS_CAP + EMBERS_CAP + SMOKE_CAP + SHOCKWAVE_CAP + \
     GLITTER_CAP + SNOW_CAP + COINS_CAP + STARS_CAP + TRAIL_CAP)

static const size_t POOL_CAPS[POOLS] = {CONFETTI_CAP, SPARKS_CAP,  FIREWORKS_CAP, EMBERS_CAP,
                                        SMOKE_CAP,    SHOCKWAVE_CAP, GLITTER_CAP, SNOW_CAP,
                                        COINS_CAP,    STARS_CAP,   TRAIL_CAP};

/* Geometry, logical px. */
#define BUTTON_MIN_W 88
#define STAGE_MIN_W 360
#define STAGE_MIN_H 96
#define READOUT_W 328
#define READOUT_LINES 14
#define READOUT_PAD 6
#define HINT_X 6
#define HINT_BOTTOM 4
#define ACTIVE_BAR_H 3
#define ACTIVE_BAR_INSET 6

/* The pointer emitters fire at every clock multiple of TICK_MS no later
 * than POINTER_WINDOW_MS after the pointer's last move. */
#define TICK_MS 12u
#define POINTER_WINDOW_MS 48u
#define STREAK_MS 18

/* The fireworks' second emission, per dying shell; speeds logical px/s,
 * size logical px. */
#define STARS_PER_SHELL 32
#define STAR_SPEED_MIN 120
#define STAR_SPEED_MAX 340
#define STAR_LIFE_MIN_MS 700
#define STAR_LIFE_MAX_MS 1100
#define STAR_PX 2

#define UP (-16384)
#define DOWN 16384

static const rmgui_particle_physics_t STILL = {0, 0, 1024};

/* The colour sets bursts pick from, built from the scheme in force. */
typedef enum {
    PAL_ACCENTS, /* focus, text, the six syntax accents */
    PAL_SPARK,   /* focus, number, text */
    PAL_WARM,    /* number, keyword, string, focus */
    PAL_SMOKE,   /* translucent text_dim, border, text */
    PAL_COOL,    /* focus, type, function, text */
    PAL_SNOW,    /* text, text_dim */
    PAL_TRAIL,   /* focus, type */
    PALETTES
} palette_t;

/* One burst: its emitter in logical units, and its knobs' initial values. */
typedef struct {
    const char *label; /* the button */
    const char *unit;  /* what the count counts */
    const char *note;  /* how it is composed */
    int32_t angle_turns_q16;
    uint16_t box_w, box_h; /* spawn box, px */
    int32_t speed_min, speed_max; /* px/s */
    uint16_t life_min_ms, life_max_ms;
    int16_t spin_rate_max;
    uint8_t w_min, w_max, h_min, h_max; /* px */
    int32_t wind;                       /* gravity_x, px/s^2 */
    rmgui_motion_ease_t fade;
    uint8_t spray; /* particles per pointer tick while a press drags; 0: none */
    palette_t palette;
    uint8_t knob[KNOBS];
} burst_t;

static const burst_t BURST[BURSTS] = {
    {"Confetti", "pieces", "RECT flutter: width follows spin", UP, 24, 4, 450, 950, 1400, 2200,
     90, 4, 6, 7, 10, 0, RMGUI_MOTION_EASE_IN_QUAD, 0, PAL_ACCENTS, {5, 5, 2, 1, 0, 1}},
    {"Sparks", "sparks", "hot streaks in every direction", 0, 4, 4, 500, 1300, 250, 600, 0, 1, 1,
     1, 1, 0, RMGUI_MOTION_EASE_OUT_QUAD, 6, PAL_SPARK, {3, 6, 3, 4, 1, 0}},
    {"Fireworks", "shells", "each shell bursts 32 stars at death", UP, 2, 2, 450, 600, 650, 850,
     0, 3, 3, 3, 3, 0, RMGUI_MOTION_EASE_IN_QUAD, 0, PAL_ACCENTS, {0, 4, 1, 0, 1, 0}},
    {"Embers", "embers", "negative gravity: embers rise", UP, 16, 6, 40, 160, 900, 1600, 0, 2, 3,
     2, 3, 0, RMGUI_MOTION_EASE_IN_QUAD, 2, PAL_WARM, {3, 1, 2, 2, 2, 0}},
    {"Smoke", "puffs", "big slow dots under heavy drag", UP, 10, 10, 30, 110, 1400, 2200, 0, 16,
     20, 16, 20, 0, RMGUI_MOTION_EASE_LINEAR, 1, PAL_SMOKE, {1, 1, 3, 4, 2, 1}},
    {"Shockwave", "points", "one speed, one life: a ring", 0, 0, 0, 420, 420, 420, 420, 0, 3, 3,
     3, 3, 0, RMGUI_MOTION_EASE_OUT_QUAD, 0, PAL_COOL, {4, 2, 0, 4, 2, 0}},
    {"Glitter", "glints", "fast spin: RECT width twinkles", 0, 48, 48, 20, 160, 250, 700, 400, 3,
     4, 3, 4, 0, RMGUI_MOTION_EASE_IN_OUT_QUAD, 3, PAL_COOL, {3, 3, 2, 4, 0, 0}},
    {"Snow", "flakes", "falls slowly, drifts on the wind", DOWN, 180, 60, 0, 40, 2200, 3200, 0,
     2, 3, 2, 3, 40, RMGUI_MOTION_EASE_IN_QUAD, 0, PAL_SNOW, {4, 3, 2, 4, 2, 0}},
    {"Coins", "coins", "slow spin: RECT flips like a coin", UP, 12, 4, 650, 950, 1100, 1500, 160,
     7, 9, 7, 9, 0, RMGUI_MOTION_EASE_IN_QUAD, 0, PAL_WARM, {2, 6, 0, 1, 0, 1}},
};

/* Paint order, back to front. */
static const int PAINT_ORDER[POOLS] = {BURST_SMOKE,     BURST_SNOW,      BURST_CONFETTI,
                                       BURST_COINS,     BURST_EMBERS,    BURST_GLITTER,
                                       BURST_SHOCKWAVE, BURST_FIREWORKS, POOL_STARS,
                                       BURST_SPARKS,    POOL_TRAIL};

typedef char rmgui_effects_knob_per_cell[CELL_BUTTON_COUNT - CELL_KNOB == KNOBS ? 1 : -1];

/* A shell at the millisecond before its death: where its stars start. */
typedef struct {
    int32_t x_q16, y_q16;
    rmgui_color_t color;
} shell_end_t;

/* Page state: heap storage allocated when the page is entered and freed
 * when it is left; fx is NULL exactly while the page is not entered. */
typedef struct {
    rmgui_button_t buttons[CELL_BUTTON_COUNT];
    rmgui_particle_t slots[POOL_SLOTS];
    unsigned long refused[POOLS];
    rmgui_motion_rng_t rng;
    uint32_t rng_from;   /* the g.seed the generator derives from */
    uint32_t seed_bumps; /* Seed presses since */
    int active;          /* the burst a click emits */
    uint8_t knob[BURSTS][KNOBS];
    /* The last click's burst: -1 before the first. */
    int last_burst, last_x, last_y;
    size_t last_spawned;
    int trail_on;
    int pressed; /* a primary press on the page body is held */
    /* The pointer emitters: armed by a move, firing through `*_until`, at
     * the pointer's last position. */
    int trail_armed, spray_armed;
    uint32_t trail_until, spray_until;
    int pointer_known, emit_x, emit_y;
    /* The colours follow the style. */
    int look_valid;
    uint64_t look_generation;
    rmgui_color_t colors[PALETTES][RMGUI_PARTICLE_COLORS_MAX];
    uint8_t color_count[PALETTES];
    int light; /* the surface is light: blend 0 paints OVER */
    /* The tree: where each cell was built this frame. */
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
} effects_state_t;

static effects_state_t *fx;

/* ------------------------------------------------------------ the values */

static int page_is_live(void)
{
    return g.ready && fx != NULL;
}

/* The page body's visible rect: where particles paint and clicks emit. */
static rmgui_rect_t body_clip(void)
{
    const rmgui_layout_snapshot_node_t *root;
    rmgui_rect_t none = {0, 0, 0, 0};
    if (!fx->built[CELL_BODY])
        return none;
    root = rmgui_layout_snapshot_node(&g.kernel, fx->nodes[CELL_BODY]);
    return root != NULL ? rmgui_rect_intersect(root->rect, root->clip) : none;
}

static uint32_t page_seed(void)
{
    return g.seed + fx->seed_bumps;
}

/* ⌊v / 65536⌋ for any int32. */
static int floor_px(int32_t v)
{
    int64_t q = (int64_t)v;
    return (int)(q >= 0 ? q / 65536 : -((-q + 65535) / 65536));
}

static rmgui_particle_t *pool_slots(int pool)
{
    size_t base = 0;
    int p;
    for (p = 0; p < pool; ++p)
        base += POOL_CAPS[p];
    return fx->slots + base;
}

static int live_count(int pool)
{
    const rmgui_particle_t *slots = pool_slots(pool);
    size_t i;
    int n = 0;
    for (i = 0; i < POOL_CAPS[pool]; ++i)
        n += slots[i].life_ms != 0;
    return n;
}

static int live_total(void)
{
    int pool;
    int n = 0;
    for (pool = 0; pool < POOLS; ++pool)
        n += live_count(pool);
    return n;
}

static unsigned long refused_total(void)
{
    int pool;
    unsigned long n = 0;
    for (pool = 0; pool < POOLS; ++pool)
        n += fx->refused[pool];
    return n;
}

static int knob_of(int burst, int knob)
{
    return fx->knob[burst][knob];
}

/* The trail and blend 0 add light on a dark surface and ink over a light
 * one. */
static rmgui_draw_mode_t ink_mode(void)
{
    return fx->light ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

static rmgui_draw_mode_t blend_mode(int value)
{
    return value == 0 ? ink_mode() : value == 1 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

/* Pool `pool`'s paint mode, fade and physics. */
static rmgui_draw_mode_t pool_mode(int pool)
{
    if (pool == POOL_TRAIL)
        return ink_mode();
    return blend_mode(knob_of(pool == POOL_STARS ? BURST_FIREWORKS : pool, KNOB_BLEND));
}

static rmgui_motion_ease_t pool_fade(int pool)
{
    if (pool == POOL_TRAIL)
        return RMGUI_MOTION_EASE_LINEAR;
    return pool == POOL_STARS ? RMGUI_MOTION_EASE_IN_QUAD : BURST[pool].fade;
}

static rmgui_particle_physics_t pool_physics(int pool)
{
    int burst = pool == POOL_STARS ? BURST_FIREWORKS : pool;
    rmgui_particle_physics_t p;
    if (pool == POOL_TRAIL)
        return STILL;
    p.gravity_x = dpx(BURST[burst].wind);
    p.gravity_y = dpx(GRAVITIES[knob_of(burst, KNOB_GRAVITY)]);
    p.drag = DRAGS[knob_of(burst, KNOB_DRAG)];
    return p;
}

/* 1 while a held press sprays the active burst. */
static int spraying(void)
{
    return fx->pressed && BURST[fx->active].spray > 0;
}

static int emitting_at(uint32_t clock_ms)
{
    return (fx->trail_on && fx->trail_armed && clock_ms <= fx->trail_until) ||
           (spraying() && fx->spray_armed && clock_ms <= fx->spray_until);
}

static int effects_moving(void)
{
    uint32_t next = (g.clock_ms / TICK_MS + 1) * TICK_MS;
    return live_total() > 0 || emitting_at(next);
}

/* --------------------------------------------------------------- the seed */

static void reseed(void)
{
    SHOW(rmgui_motion_rng_seed)(&fx->rng, page_seed());
}

/* The generator follows rmgui_showcase_seed before its next use; a changed
 * seed drops the Seed presses counted on top of the old one. */
static void sync_seed(void)
{
    if (fx->rng_from == g.seed)
        return;
    fx->rng_from = g.seed;
    fx->seed_bumps = 0;
    reseed();
}

/* ------------------------------------------------------------ the colours */

static rmgui_color_t with_alpha(rmgui_color_t c, uint8_t a)
{
    c.a = a;
    return c;
}

static int is_light(rmgui_color_t c)
{
    return (299 * c.r + 587 * c.g + 114 * c.b) / 1000 >= 128;
}

static void set_palette(palette_t palette, const rmgui_color_t *colors, uint8_t count)
{
    memcpy(fx->colors[palette], colors, count * sizeof colors[0]);
    fx->color_count[palette] = count;
}

/* Every colour set from the scheme's colours; 0, or -1 when the scheme
 * names no colour for a syntax role. */
static int build_colors(void)
{
    static const rmgui_style_syntax_t ROLES[6] = {
        RMGUI_STYLE_SYNTAX_KEYWORD, RMGUI_STYLE_SYNTAX_TYPE,   RMGUI_STYLE_SYNTAX_FUNCTION,
        RMGUI_STYLE_SYNTAX_STRING,  RMGUI_STYLE_SYNTAX_NUMBER, RMGUI_STYLE_SYNTAX_PREPROCESSOR};
    const rmgui_style_colors_t *c = &g.style.colors;
    rmgui_color_t focus = with_alpha(c->focus, 255);
    rmgui_color_t text = with_alpha(c->text, 255);
    rmgui_color_t accents[RMGUI_PARTICLE_COLORS_MAX];
    rmgui_color_t kw, type, fn, str, num;
    size_t i;

    accents[0] = focus;
    accents[1] = text;
    for (i = 0; i < 6; ++i)
        if (rmgui_style_scheme_syntax(g.scheme, ROLES[i], &accents[2 + i]) != 0)
            return -1;
    kw = accents[2];
    type = accents[3];
    fn = accents[4];
    str = accents[5];
    num = accents[6];
    set_palette(PAL_ACCENTS, accents, RMGUI_PARTICLE_COLORS_MAX);
    set_palette(PAL_SPARK, (rmgui_color_t[]){focus, num, text}, 3);
    set_palette(PAL_WARM, (rmgui_color_t[]){num, kw, str, focus}, 4);
    set_palette(PAL_SMOKE,
                (rmgui_color_t[]){with_alpha(c->text_muted, 150), with_alpha(c->border, 170),
                                  with_alpha(c->text, 90)},
                3);
    set_palette(PAL_COOL, (rmgui_color_t[]){focus, type, fn, text}, 4);
    set_palette(PAL_SNOW, (rmgui_color_t[]){text, with_alpha(c->text_muted, 255)}, 2);
    set_palette(PAL_TRAIL, (rmgui_color_t[]){focus, type}, 2);
    fx->light = is_light(c->background);
    return 0;
}

/* The colours for the style in force; 0, or -1 with the diagnostic set. */
static int sync_look(void)
{
    if (fx->look_valid && fx->look_generation == g.style_generation)
        return 0;
    fx->look_valid = 0;
    if (build_colors() != 0) {
        note_diagnostic("the effects page could not build its colours");
        return -1;
    }
    fx->look_generation = g.style_generation;
    fx->look_valid = 1;
    return 0;
}

/* Emission uses the scheme's colours and the seed in force. */
static int ready_to_emit(void)
{
    sync_seed();
    return sync_look();
}

/* ------------------------------------------------------------- lifetime */

static void leave_effects(void)
{
    free(fx);
    fx = NULL;
}

/* Page entry: every pool free, every burst at its initial knobs, the first
 * active, the generator seeded. 0; or -1 with the diagnostic set and the
 * page not entered when the state cannot be allocated. */
static int enter_effects(void)
{
    int burst;
    fx = calloc(1, sizeof *fx);
    if (fx == NULL) {
        note_diagnostic("the effects page's state could not be allocated");
        return -1;
    }
    for (burst = 0; burst < BURSTS; ++burst)
        memcpy(fx->knob[burst], BURST[burst].knob, sizeof fx->knob[burst]);
    fx->last_burst = -1;
    fx->rng_from = g.seed;
    reseed();
    return 0;
}

/* ----------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &fx->nodes[cell]) != 0)
        return -1;
    fx->built[cell] = 1;
    return 0;
}

static int add_box(int parent, unsigned serial, rmgui_layout_node_kind_t kind, int w,
                   unsigned flex, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial), kind);
    node.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(ROW_GAP);
    node.preferred_w = w;
    node.min_w = 0;
    node.flex = flex;
    node.align = kind == RMGUI_LAYOUT_NODE_KIND_VBOX ? RMGUI_LAYOUT_ALIGN_STRETCH
                                                     : RMGUI_LAYOUT_ALIGN_START;
    if (kind == RMGUI_LAYOUT_NODE_KIND_HBOX)
        node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    return node_append(&node, parent, out_index);
}

static const char *shape_name(int value)
{
    return name_tail(name_of(PARTICLE_SHAPE_NAMES, NAMES_COUNT(PARTICLE_SHAPE_NAMES),
                             (int)SHAPES[value]),
                     SHAPE_PREFIX);
}

static const char *blend_name(int value)
{
    if (value == 0)
        return "auto";
    return name_tail(name_of(DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES),
                             (int)blend_mode(value)),
                     MODE_PREFIX);
}

/* The label button `cell` shows for knob value `value` (its own label for
 * a burst or an action). Printed lengths are the device values used. */
static const char *button_label(int cell, int value, char *out, size_t cap)
{
    if (cell < BURSTS)
        return BURST[cell].label;
    if (cell == CELL_TRAIL)
        return "Trail";
    if (cell == CELL_SEED)
        return "Seed";
    switch (cell - CELL_KNOB) {
    case KNOB_COUNT:
        (void)snprintf(out, cap, "Count %zu", COUNTS[value]);
        break;
    case KNOB_GRAVITY:
        (void)snprintf(out, cap, "Gravity %d", dpx(GRAVITIES[value]));
        break;
    case KNOB_DRAG:
        (void)snprintf(out, cap, "Drag %u", (unsigned)DRAGS[value]);
        break;
    case KNOB_SPREAD:
        (void)snprintf(out, cap, "Spread %d", SPREADS_DEG[value]);
        break;
    case KNOB_SHAPE:
        (void)snprintf(out, cap, "Shape %s", shape_name(value));
        break;
    default:
        (void)snprintf(out, cap, "Blend %s", blend_name(value));
        break;
    }
    return out;
}

/* A button as wide as its widest label, so a knob keeps its width as it
 * cycles. */
static int add_button(int parent, int cell)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    int values = cell < CELL_KNOB ? 1 : KNOB_SIZES[cell - CELL_KNOB];
    int w = dpx(BUTTON_MIN_W);
    int v;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    for (v = 0; v < values; ++v) {
        char label[32];
        rmgui_size_t size =
            rmgui_button_measure(&g.font, &rs, button_label(cell, v, label, sizeof label), 0);
        if (size.w > w)
            w = size.w;
    }
    node.preferred_w = w;
    node.preferred_h = dpx(TOGGLE_H);
    node.focusable = 1;
    return add_cell(&node, parent, cell);
}

static int add_buttons(int parent, int first, int end)
{
    int cell;
    for (cell = first; cell < end; ++cell)
        if (add_button(parent, cell) != 0)
            return -1;
    return 0;
}

static int build_stage(int parent)
{
    size_t column = 0;
    size_t row = 0;
    rmgui_layout_node_t stage =
        node_new(node_id(TAG_EXHIBIT, CELL_STAGE), RMGUI_LAYOUT_NODE_KIND_FIXED);

    stage.preferred_h = dpx(STAGE_MIN_H);
    stage.min_w = 0;
    stage.flex = 1;
    if (add_box(parent, 2, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(STAGE_MIN_W), 1, &column) != 0 ||
        add_paragraph((int)column,
                      "Pick a burst, then click anywhere on the page: it bursts from the "
                      "pointer. The knobs tune the picked burst; a drag keeps a spray "
                      "going.",
                      -1, 1, 0, 0) != 0 ||
        add_cell(&stage, (int)column, CELL_STAGE) != 0 ||
        add_box((int)column, 3, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0)
        return -1;
    return add_buttons((int)row, 0, CELL_KNOB);
}

static int build_effects(int parent)
{
    size_t row = 0;
    size_t side = 0;
    size_t knobs = 0;
    rmgui_layout_node_t root =
        node_new(node_id(TAG_EXHIBIT, CELL_BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t columns =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t top = node_new(node_id(TAG_EXHIBIT, CELL_TOP), RMGUI_LAYOUT_NODE_KIND_FIXED);

    if (fx == NULL && enter_effects() != 0)
        return -1;
    memset(fx->built, 0, sizeof fx->built);
    root.flex = 1;
    root.min_w = 0;
    root.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root.pad_l = root.pad_t = root.pad_r = root.pad_b = dpx(MARGIN);
    /* The stage column takes the body's height and the width the side
     * column leaves; the side column keeps the readout and the knobs. */
    columns.gap = dpx(MARGIN);
    columns.flex = 1;
    columns.min_w = 0;
    columns.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    readout.preferred_w = dpx(READOUT_W);
    readout.preferred_h =
        READOUT_LINES * rmgui_font_line_height(body_px()) + 2 * dpx(READOUT_PAD);
    /* One pixel, so it is published and painted: last in the body's paint
     * order. */
    top.preferred_w = 1;
    top.preferred_h = 1;
    if (add_cell(&root, parent, CELL_BODY) != 0 ||
        node_append(&columns, (int)fx->nodes[CELL_BODY], &row) != 0 ||
        build_stage((int)row) != 0 ||
        add_box((int)row, 5, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(READOUT_W), 0, &side) != 0 ||
        add_cell(&readout, (int)side, CELL_READOUT) != 0 ||
        add_box((int)side, 4, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &knobs) != 0 ||
        add_buttons((int)knobs, CELL_KNOB, CELL_BUTTON_COUNT) != 0)
        return -1;
    return add_cell(&top, (int)fx->nodes[CELL_BODY], CELL_TOP);
}

/* ---------------------------------------------------------------- paint */

static rmgui_style_states_t button_states(int cell)
{
    unsigned states = fx->buttons[cell].states;
    if (cell == fx->active || (cell == CELL_TRAIL && fx->trail_on))
        states |= RMGUI_STYLE_STATE_SELECTED;
    return (rmgui_style_states_t)states;
}

static void paint_button(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    char label[32];
    int value = cell < CELL_KNOB ? 0 : knob_of(fx->active, cell - CELL_KNOB);

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, button_states(cell), &rs) != 0)
        return;
    showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                       button_label(cell, value, label, sizeof label));
    if (cell == fx->active) {
        /* The active burst's mark: a focus-coloured bar inside the stroke. */
        int h = dpx(ACTIVE_BAR_H);
        rmgui_rect_t bar = {node->rect.x + dpx(ACTIVE_BAR_INSET),
                            node->rect.y + node->rect.h - RMGUI_PAINT_STROKE_PX - h,
                            node->rect.w - 2 * dpx(ACTIVE_BAR_INSET), h};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(bar, node->clip),
                             with_alpha(g.style.colors.focus, 255));
    }
}

static void paint_stage(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char hint[64];
    int line_h = rmgui_font_line_height(body_px());

    if (BURST[fx->active].spray > 0)
        (void)snprintf(hint, sizeof hint, "click or drag anywhere: %s", BURST[fx->active].label);
    else
        (void)snprintf(hint, sizeof hint, "click anywhere: %s", BURST[fx->active].label);
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x + dpx(HINT_X),
                     node->rect.y + node->rect.h - line_h - dpx(HINT_BOTTOM), hint,
                     strlen(hint), body_px(), g.style.colors.text_muted);
}

static void paint_top(rmgui_target_t *target, int prepare)
{
    rmgui_rect_t clip = body_clip();
    size_t i;

    for (i = 0; i < POOLS; ++i) {
        int pool = PAINT_ORDER[i];
        ((void)SHOW(rmgui_particle_paint), showcase_rmgui_particle_paint)(target, prepare, clip, pool_slots(pool), POOL_CAPS[pool],
                                   pool_mode(pool), pool_fade(pool), STREAK_MS);
    }
}

/* -------------------------------------------------------------- readout */

static void readout_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x + dpx(READOUT_PAD),
                     node->rect.y + dpx(READOUT_PAD) + row * rmgui_font_line_height(body_px()),
                     text, strlen(text), body_px(),
                     row == 0 ? g.style.colors.text_muted : g.style.colors.text);
}

/* "<SHAPE> <MODE> fade <EASE>" of the active burst, every name recorded
 * when painted. */
static void readout_names(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row)
{
    int b = fx->active;
    shown_line_t line;

    memset(&line, 0, sizeof line);
    shown_line_name(&line, PARTICLE_SHAPE_NAMES, NAMES_COUNT(PARTICLE_SHAPE_NAMES),
                    (int)SHAPES[knob_of(b, KNOB_SHAPE)], SHAPE_PREFIX);
    shown_line_printf(&line, " ");
    shown_line_name(&line, DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES),
                    (int)blend_mode(knob_of(b, KNOB_BLEND)), MODE_PREFIX);
    shown_line_printf(&line, " fade ");
    shown_line_name(&line, MOTION_EASE_NAMES, NAMES_COUNT(MOTION_EASE_NAMES), (int)BURST[b].fade,
                    EASE_PREFIX);
    shown_line_paint(target, prepare, &line, node->rect, node->clip, node->rect.x + dpx(READOUT_PAD),
                     node->rect.y + dpx(READOUT_PAD) + row * rmgui_font_line_height(body_px()),
                     g.style.colors.text);
}

/* The active burst's caption: every parameter its emitter and pool use. */
static void readout_burst(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    const burst_t *d = &BURST[fx->active];
    int b = fx->active;
    char line[96];

    (void)snprintf(line, sizeof line, "%s: %zu %s  spin +-%d", d->label,
                   COUNTS[knob_of(b, KNOB_COUNT)], d->unit, d->spin_rate_max);
    readout_line(target, prepare, node, 2, line);
    readout_names(target, prepare, node, 3);
    (void)snprintf(line, sizeof line, "speed %d-%d px/s  life %u-%u ms", dpx(d->speed_min),
                   dpx(d->speed_max), (unsigned)d->life_min_ms, (unsigned)d->life_max_ms);
    readout_line(target, prepare, node, 4, line);
    (void)snprintf(line, sizeof line, "gravity %d px/s2  drag %u/256 per s",
                   dpx(GRAVITIES[knob_of(b, KNOB_GRAVITY)]),
                   (unsigned)DRAGS[knob_of(b, KNOB_DRAG)]);
    readout_line(target, prepare, node, 5, line);
    (void)snprintf(line, sizeof line, "wind %d px/s2  spread +-%d deg", dpx(d->wind),
                   SPREADS_DEG[knob_of(b, KNOB_SPREAD)]);
    readout_line(target, prepare, node, 6, line);
    (void)snprintf(line, sizeof line, "box %dx%d px  size %d-%d x %d-%d px", dpx(d->box_w),
                   dpx(d->box_h), dpx(d->w_min), dpx(d->w_max), dpx(d->h_min), dpx(d->h_max));
    readout_line(target, prepare, node, 7, line);
    readout_line(target, prepare, node, 8, d->note);
    if (d->spray > 0)
        (void)snprintf(line, sizeof line, "a drag sprays %d per %u ms", d->spray,
                       (unsigned)TICK_MS);
    else
        (void)snprintf(line, sizeof line, "one burst per click, no spray");
    readout_line(target, prepare, node, 9, line);
}

static void readout_counts(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[96];
    rmgui_motion_rng_t peek = fx->rng;

    (void)snprintf(line, sizeof line, "clock %lu ms  moving %d", (unsigned long)g.clock_ms,
                   effects_moving());
    readout_line(target, prepare, node, 0, line);
    (void)snprintf(line, sizeof line, "seed %lu  next draw %08lx", (unsigned long)page_seed(),
                   (unsigned long)SHOW(rmgui_motion_rng_next)(&peek));
    readout_line(target, prepare, node, 1, line);
    if (fx->last_burst >= 0)
        (void)snprintf(line, sizeof line, "last %s +%zu at %d,%d",
                       BURST[fx->last_burst].label, fx->last_spawned, fx->last_x, fx->last_y);
    else
        (void)snprintf(line, sizeof line, "last: none yet");
    readout_line(target, prepare, node, 10, line);
    (void)snprintf(line, sizeof line, "live %d  refused %lu", live_total(), refused_total());
    readout_line(target, prepare, node, 11, line);
    (void)snprintf(line, sizeof line, "stars %d/%d  trail %d/%d %s", live_count(POOL_STARS),
                   STARS_CAP, live_count(POOL_TRAIL), TRAIL_CAP, fx->trail_on ? "on" : "off");
    readout_line(target, prepare, node, 12, line);
    (void)snprintf(line, sizeof line, "%d slots x %zu B static, %d colours", POOL_SLOTS,
                   sizeof(rmgui_particle_t), SHOW(RMGUI_PARTICLE_COLORS_MAX));
    readout_line(target, prepare, node, 13, line);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_color_t edge = g.style.colors.border;

    edge.a = 120;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1 &&
        rect_inside(node->rect, node->clip))
        showcase_rmgui_draw_rect(target, prepare, node->rect, edge);
    readout_counts(target, prepare, node);
    readout_burst(target, prepare, node);
}

static void paint_effects(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (fx == NULL || cell < 0 || cell >= CELL_COUNT)
        return;
    if (cell < CELL_BUTTON_COUNT) {
        paint_button(target, prepare, node, cell);
        return;
    }
    switch (cell) {
    case CELL_STAGE:
        paint_stage(target, prepare, node);
        break;
    case CELL_READOUT:
        paint_readout(target, prepare, node);
        break;
    case CELL_TOP:
        paint_top(target, prepare);
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------------- emit */

static rmgui_particle_emitter_t emitter_at(int32_t x_q16, int32_t y_q16)
{
    rmgui_particle_emitter_t e;
    memset(&e, 0, sizeof e);
    e.x_q16 = x_q16;
    e.y_q16 = y_q16;
    return e;
}

/* Spawn into `pool`; the count refused is added to its refusals. */
static size_t emit(int pool, const rmgui_particle_emitter_t *e, size_t count)
{
    size_t spawned =
        SHOW(rmgui_particle_emit)(pool_slots(pool), POOL_CAPS[pool], e, &fx->rng, count);
    fx->refused[pool] += (unsigned long)(count - spawned);
    return spawned;
}

/* Burst `b`'s emitter at (x, y) device px, its knobs in force. */
static rmgui_particle_emitter_t burst_emitter(int b, int x, int y)
{
    const burst_t *d = &BURST[b];
    rmgui_particle_emitter_t e = emitter_at(x * RMGUI_MOTION_ONE, y * RMGUI_MOTION_ONE);

    e.spread_w = (uint16_t)dpx(d->box_w);
    e.spread_h = (uint16_t)dpx(d->box_h);
    e.angle_turns_q16 = d->angle_turns_q16;
    e.angle_spread_q16 = SPREADS_DEG[knob_of(b, KNOB_SPREAD)] * RMGUI_MOTION_ONE / 360;
    e.speed_min = dpx(d->speed_min);
    e.speed_max = dpx(d->speed_max);
    e.life_min_ms = d->life_min_ms;
    e.life_max_ms = d->life_max_ms;
    e.spin_rate_max = d->spin_rate_max;
    e.w_min = (uint8_t)dpx(d->w_min);
    e.w_max = (uint8_t)dpx(d->w_max);
    e.h_min = (uint8_t)dpx(d->h_min);
    e.h_max = (uint8_t)dpx(d->h_max);
    e.shape = SHAPES[knob_of(b, KNOB_SHAPE)];
    e.color_count = fx->color_count[d->palette];
    memcpy(e.colors, fx->colors[d->palette], sizeof e.colors);
    return e;
}

/* A click's burst: the active burst's count at (x, y). */
static void emit_burst(int x, int y)
{
    rmgui_particle_emitter_t e = burst_emitter(fx->active, x, y);

    fx->last_spawned = emit(fx->active, &e, COUNTS[knob_of(fx->active, KNOB_COUNT)]);
    fx->last_burst = fx->active;
    fx->last_x = x;
    fx->last_y = y;
}

/* The stars of one dying shell, in its colour and the text's. */
static void emit_stars(const shell_end_t *shell)
{
    rmgui_particle_emitter_t e = emitter_at(shell->x_q16, shell->y_q16);

    e.angle_spread_q16 = 32768;
    e.speed_min = dpx(STAR_SPEED_MIN);
    e.speed_max = dpx(STAR_SPEED_MAX);
    e.life_min_ms = STAR_LIFE_MIN_MS;
    e.life_max_ms = STAR_LIFE_MAX_MS;
    e.w_min = e.w_max = e.h_min = e.h_max = (uint8_t)dpx(STAR_PX);
    e.shape = SHAPES[knob_of(BURST_FIREWORKS, KNOB_SHAPE)];
    e.color_count = 2;
    e.colors[0] = shell->color;
    e.colors[1] = with_alpha(g.style.colors.text, 255);
    (void)emit(POOL_STARS, &e, STARS_PER_SHELL);
}

static void emit_trail(int x, int y)
{
    rmgui_particle_emitter_t e = emitter_at(x * RMGUI_MOTION_ONE, y * RMGUI_MOTION_ONE);

    e.angle_spread_q16 = 32768;
    e.speed_max = dpx(30);
    e.life_min_ms = 350;
    e.life_max_ms = 450;
    e.w_min = e.h_min = (uint8_t)dpx(3);
    e.w_max = e.h_max = (uint8_t)dpx(5);
    e.shape = RMGUI_PARTICLE_SHAPE_DOT;
    e.color_count = fx->color_count[PAL_TRAIL];
    memcpy(e.colors, fx->colors[PAL_TRAIL], sizeof e.colors);
    (void)emit(POOL_TRAIL, &e, 1);
}

/* ----------------------------------------------------------------- time */

static void step_pools(uint16_t dt_ms)
{
    int pool;
    for (pool = 0; pool < POOLS; ++pool) {
        rmgui_particle_physics_t physics = pool_physics(pool);
        (void)SHOW(rmgui_particle_step)(pool_slots(pool), POOL_CAPS[pool], &physics, dt_ms);
    }
}

/* Milliseconds until the first live shell dies; 0 when none lives. */
static uint32_t next_shell_death(void)
{
    const rmgui_particle_t *shells = pool_slots(BURST_FIREWORKS);
    uint32_t soonest = 0;
    size_t i;
    for (i = 0; i < FIREWORKS_CAP; ++i) {
        uint32_t left = (uint32_t)shells[i].life_ms - shells[i].age_ms;
        if (shells[i].life_ms != 0 && (soonest == 0 || left < soonest))
            soonest = left;
    }
    return soonest;
}

/* Steps every pool by `left` ms (>= 1), the next shell death, and bursts
 * the shells that died at its end into stars, in slot order. */
static void burst_shells(uint32_t left)
{
    const rmgui_particle_t *shells = pool_slots(BURST_FIREWORKS);
    shell_end_t dying[FIREWORKS_CAP];
    size_t count = 0;
    size_t i;

    if (left > 1)
        step_pools((uint16_t)(left - 1));
    for (i = 0; i < FIREWORKS_CAP; ++i) {
        if (shells[i].life_ms == 0 || shells[i].life_ms - shells[i].age_ms != 1)
            continue;
        dying[count].x_q16 = shells[i].x_q16;
        dying[count].y_q16 = shells[i].y_q16;
        dying[count].color = with_alpha(shells[i].color, 255);
        ++count;
    }
    step_pools(1);
    if (count == 0 || ready_to_emit() != 0)
        return;
    for (i = 0; i < count; ++i)
        emit_stars(&dying[i]);
}

/* The pointer emitters' shot at clock time `tick`. */
static void emit_tick(uint32_t tick)
{
    if (ready_to_emit() != 0)
        return;
    if (fx->trail_on && fx->trail_armed && tick <= fx->trail_until)
        emit_trail(fx->emit_x, fx->emit_y);
    if (spraying() && fx->spray_armed && tick <= fx->spray_until) {
        rmgui_particle_emitter_t e = burst_emitter(fx->active, fx->emit_x, fx->emit_y);
        (void)emit(fx->active, &e, BURST[fx->active].spray);
    }
}

/* Steps every value by dt_ms of the clock (g.clock_ms already includes it),
 * split at each pointer-emitter tick and each shell death inside it; every
 * turn advances the clock by at least 1 ms. */
static unsigned advance_effects(uint16_t dt_ms)
{
    uint32_t end = g.clock_ms;
    uint32_t t = end - dt_ms;
    unsigned turns;

    if (fx == NULL)
        return 0;
    for (turns = dt_ms + 1u; turns > 0 && t < end; --turns) {
        uint32_t tick = (t / TICK_MS + 1u) * TICK_MS;
        int fires = tick <= end && emitting_at(tick);
        uint32_t stop = fires ? tick : end;
        uint32_t left = next_shell_death();
        if (left != 0 && left <= stop - t) {
            burst_shells(left);
            t += left;
        } else {
            step_pools((uint16_t)(stop - t));
            t = stop;
        }
        if (fires && t == tick)
            emit_tick(tick);
    }
    return effects_moving() ? 1u : 0u;
}

/* ---------------------------------------------------------------- input */

/* A pointer move over the page: the armed windows of the pointer emitters.
 * A move to where the pointer already is (a rebuild's replay) moves
 * nothing. */
static void note_pointer(int x, int y)
{
    if (fx->pointer_known && x == fx->emit_x && y == fx->emit_y)
        return;
    fx->pointer_known = 1;
    fx->emit_x = x;
    fx->emit_y = y;
    if (fx->trail_on) {
        fx->trail_armed = 1;
        fx->trail_until = g.clock_ms + POINTER_WINDOW_MS;
    }
    if (spraying()) {
        fx->spray_armed = 1;
        fx->spray_until = g.clock_ms + POINTER_WINDOW_MS;
    }
}

static void activate(int cell)
{
    if (cell < BURSTS) {
        fx->active = cell;
        return;
    }
    switch (cell) {
    case CELL_TRAIL:
        fx->trail_on = !fx->trail_on;
        fx->trail_armed = 0;
        break;
    case CELL_SEED:
        sync_seed();
        ++fx->seed_bumps;
        reseed();
        break;
    default: {
        int knob = cell - CELL_KNOB;
        fx->knob[fx->active][knob] = (uint8_t)((knob_of(fx->active, knob) + 1) % KNOB_SIZES[knob]);
        break;
    }
    }
}

static void end_press(void)
{
    fx->pressed = 0;
    fx->spray_armed = 0;
}

/* The click gesture every cell shares: a press on the body starts it, its
 * release on the body emits the active burst there, the pointer leaving
 * the sheet abandons it. 1 when the event was part of it. */
static int click_event(const rmgui_input_t *in)
{
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!rect_contains(body_clip(), in->u.pointer.x, in->u.pointer.y))
            return 0;
        fx->pressed = 1;
        fx->spray_armed = 0;
        return 1;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (!fx->pressed)
            return 0;
        end_press();
        if (rect_contains(body_clip(), in->u.pointer.x, in->u.pointer.y) &&
            ready_to_emit() == 0)
            emit_burst(in->u.pointer.x, in->u.pointer.y);
        return 1;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!fx->pressed || g.pointer_inside)
            return 0;
        end_press();
        return 1;
    default:
        return 0;
    }
}

static int event_effects(size_t index, int cell, const rmgui_input_t *in)
{
    int consumed = 0;

    if (fx == NULL)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
        note_pointer(in->u.pointer.x, in->u.pointer.y);
    if (cell >= 0 && cell < CELL_BUTTON_COUNT) {
        rmgui_input_result_t res =
            SHOW(rmgui_button_input)(&fx->buttons[cell], node_rect(index), in);
        note_result(CELL_NAMES[cell], res);
        if (res.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            activate(cell);
        consumed = res.consumed;
    }
    return click_event(in) || consumed;
}

static int push_cell(int cell)
{
    const rmgui_layout_snapshot_node_t *node;
    if (!fx->built[cell])
        return 0;
    node = rmgui_layout_snapshot_node(&g.kernel, fx->nodes[cell]);
    if (node == NULL || !node->visible)
        return 0;
    return push_hotspot(CELL_NAMES[cell], CELL_NAMES[cell], g.page,
                        cell == CELL_BODY ? body_clip() : node->rect);
}

static int hotspots_effects(void)
{
    int cell;
    if (fx == NULL)
        return 0;
    for (cell = 0; cell <= CELL_BODY; ++cell)
        if (cell != CELL_READOUT && push_cell(cell) != 0)
            return -1;
    return 0;
}

/* ------------------------------------------------------------- receipt */

/* FNV-1a of every slot's fields, over every pool. */
static uint32_t pools_digest(void)
{
    uint32_t hash = 2166136261u;
    size_t i;

    for (i = 0; i < POOL_SLOTS; ++i) {
        const rmgui_particle_t *p = &fx->slots[i];
        uint32_t v[9] = {(uint32_t)p->x_q16,  (uint32_t)p->y_q16,  (uint32_t)p->vx_q16,
                         (uint32_t)p->vy_q16, (uint32_t)p->spin_turns_q16,
                         (uint32_t)(uint16_t)p->spin_rate | (uint32_t)p->age_ms << 16,
                         p->life_ms,          (uint32_t)p->w | (uint32_t)p->h << 8 |
                                                  (uint32_t)p->shape << 16,
                         packed(p->color) | (uint32_t)p->color.a << 24};
        size_t k;
        for (k = 0; k < 9 * sizeof v[0]; ++k) {
            hash ^= (v[k / 4] >> (8 * (k % 4))) & 0xFFu;
            hash *= 16777619u;
        }
    }
    return hash;
}

/* Live particles whose position lies outside the page body, and the box
 * "x0,y0,x1,y1" (inclusive) of every live position, or "none". */
static int positions(char *box, size_t cap)
{
    rmgui_rect_t body = body_clip();
    int outside = 0, seen = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    size_t i;

    for (i = 0; i < POOL_SLOTS; ++i) {
        int x = floor_px(fx->slots[i].x_q16);
        int y = floor_px(fx->slots[i].y_q16);
        if (fx->slots[i].life_ms == 0)
            continue;
        outside += !rect_contains(body, x, y);
        x0 = !seen || x < x0 ? x : x0;
        y0 = !seen || y < y0 ? y : y0;
        x1 = !seen || x > x1 ? x : x1;
        y1 = !seen || y > y1 ? y : y1;
        seen = 1;
    }
    if (seen)
        (void)snprintf(box, cap, "%d,%d,%d,%d", x0, y0, x1, y1);
    else
        (void)snprintf(box, cap, "none");
    return outside;
}

/* "<pool>:<live>,..." over every pool. */
static void live_list(char *out, size_t cap)
{
    size_t used = 0;
    int pool;

    out[0] = '\0';
    for (pool = 0; pool < POOLS && used < cap; ++pool) {
        int n = snprintf(out + used, cap - used, "%s%s:%d", pool == 0 ? "" : ",",
                         POOL_NAMES[pool], live_count(pool));
        if (n < 0)
            return;
        used += (size_t)n;
    }
}

const char *rmgui_showcase_effects_line(void)
{
    char box[48], live[160], last[64];
    int b;
    int outside;
    unsigned wake;

    if (!page_is_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    b = fx->active;
    wake = rmgui_showcase_advance(0);
    outside = positions(box, sizeof box);
    live_list(live, sizeof live);
    if (fx->last_burst >= 0)
        (void)snprintf(last, sizeof last, "burst:%s,spawned:%zu,x:%d,y:%d",
                       POOL_NAMES[fx->last_burst], fx->last_spawned, fx->last_x, fx->last_y);
    else
        (void)snprintf(last, sizeof last, "none");
    (void)snprintf(g.line, sizeof g.line,
                   "clock=%lu moving=%d wake=%u seed=%lu burst=%s "
                   "knobs=count:%zu,gravity:%d,drag:%u,spread:%d,shape:%s,blend:%s "
                   "last=%s live=%s refused=%lu out=%d box=%s digest=%08lx",
                   (unsigned long)g.clock_ms, effects_moving(), wake, (unsigned long)page_seed(),
                   POOL_NAMES[b], COUNTS[knob_of(b, KNOB_COUNT)],
                   dpx(GRAVITIES[knob_of(b, KNOB_GRAVITY)]),
                   (unsigned)DRAGS[knob_of(b, KNOB_DRAG)], SPREADS_DEG[knob_of(b, KNOB_SPREAD)],
                   shape_name(knob_of(b, KNOB_SHAPE)), blend_name(knob_of(b, KNOB_BLEND)), last,
                   live, refused_total(), outside, box, (unsigned long)pools_digest());
    return g.line;
}

static const page_hooks_t PARTICLES_TOPIC = {
    build_effects, paint_effects, event_effects, hotspots_effects,
    leave_effects, advance_effects, NULL, NULL};

enum { VIEW_PARTICLES, VIEW_RELIEF, VIEW_TARGET, VIEWS };
static const char *const VIEW_LABELS[VIEWS] = {"PARTICLES", "RELIEF", "TARGET"};
static topic_views_t views = {
    .labels = VIEW_LABELS, .count = VIEWS, .tag = TAG_EFFECTS_VIEWS};

static const page_hooks_t *active_topic(void)
{
    switch (views.selected) {
    case VIEW_RELIEF:
        return &RELIEF_TOPIC;
    case VIEW_TARGET:
        return &TARGET_TOPIC;
    default:
        return &PARTICLES_TOPIC;
    }
}

/* The selected EFFECTS topic, including during device-scale rebuilds. */
const char *effects_view_label(void)
{
    return VIEW_LABELS[views.selected];
}

/* Top-level entry selects PARTICLES; device-scale leave preserves the view. */
void effects_view_reset(void)
{
    topic_views_reset(&views, 1);
}

static int effects_build_page(int parent)
{
    if (topic_views_build(&views, parent) != 0)
        return -1;
    return active_topic()->build(parent);
}

static void paint_page(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    const page_hooks_t *topic = active_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE) {
        topic_views_paint(target, prepare, &views, node, cell);
        return;
    }
    if (topic->paint != NULL)
        topic->paint(target, prepare, index, node, cell);
}

static int event_page(size_t index, int cell, const rmgui_input_t *in)
{
    const page_hooks_t *topic = active_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE)
        return topic_views_event(&views, cell, in, topic);
    return topic->event != NULL ? topic->event(index, cell, in) : 0;
}

static int hotspots_page(void)
{
    const page_hooks_t *topic = active_topic();
    if (topic_views_hotspots(&views) != 0)
        return -1;
    return topic->hotspots != NULL ? topic->hotspots() : 0;
}

static void leave_page(void)
{
    const page_hooks_t *topic = active_topic();
    if (topic->leave != NULL)
        topic->leave();
    topic_views_reset(&views, 0);
}

static unsigned advance_page(uint16_t dt_ms)
{
    const page_hooks_t *topic = active_topic();
    return topic->advance != NULL ? topic->advance(dt_ms) : 0;
}

static int context_page(int x, int y)
{
    const page_hooks_t *topic = active_topic();
    return topic->context != NULL ? topic->context(x, y) : 0;
}

static int command_page(int command)
{
    const page_hooks_t *topic = active_topic();
    return topic->command != NULL ? topic->command(command) : 0;
}

/* EFFECTS mounts and forwards only its selected topic. */
const page_hooks_t EFFECTS_PAGE = {
    effects_build_page, paint_page, event_page, hotspots_page,
    leave_page, advance_page, context_page, command_page};
