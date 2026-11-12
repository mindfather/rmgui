/*
 * The bar, flame and heat painters of chart_bars.h, chart_flame.h and
 * chart_heat.h, through the installed headers and the link contract only.
 * Each check names the invariant it holds and, in its comment, the wrong
 * implementation that breaks it. Paints land on an opaque framebuffer
 * cleared before each one; colours are read back verbatim (every paint is
 * an opaque fill, so OVER leaves the source colour).
 *
 * usage: test-chart_perf FONT            run every check; exit 1 on failure
 *        test-chart_perf --digest FONT   print digest=<fnv-1a 32, 8 hex
 *                                        digits> of a fixed chart scene;
 *                                        the line must be equal on every
 *                                        target
 */
#include "rmgui/rmgui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 128
#define H 96

static int failures;
static rmgui_font_t g_font;
static unsigned char *g_font_bytes;
static rmgui_style_resolved_t g_rs;
static rmgui_fb_t g_fb;

static const rmgui_color_t CLEAR = {20, 24, 28, 255};
static const rmgui_rect_t EVERYWHERE = {-(1 << 30), -(1 << 30),
                                        2000000000, 2000000000};

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* The library never reads files: the test reads the font named on the
 * command line and hands the bytes to rmgui_font_init. */
static unsigned char *load_file(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data = NULL;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0 || (end = ftell(fp)) < 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    data = malloc((size_t)end);
    if (data != NULL &&
        (fread(data, 1, (size_t)end, fp) != (size_t)end ||
         ferror(fp))) {
        free(data);
        data = NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

/* A hand-filled resolved style: the chart roles the ChartStyle leg adds to
 * rmgui_style_resolved_t, set literal so this leg gates without it. */
static void init_style(void)
{
    static const rmgui_color_t series[6] = {
        {200, 80, 40, 255}, {0, 100, 200, 255}, {46, 184, 92, 255},
        {220, 40, 30, 255}, {160, 90, 220, 255}, {230, 200, 60, 255},
    };
    memset(&g_rs, 0, sizeof g_rs);
    g_rs.background = (rmgui_color_t){10, 10, 10, 255};
    g_rs.text = (rmgui_color_t){240, 240, 240, 255};
    g_rs.grid = (rmgui_color_t){60, 60, 60, 255};
    g_rs.grid_strong = (rmgui_color_t){90, 90, 90, 255};
    memcpy(g_rs.series, series, sizeof series);
}

static rmgui_color_t pixel(int x, int y)
{
    const unsigned char *p = g_fb.pixels + ((size_t)y * (size_t)g_fb.width + (size_t)x) * 4;
    rmgui_color_t c = {p[0], p[1], p[2], p[3]};
    return c;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int pixel_is(int x, int y, rmgui_color_t c)
{
    return same_color(pixel(x, y), c);
}

static void clear(void)
{
    rmgui_fb_clear(&g_fb, CLEAR);
}

/* 1 when every byte equals the snapshot (a refused paint changed none). */
static int unchanged(const unsigned char *before)
{
    return memcmp(before, g_fb.pixels,
                  (size_t)g_fb.width * (size_t)g_fb.height * 4) == 0;
}

/* The depth ramp blends 1/8 toward the chart background per step. */
static rmgui_color_t depth_color(int d)
{
    rmgui_color_t c = g_rs.series[d % 6];
    for (int k = 0; k < d; ++k) {
        c.r = (uint8_t)((c.r * 224 + g_rs.background.r * 32) / 256);
        c.g = (uint8_t)((c.g * 224 + g_rs.background.g * 32) / 256);
        c.b = (uint8_t)((c.b * 224 + g_rs.background.b * 32) / 256);
    }
    return c;
}

/* ------------------------------------------------------------- bars */

/* bars-grouped-columns: with padding 0, group g of 3 over a 90 px plot
 * owns x [30g, 30g+30) and series s of 2 the half [15s, 15s+15) of it;
 * a full-height bar (value == v_max) paints its series colour down to the
 * last row. Catches a series index read column-major, groups laid along y. */
static void check_bars_grouped(void)
{
    int32_t values[6];
    rmgui_rect_t rect = {0, 0, 90, 30};
    g_rs.padding_x = 0;
    g_rs.padding_y = 0;
    for (int g = 0; g < 3; ++g)
        for (int s = 0; s < 2; ++s)
            values[g * 2 + s] = 100;
    clear();
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 3, 2,
                           100, 0);
    for (int g = 0; g < 3; ++g)
        for (int s = 0; s < 2; ++s) {
            int x0 = 30 * g + 15 * s;
            expect(pixel_is(x0, 29, g_rs.series[s]) &&
                   pixel_is(x0 + 14, 29, g_rs.series[s]) &&
                   pixel_is(x0, 0, g_rs.series[s]),
                   "bars-grouped-columns", "bar outside its sub-column");
            if (s == 0)
                expect(pixel_is(x0 + 15, 29, g_rs.series[1]),
                       "bars-grouped-columns", "sub-column edge off by one");
        }
}

/* bars-padding-inset: plot = rect inset by padding_x/y; each bar keeps a
 * padding_x/2 inset per side, never losing its last pixel. Catches padding
 * applied once instead of per side, the gap dropped. */
static void check_bars_padding(void)
{
    int32_t values[3] = {50, 50, 50};
    rmgui_rect_t rect = {0, 0, 98, 40};
    g_rs.padding_x = 4;
    g_rs.padding_y = 4;
    clear();
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 3, 1,
                           50, 0);
    /* plot = {4,4,90,32}; group 0 column [4,34); bar [6,32) x [4,36). */
    expect(pixel_is(6, 35, g_rs.series[0]) &&
           pixel_is(31, 35, g_rs.series[0]) &&
           pixel_is(6, 4, g_rs.series[0]),
           "bars-padding-inset", "bar not inside its inset column");
    expect(pixel_is(5, 35, CLEAR) && pixel_is(32, 35, CLEAR) &&
           pixel_is(3, 35, CLEAR) && pixel_is(6, 3, CLEAR) &&
           pixel_is(6, 36, CLEAR),
           "bars-padding-inset", "gap or padding painted over");
}

/* bars-stacked-order: series stack bottom-up in index order, series 0 at
 * the bottom; equal thirds of a 30 px plot with values {1,1,1}, v_max 3.
 * Catches the stack painted top-down (mutation: order inverted). */
static void check_bars_stacked(void)
{
    int32_t values[3] = {1, 1, 1};
    rmgui_rect_t rect = {0, 0, 20, 30};
    g_rs.padding_x = 0;
    g_rs.padding_y = 0;
    clear();
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 1, 3,
                           3, 1);
    expect(pixel_is(10, 29, g_rs.series[0]) &&
           pixel_is(10, 20, g_rs.series[0]),
           "bars-stacked-order", "series 0 not at the bottom");
    expect(pixel_is(10, 19, g_rs.series[1]) &&
           pixel_is(10, 10, g_rs.series[1]),
           "bars-stacked-order", "series 1 not in the middle");
    expect(pixel_is(10, 9, g_rs.series[2]) &&
           pixel_is(10, 0, g_rs.series[2]),
           "bars-stacked-order", "series 2 not on top");
}

