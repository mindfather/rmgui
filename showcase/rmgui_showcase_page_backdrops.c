/*
 * rmgui_showcase_page_backdrops.c — the BACKDROPS exhibit page: backdrop.h
 * fields, palettes and tiles, animated with motion.h. Part of the showcase
 * host; see rmgui_showcase_internal.h.
 *
 * The page body is the scene, every technique layered: a cached radial
 * vignette, nebula and grain noise and a halo, two star tiles that follow
 * the pointer through springs (the near tile twice as far as the far one)
 * and a glow under the pointer. Over it, a grid of cards, each one
 * technique on its own canvas, painted by the calls its caption names.
 * Every palette is built from the colour scheme in force. Drift scrolls the
 * noise, the pattern tiles and the stars on the showcase clock.
 *
 * Everything is a function of the input sequence, the showcase clock, the
 * seed and the UI scale: every length is a dpx() of a logical one, and the
 * drift offsets advance one device px per that many ms scaled, so the drift
 * moves as far per second at every scale. The tiles live while the page
 * does (allocated on entry at the scale in force), the scene cache from the
 * scene's first paint; all are freed when the page is left.
 *
 * The scene's noise does not re-run rmgui_backdrop_noise over the whole
 * cache on every drift step: the nebula and the grain are each rendered
 * once, per style, seed and scale, into a seamless wrap tile (the value
 * noise cross-faded against itself one period along each axis, so the
 * edges match), and a drift step composes the cache from a cached ground
 * (the radial and the halo, which do not move) plus two tile blits at the
 * drift's offsets. The tiled field is periodic where the painter's is not;
 * that is the accepted cost of the composition. Measured as (Drift-on run
 * minus Drift-off run) over 300 --advance 40 frames at 1180x760, best of
 * 3, native and as the same host under node/wasm: the whole-cache redraw
 * this replaced cost 3.54 ms/frame native, 4.13 wasm; the tile composition
 * costs 1.76 native, 2.24 wasm. The budget this file is held to: a
 * Drift-on frame adds at most 2.5 ms native and 3 ms wasm over a Drift-off
 * frame.
 */
#include "rmgui_showcase_topics.h"
#include "rmgui_showcase_skin_internal.h"
#include "target_source_internal.h"

#include <stdio.h>
#include <string.h>

/* The exhibit cells: the grid's canvases in grid order, the Drift button,
 * the page body's root, then the panels under the controls and the cards. */
enum {
    CELL_RADIAL,
    CELL_NOISE,
    CELL_DRIFTING,
    CELL_PARALLAX,
    CELL_TILES,
    CELL_RAMPS,
    CELL_BLEND,
    CELL_GRID_COUNT,
    CELL_DRIFT = CELL_GRID_COUNT,
    /* The page body's root: paints the scene, first in the body, and hears
     * the pointer moves the cells over it miss. */
    CELL_SCENE,
    CELL_INTRO_CARD,
    /* Card i is CELL_CARD + i. */
    CELL_CARD,
    CELL_COUNT = CELL_CARD + CELL_GRID_COUNT,
    /* Container ids: node_id(TAG_EXHIBIT, CONTAINER_BASE + n). */
    CONTAINER_BASE = 64
};

/* Hotspot names of the canvases, the button and the scene. */
static const char *const CELL_NAMES[CELL_INTRO_CARD] = {
    "radial", "noise", "drifting", "parallax", "tiles", "ramps", "blend", "drift", "scene"};

static const char *const CAPTIONS[CELL_GRID_COUNT] = {
    "rmgui_backdrop_radial: vignette, glow",
    "rmgui_backdrop_noise: nebula, grain",
    "rmgui_backdrop_noise offset by Drift",
    "rmgui_backdrop_tile x2 on rmgui_motion springs",
    "rmgui_backdrop_tile: stripes, checker, dots",
    "rmgui_backdrop_palette from scheme stops",
    "RMGUI_DRAW_MODE_OVER left, RMGUI_DRAW_MODE_ADD right"};

static const char DRIFT_LABEL[] = "Drift";
static const char INTRO[] =
    "The page is the scene: a cached radial and noise, two star tiles following the "
    "pointer, a glow under it. Palettes come from the colour scheme; Drift scrolls "
    "noise, tiles and stars.";

/* Geometry, logical px. */
#define GRID_COLUMNS 4
#define CELL_GAP 4
#define CANVAS_H 64
#define CARD_PAD 4
#define CARD_RADIUS 6
#define GLOW_RADIUS 150
#define CELL_GLOW_RADIUS 48
/* The star tiles' side, and the noise cells' and pattern cells' sides. */
#define STAR_TILE 192
#define NEBULA_CELL 32
#define GRAIN_CELL 4
#define PATTERN_CELL 8
#define DOT_RADIUS 3
#define RAMP_GAP 3
#define TICK_H 5
#define FAR_STARS 90
#define NEAR_STARS 22

/* The drift: an offset moves one logical px per that many ms of drift. */
#define NOISE_X_MS 40u
#define NOISE_Y_MS 100u
#define FAR_X_MS 50u
#define FAR_Y_MS 100u
#define PATTERN_MS 50u
/* The pointer's parallax springs. */
#define PARALLAX_K 90
#define PARALLAX_C 19

/* The pattern tiles, indexed as the tiles cell paints them top to bottom. */
enum { PATTERN_STRIPES, PATTERN_CHECKER, PATTERN_DOTS, PATTERNS };

/* What the look or the scene cache was built from. `scale` is the cache's
 * alone: the noise tiles bake the scale's lattice size. */
typedef struct {
    uint64_t generation; /* g.style_generation */
    uint32_t seed;
    int w, h, noise_x, noise_y;
    int scale;
    int valid;
} look_key_t;

/* What a grid canvas's pixels are a function of: the look, its size, the
 * scale, and the offsets its painter reads from the drift or the springs. */
typedef struct {
    uint64_t generation;
    uint32_t seed;
    int w, h, scale, motion[4];
    int valid;
} canvas_key_t;

typedef struct {
    rmgui_fb_t fb;
    rmgui_source_stamp_t stamp;
} backdrop_tile_t;

/* Page state: entered with the page, dropped when it is left. The palettes
 * are static storage; the tiles and the caches are rmgui_fb_t blocks the
 * page owns. Each grid canvas's cache is its canvas's size (dpx(CANVAS_H)
 * tall, one of GRID_COLUMNS columns wide), so together they hold at most
 * 4 * CELL_GRID_COUNT * dpx(CANVAS_H) * sheet width / GRID_COLUMNS bytes. */
static struct {
    int entered;
    rmgui_button_t drift_button;
    int drift_on;
    /* Wraps at 2^32 ms; every offset derived from it fits an int. */
    uint32_t drift_ms;
    int pointer_known, pointer_x, pointer_y;
    rmgui_motion_spring_t px, py; /* the pointer in the body, px Q16 */
    look_key_t look, cached;
    look_key_t tiles, ground;
    rmgui_backdrop_palette_t base, nebula, grain, halo, glow, focus_ramp, syntax_ramp;
    rmgui_color_t keyword;
    int light; /* the surface is light: glows paint OVER, else ADD */
    backdrop_tile_t far, near, patterns[PATTERNS];
    rmgui_fb_t cache;
    /* The scene's noise as two seamless wrap tiles (nebula, grain) and the
     * motionless ground (radial, halo) the cache composes them over. */
    backdrop_tile_t noise[2];
    rmgui_fb_t ground_fb;
    rmgui_fb_t canvas[CELL_GRID_COUNT];
    canvas_key_t canvas_key[CELL_GRID_COUNT];
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
} bd;

enum { BACKDROPS_SCENES, BACKDROPS_TEXTURES, BACKDROPS_VIEW_COUNT };
static const char *const BACKDROPS_VIEW_LABELS[BACKDROPS_VIEW_COUNT] = {"SCENES", "TEXTURES"};
static topic_views_t backdrops_views = {
    .labels = BACKDROPS_VIEW_LABELS,
    .count = BACKDROPS_VIEW_COUNT,
    .tag = TAG_BACKDROP_VIEWS
};

