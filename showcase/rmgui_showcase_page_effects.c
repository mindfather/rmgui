/*
 * rmgui_showcase_page_effects.c — the EFFECTS exhibit page: particle.h pools
 * and backdrop.h fields. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 *
 * The page body is a stage over a stylized backdrop built from the colour
 * scheme in force: a radial light and vignette, a noise nebula and grain,
 * and two parallax star tiles that follow the pointer through springs, plus
 * a glow under the pointer. Confetti bursts from its button (its count,
 * gravity, drag, spread, shape and blend are the knob buttons beside it),
 * sparks burst from theirs, a press on the stage bursts sparks at the
 * pointer and a drag sprays them, and the trail follows the pointer. Drift
 * scrolls the nebula and the stars on the clock. A readout names every
 * value.
 *
 * Everything that moves is a function of the input sequence and the showcase
 * clock. The pointer emitters (trail, drag sparks) fire at every clock
 * multiple of TICK_MS within POINTER_WINDOW_MS of the pointer's last move,
 * and the advance hook splits its step at those instants, so any split of
 * an advance paints the same bytes. The generator is seeded from
 * rmgui_showcase_seed plus the Seed button's presses. Particles paint only
 * inside the page body. The backdrop cache and the two tiles live while the
 * page does: allocated when the page is entered (the cache when the body is
 * first painted), freed when it is left.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The exhibit cells. The buttons come first, in hotspot order: the actions,
 * then one knob per confetti parameter (CELL_KNOB + knob). */
enum {
    CELL_CONFETTI,
    CELL_SPARKS,
    CELL_TRAIL,
    CELL_DRIFT,
    CELL_SEED,
    CELL_KNOB,
    CELL_BUTTON_COUNT = CELL_KNOB + 6,
    CELL_STAGE = CELL_BUTTON_COUNT,
    CELL_READOUT,
    /* The page body's root: paints the backdrop, first in the body. */
    CELL_BACKDROP,
    /* Paints last in the page body: the particles. */
    CELL_TOP,
    CELL_COUNT,
    /* Container ids start here: node_id(TAG_EXHIBIT, CONTAINER_BASE + n). */
    CONTAINER_BASE = 64
};

/* The confetti burst's parameters, each cycled by its knob button. */
enum { KNOB_COUNT, KNOB_GRAVITY, KNOB_DRAG, KNOB_SPREAD, KNOB_SHAPE, KNOB_MODE, KNOBS };

typedef char rmgui_effects_knob_per_cell[CELL_BUTTON_COUNT - CELL_KNOB == KNOBS ? 1 : -1];

static const char *const CELL_NAMES[CELL_COUNT] = {
    "confetti", "sparks", "trail",  "drift", "seed",  "count",   "gravity", "drag",
    "spread",   "shape",  "blend",  "stage", "readout", "backdrop", "top"};

static const char *const ACTION_LABELS[CELL_KNOB] = {"Confetti", "Sparks", "Trail", "Drift",
                                                     "Seed"};

static const size_t COUNTS[] = {160, 48, 256};
static const int32_t GRAVITIES[] = {900, 300, 0, -400};
static const uint16_t DRAGS[] = {300, 0, 900};
static const int SPREADS_DEG[] = {30, 90, 180};
static const int KNOB_SIZES[KNOBS] = {3, 4, 3, 3, 3, 2};

#define SHAPE_PREFIX (sizeof "RMGUI_PARTICLE_SHAPE_" - 1u)
#define MODE_PREFIX (sizeof "RMGUI_DRAW_MODE_" - 1u)
#define EASE_PREFIX (sizeof "RMGUI_MOTION_EASE_" - 1u)

/* Pools, slots. */
#define CONFETTI_CAP 256
#define SPARKS_CAP 128
#define TRAIL_CAP 96

/* Geometry, px. */
#define BUTTON_MIN_W 88
#define STAGE_MIN_W 360
#define STAGE_MIN_H 96
#define READOUT_W 328
#define READOUT_LINES 16
#define READOUT_PAD 6
#define TILE_PX 256
#define GLOW_RADIUS 150

/* The pointer emitters fire at every clock multiple of TICK_MS no later
 * than POINTER_WINDOW_MS after the pointer's last move. */
#define TICK_MS 12u
#define POINTER_WINDOW_MS 48u
#define STREAK_MS 18
#define SPARKS_BURST 96
#define STAGE_BURST 40
#define DRAG_SPARKS 6
/* The pointer's parallax springs, and the drift: noise and star offsets
 * move one px per that many ms of drift. */
#define PARALLAX_K 90
#define PARALLAX_C 19
#define NOISE_X_MS 40u
#define NOISE_Y_MS 110u
#define FAR_X_MS 80u
#define FAR_Y_MS 160u

static const rmgui_particle_physics_t EMBER = {0, 1600, 768};
static const rmgui_particle_physics_t STILL = {0, 0, 1024};

/* What a cache or tile set was built from. */
typedef struct {
    uint64_t generation; /* g.style_generation */
    uint32_t seed;
    int w, h, noise_x, noise_y;
    int valid;
} look_key_t;

/* Page state: entered with the page, dropped when it is left. The pools and
 * palettes are static storage; the cache and tiles are rmgui_fb_t blocks the
 * page owns. */
static struct {
    int entered;
    rmgui_button_t buttons[CELL_BUTTON_COUNT];
    rmgui_particle_t confetti[CONFETTI_CAP];
    rmgui_particle_t sparks[SPARKS_CAP];
    rmgui_particle_t trail[TRAIL_CAP];
    rmgui_motion_rng_t rng;
    uint32_t rng_from;   /* the g.seed the generator derives from */
    uint32_t seed_bumps; /* Seed presses since */
    size_t confetti_spawned;
    unsigned long confetti_refused, sparks_refused, trail_refused;
    int knob[KNOBS];
    int trail_on, drift_on, dragging;
    uint32_t drift_ms;
    /* The pointer emitters: armed by a move, firing through `*_until`, at
     * the pointer's last position. */
    int trail_armed, drag_armed;
    uint32_t trail_until, drag_until;
    int pointer_known, emit_x, emit_y;
    rmgui_motion_spring_t px, py; /* the pointer in the body, px Q16 */
    /* The look: palettes, particle colours and tiles follow the style and
     * the seed; the cache also follows the body's size and the drift. */
    look_key_t look, cached;
    rmgui_backdrop_palette_t base, nebula, grain, halo, glow;
    rmgui_color_t confetti_colors[RMGUI_PARTICLE_COLORS_MAX];
    rmgui_color_t spark_colors[3], trail_colors[2];
    int light; /* the surface is light: sparks, trail and glow paint OVER */
    rmgui_fb_t cache, far, near;
    /* Written by the last paint: spark heads the sparks' paint brightened. */
    int lit;
    uint32_t head_sum[SPARKS_CAP];
    uint8_t head_seen[SPARKS_CAP];
    /* The tree: where each cell was built this frame. */
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
} fx;