/* bars-stacked-clamp: a stack overshooting v_max is cut at the plot's top
 * edge; nothing paints above it. Catches the cumulative sum unclamped. */
static void check_bars_stacked_clamp(void)
{
    int32_t values[3] = {2, 2, 2};
    rmgui_rect_t rect = {0, 0, 20, 30};
    g_rs.padding_x = 0;
    g_rs.padding_y = 0;
    clear();
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 1, 3,
                           3, 1);
    expect(pixel_is(10, 0, g_rs.series[1]) &&
           pixel_is(10, 29, g_rs.series[0]),
           "bars-stacked-clamp", "overflow not clamped to the top edge");
}

/* bar-h-width: the fill is round(value * row.w / v_max) px from row.x,
 * full row height; value >= v_max fills the row, value <= 0 or v_max <= 0
 * paints nothing. Catches a truncating divide, a clamp skipped. */
static void check_bar_h(void)
{
    rmgui_rect_t row = {10, 5, 40, 6};
    unsigned char *before =
        malloc((size_t)g_fb.width * (size_t)g_fb.height * 4);
    rmgui_color_t fill = {1, 2, 3, 255};
    clear();
    rmgui_chart_bar_h(&g_fb, row, EVERYWHERE, &g_rs, 1, 3, fill);
    /* round(40/3) = 13: x [10, 23) filled. */
    expect(pixel_is(10, 5, fill) && pixel_is(22, 10, fill) &&
           pixel_is(23, 5, CLEAR) && pixel_is(10, 11, CLEAR),
           "bar-h-width", "fill width not round(value*row.w/v_max)");
    clear();
    rmgui_chart_bar_h(&g_fb, row, EVERYWHERE, &g_rs, 7, 3, fill);
    expect(pixel_is(49, 5, fill), "bar-h-width", "value > v_max not clamped");
    clear();
    memcpy(before, g_fb.pixels, (size_t)g_fb.width * (size_t)g_fb.height * 4);
    rmgui_chart_bar_h(&g_fb, row, EVERYWHERE, &g_rs, 1, 0, fill);
    rmgui_chart_bar_h(&g_fb, row, EVERYWHERE, &g_rs, -1, 3, fill);
    rmgui_chart_bar_h(NULL, row, EVERYWHERE, &g_rs, 1, 3, fill);
    expect(unchanged(before), "bar-h-width", "refusal painted");
    free(before);
}