/* The ramps cell's stops: base 3, focus 3, syntax 6. */
static const uint8_t BASE_AT[3] = {0, 120, 255};
static const uint8_t FOCUS_AT[3] = {0, 128, 255};
static const uint8_t SYNTAX_AT[6] = {0, 51, 102, 153, 204, 255};

/* ------------------------------------------------------------ the values */

/* Whether the entered SCENES topic reads the pointer and publishes its receipt. */
int backdrops_scenes_live(void)
{
    return g.ready && bd.entered && backdrops_views.selected == BACKDROPS_SCENES;
}

static rmgui_rect_t cell_rect(int cell, int visible_only)
{
    const rmgui_layout_snapshot_node_t *node;
    rmgui_rect_t none = {0, 0, 0, 0};
    if (!bd.built[cell])
        return none;
    node = rmgui_layout_snapshot_node(&g.kernel, bd.nodes[cell]);
    if (node == NULL)
        return none;
    return visible_only ? rmgui_rect_intersect(node->rect, node->clip) : node->rect;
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

/* The drift's offset in device px at one logical px per `ms_per_px` ms:
 * at most (2^32 - 1) * 4 / ms_per_px, so twice it stays below 2^31 for
 * every ms_per_px >= 16. */
static int drift_px(uint32_t ms_per_px)
{
    int64_t scaled = ((int64_t)bd.drift_ms * g.scale_percent + 50) / 100;
    return (int)(scaled / (int64_t)ms_per_px);
}

/* The parallax and drift offsets of the far and near star tiles; the near
 * tile moves exactly twice as far with the drift. */
static void parallax(int *far_x, int *far_y, int *near_x, int *near_y)
{
    int x = floor_px(bd.px.value_q16);
    int y = floor_px(bd.py.value_q16);
    *far_x = floor_div(x, 16) + drift_px(FAR_X_MS);
    *far_y = floor_div(y, 16) + drift_px(FAR_Y_MS);
    *near_x = floor_div(x, 8) + 2 * drift_px(FAR_X_MS);
    *near_y = floor_div(y, 8) + 2 * drift_px(FAR_Y_MS);
}

/* 1 when the pointer is over the scene; its position then. */
static int glow_at(int *x, int *y)
{
    if (!g.pointer_inside || !rect_contains(cell_rect(CELL_SCENE, 1), g.pointer_x, g.pointer_y))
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

static int backdrops_moving(void)
{
    return bd.drift_on || spring_moving(&bd.px) || spring_moving(&bd.py);
}

static rmgui_draw_mode_t ink_mode(void)
{
    return bd.light ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * RMGUI_FB_BYTES_PER_PIXEL;
}

static size_t heap_bytes(void)
{
    size_t total = fb_bytes(&bd.far.fb) + fb_bytes(&bd.near.fb) + fb_bytes(&bd.cache) +
                   fb_bytes(&bd.ground_fb) + fb_bytes(&bd.noise[0].fb) + fb_bytes(&bd.noise[1].fb);
    int i;
    for (i = 0; i < PATTERNS; ++i)
        total += fb_bytes(&bd.patterns[i].fb);
    for (i = 0; i < CELL_GRID_COUNT; ++i)
        total += fb_bytes(&bd.canvas[i]);
    return total;
}

/* The pattern tiles' side: two pattern cells, so every pattern wraps. */
static int pattern_side(void)
{
    return 2 * dpx(PATTERN_CELL);
}

/* The lattice exponent whose cell side 2^k is nearest dpx(logical), in 1..8. */
static int cell_log2(int logical)
{
    int want = dpx(logical);
    int best = 1;
    int k;
    for (k = 2; k <= 8; ++k) {
        int d = (1 << k) - want;
        int d_best = (1 << best) - want;
        if ((d < 0 ? -d : d) < (d_best < 0 ? -d_best : d_best))
            best = k;
    }
    return best;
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

/* --------------------------------------------------------------- the look */

static rmgui_color_t with_alpha(rmgui_color_t c, uint8_t a)
{
    c.a = a;
    return c;
}

static rmgui_color_t mix(rmgui_color_t from, rmgui_color_t to, int percent)
{
    return rmgui_motion_mix_color(from, to, RMGUI_MOTION_ONE * percent / 100);
}

static int is_light(rmgui_color_t c)
{
    return (299 * c.r + 587 * c.g + 114 * c.b) / 1000 >= 128;
}

static int palette(rmgui_backdrop_palette_t *out, const rmgui_backdrop_stop_t *stops,
                   size_t count)
{
    return SHOW(rmgui_backdrop_palette)(out, stops, count);
}

/* The ramps: the base (surface to its vignette rim), surface through focus
 * to text, and the scheme's six syntax accents. */
static int build_ramps(rmgui_color_t surface, rmgui_color_t rim)
{
    static const rmgui_style_syntax_t ROLES[6] = {
        RMGUI_STYLE_SYNTAX_KEYWORD, RMGUI_STYLE_SYNTAX_TYPE,   RMGUI_STYLE_SYNTAX_FUNCTION,
        RMGUI_STYLE_SYNTAX_STRING,  RMGUI_STYLE_SYNTAX_NUMBER, RMGUI_STYLE_SYNTAX_PREPROCESSOR};
    const rmgui_style_colors_t *c = &g.style.colors;
    rmgui_backdrop_stop_t base[3] = {
        {BASE_AT[0], surface}, {BASE_AT[1], surface}, {BASE_AT[2], rim}};
    rmgui_backdrop_stop_t focus[3] = {{FOCUS_AT[0], surface},
                                      {FOCUS_AT[1], with_alpha(c->focus, 255)},
                                      {FOCUS_AT[2], with_alpha(c->text, 255)}};
    rmgui_backdrop_stop_t syntax[6];
    size_t i;

    for (i = 0; i < 6; ++i) {
        syntax[i].at = SYNTAX_AT[i];
        if (rmgui_style_scheme_syntax(g.scheme, ROLES[i], &syntax[i].color) != 0)
            return -1;
        syntax[i].color.a = 255;
    }
    bd.keyword = syntax[0].color;
    return palette(&bd.base, base, 3) != 0 || palette(&bd.focus_ramp, focus, 3) != 0 ||
                   palette(&bd.syntax_ramp, syntax, 6) != 0
               ? -1
               : 0;
}

/* Every palette from the scheme's colours: the nebula and the halo tint
 * toward the focus colour, the grain is faint text, the glow is focus. */
static int build_palettes(void)
{
    const rmgui_style_colors_t *c = &g.style.colors;
    rmgui_color_t surface = with_alpha(c->background, 255);
    rmgui_color_t rim = mix(surface, (rmgui_color_t){0, 0, 0, 255}, 40);

    bd.light = is_light(c->background);
    if (build_ramps(surface, rim) != 0)
        return -1;
    {
        rmgui_backdrop_stop_t nebula[4] = {{0, with_alpha(c->focus, 0)},
                                           {110, with_alpha(c->focus, 0)},
                                           {185, with_alpha(c->focus, 48)},
                                           {255, with_alpha(bd.keyword, 84)}};
        rmgui_backdrop_stop_t grain[2] = {{200, with_alpha(c->text, 0)},
                                          {255, with_alpha(c->text, 22)}};
        rmgui_backdrop_stop_t halo[2] = {{0, with_alpha(c->focus, 64)},
                                         {255, with_alpha(c->focus, 0)}};
        rmgui_backdrop_stop_t glow[3] = {{0, with_alpha(c->focus, bd.light ? 70 : 130)},
                                         {90, with_alpha(c->focus, bd.light ? 30 : 48)},
                                         {255, with_alpha(c->focus, 0)}};
        return palette(&bd.nebula, nebula, 4) != 0 || palette(&bd.grain, grain, 2) != 0 ||
                       palette(&bd.halo, halo, 2) != 0 || palette(&bd.glow, glow, 3) != 0
                   ? -1
                   : 0;
    }
}

/* A square of side `size` of one colour, premultiplied, wrapping, kept where
 * a brighter pixel already is. */
static void star_block(rmgui_fb_t *tile, int x, int y, int size, rmgui_color_t c, int a)
{
    int dy, dx;
    for (dy = 0; dy < size; ++dy)
        for (dx = 0; dx < size; ++dx) {
            int px = ((x + dx) % tile->width + tile->width) % tile->width;
            int py = ((y + dy) % tile->height + tile->height) % tile->height;
            uint8_t *p = tile->pixels +
                         ((size_t)py * (size_t)tile->width + (size_t)px) * RMGUI_FB_BYTES_PER_PIXEL;
            if (a <= p[3])
                continue;
            p[0] = (uint8_t)((c.r * a + 127) / 255);
            p[1] = (uint8_t)((c.g * a + 127) / 255);
            p[2] = (uint8_t)((c.b * a + 127) / 255);
            p[3] = (uint8_t)a;
        }
}

/* A field of `count` stars; a near star is a core of two star px with a
 * faint cross, one star px being dpx(1). */
static void paint_stars(backdrop_tile_t *source, rmgui_motion_rng_t *rng, int count, int near)
{
    rmgui_fb_t *tile = &source->fb;
    int unit = dpx(1);
    int i;
    rmgui_fb_clear(tile, (rmgui_color_t){0, 0, 0, 0});
    for (i = 0; i < count; ++i) {
        uint32_t r = rmgui_motion_rng_next(rng);
        int x = (int)((r & 0xFFFFu) % (uint32_t)tile->width);
        int y = (int)((rmgui_motion_rng_next(rng) & 0xFFFFu) % (uint32_t)tile->height);
        int a = near ? 170 + (int)((r >> 16) % 70) : 60 + (int)((r >> 16) % 110);
        rmgui_color_t c = (r >> 24) % 5 == 0   ? g.style.colors.focus
                          : (r >> 24) % 5 == 1 ? bd.keyword
                                               : g.style.colors.text;
        if (!near) {
            star_block(tile, x, y, unit, c, a);
            continue;
        }
        star_block(tile, x, y, 2 * unit, c, a);
        star_block(tile, x - unit, y, unit, c, a / 3);
        star_block(tile, x + 2 * unit, y + unit, unit, c, a / 3);
        star_block(tile, x, y - unit, unit, c, a / 3);
        star_block(tile, x + unit, y + 2 * unit, unit, c, a / 3);
    }
    showcase_advance_source_stamp(&source->stamp);
}

static void set_pixel(rmgui_fb_t *tile, int x, int y, rmgui_color_t c)
{
    uint8_t *p =
        tile->pixels + ((size_t)y * (size_t)tile->width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

/* The three pattern tiles, each two pattern cells square: diagonal stripes
 * and a checker (opaque), and a dot per cell (transparent around it). */
static void paint_patterns(void)
{
    const rmgui_style_colors_t *c = &g.style.colors;
    rmgui_color_t surface = with_alpha(c->background, 255);
    rmgui_color_t stripe_a = mix(surface, with_alpha(c->focus, 255), 30);
    rmgui_color_t stripe_b = mix(surface, with_alpha(c->focus, 255), 12);
    rmgui_color_t check_a = mix(surface, with_alpha(c->text, 255), 12);
    rmgui_color_t dot = with_alpha(bd.keyword, 255);
    int side = pattern_side();
    int cell = side / 2;
    int r2 = 4 * dpx(DOT_RADIUS) * dpx(DOT_RADIUS);
    int x, y;

    rmgui_fb_clear(&bd.patterns[PATTERN_DOTS].fb, (rmgui_color_t){0, 0, 0, 0});
    for (y = 0; y < side; ++y)
        for (x = 0; x < side; ++x) {
            int dx = 2 * (x % cell) + 1 - cell;
            int dy = 2 * (y % cell) + 1 - cell;
            set_pixel(&bd.patterns[PATTERN_STRIPES].fb, x, y,
                      (x + y) % side < cell ? stripe_a : stripe_b);
            set_pixel(&bd.patterns[PATTERN_CHECKER].fb, x, y,
                      (x < cell) == (y < cell) ? check_a : surface);
            if (dx * dx + dy * dy <= r2)
                set_pixel(&bd.patterns[PATTERN_DOTS].fb, x, y, dot);
        }
    for (int i = 0; i < PATTERNS; ++i)
        showcase_advance_source_stamp(&bd.patterns[i].stamp);
}

/* Rebuild for a fresh frame, after predecessor borrows have been retired.
 * 0, or -1 with the diagnostic set. */
static int sync_look(void)
{
    rmgui_motion_rng_t stars;

    if (bd.look.valid && bd.look.generation == g.style_generation && bd.look.seed == g.seed)
        return 0;
    if (!bd.look.valid || bd.look.generation != g.style_generation) {
        bd.look.valid = 0;
        if (build_palettes() != 0) {
            note_diagnostic("the backdrops page could not build its palettes");
            return -1;
        }
        paint_patterns();
    }
    SHOW(rmgui_motion_rng_seed)(&stars, g.seed ^ 0x5eed5eedu);
    paint_stars(&bd.far, &stars, FAR_STARS, 0);
    paint_stars(&bd.near, &stars, NEAR_STARS, 1);
    bd.look.generation = g.style_generation;
    bd.look.seed = g.seed;
    bd.look.valid = 1;
    return 0;
}

/* The scene's noise tiles' sides, device px: multiples of every lattice
 * cell the noise painter clamps to (2^8 px), several cells across so the
 * texture does not visibly repeat. */
#define NEBULA_TILE 512
#define GRAIN_TILE 256

/* One seamless wrap tile of the noise `seed`, `cell_log2` and `pal` give:
 * the field over the tile's area cross-faded against the same field one
 * period along each axis (weights (S-x)(S-y), x(S-y), (S-x)y, xy over S^2,
 * which sum to S^2), so opposite edges agree and the tile scrolls without
 * a seam. 0, or -1 with the diagnostic set. */
static int noise_tile(backdrop_tile_t *source, int side, uint32_t seed, int cell_log2,
                      const rmgui_backdrop_palette_t *pal)
{
    rmgui_fb_t *tile = &source->fb;
    rmgui_fb_t scratch = {0};
    rmgui_rect_t all;
    const int offset[3][2] = {{-side, 0}, {0, -side}, {-side, -side}};
    uint32_t square = (uint32_t)side * (uint32_t)side;
    int pass, x, y;

    if (rmgui_fb_alloc(&scratch, side, side) != 0 ||
        ((tile->width != side || tile->height != side) &&
         rmgui_fb_resize(tile, side, side) != 0)) {
        rmgui_fb_free(&scratch);
        note_diagnostic("the backdrops page could not allocate a noise tile");
        return -1;
    }
    all = (rmgui_rect_t){0, 0, side, side};
    rmgui_fb_clear(tile, (rmgui_color_t){0, 0, 0, 0});
    SHOW(rmgui_backdrop_noise)(tile, all, seed, cell_log2, 0, 0, pal,
                               RMGUI_DRAW_MODE_OVER);
    for (pass = 0; pass < 4; ++pass) {
        if (pass > 0) {
            rmgui_fb_clear(&scratch, (rmgui_color_t){0, 0, 0, 0});
            rmgui_backdrop_noise(&scratch, all, seed, cell_log2, offset[pass - 1][0],
                                 offset[pass - 1][1], pal, RMGUI_DRAW_MODE_OVER);
        }
        for (y = 0; y < side; ++y) {
            uint32_t *dst =
                (uint32_t *)(tile->pixels +
                             (size_t)y * (size_t)tile->width * RMGUI_FB_BYTES_PER_PIXEL);
            const uint32_t *src =
                (const uint32_t *)(scratch.pixels +
                                   (size_t)y * (size_t)scratch.width * RMGUI_FB_BYTES_PER_PIXEL);
            for (x = 0; x < side; ++x) {
                /* Pass 0 scales the field by (S-x)(S-y)/S^2; pass n blends
                 * the field shifted by offset[n-1] in with x(S-y)/S^2,
                 * (S-x)y/S^2, xy/S^2. The four weights sum to S^2, each
                 * product stays under 255 * 2^26, and the channels ride
                 * one uint32 per premultiplied pixel. */
                uint32_t wn =
                    pass == 0
                        ? (uint32_t)(side - x) * (uint32_t)(side - y)
                        : pass == 1 ? (uint32_t)x * (uint32_t)(side - y)
                                    : pass == 2 ? (uint32_t)(side - x) * (uint32_t)y
                                                : (uint32_t)x * (uint32_t)y;
                uint32_t t = dst[x], s = pass == 0 ? 0 : src[x], out = 0;
                int c;
                for (c = 0; c < 4; ++c, t >>= 8, s >>= 8)
                    out |= (pass == 0
                                ? ((t & 255u) * wn + square / 2u) / square
                                : ((t & 255u) + ((s & 255u) * wn + square / 2u) / square))
                           << (8 * c);
                dst[x] = out;
            }
        }
    }
    rmgui_fb_free(&scratch);
    showcase_advance_source_stamp(&source->stamp);
    return 0;
}

/* The noise tiles for the look and scale in force: the scene's nebula and
 * grain, each cross-faded into a wrap tile. 0, or -1 with the diagnostic
 * set. */
static int sync_tiles(void)
{
    if (bd.tiles.valid && bd.tiles.generation == bd.look.generation &&
        bd.tiles.seed == bd.look.seed && bd.tiles.scale == g.scale_percent)
        return 0;
    bd.tiles.valid = 0;
    if (noise_tile(&bd.noise[0], NEBULA_TILE, bd.look.seed,
                   cell_log2(4 * NEBULA_CELL), &bd.nebula) != 0 ||
        noise_tile(&bd.noise[1], GRAIN_TILE, bd.look.seed ^ 0x9e3779b9u,
                   cell_log2(GRAIN_CELL), &bd.grain) != 0)
        return -1;
    bd.tiles.generation = bd.look.generation;
    bd.tiles.seed = bd.look.seed;
    bd.tiles.scale = g.scale_percent;
    bd.tiles.valid = 1;
    return 0;
}

/* The base radial's radius over a w x h scene centred at (w / 2, h / 3):
 * past the farthest bottom corner, so the opaque rim covers every pixel. */
static int ground_radius(int w, int h)
{
    int cx = w / 2;
    int cy = h / 3;
    return isqrt((int64_t)cx * cx + (int64_t)(h - cy) * (h - cy)) + 1;
}

/* The motionless ground of the scene cache, w x h: the base radial
 * (opaque) and the halo, which the drift never moves. 0, or -1 with the
 * diagnostic set. */
static int sync_ground(int w, int h)
{
    rmgui_rect_t all;
    int cx = w / 2;
    int cy = h / 3;

    if (bd.ground.valid && bd.ground.generation == bd.look.generation &&
        bd.ground.seed == bd.look.seed && bd.ground.w == w && bd.ground.h == h)
        return 0;
    bd.ground.valid = 0;
    if ((bd.ground_fb.width != w || bd.ground_fb.height != h) &&
        SHOW(rmgui_fb_resize)(&bd.ground_fb, w, h) != 0) {
        note_diagnostic("the backdrops page could not allocate its scene ground");
        return -1;
    }
    all = (rmgui_rect_t){0, 0, w, h};
    show_native_cpu_surface();
    rmgui_backdrop_radial(&bd.ground_fb, all, cx, cy, ground_radius(w, h), &bd.base,
                          RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_radial(&bd.ground_fb, all, cx, h / 5, h, &bd.halo, RMGUI_DRAW_MODE_OVER);
    bd.ground.generation = bd.look.generation;
    bd.ground.seed = bd.look.seed;
    bd.ground.w = w;
    bd.ground.h = h;
    bd.ground.valid = 1;
    return 0;
}

/* The scene cache, w x h: the ground copied over, then the nebula and
 * grain tiles blitted at the drift's offsets — a drift step costs a copy
 * and two tile blits, not a whole-cache noise repaint (#9). 0, or -1 with
 * the diagnostic set. */
static int sync_cache(int w, int h)
{
    int nx = drift_px(NOISE_X_MS);
    int ny = drift_px(NOISE_Y_MS);
    rmgui_rect_t all = {0, 0, w, h};
    int y;

    if (bd.cached.valid && bd.cached.generation == bd.look.generation &&
        bd.cached.seed == bd.look.seed && bd.cached.w == w && bd.cached.h == h &&
        bd.cached.scale == g.scale_percent && bd.cached.noise_x == nx &&
        bd.cached.noise_y == ny)
        return 0;
    bd.cached.valid = 0;
    if (sync_tiles() != 0 || sync_ground(w, h) != 0)
        return -1;
    if ((bd.cache.width != w || bd.cache.height != h) &&
        SHOW(rmgui_fb_resize)(&bd.cache, w, h) != 0) {
        note_diagnostic("the backdrops page could not allocate its scene cache");
        return -1;
    }
    show_native_cpu_surface();
    for (y = 0; y < h; ++y)
        memcpy(bd.cache.pixels + (size_t)y * (size_t)bd.cache.width * RMGUI_FB_BYTES_PER_PIXEL,
               bd.ground_fb.pixels + (size_t)y * (size_t)bd.ground_fb.width * RMGUI_FB_BYTES_PER_PIXEL,
               (size_t)w * RMGUI_FB_BYTES_PER_PIXEL);
    rmgui_backdrop_tile(&bd.cache, all, &bd.noise[0].fb, nx, ny, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile(&bd.cache, all, &bd.noise[1].fb, 2 * nx, 2 * ny, RMGUI_DRAW_MODE_OVER);
    bd.cached = bd.look;
    bd.cached.w = w;
    bd.cached.h = h;
    bd.cached.scale = g.scale_percent;
    bd.cached.noise_x = nx;
    bd.cached.noise_y = ny;
    bd.cached.valid = 1;
    return 0;
}

/* ------------------------------------------------------------- lifetime */

static void leave_backdrops(void)
{
    int i;
    if (bd.entered)
        showcase_retire_sources();
    SHOW(rmgui_fb_free)(&bd.cache);
    rmgui_fb_free(&bd.ground_fb);
    rmgui_fb_free(&bd.noise[0].fb);
    rmgui_fb_free(&bd.noise[1].fb);
    rmgui_fb_free(&bd.far.fb);
    rmgui_fb_free(&bd.near.fb);
    for (i = 0; i < PATTERNS; ++i)
        rmgui_fb_free(&bd.patterns[i].fb);
    for (i = 0; i < CELL_GRID_COUNT; ++i)
        rmgui_fb_free(&bd.canvas[i]);
    memset(&bd, 0, sizeof bd);
}

/* Page entry at the scale in force: the tiles, the springs at rest. */
static int enter_backdrops(void)
{
    int star = dpx(STAR_TILE);
    int side = pattern_side();
    int i;

    memset(&bd, 0, sizeof bd);
    if (SHOW(rmgui_fb_alloc)(&bd.far.fb, star, star) != 0 ||
        rmgui_fb_alloc(&bd.near.fb, star, star) != 0) {
        leave_backdrops();
        note_diagnostic("the backdrops page's star tiles could not be allocated");
        return -1;
    }
    for (i = 0; i < PATTERNS; ++i)
        if (rmgui_fb_alloc(&bd.patterns[i].fb, side, side) != 0) {
            leave_backdrops();
            note_diagnostic("the backdrops page's pattern tiles could not be allocated");
            return -1;
        }
    if (SHOW(rmgui_motion_spring_init)(&bd.px, 0, PARALLAX_K, PARALLAX_C) != 0 ||
        rmgui_motion_spring_init(&bd.py, 0, PARALLAX_K, PARALLAX_C) != 0) {
        leave_backdrops();
        note_diagnostic("a backdrops page spring was refused");
        return -1;
    }
    bd.entered = 1;
    return 0;
}

/* ----------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &bd.nodes[cell]) != 0)
        return -1;
    bd.built[cell] = 1;
    return 0;
}

/* The drift speed of one logical px per `ms_per_px` ms in device px/s, one
 * decimal, in one of two buffers `which`. */
static const char *rate(uint32_t ms_per_px, int which)
{
    static char text[2][16];
    int tenths = (int)((100 * g.scale_percent + ms_per_px / 2) / ms_per_px);
    (void)snprintf(text[which], sizeof text[which], "%d.%d", tenths / 10, tenths % 10);
    return text[which];
}

/* The readout under a grid cell, or NULL: the device values its painter
 * uses. */
static const char *readout(int cell)
{
    switch (cell) {
    case CELL_RADIAL:
        return text_slot(NULL, "glow r %d px", dpx(CELL_GLOW_RADIUS));
    case CELL_NOISE:
        return text_slot(NULL, "cells %d and %d px", 1 << cell_log2(NEBULA_CELL),
                         1 << cell_log2(GRAIN_CELL));
    case CELL_DRIFTING:
        return text_slot(NULL, "%s and %s px/s", rate(NOISE_X_MS, 0), rate(NOISE_Y_MS, 1));
    case CELL_PARALLAX:
        return text_slot(NULL, "tiles %d px, far 1/16, near 1/8", dpx(STAR_TILE));
    case CELL_TILES:
        return text_slot(NULL, "tiles %d px at %s px/s", pattern_side(), rate(PATTERN_MS, 0));
    case CELL_RAMPS:
        return text_slot(NULL, "3, 3 and 6 borrowed stops; uint8_t indices");
    default:
        return NULL;
    }
}

/* A card: a padded box of `kind` whose panel cell `cell` paints. */
static int add_card(int parent, int cell, rmgui_layout_node_kind_t kind)
{
    rmgui_layout_node_t card = node_new(node_id(TAG_EXHIBIT, (unsigned)cell), kind);

    card.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(CELL_GAP);
    card.min_w = 0;
    card.align = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? RMGUI_LAYOUT_ALIGN_START
                                                    : RMGUI_LAYOUT_ALIGN_STRETCH;
    card.pad_l = card.pad_t = card.pad_r = card.pad_b = dpx(CARD_PAD);
    return add_cell(&card, parent, cell);
}

/* One grid cell's card: canvas, caption, then the readout when it has one;
 * the canvases of a grid row line up whatever their captions wrap to. */
static int add_grid_cell(int parent, int cell)
{
    rmgui_layout_node_t canvas =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    const char *text = readout(cell);
    int card = CELL_CARD + cell;

    canvas.preferred_h = dpx(CANVAS_H);
    canvas.min_w = 0;
    if (add_card(parent, card, RMGUI_LAYOUT_NODE_KIND_VBOX) != 0 ||
        add_cell(&canvas, (int)bd.nodes[card], cell) != 0 ||
        add_paragraph((int)bd.nodes[card], CAPTIONS[cell], -1, 0, 0, 0) != 0)
        return -1;
    return text != NULL ? add_paragraph((int)bd.nodes[card], text, -1, 1, 0, 0) : 0;
}

static int add_grid(int parent)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE), RMGUI_LAYOUT_NODE_KIND_GRID);
    rmgui_layout_grid_t grid;
    static const rmgui_layout_grid_column_t column = {RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE, 1};
    static rmgui_layout_grid_column_t columns[GRID_COLUMNS];
    uint32_t handle = 0;
    size_t index = 0;
    int i;

    memset(&grid, 0, sizeof grid);
    grid.column_count = GRID_COLUMNS;
    grid.columns = columns;
    for (i = 0; i < GRID_COLUMNS; ++i) {
        columns[i] = column;
    }
    grid.column_gap = dpx(MARGIN);
    grid.row_gap = dpx(ROW_GAP);
    if (rmgui_layout_grid_declare(&g.kernel, &grid, &handle) != 0) {
        note_diagnostic("the backdrops page's cell grid was refused");
        return -1;
    }
    node.grid = handle;
    node.min_w = 0;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&node, parent, &index) != 0)
        return -1;
    for (i = 0; i < CELL_GRID_COUNT; ++i)
        if (add_grid_cell((int)index, i) != 0)
            return -1;
    return 0;
}

/* The Drift button beside the page's introduction, on a card. */
static int add_controls(int parent)
{
    rmgui_layout_node_t button =
        node_new(node_id(TAG_EXHIBIT, CELL_DRIFT), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    button.preferred_w = rmgui_button_measure(&g.font, &rs, DRIFT_LABEL, 0).w;
    button.preferred_h = dpx(TOGGLE_H);
    button.focusable = 1;
    if (add_card(parent, CELL_INTRO_CARD, RMGUI_LAYOUT_NODE_KIND_HBOX) != 0 ||
        add_cell(&button, (int)bd.nodes[CELL_INTRO_CARD], CELL_DRIFT) != 0)
        return -1;
    return add_paragraph((int)bd.nodes[CELL_INTRO_CARD], INTRO, -1, 0, 0, 1);
}

static int build_backdrops(int parent)
{
    rmgui_layout_node_t root =
        node_new(node_id(TAG_EXHIBIT, CELL_SCENE), RMGUI_LAYOUT_NODE_KIND_VBOX);

    if (!bd.entered && enter_backdrops() != 0)
        return -1;
    memset(bd.built, 0, sizeof bd.built);
    root.flex = 1;
    root.min_w = 0;
    root.gap = dpx(ROW_GAP);
    root.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root.pad_l = root.pad_t = root.pad_r = root.pad_b = dpx(MARGIN);
    if (add_cell(&root, parent, CELL_SCENE) != 0 || add_controls((int)bd.nodes[CELL_SCENE]) != 0)
        return -1;
    return add_grid((int)bd.nodes[CELL_SCENE]);
}

/* ---------------------------------------------------------------- paint */

/* `tile` over `vis` (a part of `anchor`) of fb, its pixel (offset_x,
 * offset_y) at anchor's top-left. */
static void tile_at(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t anchor, const rmgui_fb_t *tile,
                    int offset_x, int offset_y, rmgui_draw_mode_t mode)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    ((void)SHOW(rmgui_backdrop_tile), showcase_rmgui_backdrop_tile)(target, prepare, vis, tile, offset_x + (vis.x - anchor.x),
                              offset_y + (vis.y - anchor.y), mode);
}

static void owned_tile_at(rmgui_target_t *target, int prepare, rmgui_fb_t *fb,
                          rmgui_rect_t vis, rmgui_rect_t anchor, const backdrop_tile_t *tile,
                          int offset_x, int offset_y, rmgui_draw_mode_t mode)
{
    if (!prepare && target != NULL && target->kind == RMGUI_TARGET_RECORD &&
        rmgui__target_source_owned(target, &tile->fb, &tile->stamp) == UINT32_MAX)
        return;
    tile_at(target, prepare, fb, vis, anchor, &tile->fb, offset_x, offset_y, mode);
}

/* The base vignette over `r`: surface at the centre, the rim at the
 * corners. */
static void paint_vignette(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    int hw = r.w / 2;
    int hh = r.h / 2;
    ((void)SHOW(rmgui_backdrop_radial), showcase_rmgui_backdrop_radial)(target, prepare, vis, r.x + hw, r.y + hh,
                                isqrt((int64_t)hw * hw + (int64_t)hh * hh) + 1, &bd.base,
                                RMGUI_DRAW_MODE_OVER);
}

static void paint_radial(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    paint_vignette(target, prepare, fb, vis, r);
    showcase_rmgui_backdrop_radial(target, prepare, vis, r.x + r.w / 3, r.y + r.h / 2, dpx(CELL_GLOW_RADIUS), &bd.glow,
                          ink_mode());
}

/* The nebula and the grain over the surface, their lattice anchored at r's
 * top-left and shifted by (dx, dy). */
static void paint_nebula(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r, int dx, int dy)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    showcase_rmgui_fb_fill_rect(target, prepare, vis, with_alpha(g.style.colors.background, 255));
    ((void)SHOW(rmgui_backdrop_noise), showcase_rmgui_backdrop_noise)(target, prepare, vis, g.seed, cell_log2(NEBULA_CELL), dx - r.x, dy - r.y,
                               &bd.nebula, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_backdrop_noise(target, prepare, vis, g.seed ^ 0x9e3779b9u, cell_log2(GRAIN_CELL), -r.x, -r.y,
                         &bd.grain, RMGUI_DRAW_MODE_OVER);
}

/* Two nebula layers drifting at different speeds and directions. */
static void paint_drifting(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    paint_nebula(target, prepare, fb, vis, r, drift_px(NOISE_X_MS), drift_px(NOISE_Y_MS));
    showcase_rmgui_backdrop_noise(target, prepare, vis, g.seed ^ 0x51ed270bu, cell_log2(NEBULA_CELL / 2),
                         -2 * drift_px(NOISE_X_MS) - r.x, drift_px(NOISE_X_MS) - r.y, &bd.nebula,
                         RMGUI_DRAW_MODE_OVER);
}

static void paint_parallax(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    int far_x, far_y, near_x, near_y;
    parallax(&far_x, &far_y, &near_x, &near_y);
    paint_vignette(target, prepare, fb, vis, r);
    owned_tile_at(target, prepare, fb, vis, r, &bd.far, far_x, far_y, RMGUI_DRAW_MODE_OVER);
    owned_tile_at(target, prepare, fb, vis, r, &bd.near, near_x, near_y, RMGUI_DRAW_MODE_OVER);
}

/* Three bands: stripes scrolling left, a checker scrolling diagonally,
 * dots over a tinted ground scrolling up. */
static void paint_tiles(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    int d = drift_px(PATTERN_MS);
    int band_h = r.h / 3;
    rmgui_rect_t dots = {r.x, r.y + 2 * band_h, r.w, r.h - 2 * band_h};
    rmgui_rect_t dots_vis = rmgui_rect_intersect(dots, vis);
    int i;

    /* The bands are disjoint, so the dot ground can precede all three tiles. */
    if (dots_vis.w > 0 && dots_vis.h > 0)
        showcase_rmgui_fb_fill_rect(target, prepare, dots_vis,
                           mix(with_alpha(g.style.colors.background, 255),
                               with_alpha(g.style.colors.text, 255), 6));

    for (i = 0; i < PATTERNS; ++i) {
        rmgui_rect_t band = i == PATTERN_DOTS ? dots :
            (rmgui_rect_t){r.x, r.y + i * band_h, r.w, band_h};
        rmgui_rect_t in = i == PATTERN_DOTS ? dots_vis : rmgui_rect_intersect(band, vis);
        if (in.w <= 0 || in.h <= 0)
            continue;
        owned_tile_at(target, prepare, fb, in, band, &bd.patterns[i], i == PATTERN_DOTS ? 0 : d,
                      i == PATTERN_STRIPES ? 0 : d, RMGUI_DRAW_MODE_OVER);
    }
}

/* One ramp: `pal` across `band`, a tick at each of the `count` stops `at`. */
static void paint_ramp(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t band,
                       const rmgui_backdrop_palette_t *pal, const uint8_t *at, size_t count)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    int span = band.w > 1 ? band.w - 1 : 1;
    int x;
    size_t i;

    for (x = 0; x < band.w; ++x) {
        rmgui_rect_t column = rmgui_rect_intersect((rmgui_rect_t){band.x + x, band.y, 1, band.h}, vis);
        if (column.w > 0 && column.h > 0)
            showcase_rmgui_fb_fill_rect(target, prepare, column, pal->colors[x * 255 / span]);
    }
    for (i = 0; i < count; ++i) {
        rmgui_rect_t tick = rmgui_rect_intersect(
            (rmgui_rect_t){band.x + at[i] * span / 255, band.y + band.h - dpx(TICK_H), 1,
                           dpx(TICK_H)},
            vis);
        if (tick.w > 0 && tick.h > 0)
            showcase_rmgui_draw_fill_rect(target, prepare, tick, g.style.colors.text);
    }
}

/* Band `i` of the ramps canvas `r`, top to bottom: base, focus, syntax. */
static rmgui_rect_t ramp_band(rmgui_rect_t r, int i)
{
    int gap = dpx(RAMP_GAP);
    int band_h = (r.h - 2 * gap) / 3;
    rmgui_rect_t band = {r.x, r.y + i * (band_h + gap), r.w, band_h};
    if (i == 2)
        band.h = r.y + r.h - band.y;
    return band;
}

static void paint_ramps(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    paint_ramp(target, prepare, fb, vis, ramp_band(r, 0), &bd.base, BASE_AT, 3);
    paint_ramp(target, prepare, fb, vis, ramp_band(r, 1), &bd.focus_ramp, FOCUS_AT, 3);
    paint_ramp(target, prepare, fb, vis, ramp_band(r, 2), &bd.syntax_ramp, SYNTAX_AT, 6);
}

/* The same glow and near stars over the surface-to-text ramp, OVER left
 * and ADD right. */
static void paint_blend(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    static const rmgui_draw_mode_t MODES[2] = {RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD};
    int half = r.w / 2;
    rmgui_rect_t sides[2] = {{r.x, r.y, half, r.h}, {r.x + half, r.y, r.w - half, r.h}};
    rmgui_rect_t clips[2] = {rmgui_rect_intersect(sides[0], vis), rmgui_rect_intersect(sides[1], vis)};
    int i;

    (void)SHOW(RMGUI_DRAW_MODE_OVER);
    (void)SHOW(RMGUI_DRAW_MODE_ADD);
    /* The two bases can be painted together: each effect stays in its own half. */
    for (i = 0; i < 2; ++i)
        if (clips[i].w > 0 && clips[i].h > 0)
            paint_ramp(target, prepare, fb, clips[i], sides[i], &bd.focus_ramp, FOCUS_AT, 0);
    for (i = 0; i < 2; ++i) {
        rmgui_rect_t side = sides[i];
        rmgui_rect_t in = clips[i];
        if (in.w <= 0 || in.h <= 0)
            continue;
        showcase_rmgui_backdrop_radial(target, prepare, in, side.x + side.w / 2, side.y + side.h / 2,
                              dpx(CELL_GLOW_RADIUS), &bd.glow, MODES[i]);
        owned_tile_at(target, prepare, fb, in, side, &bd.near, 0, 0, MODES[i]);
    }
}

/* `tile` over `vis` of the scene `r` at the drift's noise offsets scaled by
 * `speed`, as sync_cache blits it into the cache. */
static void scene_noise_tile(rmgui_target_t *target, int prepare, rmgui_rect_t vis, rmgui_rect_t r,
                             const backdrop_tile_t *tile, int speed)
{
    owned_tile_at(target, prepare, &g.fb, vis, r, tile, speed * drift_px(NOISE_X_MS),
                  speed * drift_px(NOISE_Y_MS), RMGUI_DRAW_MODE_OVER);
}

/* The scene cache's composition recorded straight into a native frame in
 * sync_cache's order: the ground's radials, then the nebula and grain wrap
 * tiles (immutable per look and scale) at the drift's offsets. Neither the
 * ground nor the cache is composed on the CPU. 0, or -1 with the
 * diagnostic set. */
static int record_scene_ground(rmgui_target_t *target, int prepare, rmgui_rect_t vis, rmgui_rect_t r)
{
    if (sync_tiles() != 0)
        return -1;
    showcase_rmgui_backdrop_radial(target, prepare, vis, r.x + r.w / 2, r.y + r.h / 3,
                                   ground_radius(r.w, r.h), &bd.base, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_backdrop_radial(target, prepare, vis, r.x + r.w / 2, r.y + r.h / 5, r.h,
                                   &bd.halo, RMGUI_DRAW_MODE_OVER);
    scene_noise_tile(target, prepare, vis, r, &bd.noise[0], 1);
    scene_noise_tile(target, prepare, vis, r, &bd.noise[1], 2);
    return 0;
}

/* The cache (or, native, its composition), the far and near stars at their
 * parallax, and the glow. */
static void paint_scene(rmgui_target_t *target, int prepare, rmgui_rect_t vis, rmgui_rect_t r)
{
    int far_x, far_y, near_x, near_y, gx, gy;

    if (show_is_native(target)) {
        if (record_scene_ground(target, prepare, vis, r) != 0)
            return;
    } else {
        if (sync_cache(r.w, r.h) != 0)
            return;
        tile_at(target, prepare, &g.fb, vis, r, &bd.cache, 0, 0, RMGUI_DRAW_MODE_OVER);
    }
    parallax(&far_x, &far_y, &near_x, &near_y);
    owned_tile_at(target, prepare, &g.fb, vis, r, &bd.far, far_x, far_y, RMGUI_DRAW_MODE_OVER);
    owned_tile_at(target, prepare, &g.fb, vis, r, &bd.near, near_x, near_y, RMGUI_DRAW_MODE_OVER);
    if (glow_at(&gx, &gy))
        showcase_rmgui_backdrop_radial(target, prepare, vis, gx, gy, dpx(GLOW_RADIUS), &bd.glow, ink_mode());
}

static void paint_drift_button(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    unsigned states = bd.drift_button.states;
    if (bd.drift_on)
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)states, &rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, DRIFT_LABEL);
}

