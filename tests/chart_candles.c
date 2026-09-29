/*
 * The candlestick painter (chart_candles.h) against hand-derived extents:
 * every check paints into a clean framebuffer and compares all bytes with
 * literal slot/body/wick rectangles filled verbatim, so a shifted slot, a
 * wick off the slot centre, a swapped up/down colour, or a lost clamp
 * fails. Each check names the invariant it holds and, in its comment, the
 * wrong implementation that breaks it.
 *
 * usage: test-chart_candles            run every check; exit 1 on any failure
 *        test-chart_candles --digest   print digest=<fnv-1a 32, 8 hex digits>
 *                                      of a fixed scene; the line must be
 *                                      equal on every target
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

static const rmgui_color_t UP = {46, 184, 92, 255};
static const rmgui_color_t DOWN = {226, 36, 36, 255};
static const rmgui_color_t CLEAR = {0, 0, 0, 0};
static const rmgui_rect_t EVERYWHERE = {0, 0, 1 << 15, 1 << 15};

/* ---------------------------------------------------------- utilities */

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d\n", w, h);
        exit(1);
    }
}

static void zero(rmgui_fb_t *fb)
{
    rmgui_fb_clear(fb, CLEAR);
}

static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *px = fb->pixels + ((size_t)y * fb->width + x) * 4;
    rmgui_color_t c = {px[0], px[1], px[2], px[3]};
    return c;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int fb_equal(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return a->width == b->width && a->height == b->height &&
           memcmp(a->pixels, b->pixels,
                  (size_t)a->width * (size_t)a->height * 4) == 0;
}

/* The painter's rs: opaque up/down, every other role zero. */
static rmgui_style_resolved_t style(void)
{
    rmgui_style_resolved_t rs;
    memset(&rs, 0, sizeof rs);
    rs.up = UP;
    rs.down = DOWN;
    return rs;
}

/* One expected bar of the picture: a literal rect and its ink. */
typedef struct {
    rmgui_rect_t rect;
    rmgui_color_t ink;
} want_t;

/* 1 when every byte of `got` equals the want list filled verbatim
 * (rmgui_fb_fill_rect, an independent path from the painter's blends)
 * into a clean fb of the same size. */
static int matches(const rmgui_fb_t *got, const want_t *want, size_t n,
                   const char *what, const char *detail)
{
    rmgui_fb_t want_fb;
    size_t i;
    int ok;

    alloc_fb(&want_fb, got->width, got->height);
    zero(&want_fb);
    for (i = 0; i < n; ++i)
        rmgui_fb_fill_rect(&want_fb, want[i].rect, want[i].ink);
    ok = fb_equal(got, &want_fb);
    rmgui_fb_free(&want_fb);
    expect(ok, what, detail);
    return ok;
}

/* The checks below pass an fb-sized clip, so clipping itself is
 * check_clip's subject alone. */

/* ------------------------------------------------------------ extents */

/*
 * extents: candle i's body occupies the slot [rect.x + i*rect.w/count,
 * ..+rect.w/count) less one gap pixel, its wick the 1px column at the slot
 * centre x + body_w/2, both spans between the clamped high/low (wick) and
 * open/close (body) rows. Catches a slot at i*slot_w (drift), a wick at
 * the slot's left edge, a body grown into the gap.
 *
 * rect {8,6,30,20}, count 5: slot_w 6, body_w 5, x = 8,14,20,26,32,
 * wick x = 10,16,22,28,34; y(v) = 6 + (100-v)/5 on view {0,100,0,1000}.
 */