/* ------------------------------------------------------------ flame */

/* The fixed tree every flame check shares, over rect {0,0,100,90},
 * total 100: roots A (60) and B (40); A's children A1 (30), A2 (30);
 * A1's children A1a (10) and A1b (25, overshoots: 10+25 > 30, clamped).
 * Cells: A [0,60)x[0,30), B [60,100)x[0,30), A1 [0,30)x[30,60),
 * A2 [30,60)x[30,60), A1a [0,10)x[60,90), A1b [10,30)x[60,90). */
#define FLAME_RECT {0, 0, 100, 90}
static const rmgui_chart_frame_t FLAME[] = {
    {-1, "alpha", 5, 60},
    {-1, "beta", 4, 40},
    {0, "a1", 2, 30},
    {0, "a2", 2, 30},
    {2, "a1a", 3, 10},
    {2, "a1b", 3, 25},
};

static void paint_flame(const rmgui_chart_frame_t *frames, size_t count)
{
    rmgui_rect_t rect = FLAME_RECT;
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            frames, count, 100);
}

/* Geometry-only paint: a NULL font paints the cells without labels, so
 * text pixels cannot corrupt the colour oracles. */
static void paint_flame_bare(void)
{
    rmgui_rect_t rect = FLAME_RECT;
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, NULL, 12,
                            FLAME, 6, 100);
}

/* flame-layout: children widths are proportional to their inclusive values
 * against the parent's, inside the parent's span; rows split rect.h over
 * max_depth+1. Catches children sized against the total, rows stacked
 * bottom-up. */
static void check_flame_layout(void)
{
    clear();
    paint_flame_bare();
    /* Both roots paint series[0]; the discriminators are the rows below:
     * A's children cover exactly A's span, B has none. */
    expect(pixel_is(59, 15, depth_color(0)) &&
           pixel_is(60, 15, depth_color(0)) &&
           pixel_is(99, 15, depth_color(0)),
           "flame-layout", "root spans not proportional to values");
    expect(pixel_is(29, 45, depth_color(1)) &&
           pixel_is(30, 45, depth_color(1)) &&
           pixel_is(59, 45, depth_color(1)) &&
           pixel_is(60, 45, CLEAR) && pixel_is(99, 45, CLEAR) &&
           pixel_is(5, 75, depth_color(2)),
           "flame-layout", "child span wrong inside parent");
}

/* flame-clamp: A1b (25, after A1a's 10, against A1's 30) is cut at the
 * parent's right edge x=30; no pixel of the depth-2 colour lands at or
 * beyond it. Catches the overshoot clamp dropped (mutation: child width
 * exceeds parent). */
static void check_flame_clamp(void)
{
    clear();
    paint_flame_bare();
    expect(pixel_is(29, 75, depth_color(2)),
           "flame-clamp", "clamped child lost its last pixel");
    expect(!same_color(pixel(30, 75), depth_color(2)) &&
           !same_color(pixel(59, 75), depth_color(2)),
           "flame-clamp", "child width exceeds its parent");
}