/* Grid canvas `cell` over `vis` (a part of r) of fb. */
static void paint_cell(rmgui_target_t *target, int prepare, int cell, rmgui_fb_t *fb, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    switch (cell) {
    case CELL_RADIAL:
        paint_radial(target, prepare, fb, vis, r);
        break;
    case CELL_NOISE:
        paint_nebula(target, prepare, fb, vis, r, 0, 0);
        break;
    case CELL_DRIFTING:
        paint_drifting(target, prepare, fb, vis, r);
        break;
    case CELL_PARALLAX:
        paint_parallax(target, prepare, fb, vis, r);
        break;
    case CELL_TILES:
        paint_tiles(target, prepare, fb, vis, r);
        break;
    case CELL_RAMPS:
        paint_ramps(target, prepare, fb, vis, r);
        break;
    default:
        paint_blend(target, prepare, fb, vis, r);
        break;
    }
}

static canvas_key_t canvas_key(int cell, rmgui_rect_t r)
{
    canvas_key_t key;
    memset(&key, 0, sizeof key);
    key.generation = bd.look.generation;
    key.seed = bd.look.seed;
    key.w = r.w;
    key.h = r.h;
    key.scale = g.scale_percent;
    key.valid = 1;
    if (cell == CELL_DRIFTING) {
        key.motion[0] = drift_px(NOISE_X_MS);
        key.motion[1] = drift_px(NOISE_Y_MS);
    } else if (cell == CELL_PARALLAX) {
        parallax(&key.motion[0], &key.motion[1], &key.motion[2], &key.motion[3]);
    } else if (cell == CELL_TILES) {
        key.motion[0] = drift_px(PATTERN_MS);
    }
    return key;
}