static void check_extents(void)
{
    static const rmgui_chart_candle_t candles[5] = {
        {20, 90, 10, 80},     /* up, mid range */
        {80, 90, 10, 20},     /* down, mid range */
        {50, 70, 30, 50},     /* close == open: 1px body, up */
        {120, 200, 110, 150}, /* every field above v1: clamps to row 6 */
        {-20, -10, -100, -40} /* every field below v0: clamps to row 25 */
    };
    static const want_t want[] = {
        {{10, 8, 1, 17}, UP},    {{8, 10, 5, 13}, UP},
        {{16, 8, 1, 17}, DOWN},  {{14, 10, 5, 13}, DOWN},
        {{22, 12, 1, 9}, UP},    {{20, 16, 5, 1}, UP},
        {{28, 6, 1, 1}, UP},     {{26, 6, 5, 1}, UP},
        {{34, 25, 1, 1}, DOWN},  {{32, 25, 5, 1}, DOWN},
    };
    static const rmgui_chart_view_t view = {0, 100, 0, 1000};
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();

    alloc_fb(&fb, 48, 40);
    zero(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){8, 6, 30, 20}, EVERYWHERE,
                              &view, &rs, candles, 5);
    matches(&fb, want, sizeof want / sizeof want[0], "candles-extents",
            "slot x, body_w slot-1, wick at slot centre, clamped rows");
    expect(same_color(pixel(&fb, 10, 8), UP), "candles-extents",
           "wick top pixel of candle 0 is up ink at alpha 255");
    expect(same_color(pixel(&fb, 8, 22), UP), "candles-extents",
           "body bottom-left of candle 0 is up ink");
    expect(same_color(pixel(&fb, 14, 10), DOWN), "candles-extents",
           "body top-left of candle 1 is down ink");
    expect(same_color(pixel(&fb, 20, 16), UP), "candles-extents",
           "close == open paints its 1px body row up");
    expect(same_color(pixel(&fb, 26, 6), UP), "candles-extents",
           "a candle above the view clamps to rect's top row");
    expect(same_color(pixel(&fb, 32, 25), DOWN), "candles-extents",
           "a candle below the view clamps to rect's bottom row");
    expect(pixel(&fb, 13, 16).a == 0 && pixel(&fb, 37, 16).a == 0,
           "candles-extents", "the 1px slot gaps stay unpainted");
    rmgui_fb_free(&fb);
}

/* -------------------------------------------------------- colour rule */

/*
 * colour-rule: close > open is rs->up, close < open is rs->down,
 * close == open is rs->up. Catches the rule flipped, == treated as down.
 * rect {2,2,10,20}, count 1: body [2..10], mid pixel (6, 11).
 */
static void check_colour_rule(void)
{
    static const rmgui_chart_view_t view = {0, 100, 0, 100};
    static const rmgui_chart_candle_t cases[3] = {
        {40, 80, 20, 60},
        {60, 80, 20, 40},
        {50, 80, 20, 50},
    };
    static const char *names[3] = {"close > open", "close < open",
                                   "close == open"};
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();
    int i;

    alloc_fb(&fb, 24, 24);
    for (i = 0; i < 3; ++i) {
        rmgui_color_t ink = i == 1 ? DOWN : UP;
        zero(&fb);
        rmgui_chart_candles_paint(&fb, (rmgui_rect_t){2, 2, 10, 20},
                                  EVERYWHERE, &view, &rs, &cases[i], 1);
        expect(same_color(pixel(&fb, 6, 11), ink), "candles-colour-rule",
               names[i]);
    }
    rmgui_fb_free(&fb);
}

/* --------------------------------------------------------------- clamp */

/*
 * clamp: a candle entirely above the view paints only rect's top row and
 * one entirely below only its bottom row, although clip allows the whole
 * fb. Catches clamping removed: candle A's rows then map above rect.y and
 * candle B's below the bottom row, outside rect but inside clip, and the
 * whole-fb compare fails. rect {4,8,24,12}: rows 8..19, body [4..26],
 * wick column 15.
 */
static void check_clamp(void)
{
    static const rmgui_chart_view_t view = {0, 100, 0, 1000};
    static const rmgui_chart_candle_t above = {150, 180, 140, 160};
    static const rmgui_chart_candle_t below = {-30, -20, -80, -50};
    static const want_t want_a[] = {{ {15, 8, 1, 1}, UP}, {{4, 8, 23, 1}, UP}};
    static const want_t want_b[] = {{{15, 19, 1, 1}, DOWN},
                                    {{4, 19, 23, 1}, DOWN}};
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();

    alloc_fb(&fb, 48, 40);
    zero(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 8, 24, 12}, EVERYWHERE,
                              &view, &rs, &above, 1);
    matches(&fb, want_a, 2, "candles-clamp",
            "above-range candle paints only rect's top row");
    zero(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 8, 24, 12}, EVERYWHERE,
                              &view, &rs, &below, 1);
    matches(&fb, want_b, 2, "candles-clamp",
            "below-range candle paints only rect's bottom row");
    rmgui_fb_free(&fb);
}

/* ------------------------------------------------------------ overfull */

/*
 * overfull: count above rect.w still paints one pixel per candle; ten
 * candles across six columns land on x = 5 + i*6/10, every column 5..10
 * covered. Catches a zero slot width skipped, a column past the rect.
 * rect {5,10,6,8}: rows y(80)=11..y(10)=17 per candle (view {0,100}).
 */