static void check_flame_depth_color(void)
{
    clear();
    paint_flame_bare();
    expect(pixel_is(15, 45, (rmgui_color_t){1, 88, 176, 255}) &&
           pixel_is(5, 75, (rmgui_color_t){37, 143, 72, 255}),
           "flame-depth-color", "depth blend must approach the chart background");
    for (int light = 0; light < 2; ++light) {
        rmgui_color_t root = {80, 140, 200, 255};
        rmgui_color_t deepest;
        for (int i = 0; i < 6; ++i)
            g_rs.series[i] = root;
        g_rs.background = light ? (rmgui_color_t){240, 240, 240, 255}
                                : (rmgui_color_t){10, 10, 10, 255};
        clear();
        paint_flame_bare();
        deepest = pixel(5, 75);
        expect(pixel_is(15, 15, root) &&
               (light ? pixel_is(5, 75, (rmgui_color_t){117, 163, 209, 255})
                      : pixel_is(5, 75, (rmgui_color_t){63, 108, 155, 255})) &&
               (light ? deepest.r > root.r && deepest.g > root.g && deepest.b > root.b
                      : deepest.r < root.r && deepest.g < root.g && deepest.b < root.b),
               "flame-depth-direction", "depth must fade toward either light or dark background");
    }
    init_style();
}

/* flame-hit: every painted cell centre round-trips to its frame; a point
 * outside the rect misses. Catches the hit test disagreeing with the
 * painted layout. */
static void check_flame_hit(void)
{
    rmgui_rect_t rect = FLAME_RECT;
    static const struct { int x, y; size_t idx; } centres[] = {
        {30, 15, 0}, {80, 15, 1}, {15, 45, 2},
        {45, 45, 3}, {5, 75, 4}, {20, 75, 5},
    };
    size_t idx = 999;
    for (size_t k = 0; k < sizeof centres / sizeof centres[0]; ++k) {
        expect(rmgui_chart_flame_hit(&rect, FLAME, 6, 100,
                                     centres[k].x, centres[k].y,
                                     &idx) == 0 && idx == centres[k].idx,
               "flame-hit", "cell centre did not round-trip");
    }
    expect(rmgui_chart_flame_hit(&rect, FLAME, 6, 100, -1, 15, &idx) == -1 &&
           rmgui_chart_flame_hit(&rect, FLAME, 6, 100, 30, 90, &idx) == -1 &&
           rmgui_chart_flame_hit(&rect, FLAME, 6, 100, 30, 15, NULL) == -1 &&
           rmgui_chart_flame_hit(&rect, FLAME, 0, 100, 30, 15, &idx) == -1,
           "flame-hit", "miss not refused");
}

/* flame-label: the label paints inside its cell band, clipped to the cell:
 * a label far wider than the cell never marks the neighbour's cell.
 * Catches the text clip dropped, the label painted under the neighbour. */
static void check_flame_label(void)
{
    static const char LONG[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    rmgui_chart_frame_t frames[6];
    memcpy(frames, FLAME, sizeof frames);
    frames[0].text = LONG;
    frames[0].text_len = sizeof LONG - 1;
    for (int k = 1; k < 6; ++k) {
        frames[k].text = NULL;
        frames[k].text_len = 0;
    }
    clear();
    paint_flame(frames, 6);
    /* Small-px text blends: no pixel may reach the ink exactly, so the
     * oracle is any pixel inside A's cell band that differs from the solid
     * cell fill. */
    int labelled = 0;
    for (int y = 1; y < 29 && !labelled; ++y)
        for (int x = 1; x < 59; ++x)
            if (!pixel_is(x, y, depth_color(0)))
                labelled = 1;
    expect(labelled, "flame-label", "no label pixel in the cell band");
    /* B's cell (x [60,100), y [0,30)) stays its solid fill: no bleed. */
    int bled = 0;
    for (int y = 0; y < 30 && !bled; ++y)
        for (int x = 60; x < 100; ++x)
            if (!pixel_is(x, y, depth_color(0)))
                bled = 1;
    expect(!bled, "flame-label", "label bled into the neighbour cell");
    g_rs.background = (rmgui_color_t){255, 255, 255, 255};
    g_rs.text = g_rs.series[0] = (rmgui_color_t){0, 0, 0, 255};
    clear();
    paint_flame(frames, 6);
    labelled = 0;
    for (int y = 1; y < 29 && !labelled; ++y)
        for (int x = 1; x < 59; ++x)
            if (pixel(x, y).r > 128)
                labelled = 1;
    expect(labelled, "flame-label-contrast", "dark cells need the light background role for labels");
    init_style();
}

/* ------------------------------------------------------------- heat */

/* heat-cells: the grid is exactly rows x cols over rect; each cell centre
 * is rmgui_chart_heat_color of its value; values outside [v0,v1] clamp.
 * Catches the ramp inverted (mutation: v0 at series[0]), cells offset. */
static void check_heat_cells(void)
{
    int32_t cells[6] = {0, 25, 100, 200, -5, 50};
    rmgui_rect_t rect = {0, 0, 60, 20};
    clear();
    rmgui_chart_heat_paint(&g_fb, rect, EVERYWHERE, &g_rs, cells, 2, 3,
                           0, 100);
    /* cells are 20x10; centres at (10+20c, 5+10r). */
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 3; ++c) {
            int32_t v = cells[r * 3 + c];
            rmgui_color_t want =
                rmgui_chart_heat_color(&g_rs, v, 0, 100);
            expect(pixel_is(10 + 20 * c, 5 + 10 * r, want),
                   "heat-cells", "cell centre colour != heat_color");
        }
    expect(pixel_is(10, 5, g_rs.background) &&
           pixel_is(50, 5, g_rs.series[0]),
           "heat-cells", "ramp stops not at background/series[0]");
}