static int same_key(const canvas_key_t *a, const canvas_key_t *b)
{
    int i;
    for (i = 0; i < 4; ++i)
        if (a->motion[i] != b->motion[i])
            return 0;
    return a->valid && b->valid && a->generation == b->generation && a->seed == b->seed &&
           a->w == b->w && a->h == b->h && a->scale == b->scale;
}

/* Copies `area` of g.fb from the cache of the canvas at r, whose pixel
 * (0, 0) is r's top-left. */
static void copy_canvas(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_rect_t r, const rmgui_fb_t *cache)
{
    rmgui_rect_t in = rmgui_rect_intersect(rmgui_rect_intersect(area, r),
                                           (rmgui_rect_t){0, 0, target->width, target->height});
    if (in.w <= 0 || in.h <= 0)
        return;
    showcase_rmgui_fb_blit_filtered(target, prepare, cache,
        (rmgui_rect_t){in.x - r.x, in.y - r.y, in.w, in.h}, in, in);
}

/*
 * A grid canvas, from its cache. Every canvas painter's first write to each
 * pixel it writes is a store (an opaque vignette, fill, ramp column or
 * pattern), and every later write is a function of that pixel alone, so the
 * canvas painted into its own fb and copied is the canvas painted in place.
 * The painters write every pixel of r but the ramps, which write their three
 * bands; a ramp's ticks stay inside its band only when the band is at least
 * dpx(TICK_H) tall, else the ramps paint in place, as does any canvas whose
 * cache cannot be had. A native frame always paints in place: it records
 * the painters' commands and never rasterizes a canvas cache.
 */