/* ------------------------------------------------------------ the values */

static int page_is_live(void)
{
    return g.ready && fx.entered && PAGES[g.page].hooks == &EFFECTS_PAGE;
}

/* The page body's visible rect: where the backdrop and particles paint. */
static rmgui_rect_t body_clip(void)
{
    const rmgui_layout_snapshot_node_t *root;
    rmgui_rect_t none = {0, 0, 0, 0};
    if (!fx.built[CELL_BACKDROP])
        return none;
    root = rmgui_layout_snapshot_node(&g.kernel, fx.nodes[CELL_BACKDROP]);
    return root != NULL ? rmgui_rect_intersect(root->rect, root->clip) : none;
}

static uint32_t page_seed(void)
{
    return g.seed + fx.seed_bumps;
}

/* ⌊v / 65536⌋ for any int32. */
static int floor_px(int32_t v)
{
    int64_t q = (int64_t)v;
    return (int)(q >= 0 ? q / 65536 : -((-q + 65535) / 65536));
}

/* ⌊a / b⌋ for b > 0. */
static int floor_div(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static int live_count(const rmgui_particle_t *pool, size_t capacity)
{
    size_t i;
    int n = 0;
    for (i = 0; i < capacity; ++i)
        n += pool[i].life_ms != 0;
    return n;
}

/* Sparks, the trail and the pointer glow add light on a dark surface and
 * ink over a light one. */
static rmgui_draw_mode_t ink_mode(void)
{
    return fx.light ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

static rmgui_draw_mode_t confetti_mode(void)
{
    return fx.knob[KNOB_MODE] == 0 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

static rmgui_particle_shape_t confetti_shape(void)
{
    static const rmgui_particle_shape_t SHAPES[] = {
        RMGUI_PARTICLE_SHAPE_RECT, RMGUI_PARTICLE_SHAPE_STREAK, RMGUI_PARTICLE_SHAPE_DOT};
    return SHAPES[fx.knob[KNOB_SHAPE]];
}

static rmgui_particle_physics_t confetti_physics(void)
{
    rmgui_particle_physics_t p = {0, GRAVITIES[fx.knob[KNOB_GRAVITY]],
                                  DRAGS[fx.knob[KNOB_DRAG]]};
    return p;
}

/* The parallax and drift offsets of the far and near star tiles. */
static void parallax(int *far_x, int *far_y, int *near_x, int *near_y)
{
    int x = floor_px(fx.px.value_q16);
    int y = floor_px(fx.py.value_q16);
    *far_x = floor_div(x, 16) + (int)(fx.drift_ms / FAR_X_MS);
    *far_y = floor_div(y, 16) + (int)(fx.drift_ms / FAR_Y_MS);
    *near_x = floor_div(x, 8) + (int)(fx.drift_ms / (FAR_X_MS / 2));
    *near_y = floor_div(y, 8) + (int)(fx.drift_ms / (FAR_Y_MS / 2));
}

/* 1 when the pointer is over the page body; its position then. */
static int glow_at(int *x, int *y)
{
    rmgui_rect_t body = body_clip();
    if (!g.pointer_inside || !rect_contains(body, g.pointer_x, g.pointer_y))
        return 0;
    *x = g.pointer_x;
    *y = g.pointer_y;
    return 1;
}

/* 1 while `spring` is off its target or moving: a copy stepped by 1 ms
 * reports a change exactly then. */
static int spring_moving(const rmgui_motion_spring_t *spring)
{
    rmgui_motion_spring_t probe = *spring;
    return rmgui_motion_spring_step(&probe, 1);
}

static int emitting_at(uint32_t clock_ms)
{
    return (fx.trail_on && fx.trail_armed && clock_ms <= fx.trail_until) ||
           (fx.dragging && fx.drag_armed && clock_ms <= fx.drag_until);
}

static int effects_moving(void)
{
    uint32_t next = (g.clock_ms / TICK_MS + 1) * TICK_MS;
    return live_count(fx.confetti, CONFETTI_CAP) > 0 || live_count(fx.sparks, SPARKS_CAP) > 0 ||
           live_count(fx.trail, TRAIL_CAP) > 0 || spring_moving(&fx.px) ||
           spring_moving(&fx.py) || fx.drift_on || emitting_at(next);
}

/* --------------------------------------------------------------- the seed */

static void reseed(void)
{
    SHOW(rmgui_motion_rng_seed)(&fx.rng, page_seed());
}

/* The generator follows rmgui_showcase_seed before its next use; a changed
 * seed drops the Seed presses counted on top of the old one. */
static void sync_seed(void)
{
    if (fx.rng_from == g.seed)
        return;
    fx.rng_from = g.seed;
    fx.seed_bumps = 0;
    reseed();
}

/* --------------------------------------------------------------- the look */

static rmgui_color_t with_alpha(rmgui_color_t c, uint8_t a)
{
    c.a = a;
    return c;
}

static int is_light(rmgui_color_t c)
{
    return (299 * c.r + 587 * c.g + 114 * c.b) / 1000 >= 128;
}

/* The scheme's colour for source text in `role`: its vivid accents. */
static int syntax_color(rmgui_style_syntax_t role, rmgui_color_t *out)
{
    return rmgui_style_scheme_syntax(g.scheme, role, out);
}

static int build_colors(void)
{
    static const rmgui_style_syntax_t ROLES[6] = {
        RMGUI_STYLE_SYNTAX_KEYWORD, RMGUI_STYLE_SYNTAX_TYPE,   RMGUI_STYLE_SYNTAX_FUNCTION,
        RMGUI_STYLE_SYNTAX_STRING,  RMGUI_STYLE_SYNTAX_NUMBER, RMGUI_STYLE_SYNTAX_PREPROCESSOR};
    const rmgui_style_colors_t *c = &g.style.colors;
    size_t i;

    fx.confetti_colors[0] = with_alpha(c->focus, 255);
    fx.confetti_colors[1] = with_alpha(c->text, 255);
    for (i = 0; i < 6; ++i)
        if (syntax_color(ROLES[i], &fx.confetti_colors[2 + i]) != 0)
            return -1;
    fx.spark_colors[0] = with_alpha(c->focus, 255);
    fx.spark_colors[1] = fx.confetti_colors[6]; /* NUMBER */
    fx.spark_colors[2] = with_alpha(c->text, 255);
    fx.trail_colors[0] = with_alpha(c->focus, 255);
    fx.trail_colors[1] = fx.confetti_colors[3]; /* TYPE */
    fx.light = is_light(c->surface);
    return 0;
}

static int palette(rmgui_backdrop_palette_t *out, const rmgui_backdrop_stop_t *stops,
                   size_t count)
{
    return SHOW(rmgui_backdrop_palette)(out, stops, count);
}

/* Every palette from the scheme's colours: the base field runs from the
 * surface (stop 0) to a vignette; the nebula and the halo tint toward the
 * focus colour; the grain is faint text. */
static int build_palettes(void)
{
    const rmgui_style_colors_t *c = &g.style.colors;
    rmgui_color_t surface = with_alpha(c->surface, 255);
    rmgui_color_t rim = rmgui_motion_mix_color(surface, (rmgui_color_t){0, 0, 0, 255},
                                               RMGUI_MOTION_ONE * 2 / 5);
    rmgui_backdrop_stop_t base[3] = {{0, surface}, {120, surface}, {255, rim}};
    rmgui_backdrop_stop_t nebula[4] = {{0, with_alpha(c->focus, 0)},
                                       {110, with_alpha(c->focus, 0)},
                                       {185, with_alpha(c->focus, 48)},
                                       {255, with_alpha(fx.confetti_colors[2], 84)}};
    rmgui_backdrop_stop_t grain[2] = {{200, with_alpha(c->text, 0)},
                                      {255, with_alpha(c->text, 22)}};
    rmgui_backdrop_stop_t halo[2] = {{0, with_alpha(c->focus, 64)}, {255, with_alpha(c->focus, 0)}};
    rmgui_backdrop_stop_t glow[3] = {{0, with_alpha(c->focus, fx.light ? 70 : 130)},
                                     {90, with_alpha(c->focus, fx.light ? 30 : 48)},
                                     {255, with_alpha(c->focus, 0)}};

    return palette(&fx.base, base, 3) != 0 || palette(&fx.nebula, nebula, 4) != 0 ||
                   palette(&fx.grain, grain, 2) != 0 || palette(&fx.halo, halo, 2) != 0 ||
                   palette(&fx.glow, glow, 3) != 0
               ? -1
               : 0;
}

/* One star pixel, premultiplied, kept where a brighter one already is. */
static void star_pixel(rmgui_fb_t *tile, int x, int y, rmgui_color_t c, int a)
{
    uint8_t *p;
    x = ((x % TILE_PX) + TILE_PX) % TILE_PX;
    y = ((y % TILE_PX) + TILE_PX) % TILE_PX;
    p = tile->pixels + ((size_t)y * TILE_PX + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
    if (a <= p[3])
        return;
    p[0] = (uint8_t)((c.r * a + 127) / 255);
    p[1] = (uint8_t)((c.g * a + 127) / 255);
    p[2] = (uint8_t)((c.b * a + 127) / 255);
    p[3] = (uint8_t)a;
}

/* A field of `count` stars; a near star is a 2x2 core with a faint cross. */
static void paint_stars(rmgui_fb_t *tile, rmgui_motion_rng_t *rng, int count, int near)
{
    int i;
    rmgui_fb_clear(tile, (rmgui_color_t){0, 0, 0, 0});
    for (i = 0; i < count; ++i) {
        uint32_t r = rmgui_motion_rng_next(rng);
        int x = (int)(r % TILE_PX);
        int y = (int)((r >> 8) % TILE_PX);
        int a = near ? 170 + (int)((r >> 16) % 70) : 60 + (int)((r >> 16) % 110);
        rmgui_color_t c = (r >> 24) % 5 == 0 ? g.style.colors.focus
                          : (r >> 24) % 5 == 1 ? fx.confetti_colors[2]
                                               : g.style.colors.text;
        star_pixel(tile, x, y, c, a);
        if (!near)
            continue;
        star_pixel(tile, x + 1, y, c, a);
        star_pixel(tile, x, y + 1, c, a);
        star_pixel(tile, x + 1, y + 1, c, a);
        star_pixel(tile, x - 1, y, c, a / 3);
        star_pixel(tile, x + 2, y + 1, c, a / 3);
        star_pixel(tile, x, y - 1, c, a / 3);
        star_pixel(tile, x + 1, y + 2, c, a / 3);
    }
}

/* The colours, palettes and star tiles for the style and seed in force;
 * 0, or -1 with the diagnostic set. */
static int sync_look(void)
{
    rmgui_motion_rng_t stars;

    if (fx.look.valid && fx.look.generation == g.style_generation &&
        fx.look.seed == page_seed())
        return 0;
    fx.look.valid = 0;
    if (build_colors() != 0 || build_palettes() != 0) {
        note_diagnostic("the effects page could not build its palettes");
        return -1;
    }
    rmgui_motion_rng_seed(&stars, page_seed() ^ 0x5eed5eedu);
    paint_stars(&fx.far, &stars, 110, 0);
    paint_stars(&fx.near, &stars, 26, 1);
    fx.look.generation = g.style_generation;
    fx.look.seed = page_seed();
    fx.look.valid = 1;
    return 0;
}

static int isqrt(int64_t v)
{
    int64_t r = 0;
    int64_t bit = (int64_t)1 << 62;
    while (bit > v)
        bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (int)r;
}

/* The body-sized backdrop cache: the base radial (opaque), the nebula and
 * grain noise at the drift's offset, and the halo. 0, or -1 with the
 * diagnostic set. */
static int sync_cache(int w, int h)
{
    int nx = (int)(fx.drift_ms / NOISE_X_MS);
    int ny = (int)(fx.drift_ms / NOISE_Y_MS);
    rmgui_rect_t all = {0, 0, w, h};
    int cx = w / 2;
    int cy = h / 3;

    if (fx.cached.valid && fx.cached.generation == fx.look.generation &&
        fx.cached.seed == fx.look.seed && fx.cached.w == w && fx.cached.h == h &&
        fx.cached.noise_x == nx && fx.cached.noise_y == ny)
        return 0;
    fx.cached.valid = 0;
    if ((fx.cache.width != w || fx.cache.height != h) &&
        SHOW(rmgui_fb_resize)(&fx.cache, w, h) != 0) {
        note_diagnostic("the effects page could not allocate its backdrop cache");
        return -1;
    }
    SHOW(rmgui_backdrop_radial)(&fx.cache, all, cx, cy,
                                isqrt((int64_t)cx * cx + (int64_t)(h - cy) * (h - cy)) + 1,
                                &fx.base, RMGUI_DRAW_MODE_OVER);
    SHOW(rmgui_backdrop_noise)(&fx.cache, all, fx.look.seed, 7, nx, ny, &fx.nebula,
                               RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_noise(&fx.cache, all, fx.look.seed ^ 0x9e3779b9u, 2, 2 * nx, 2 * ny,
                         &fx.grain, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_radial(&fx.cache, all, cx, h / 5, h, &fx.halo, RMGUI_DRAW_MODE_OVER);
    fx.cached = fx.look;
    fx.cached.w = w;
    fx.cached.h = h;
    fx.cached.noise_x = nx;
    fx.cached.noise_y = ny;
    fx.cached.valid = 1;
    return 0;
}

/* ------------------------------------------------------------- lifetime */

static void leave_effects(void)
{
    SHOW(rmgui_fb_free)(&fx.cache);
    rmgui_fb_free(&fx.far);
    rmgui_fb_free(&fx.near);
    memset(&fx, 0, sizeof fx);
}

/* Page entry: the tiles, every pool free, the springs at rest, the
 * generator seeded. */
static int enter_effects(void)
{
    memset(&fx, 0, sizeof fx);
    if (SHOW(rmgui_fb_alloc)(&fx.far, TILE_PX, TILE_PX) != 0 ||
        rmgui_fb_alloc(&fx.near, TILE_PX, TILE_PX) != 0) {
        leave_effects();
        note_diagnostic("the effects page's star tiles could not be allocated");
        return -1;
    }
    if (SHOW(rmgui_motion_spring_init)(&fx.px, 0, PARALLAX_K, PARALLAX_C) != 0 ||
        rmgui_motion_spring_init(&fx.py, 0, PARALLAX_K, PARALLAX_C) != 0) {
        leave_effects();
        note_diagnostic("an effects page spring was refused");
        return -1;
    }
    fx.rng_from = g.seed;
    reseed();
    fx.entered = 1;
    return 0;
}

/* ----------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &fx.nodes[cell]) != 0)
        return -1;
    fx.built[cell] = 1;
    return 0;
}

static int add_box(int parent, unsigned serial, rmgui_layout_node_kind_t kind, int w,
                   unsigned flex, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial), kind);
    node.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? MARGIN : ROW_GAP;
    node.preferred_w = w;
    node.min_w = 0;
    node.flex = flex;
    node.align = kind == RMGUI_LAYOUT_NODE_KIND_VBOX ? RMGUI_LAYOUT_ALIGN_STRETCH
                                                     : RMGUI_LAYOUT_ALIGN_START;
    if (kind == RMGUI_LAYOUT_NODE_KIND_HBOX)
        node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    return node_append(&node, parent, out_index);
}

/* The label button `cell` shows for knob value `value` (the action's own
 * label for an action). */
static const char *button_label(int cell, int value, char *out, size_t cap)
{
    int knob = cell - CELL_KNOB;
    if (cell < CELL_KNOB)
        return ACTION_LABELS[cell];
    switch (knob) {
    case KNOB_COUNT:
        (void)snprintf(out, cap, "Count %zu", COUNTS[value]);
        break;
    case KNOB_GRAVITY:
        (void)snprintf(out, cap, "Gravity %ld", (long)GRAVITIES[value]);
        break;
    case KNOB_DRAG:
        (void)snprintf(out, cap, "Drag %u", (unsigned)DRAGS[value]);
        break;
    case KNOB_SPREAD:
        (void)snprintf(out, cap, "Spread %d", SPREADS_DEG[value]);
        break;
    case KNOB_SHAPE:
        (void)snprintf(out, cap, "Shape %s",
                       name_tail(name_of(PARTICLE_SHAPE_NAMES, NAMES_COUNT(PARTICLE_SHAPE_NAMES),
                                         value),
                                 SHAPE_PREFIX));
        break;
    default:
        (void)snprintf(out, cap, "Blend %s",
                       name_tail(name_of(DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES), value),
                                 MODE_PREFIX));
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
    int w = BUTTON_MIN_W;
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
    node.preferred_h = TOGGLE_H;
    node.focusable = 1;
    return add_cell(&node, parent, cell);
}

static int build_stage(int parent)
{
    size_t column = 0;
    size_t row = 0;
    int cell;
    rmgui_layout_node_t stage =
        node_new(node_id(TAG_EXHIBIT, CELL_STAGE), RMGUI_LAYOUT_NODE_KIND_FIXED);

    stage.preferred_h = STAGE_MIN_H;
    stage.min_w = 0;
    stage.flex = 1;
    if (add_box(parent, 2, RMGUI_LAYOUT_NODE_KIND_VBOX, STAGE_MIN_W, 1, &column) != 0 ||
        add_paragraph((int)column,
                      "Confetti and Sparks burst from their buttons, a press or drag "
                      "on the stage sprays sparks, Trail follows the pointer. The "
                      "backdrop is built from the colour scheme; Drift scrolls it.",
                      -1, 1, 0, 0) != 0 ||
        add_cell(&stage, (int)column, CELL_STAGE) != 0 ||
        add_box((int)column, 3, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0)
        return -1;
    for (cell = 0; cell < CELL_KNOB; ++cell)
        if (add_button((int)row, cell) != 0)
            return -1;
    if (add_box((int)column, 4, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0)
        return -1;
    for (cell = CELL_KNOB; cell < CELL_BUTTON_COUNT; ++cell)
        if (add_button((int)row, cell) != 0)
            return -1;
    return 0;
}

static int build_effects(int parent)
{
    size_t row = 0;
    size_t side = 0;
    rmgui_layout_node_t root =
        node_new(node_id(TAG_EXHIBIT, CELL_BACKDROP), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t columns =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t top = node_new(node_id(TAG_EXHIBIT, CELL_TOP), RMGUI_LAYOUT_NODE_KIND_FIXED);

    if (!fx.entered && enter_effects() != 0)
        return -1;
    memset(fx.built, 0, sizeof fx.built);
    root.flex = 1;
    root.min_w = 0;
    root.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root.pad_l = root.pad_t = root.pad_r = root.pad_b = MARGIN;
    /* The stage column takes the body's height and the width the readout
     * leaves; the readout keeps its own height. */
    columns.gap = MARGIN;
    columns.flex = 1;
    columns.min_w = 0;
    columns.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    readout.preferred_w = READOUT_W;
    readout.preferred_h = READOUT_LINES * rmgui_font_line_height(SHEET_FONT_PX) + 2 * READOUT_PAD;
    /* One pixel, so it is published and painted: last in the body's paint
     * order. */
    top.preferred_w = 1;
    top.preferred_h = 1;
    if (add_cell(&root, parent, CELL_BACKDROP) != 0 ||
        node_append(&columns, (int)fx.nodes[CELL_BACKDROP], &row) != 0 ||
        build_stage((int)row) != 0 ||
        add_box((int)row, 5, RMGUI_LAYOUT_NODE_KIND_VBOX, READOUT_W, 0, &side) != 0 ||
        add_cell(&readout, (int)side, CELL_READOUT) != 0)
        return -1;
    return add_cell(&top, (int)fx.nodes[CELL_BACKDROP], CELL_TOP);
}

/* ---------------------------------------------------------------- paint */

static void paint_backdrop(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_rect_t body = rmgui_rect_intersect(node->rect, node->clip);
    int far_x, far_y, near_x, near_y, gx, gy;

    if (body.w <= 0 || body.h <= 0)
        return;
    sync_seed();
    if (sync_look() != 0 || sync_cache(body.w, body.h) != 0)
        return;
    parallax(&far_x, &far_y, &near_x, &near_y);
    SHOW(rmgui_fb_blit)(&g.fb, &fx.cache, body.x, body.y);
    SHOW(rmgui_backdrop_tile)(&g.fb, body, &fx.far, far_x, far_y, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile(&g.fb, body, &fx.near, near_x, near_y, RMGUI_DRAW_MODE_OVER);
    if (glow_at(&gx, &gy))
        rmgui_backdrop_radial(&g.fb, body, gx, gy, GLOW_RADIUS, &fx.glow, ink_mode());
}

static rmgui_style_states_t button_states(int cell)
{
    unsigned states = fx.buttons[cell].states;
    if ((cell == CELL_TRAIL && fx.trail_on) || (cell == CELL_DRIFT && fx.drift_on))
        states |= RMGUI_STYLE_STATE_SELECTED;
    return (rmgui_style_states_t)states;
}

static void paint_button(const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    char label[32];
    int value = cell < CELL_KNOB ? 0 : fx.knob[cell - CELL_KNOB];

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, button_states(cell), &rs) != 0)
        return;
    rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                       button_label(cell, value, label, sizeof label));
}

static void paint_stage(const rmgui_layout_snapshot_node_t *node)
{
    static const char HINT[] = "press or drag here: sparks";
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    rmgui_color_t edge = g.style.colors.border;

    edge.a = 90;
    if (rect_inside(node->rect, node->clip))
        rmgui_draw_rect(&g.fb, node->rect, edge);
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x + 6,
                     node->rect.y + node->rect.h - line_h - 4, HINT, strlen(HINT), SHEET_FONT_PX,
                     g.style.colors.text_dim);
}

/* The sparks, and how many of their heads their paint brightened. */
static void paint_sparks(rmgui_rect_t clip)
{
    rmgui_rect_t in = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    size_t i;

    for (i = 0; i < SPARKS_CAP; ++i) {
        int x = floor_px(fx.sparks[i].x_q16);
        int y = floor_px(fx.sparks[i].y_q16);
        const uint8_t *p;
        fx.head_seen[i] = fx.sparks[i].life_ms != 0 && rect_contains(in, x, y);
        if (!fx.head_seen[i])
            continue;
        p = g.fb.pixels + ((size_t)y * (size_t)g.fb.width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
        fx.head_sum[i] = (uint32_t)p[0] + p[1] + p[2];
    }
    rmgui_particle_paint(&g.fb, clip, fx.sparks, SPARKS_CAP, ink_mode(),
                         RMGUI_MOTION_EASE_OUT_QUAD, STREAK_MS);
    fx.lit = 0;
    for (i = 0; i < SPARKS_CAP; ++i) {
        int x = floor_px(fx.sparks[i].x_q16);
        int y = floor_px(fx.sparks[i].y_q16);
        const uint8_t *p;
        if (!fx.head_seen[i])
            continue;
        p = g.fb.pixels + ((size_t)y * (size_t)g.fb.width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
        fx.lit += (uint32_t)p[0] + p[1] + p[2] > fx.head_sum[i];
    }
}

static void paint_top(void)
{
    rmgui_rect_t clip = body_clip();

    SHOW(rmgui_particle_paint)(&g.fb, clip, fx.confetti, CONFETTI_CAP, confetti_mode(),
                               RMGUI_MOTION_EASE_IN_QUAD, STREAK_MS);
    rmgui_particle_paint(&g.fb, clip, fx.trail, TRAIL_CAP, ink_mode(), RMGUI_MOTION_EASE_LINEAR,
                         0);
    paint_sparks(clip);
}

/* -------------------------------------------------------------- readout */

static void readout_line(const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x + READOUT_PAD,
                     node->rect.y + READOUT_PAD + row * rmgui_font_line_height(SHEET_FONT_PX),
                     text, strlen(text), SHEET_FONT_PX,
                     row == 0 ? g.style.colors.text_dim : g.style.colors.text);
}

static void readout_names(const rmgui_layout_snapshot_node_t *node, int row,
                          const shown_line_t *line)
{
    shown_line_paint(line, node->rect, node->clip, node->rect.x + READOUT_PAD,
                     node->rect.y + READOUT_PAD + row * rmgui_font_line_height(SHEET_FONT_PX),
                     g.style.colors.text);
}

/* "<pool> <SHAPE> <MODE> fade <EASE>", every name recorded when painted. */
static void readout_pool(const rmgui_layout_snapshot_node_t *node, int row, const char *pool,
                         rmgui_particle_shape_t shape, rmgui_draw_mode_t mode,
                         rmgui_motion_ease_t fade)
{
    shown_line_t line;
    memset(&line, 0, sizeof line);
    shown_line_printf(&line, "%s ", pool);
    shown_line_name(&line, PARTICLE_SHAPE_NAMES, NAMES_COUNT(PARTICLE_SHAPE_NAMES), (int)shape,
                    SHAPE_PREFIX);
    shown_line_printf(&line, " ");
    shown_line_name(&line, DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES), (int)mode, MODE_PREFIX);
    shown_line_printf(&line, " fade ");
    shown_line_name(&line, MOTION_EASE_NAMES, NAMES_COUNT(MOTION_EASE_NAMES), (int)fade,
                    EASE_PREFIX);
    readout_names(node, row, &line);
}

static void readout_counts(const rmgui_layout_snapshot_node_t *node)
{
    char line[96];
    rmgui_motion_rng_t peek = fx.rng;

    (void)snprintf(line, sizeof line, "clock %lu ms  moving %d  drift %s",
                   (unsigned long)g.clock_ms, effects_moving(), fx.drift_on ? "on" : "off");
    readout_line(node, 0, line);
    (void)snprintf(line, sizeof line, "seed %lu  next draw %08lx", (unsigned long)page_seed(),
                   (unsigned long)SHOW(rmgui_motion_rng_next)(&peek));
    readout_line(node, 1, line);
    (void)snprintf(line, sizeof line, "confetti %d/%d  last +%zu  refused %lu",
                   live_count(fx.confetti, CONFETTI_CAP), CONFETTI_CAP, fx.confetti_spawned,
                   fx.confetti_refused);
    readout_line(node, 2, line);
    (void)snprintf(line, sizeof line, "sparks %d/%d  refused %lu",
                   live_count(fx.sparks, SPARKS_CAP), SPARKS_CAP, fx.sparks_refused);
    readout_line(node, 3, line);
    (void)snprintf(line, sizeof line, "trail %d/%d  %s  refused %lu",
                   live_count(fx.trail, TRAIL_CAP), TRAIL_CAP, fx.trail_on ? "on" : "off",
                   fx.trail_refused);
    readout_line(node, 4, line);
}

static void readout_look(const rmgui_layout_snapshot_node_t *node)
{
    char line[96];
    int far_x, far_y, near_x, near_y, gx, gy;

    parallax(&far_x, &far_y, &near_x, &near_y);
    (void)snprintf(line, sizeof line, "gravity %ld px/s2  drag %u/256 per s",
                   (long)GRAVITIES[fx.knob[KNOB_GRAVITY]], (unsigned)DRAGS[fx.knob[KNOB_DRAG]]);
    readout_line(node, 8, line);
    (void)snprintf(line, sizeof line, "spread +-%d deg  colours %d of %d",
                   SPREADS_DEG[fx.knob[KNOB_SPREAD]], RMGUI_PARTICLE_COLORS_MAX,
                   SHOW(RMGUI_PARTICLE_COLORS_MAX));
    readout_line(node, 9, line);
    (void)snprintf(line, sizeof line, "palettes of 2-4 stops (max %d)",
                   SHOW(RMGUI_BACKDROP_STOPS_MAX));
    readout_line(node, 10, line);
    (void)snprintf(line, sizeof line, "stop0 #%06lx  surface #%06lx",
                   (unsigned long)packed(fx.base.colors[0]),
                   (unsigned long)packed(g.style.colors.surface));
    readout_line(node, 11, line);
    (void)snprintf(line, sizeof line, "parallax far %d,%d  near %d,%d", far_x, far_y, near_x,
                   near_y);
    readout_line(node, 12, line);
    (void)snprintf(line, sizeof line, "noise offset %d,%d  cache %dx%d", fx.cached.noise_x,
                   fx.cached.noise_y, fx.cache.width, fx.cache.height);
    readout_line(node, 13, line);
    if (glow_at(&gx, &gy))
        (void)snprintf(line, sizeof line, "glow at %d,%d  r %d", gx, gy, GLOW_RADIUS);
    else
        (void)snprintf(line, sizeof line, "glow off: pointer outside");
    readout_line(node, 14, line);
    (void)snprintf(line, sizeof line, "stars 2 tiles %dx%d", TILE_PX, TILE_PX);
    readout_line(node, 15, line);
}

static void paint_readout(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_color_t panel = g.style.colors.surface;

    panel.a = 214;
    rmgui_draw_fill_rounded(&g.fb, node->rect, 6, panel);
    readout_counts(node);
    readout_pool(node, 5, "confetti", confetti_shape(), confetti_mode(), RMGUI_MOTION_EASE_IN_QUAD);
    readout_pool(node, 6, "sparks", RMGUI_PARTICLE_SHAPE_STREAK, ink_mode(),
                 RMGUI_MOTION_EASE_OUT_QUAD);
    readout_pool(node, 7, "trail", RMGUI_PARTICLE_SHAPE_DOT, ink_mode(), RMGUI_MOTION_EASE_LINEAR);
    readout_look(node);
}

static void paint_effects(size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!fx.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    if (cell < CELL_BUTTON_COUNT) {
        paint_button(node, cell);
        return;
    }
    switch (cell) {
    case CELL_BACKDROP:
        paint_backdrop(node);
        break;
    case CELL_STAGE:
        paint_stage(node);
        break;
    case CELL_READOUT:
        paint_readout(node);
        break;
    case CELL_TOP:
        paint_top();
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------------- emit */

static rmgui_particle_emitter_t emitter_at(int x, int y)
{
    rmgui_particle_emitter_t e;
    memset(&e, 0, sizeof e);
    e.x_q16 = x * RMGUI_MOTION_ONE;
    e.y_q16 = y * RMGUI_MOTION_ONE;
    return e;
}

/* Spawn into `pool`; the count refused is added to *refused. */
static size_t emit(rmgui_particle_t *pool, size_t capacity, const rmgui_particle_emitter_t *e,
                   size_t count, unsigned long *refused)
{
    size_t spawned = SHOW(rmgui_particle_emit)(pool, capacity, e, &fx.rng, count);
    *refused += (unsigned long)(count - spawned);
    return spawned;
}

/* The confetti burst: up from the top of `from`, across its width. */
static void emit_confetti(rmgui_rect_t from)
{
    rmgui_particle_emitter_t e = emitter_at(from.x + from.w / 2, from.y);

    e.spread_w = (uint16_t)from.w;
    e.spread_h = 4;
    e.angle_turns_q16 = -16384;
    e.angle_spread_q16 = SPREADS_DEG[fx.knob[KNOB_SPREAD]] * RMGUI_MOTION_ONE / 360;
    e.speed_min = 450;
    e.speed_max = 950;
    e.life_min_ms = 1400;
    e.life_max_ms = 2200;
    e.spin_rate_max = 90;
    e.w_min = 4;
    e.w_max = 6;
    e.h_min = 7;
    e.h_max = 10;
    e.shape = confetti_shape();
    e.color_count = RMGUI_PARTICLE_COLORS_MAX;
    memcpy(e.colors, fx.confetti_colors, sizeof e.colors);
    fx.confetti_spawned = emit(fx.confetti, CONFETTI_CAP, &e, COUNTS[fx.knob[KNOB_COUNT]],
                               &fx.confetti_refused);
}

/* Sparks in every direction from (x, y). */
static void emit_sparks(int x, int y, int32_t speed_min, int32_t speed_max, size_t count)
{
    rmgui_particle_emitter_t e = emitter_at(x, y);

    e.spread_w = 4;
    e.spread_h = 4;
    e.angle_spread_q16 = 32768;
    e.speed_min = speed_min;
    e.speed_max = speed_max;
    e.life_min_ms = 250;
    e.life_max_ms = 600;
    e.w_min = e.w_max = e.h_min = e.h_max = 1;
    e.shape = RMGUI_PARTICLE_SHAPE_STREAK;
    e.color_count = 3;
    memcpy(e.colors, fx.spark_colors, sizeof fx.spark_colors);
    (void)emit(fx.sparks, SPARKS_CAP, &e, count, &fx.sparks_refused);
}

static void emit_trail(int x, int y)
{
    rmgui_particle_emitter_t e = emitter_at(x, y);

    e.angle_spread_q16 = 32768;
    e.speed_max = 30;
    e.life_min_ms = 350;
    e.life_max_ms = 450;
    e.w_min = e.h_min = 3;
    e.w_max = e.h_max = 5;
    e.shape = RMGUI_PARTICLE_SHAPE_DOT;
    e.color_count = 2;
    memcpy(e.colors, fx.trail_colors, sizeof fx.trail_colors);
    (void)emit(fx.trail, TRAIL_CAP, &e, 1, &fx.trail_refused);
}

/* Emission uses the scheme's colours and the seed in force. */
static int ready_to_emit(void)
{
    sync_seed();
    return sync_look();
}

/* ----------------------------------------------------------------- time */

static void step_pools(uint16_t dt_ms)
{
    rmgui_particle_physics_t fall = confetti_physics();
    (void)SHOW(rmgui_particle_step)(fx.confetti, CONFETTI_CAP, &fall, dt_ms);
    (void)rmgui_particle_step(fx.sparks, SPARKS_CAP, &EMBER, dt_ms);
    (void)rmgui_particle_step(fx.trail, TRAIL_CAP, &STILL, dt_ms);
}

/* The pointer emitters' shot at clock time `tick`. */
static void emit_tick(uint32_t tick)
{
    if (ready_to_emit() != 0)
        return;
    if (fx.trail_on && fx.trail_armed && tick <= fx.trail_until)
        emit_trail(fx.emit_x, fx.emit_y);
    if (fx.dragging && fx.drag_armed && tick <= fx.drag_until)
        emit_sparks(fx.emit_x, fx.emit_y, 200, 700, DRAG_SPARKS);
}

/* Steps every value by dt_ms of the clock (g.clock_ms already includes it),
 * split at each pointer-emitter tick inside it. */
static unsigned advance_effects(uint16_t dt_ms)
{
    uint32_t end = g.clock_ms;
    uint32_t t = end - dt_ms;
    unsigned turns;

    if (!fx.entered)
        return 0;
    (void)SHOW(rmgui_motion_spring_step)(&fx.px, dt_ms);
    (void)rmgui_motion_spring_step(&fx.py, dt_ms);
    if (fx.drift_on)
        fx.drift_ms += dt_ms;
    for (turns = dt_ms / TICK_MS + 1u; turns > 0; --turns) {
        uint32_t tick = (t / TICK_MS + 1u) * TICK_MS;
        if (tick > end || !emitting_at(tick))
            break;
        step_pools((uint16_t)(tick - t));
        emit_tick(tick);
        t = tick;
    }
    step_pools((uint16_t)(end - t));
    return effects_moving() ? 1u : 0u;
}

/* ---------------------------------------------------------------- input */

/* A pointer move over the page: the parallax springs' target, and the armed
 * windows of the pointer emitters. A move to where the pointer already is
 * (a rebuild's replay) moves nothing. */
static void note_pointer(int x, int y)
{
    rmgui_rect_t body = body_clip();
    int bx = x - body.x;
    int by = y - body.y;

    if (fx.pointer_known && x == fx.emit_x && y == fx.emit_y)
        return;
    fx.pointer_known = 1;
    fx.emit_x = x;
    fx.emit_y = y;
    bx = bx < -32767 ? -32767 : bx > 32767 ? 32767 : bx;
    by = by < -32767 ? -32767 : by > 32767 ? 32767 : by;
    fx.px.target_q16 = bx * RMGUI_MOTION_ONE;
    fx.py.target_q16 = by * RMGUI_MOTION_ONE;
    if (fx.trail_on) {
        fx.trail_armed = 1;
        fx.trail_until = g.clock_ms + POINTER_WINDOW_MS;
    }
    if (fx.dragging) {
        fx.drag_armed = 1;
        fx.drag_until = g.clock_ms + POINTER_WINDOW_MS;
    }
}

static void cycle_knob(int knob)
{
    fx.knob[knob] = (fx.knob[knob] + 1) % KNOB_SIZES[knob];
}

static void activate(int cell, rmgui_rect_t r)
{
    switch (cell) {
    case CELL_CONFETTI:
        if (ready_to_emit() == 0)
            emit_confetti(r);
        break;
    case CELL_SPARKS:
        if (ready_to_emit() == 0)
            emit_sparks(r.x + r.w / 2, r.y + r.h / 2, 700, 1500, SPARKS_BURST);
        break;
    case CELL_TRAIL:
        fx.trail_on = !fx.trail_on;
        fx.trail_armed = 0;
        break;
    case CELL_DRIFT:
        fx.drift_on = !fx.drift_on;
        break;
    case CELL_SEED:
        sync_seed();
        ++fx.seed_bumps;
        reseed();
        break;
    default:
        cycle_knob(cell - CELL_KNOB);
        break;
    }
}

/* A press on the stage bursts sparks at the pointer and starts a drag: its
 * moves spray sparks until the release (or the pointer leaves). */
static int stage_event(rmgui_rect_t r, const rmgui_input_t *in)
{
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!rect_contains(r, in->u.pointer.x, in->u.pointer.y) || ready_to_emit() != 0)
            return 0;
        emit_sparks(in->u.pointer.x, in->u.pointer.y, 500, 1300, STAGE_BURST);
        fx.dragging = 1;
        fx.drag_armed = 0;
        return 1;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!fx.dragging)
            return 0;
        fx.dragging = 0;
        fx.drag_armed = 0;
        return 1;
    default:
        return 0;
    }
}

static int event_effects(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_rect_t r = node_rect(index);
    rmgui_input_result_t res;

    if (!fx.entered)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
        note_pointer(in->u.pointer.x, in->u.pointer.y);
    if (cell == CELL_STAGE)
        return stage_event(r, in);
    if (cell < 0 || cell >= CELL_BUTTON_COUNT)
        return 0;
    res = SHOW(rmgui_button_input)(&fx.buttons[cell], r, in);
    note_result(CELL_NAMES[cell], res);
    if (res.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        activate(cell, r);
    return res.consumed;
}

static int push_cell(int cell)
{
    const rmgui_layout_snapshot_node_t *node;
    if (!fx.built[cell])
        return 0;
    node = rmgui_layout_snapshot_node(&g.kernel, fx.nodes[cell]);
    if (node == NULL || !node->visible)
        return 0;
    return push_hotspot(CELL_NAMES[cell], CELL_NAMES[cell], g.page,
                        cell == CELL_BACKDROP ? body_clip() : node->rect);
}

static int hotspots_effects(void)
{
    int cell;
    for (cell = 0; cell <= CELL_BACKDROP; ++cell)
        if (cell != CELL_READOUT && push_cell(cell) != 0)
            return -1;
    return 0;
}

/* ------------------------------------------------------------- receipt */

/* FNV-1a of every confetti slot's fields. */
static uint32_t confetti_digest(void)
{
    uint32_t hash = 2166136261u;
    size_t i;

    for (i = 0; i < CONFETTI_CAP; ++i) {
        const rmgui_particle_t *p = &fx.confetti[i];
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

/* Live confetti whose position lies outside the page body. */
static int confetti_outside(void)
{
    rmgui_rect_t body = body_clip();
    size_t i;
    int n = 0;
    for (i = 0; i < CONFETTI_CAP; ++i)
        n += fx.confetti[i].life_ms != 0 &&
             !rect_contains(body, floor_px(fx.confetti[i].x_q16), floor_px(fx.confetti[i].y_q16));
    return n;
}

const char *rmgui_showcase_effects_line(void)
{
    char glow[32];
    int far_x, far_y, near_x, near_y, gx, gy;
    unsigned wake;

    if (!page_is_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    wake = rmgui_showcase_advance(0);
    parallax(&far_x, &far_y, &near_x, &near_y);
    if (glow_at(&gx, &gy))
        (void)snprintf(glow, sizeof glow, "%d,%d", gx, gy);
    else
        (void)snprintf(glow, sizeof glow, "off");
    (void)snprintf(
        g.line, sizeof g.line,
        "clock=%lu moving=%d wake=%u seed=%lu "
        "confetti=live:%d/%d,spawned:%zu,refused:%lu,out:%d,digest:%08lx "
        "sparks=live:%d/%d,lit:%d trail=live:%d/%d parallax=far:%d,%d,near:%d,%d glow=%s "
        "stop0=#%06lx surface=#%06lx",
        (unsigned long)g.clock_ms, effects_moving(), wake, (unsigned long)page_seed(),
        live_count(fx.confetti, CONFETTI_CAP), CONFETTI_CAP, fx.confetti_spawned,
        fx.confetti_refused, confetti_outside(), (unsigned long)confetti_digest(),
        live_count(fx.sparks, SPARKS_CAP), SPARKS_CAP, fx.lit, live_count(fx.trail, TRAIL_CAP),
        TRAIL_CAP, far_x, far_y, near_x, near_y, glow, (unsigned long)packed(fx.base.colors[0]),
        (unsigned long)packed(g.style.colors.surface));
    return g.line;
}

const page_hooks_t EFFECTS_PAGE = {build_effects, paint_effects, event_effects,
                                   hotspots_effects, leave_effects, advance_effects};