static void check_overfull(void)
{
    static const rmgui_chart_view_t view = {0, 100, 0, 100};
    static const rmgui_chart_candle_t candles[10] = {
        {20, 80, 10, 70}, {20, 80, 10, 70}, {20, 80, 10, 70},
        {20, 80, 10, 70}, {20, 80, 10, 70}, {20, 80, 10, 70},
        {20, 80, 10, 70}, {20, 80, 10, 70}, {20, 80, 10, 70},
        {20, 80, 10, 70},
    };
    want_t want[6];
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();
    int i;

    for (i = 0; i < 6; ++i) {
        rmgui_rect_t r = {5 + i, 11, 1, 7};
        want[i].rect = r;
        want[i].ink = UP;
    }
    alloc_fb(&fb, 48, 40);
    zero(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){5, 10, 6, 8}, EVERYWHERE,
                              &view, &rs, candles, 10);
    matches(&fb, want, 6, "candles-overfull",
            "count above rect.w paints 1px columns, all inside the rect");
    rmgui_fb_free(&fb);
}

/* -------------------------------------------------------------- single */

/*
 * single: one candle spans rect.w less its gap pixel with the wick at
 * x + body_w/2. Catches a wick at rect's centre, a body at slot_w.
 * rect {3,4,31,20}: body_w 30, body [3..32], wick column 18,
 * y(v) = 4 + (100-v)/5 on view {0,100,0,100}.
 */
static void check_single(void)
{
    static const rmgui_chart_view_t view = {0, 100, 0, 100};
    static const rmgui_chart_candle_t candle = {40, 90, 10, 60};
    static const want_t want[] = {{{18, 6, 1, 17}, UP}, {{3, 12, 30, 5}, UP}};
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();

    alloc_fb(&fb, 48, 40);
    zero(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){3, 4, 31, 20}, EVERYWHERE,
                              &view, &rs, &candle, 1);
    matches(&fb, want, 2, "candles-single",
            "body spans rect.w-1 from rect.x, wick at x + body_w/2");
    expect(same_color(pixel(&fb, 18, 6), UP), "candles-single",
           "wick top pixel at column 18");
    expect(pixel(&fb, 33, 12).a == 0, "candles-single",
           "the gap column after the body stays unpainted");
    rmgui_fb_free(&fb);
}

/* ------------------------------------------------------------ refusals */

/*
 * refusals: NULL fb/rs/view/candles, a zero count, an empty rect, and a
 * view with v0 >= v1 or t0 >= t1 paint nothing. Catches a refused view
 * painted anyway, a NULL rs dereferenced.
 */
static void check_refusals(void)
{
    static const rmgui_chart_candle_t candle = {20, 80, 10, 70};
    static const rmgui_chart_view_t views[] = {
        {100, 0, 0, 1000},    /* inverted values */
        {50, 50, 0, 1000},    /* empty value range */
        {0, 100, 2000, 1000}, /* inverted time */
        {0, 100, 1000, 1000}, /* empty time range */
    };
    static const rmgui_rect_t rects[] = {
        {0, 0, 0, 20},
        {0, 0, 20, 0},
    };
    rmgui_fb_t fb, before;
    rmgui_style_resolved_t rs = style();
    size_t i;

    alloc_fb(&fb, 48, 40);
    alloc_fb(&before, 48, 40);
    zero(&fb);
    zero(&before);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[0], &rs, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[1], &rs, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[2], &rs, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[3], &rs, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[0], NULL, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              NULL, &rs, &candle, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[0], &rs, NULL, 1);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){4, 4, 30, 20}, EVERYWHERE,
                              &views[0], &rs, &candle, 0);
    for (i = 0; i < sizeof rects / sizeof rects[0]; ++i)
        rmgui_chart_candles_paint(&fb, rects[i], EVERYWHERE, &views[0], &rs,
                                  &candle, 1);
    expect(fb_equal(&fb, &before), "candles-refusal",
           "NULL parts, zero count, empty rect, v0 >= v1, t0 >= t1 "
           "paint nothing");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
}

/* ---------------------------------------------------------------- clip */

/*
 * clip: only pixels inside clip ∩ rect paint; candle 0 falls left of the
 * clip entirely, candle 2's body loses its right columns, candle 3 falls
 * right of it entirely. Catches the clip ignored, the rect painted past
 * the clip. rect {2,2,20,20}, clip {6,6,8,8}, count 4: slot_w 5, body_w 4,
 * x = 2,7,12,17; y(v) = 2 + (80-v)/4 on view {0,80,0,80}.
 */