static void paint_canvas(rmgui_target_t *target, int prepare, int cell, rmgui_rect_t vis, rmgui_rect_t r)
{
    rmgui_fb_t *cache = &bd.canvas[cell];
    canvas_key_t key = canvas_key(cell, r);
    int i;

    if (show_is_native(target) ||
        (cell == CELL_RAMPS && (ramp_band(r, 0).h < dpx(TICK_H) || ramp_band(r, 2).h < dpx(TICK_H)))) {
        paint_cell(target, prepare, cell, &g.fb, vis, r);
    } else if (!same_key(&key, &bd.canvas_key[cell]) &&
               (cache->width != r.w || cache->height != r.h) &&
               rmgui_fb_resize(cache, r.w, r.h) != 0) {
        bd.canvas_key[cell].valid = 0;
        paint_cell(target, prepare, cell, &g.fb, vis, r);
    } else {
        if (!same_key(&key, &bd.canvas_key[cell])) {
            show_native_cpu_surface();
            paint_cell(NULL, 0, cell, cache, (rmgui_rect_t){0, 0, r.w, r.h}, (rmgui_rect_t){0, 0, r.w, r.h});
            bd.canvas_key[cell] = key;
        }
        if (cell != CELL_RAMPS)
            copy_canvas(target, prepare, vis, r, cache);
        for (i = 0; cell == CELL_RAMPS && i < 3; ++i)
            copy_canvas(target, prepare, rmgui_rect_intersect(ramp_band(r, i), vis), r, cache);
    }
    if (rect_inside(r, vis))
        showcase_rmgui_draw_rect(target, prepare, r, g.style.colors.border);
}