/* heat-refusal: v0 == v1, NULL cells and zero rows paint nothing;
 * heat_color of an empty ramp is background. Catches a divide by
 * v1 - v0 == 0. */
static void check_heat_refusal(void)
{
    int32_t cells[4] = {1, 2, 3, 4};
    rmgui_rect_t rect = {0, 0, 20, 20};
    unsigned char *before =
        malloc((size_t)g_fb.width * (size_t)g_fb.height * 4);
    clear();
    memcpy(before, g_fb.pixels, (size_t)g_fb.width * (size_t)g_fb.height * 4);
    rmgui_chart_heat_paint(&g_fb, rect, EVERYWHERE, &g_rs, cells, 2, 2, 5, 5);
    rmgui_chart_heat_paint(&g_fb, rect, EVERYWHERE, &g_rs, NULL, 2, 2, 0, 9);
    rmgui_chart_heat_paint(&g_fb, rect, EVERYWHERE, &g_rs, cells, 0, 2, 0, 9);
    rmgui_chart_heat_paint(NULL, rect, EVERYWHERE, &g_rs, cells, 2, 2, 0, 9);
    expect(unchanged(before), "heat-refusal", "refusal painted");
    expect(same_color(rmgui_chart_heat_color(&g_rs, 7, 5, 5),
                      g_rs.background),
           "heat-refusal", "empty ramp not background");
    free(before);
}

/* --------------------------------------------------------- refusals */

/* bars-flame-refusal: NULL and empty arguments paint nothing and do not
 * crash. Catches a guard dropped at the boundary. */
static void check_bars_flame_refusal(void)
{
    int32_t values[4] = {1, 2, 3, 4};
    rmgui_rect_t rect = {0, 0, 40, 30};
    unsigned char *before =
        malloc((size_t)g_fb.width * (size_t)g_fb.height * 4);
    clear();
    memcpy(before, g_fb.pixels, (size_t)g_fb.width * (size_t)g_fb.height * 4);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, NULL, 2, 2, 9, 0);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 0, 2, 9, 0);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 2, 0, 9, 1);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 2, 2, 0, 0);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, &g_rs, values, 2, 2, -3, 1);
    rmgui_chart_bars_paint(NULL, rect, EVERYWHERE, &g_rs, values, 2, 2, 9, 0);
    rmgui_chart_bars_paint(&g_fb, rect, EVERYWHERE, NULL, values, 2, 2, 9, 0);
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            NULL, 6, 100);
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            FLAME, 0, 100);
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            FLAME, 6, 0);
    rmgui_chart_flame_paint(&g_fb, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            FLAME, 6, -5);
    rmgui_chart_flame_paint(NULL, rect, EVERYWHERE, &g_rs, &g_font, 12,
                            FLAME, 6, 100);
    expect(unchanged(before), "bars-flame-refusal", "refusal painted");
    free(before);
}

/* bars-flame-clip: paints write only inside clip ∩ rect. Catches the clip
 * intersect skipped (a fill run to the rect's own edge). */