static void check_clip(void)
{
    static const rmgui_chart_view_t view = {0, 80, 0, 80};
    static const rmgui_chart_candle_t candles[4] = {
        {10, 70, 0, 60},
        {60, 70, 10, 20},
        {40, 70, 10, 40},
        {100, 140, 90, 140},
    };
    static const want_t full[] = {
        {{4, 4, 1, 18}, UP},    {{2, 7, 4, 13}, UP},
        {{9, 4, 1, 16}, DOWN},  {{7, 7, 4, 11}, DOWN},
        {{14, 4, 1, 16}, UP},   {{12, 12, 4, 1}, UP},
        {{19, 2, 1, 1}, UP},    {{17, 2, 4, 1}, UP},
    };
    static const rmgui_rect_t clip = {6, 6, 8, 8};
    rmgui_fb_t fb, want_fb;
    rmgui_style_resolved_t rs = style();
    size_t i;

    alloc_fb(&fb, 48, 40);
    alloc_fb(&want_fb, 48, 40);
    zero(&fb);
    zero(&want_fb);
    for (i = 0; i < sizeof full / sizeof full[0]; ++i)
        rmgui_fb_fill_rect(&want_fb,
                           rmgui_rect_intersect(full[i].rect, clip),
                           full[i].ink);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){2, 2, 20, 20}, clip, &view,
                              &rs, candles, 4);
    expect(fb_equal(&fb, &want_fb), "candles-clip",
           "only clip ∩ rect paints, per bar partial and whole");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&want_fb);
}

/* -------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_fb(const rmgui_fb_t *fb)
{
    size_t i, bytes = (size_t)fb->width * (size_t)fb->height * 4;

    for (i = 0; i < bytes; ++i) {
        fnv ^= fb->pixels[i];
        fnv *= 16777619u;
    }
}

/* Every channel varies, alpha included (0 and 255 among them). */
static void pattern(rmgui_fb_t *fb)
{
    int x, y;

    for (y = 0; y < fb->height; ++y)
        for (x = 0; x < fb->width; ++x) {
            uint8_t *px = fb->pixels + ((size_t)y * fb->width + x) * 4;
            px[0] = (uint8_t)(x * 37 + y * 11);
            px[1] = (uint8_t)(x * 5 + y * 29);
            px[2] = (uint8_t)((x * 13) ^ (y * 7));
            px[3] = (uint8_t)(((x + y) % 5 == 0) ? 255 : (x * 3 + y * 17) * 7);
        }
}

/* Two fixed scenes: twelve candles across a wide rect unclipped, nine
 * more across a second rect under an interior clip, over a patterned fb. */
static int print_digest(void)
{
    static const rmgui_chart_view_t view_a = {0, 400, 1000, 61000};
    static const rmgui_chart_candle_t twelve[12] = {
        {10, 80, 0, 60},      {60, 90, 30, 20},     {40, 70, 10, 40},
        {120, 180, 110, 160}, {-40, -10, -80, -20}, {200, 260, 180, 240},
        {240, 300, 200, 280}, {60, 70, 50, 70},     {0, 10, -10, 10},
        {80, 140, 60, 120},   {30, 50, 20, 50},     {140, 160, 120, 130},
    };
    static const rmgui_chart_view_t view_b = {50, 350, 0, 60000};
    static const rmgui_chart_candle_t nine[9] = {
        {60, 120, 40, 100},   {100, 160, 80, 140},  {360, 380, 350, 370},
        {30, 60, 10, 50},     {200, 280, 180, 260}, {120, 130, 110, 120},
        {340, 350, 300, 320}, {60, 90, 50, 80},     {150, 210, 140, 200},
    };
    rmgui_fb_t fb;
    rmgui_style_resolved_t rs = style();

    alloc_fb(&fb, 96, 72);
    pattern(&fb);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){3, 3, 86, 60}, EVERYWHERE,
                              &view_a, &rs, twelve, 12);
    rmgui_chart_candles_paint(&fb, (rmgui_rect_t){30, 6, 60, 40},
                              (rmgui_rect_t){34, 10, 50, 30}, &view_b, &rs,
                              nine, 9);
    hash_fb(&fb);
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
        fprintf(stderr, "usage: test-chart_candles [--digest]\n");
        return 2;
    }
    check_extents();
    check_colour_rule();
    check_clamp();
    check_overfull();
    check_single();
    check_refusals();
    check_clip();
    if (failures != 0) {
        printf("chart_candles: %d FAILED\n", failures);
        return 1;
    }
    printf("chart_candles: PASS\n");
    return 0;
}