/* The rows [row0, row1) of rmgui_draw_fill_rounded(&g.fb, rect, corner,
 * color), `corner` already clamped to half rect's shorter side and >= 0:
 * each row one fill_rect run, inset by draw.h's corner formula. */
static void panel_rows(rmgui_target_t *target, int prepare, rmgui_rect_t rect, int corner, rmgui_color_t color, int row0, int row1)
{
    int y;
    row0 = row0 > 0 ? row0 : 0;
    row1 = row1 < g.fb.height ? row1 : g.fb.height;
    for (y = row0; y < row1; ++y) {
        int from_top = y - rect.y;
        int from_bottom = rect.y + rect.h - 1 - y;
        int d = from_top < from_bottom ? from_top : from_bottom;
        int inset = 0;
        if (d < corner)
            inset = corner - isqrt((int64_t)corner * corner -
                                   (int64_t)(corner - d) * (corner - d));
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){rect.x + inset, y, rect.w - 2 * inset, 1},
                             color);
    }
}

/* The canvas of grid card `cell` when the canvas paint that follows the
 * card stores every pixel of its rect (every canvas but the ramps, whose
 * gaps show the card; see paint_canvas): whole, visible and inside the
 * card `card`. 0 otherwise. */
static int covering_canvas(int cell, rmgui_rect_t card, rmgui_rect_t *out)
{
    const rmgui_layout_snapshot_node_t *canvas;
    int i = cell - CELL_CARD;
    if (i < 0 || i >= CELL_GRID_COUNT || i == CELL_RAMPS || !bd.built[i])
        return 0;
    canvas = rmgui_layout_snapshot_node(&g.kernel, bd.nodes[i]);
    if (canvas == NULL || !canvas->visible || canvas->rect.w <= 0 || canvas->rect.h <= 0 ||
        !rect_inside(canvas->rect, canvas->clip) || !rect_inside(canvas->rect, card))
        return 0;
    *out = canvas->rect;
    return 1;
}