static void check_clip(void)
{
    int32_t values[4] = {9, 9, 9, 9};
    int32_t cells[4] = {0, 30, 60, 100};
    rmgui_rect_t rect = {0, 0, 60, 40};
    rmgui_rect_t clip = {10, 10, 20, 15};
    clear();
    rmgui_chart_bars_paint(&g_fb, rect, clip, &g_rs, values, 2, 2, 9, 0);
    rmgui_chart_flame_paint(&g_fb, rect, clip, &g_rs, &g_font, 12,
                            FLAME, 6, 100);
    rmgui_chart_heat_paint(&g_fb, rect, clip, &g_rs, cells, 2, 2, 0, 100);
    expect(pixel_is(0, 0, CLEAR) && pixel_is(9, 20, CLEAR) &&
           pixel_is(30, 20, CLEAR) && pixel_is(20, 9, CLEAR) &&
           pixel_is(20, 25, CLEAR) && pixel_is(127, 95, CLEAR),
           "bars-flame-clip", "paint escaped the clip");
}

/* ------------------------------------------------------------- digest */

static int print_digest(void)
{
    static const int32_t grouped[8] = {30, 70, 50, 50, 80, 20, 10, 90};
    static const int32_t stacked[9] = {1, 2, 3, 3, 2, 1, 2, 2, 2};
    static const int32_t cells[18] = {0, 17, 33, 50, 67, 83,
                                      100, 83, 67, 50, 33, 17,
                                      25, 25, 75, 75, 0, 100};
    rmgui_rect_t bounds = {0, 0, W, H};
    uint32_t fnv = 2166136261u;
    clear();
    g_rs.padding_x = 2;
    g_rs.padding_y = 2;
    rmgui_chart_bars_paint(&g_fb, bounds, EVERYWHERE, &g_rs, grouped,
                           4, 2, 100, 0);
    rmgui_chart_bars_paint(&g_fb, (rmgui_rect_t){64, 0, 64, 40}, EVERYWHERE,
                           &g_rs, stacked, 3, 3, 9, 1);
    for (int k = 0; k < 3; ++k)
        rmgui_chart_bar_h(&g_fb, (rmgui_rect_t){4, 44 + k * 6, 60, 5},
                          EVERYWHERE, &g_rs, 20 + 30 * k, 100,
                          g_rs.series[k]);
    rmgui_chart_flame_paint(&g_fb, (rmgui_rect_t){0, 64, 100, 32},
                            EVERYWHERE, &g_rs, &g_font, 9, FLAME, 6, 100);
    rmgui_chart_heat_paint(&g_fb, (rmgui_rect_t){104, 44, 24, 48},
                           (rmgui_rect_t){104, 44, 24, 40}, &g_rs, cells,
                           3, 6, 0, 100);
    for (size_t i = 0; i < (size_t)W * H * 4; ++i) {
        fnv ^= g_fb.pixels[i];
        fnv *= 16777619u;
    }
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    int digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    const char *font_path = argv[digest ? 2 : 1];
    size_t length = 0;
    if ((digest && argc != 3) || (!digest && argc != 2)) {
        fprintf(stderr, "usage: test-chart_perf [--digest] FONT\n");
        return 2;
    }
    g_font_bytes = load_file(font_path, &length);
    if (g_font_bytes == NULL ||
        rmgui_font_init(&g_font, g_font_bytes, length) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n",
               font_path);
        return 1;
    }
    if (rmgui_fb_alloc(&g_fb, W, H) != 0) {
        printf("FAIL fb: rmgui_fb_alloc refused %dx%d\n", W, H);
        return 1;
    }
    init_style();
    if (digest)
        return print_digest();
    check_bars_grouped();
    check_bars_padding();
    check_bars_stacked();
    check_bars_stacked_clamp();
    check_bar_h();
    check_flame_layout();
    check_flame_clamp();
    check_flame_depth_color();
    check_flame_hit();
    check_flame_label();
    check_heat_cells();
    check_heat_refusal();
    check_bars_flame_refusal();
    check_clip();
    rmgui_font_fini(&g_font);
    rmgui_fb_free(&g_fb);
    free(g_font_bytes);
    if (failures != 0) {
        printf("chart_perf: %d FAILED\n", failures);
        return 1;
    }
    printf("chart_perf: PASS\n");
    return 0;
}