/*
 * A card's panel: the surface, mostly opaque, so the scene shows through.
 * Beside a covering canvas the panel is the same blend, per pixel, as the
 * whole rounded fill: the rows off the canvas and the corner rows are that
 * fill, the rest of the canvas's rows (inset 0) are plain fills left and
 * right of it, and the canvas's own pixels are left to the canvas.
 */
static void paint_card(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t r = node->rect, hole;
    rmgui_color_t panel = g.style.colors.background;
    int radius = dpx(CARD_RADIUS);
    int shorter = r.w < r.h ? r.w : r.h;
    /* The rows fill_rounded insets: radius clamped to half the shorter side. */
    int corner = radius < shorter / 2 ? radius : shorter / 2;
    int top, bottom;

    panel.a = 214;
    if (!rect_inside(r, node->clip))
        return;
    if (covering_canvas(cell, r, &hole)) {
        rmgui_rect_t strips[4] = {
            {r.x, r.y, r.w, hole.y - r.y},
            {r.x, hole.y + hole.h, r.w, r.y + r.h - hole.y - hole.h},
            {r.x, hole.y, hole.x - r.x, hole.h},
            {hole.x + hole.w, hole.y, r.x + r.w - hole.x - hole.w, hole.h}
        };
        int painted = 0;
        size_t i;
        for (i = 0; i < sizeof strips / sizeof strips[0]; ++i)
            painted |= showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                            RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                            r, rmgui_rect_intersect(strips[i], node->clip));
        if (painted == 1)
            return;
    } else if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                   RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                   r, node->clip) == 1) {
        return;
    }
    corner = corner > 0 ? corner : 0;
    if (!covering_canvas(cell, r, &hole)) {
        showcase_rmgui_draw_fill_rounded(target, prepare, r, radius, panel);
        return;
    }
    top = hole.y > r.y + corner ? hole.y : r.y + corner;
    bottom = hole.y + hole.h < r.y + r.h - corner ? hole.y + hole.h : r.y + r.h - corner;
    if (top >= bottom) {
        showcase_rmgui_draw_fill_rounded(target, prepare, r, radius, panel);
        return;
    }
    panel_rows(target, prepare, r, corner, panel, r.y, top);
    showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){r.x, top, hole.x - r.x, bottom - top}, panel);
    showcase_rmgui_draw_fill_rect(target, prepare,
                         (rmgui_rect_t){hole.x + hole.w, top, r.x + r.w - hole.x - hole.w,
                                        bottom - top},
                         panel);
    panel_rows(target, prepare, r, corner, panel, bottom, r.y + r.h);
}

static void paint_backdrops(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t vis = rmgui_rect_intersect(node->rect, node->clip);

    (void)index;
    if (!bd.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    if (cell == CELL_DRIFT) {
        paint_drift_button(target, prepare, node);
        return;
    }
    if (vis.w <= 0 || vis.h <= 0 || sync_look() != 0)
        return;
    if (cell == CELL_SCENE)
        paint_scene(target, prepare, vis, node->rect);
    else if (cell >= CELL_INTRO_CARD)
        paint_card(target, prepare, node, cell);
    else
        paint_canvas(target, prepare, cell, vis, node->rect);
}

/* ----------------------------------------------------------------- time */

static unsigned advance_backdrops(uint16_t dt_ms)
{
    if (!bd.entered)
        return 0;
    (void)SHOW(rmgui_motion_spring_step)(&bd.px, dt_ms);
    (void)rmgui_motion_spring_step(&bd.py, dt_ms);
    if (bd.drift_on)
        bd.drift_ms += dt_ms;
    return backdrops_moving() ? 1u : 0u;
}

/* ---------------------------------------------------------------- input */

/* A pointer move over the page: the parallax springs' target, relative to
 * the page body. A move to where the pointer already is (a rebuild's replay)
 * moves nothing. */
static void note_pointer(int x, int y)
{
    rmgui_rect_t body = cell_rect(CELL_SCENE, 1);
    int bx = x - body.x;
    int by = y - body.y;

    if (bd.pointer_known && x == bd.pointer_x && y == bd.pointer_y)
        return;
    bd.pointer_known = 1;
    bd.pointer_x = x;
    bd.pointer_y = y;
    bx = bx < -32767 ? -32767 : bx > 32767 ? 32767 : bx;
    by = by < -32767 ? -32767 : by > 32767 ? 32767 : by;
    bd.px.target_q16 = bx * RMGUI_MOTION_ONE;
    bd.py.target_q16 = by * RMGUI_MOTION_ONE;
}

static int event_backdrops(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t res;

    if (!bd.entered)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
        note_pointer(in->u.pointer.x, in->u.pointer.y);
    if (cell != CELL_DRIFT)
        return 0;
    res = SHOW(rmgui_button_input)(&bd.drift_button, node_rect(index), in);
    note_result(CELL_NAMES[CELL_DRIFT], res);
    if (res.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        bd.drift_on = !bd.drift_on;
    return res.consumed;
}

static int hotspots_backdrops(void)
{
    int cell;
    for (cell = 0; cell < CELL_INTRO_CARD; ++cell) {
        const rmgui_layout_snapshot_node_t *node;
        if (!bd.built[cell])
            continue;
        node = rmgui_layout_snapshot_node(&g.kernel, bd.nodes[cell]);
        if (node == NULL || !node->visible)
            continue;
        if (push_hotspot(CELL_NAMES[cell], CELL_NAMES[cell], g.page,
                         cell == CELL_SCENE ? cell_rect(CELL_SCENE, 1) : node->rect) != 0)
            return -1;
    }
    return 0;
}

/* ------------------------------------------------------------- receipt */

const char *rmgui_showcase_backdrops_line(void)
{
    char glow[32];
    int far_x, far_y, near_x, near_y, gx, gy;
    unsigned wake;

    if (!backdrops_scenes_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    wake = rmgui_showcase_advance(0);
    parallax(&far_x, &far_y, &near_x, &near_y);
    if (glow_at(&gx, &gy))
        (void)snprintf(glow, sizeof glow, "%d,%d", gx, gy);
    else
        (void)snprintf(glow, sizeof glow, "off");
    (void)snprintf(g.line, sizeof g.line,
                   "clock=%lu moving=%d wake=%u drift=%s drift_ms=%lu "
                   "parallax=far:%d,%d,near:%d,%d glow=%s stop0=#%06lx surface=#%06lx "
                   "cache=%dx%d heap=%zu",
                   (unsigned long)g.clock_ms, backdrops_moving(), wake,
                   bd.drift_on ? "on" : "off", (unsigned long)bd.drift_ms, far_x, far_y,
                   near_x, near_y, glow, (unsigned long)packed(bd.base.colors[0]),
                   (unsigned long)packed(g.style.colors.background), bd.cache.width,
                   bd.cache.height, heap_bytes());
    return g.line;
}

static const page_hooks_t SCENES_TOPIC = {
    build_backdrops, paint_backdrops, event_backdrops, hotspots_backdrops,
    leave_backdrops, advance_backdrops, NULL, NULL
};

static const page_hooks_t *backdrops_topic(void)
{
    switch (backdrops_views.selected) {
    case BACKDROPS_TEXTURES:
        return &TEXTURES_TOPIC;
    default:
        return &SCENES_TOPIC;
    }
}

/* Label of the selected BACKDROPS topic, including across resize rebuilds. */
const char *backdrops_view_label(void)
{
    return BACKDROPS_VIEW_LABELS[backdrops_views.selected];
}

/* Start new top-level BACKDROPS navigation in SCENES. */
void backdrops_view_reset(void)
{
    topic_views_reset(&backdrops_views, 1);
}

static int build_backdrops_page(int parent)
{
    if (topic_views_build(&backdrops_views, parent) != 0)
        return -1;
    return backdrops_topic()->build(parent);
}

static void paint_backdrops_page(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    if (cell >= TOPIC_VIEW_CELL_BASE)
        topic_views_paint(target, prepare, &backdrops_views, node, cell);
    else
        backdrops_topic()->paint(target, prepare, index, node, cell);
}

static int event_backdrops_page(size_t index, int cell, const rmgui_input_t *in)
{
    const page_hooks_t *active = backdrops_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE)
        return topic_views_event(&backdrops_views, cell, in, active);
    return active->event(index, cell, in);
}

static int hotspots_backdrops_page(void)
{
    if (topic_views_hotspots(&backdrops_views) != 0)
        return -1;
    return backdrops_topic()->hotspots();
}

static void leave_backdrops_page(void)
{
    const page_hooks_t *active = backdrops_topic();
    if (active->leave != NULL)
        active->leave();
    topic_views_reset(&backdrops_views, 0);
}

static unsigned advance_backdrops_page(uint16_t dt_ms)
{
    const page_hooks_t *active = backdrops_topic();
    return active->advance != NULL ? active->advance(dt_ms) : 0;
}

static int context_backdrops_page(int x, int y)
{
    const page_hooks_t *active = backdrops_topic();
    return active->context != NULL ? active->context(x, y) : 0;
}

static int command_backdrops_page(int command)
{
    const page_hooks_t *active = backdrops_topic();
    return active->command != NULL ? active->command(command) : 0;
}

const page_hooks_t BACKDROPS_PAGE = {
    build_backdrops_page, paint_backdrops_page, event_backdrops_page,
    hotspots_backdrops_page, leave_backdrops_page, advance_backdrops_page,
    context_backdrops_page, command_backdrops_page
};
