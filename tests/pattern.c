/*
 * The pattern.h contract, through the installed headers and the link
 * contract only. Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-pattern            run every check; exit 1 on any failure
 *        test-pattern --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                                fixed scene of both renderers; the line
 *                                must be equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/pattern.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BPP RMGUI_FB_BYTES_PER_PIXEL

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* ------------------------------------------------------------ fixtures */

static rmgui_fb_t fb_make(int w, int h)
{
    rmgui_fb_t fb = {0, 0, NULL};
    if (rmgui_fb_alloc(&fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc(%d, %d) refused\n", w, h);
        exit(1);
    }
    return fb;
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * BPP;
}

static uint8_t *fb_px(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * BPP;
}

static int fb_equal(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return a->width == b->width && a->height == b->height &&
           memcmp(a->pixels, b->pixels, fb_bytes(a)) == 0;
}

static void fb_noise(rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        fb->pixels[i] = (uint8_t)((i * 37u + 11u + (i >> 7) * 13u) & 255u);
}

static const rmgui_color_t GROUT = {10, 20, 30, 255};
static const rmgui_color_t STAR = {200, 40, 40, 255};
static const rmgui_color_t CROSS = {40, 200, 40, 255};
static const rmgui_color_t FIELD = {40, 40, 200, 255};

static rmgui_pattern_zellige_colors_t opaque_colors(void)
{
    rmgui_pattern_zellige_colors_t c = {GROUT, STAR, CROSS, FIELD};
    return c;
}

static rmgui_pattern_zellige_colors_t translucent_colors(void)
{
    rmgui_pattern_zellige_colors_t c = {{10, 20, 30, 60},
                                        {200, 40, 40, 128},
                                        {40, 200, 40, 100},
                                        {40, 40, 200, 200}};
    return c;
}

/* The premultiplied bytes of a straight colour, derived here independently:
 * round(channel * alpha / 255) with halves up. */
static void expected_premultiplied(rmgui_color_t c, uint8_t out[4])
{
    out[0] = (uint8_t)((c.r * c.a + 127) / 255);
    out[1] = (uint8_t)((c.g * c.a + 127) / 255);
    out[2] = (uint8_t)((c.b * c.a + 127) / 255);
    out[3] = c.a;
}

static int pixel_is(const rmgui_fb_t *fb, int x, int y, rmgui_color_t colour)
{
    uint8_t want[4];
    expected_premultiplied(colour, want);
    return memcmp(fb_px(fb, x, y), want, 4) == 0;
}

static rmgui_fb_t zellige_tile(int w, int h, int cell, int grout,
                               rmgui_pattern_zellige_colors_t colors)
{
    rmgui_fb_t tile = fb_make(w, h);
    if (rmgui_pattern_zellige(&tile, cell, grout, &colors) != 0) {
        printf("FAIL rmgui_pattern_zellige(%d x %d, cell %d, grout %d) refused\n", w, h,
               cell, grout);
        exit(1);
    }
    return tile;
}

/* `small` laid over a transparent fb of big's size with rmgui_backdrop_tile. */
static rmgui_fb_t tiled(const rmgui_fb_t *small, int w, int h)
{
    rmgui_fb_t out = fb_make(w, h);
    rmgui_backdrop_tile(&out, (rmgui_rect_t){0, 0, w, h}, small, 0, 0, RMGUI_DRAW_MODE_OVER);
    return out;
}

/* ------------------------------------------------------------- zellige */

/* A tile rendered once and laid 2 x 2 equals the renderer's output at twice
 * the size with the same cell period, for opaque and translucent colours,
 * a one-cell tile and a tile of several cells. The wrong implementation
 * draws only the stars centred inside the tile, so the half stars on its
 * right and bottom edges are missing and every seam differs. */
static void check_zellige_periodic(void)
{
    static const struct { int w, h, cell, grout; } cases[] = {
        {16, 16, 16, 2}, {24, 36, 12, 1}, {60, 40, 20, 3}, {42, 28, 14, 2}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        for (int translucent = 0; translucent < 2; ++translucent) {
            rmgui_pattern_zellige_colors_t colors =
                translucent ? translucent_colors() : opaque_colors();
            rmgui_fb_t small = zellige_tile(cases[i].w, cases[i].h, cases[i].cell,
                                            cases[i].grout, colors);
            rmgui_fb_t big = zellige_tile(cases[i].w * 2, cases[i].h * 2, cases[i].cell,
                                          cases[i].grout, colors);
            rmgui_fb_t laid = tiled(&small, cases[i].w * 2, cases[i].h * 2);
            expect(fb_equal(&laid, &big), "a 2 x 2 tiling equals the double-size render",
                   translucent ? "translucent" : "opaque");
            rmgui_fb_free(&small);
            rmgui_fb_free(&big);
            rmgui_fb_free(&laid);
        }
    }
}

/* The tile is mirror-symmetric about its vertical and horizontal axes with
 * exactly equal bytes: all four channels of pixel (x, y) equal those of
 * (w-1-x, y) and (x, h-1-y). The wrong implementation rounds a piece's
 * corners from one side only (or lays pieces from the tile's centre), so
 * some edge pixel differs by a coverage step. */
static void check_zellige_symmetric(void)
{
    for (int translucent = 0; translucent < 2; ++translucent) {
        rmgui_pattern_zellige_colors_t colors =
            translucent ? translucent_colors() : opaque_colors();
        rmgui_fb_t tile = zellige_tile(63, 42, 21, 2, colors);
        int bad_x = 0, bad_y = 0;
        for (int y = 0; y < tile.height; ++y) {
            for (int x = 0; x < tile.width; ++x) {
                bad_x += memcmp(fb_px(&tile, x, y), fb_px(&tile, tile.width - 1 - x, y), BPP) != 0;
                bad_y += memcmp(fb_px(&tile, x, y), fb_px(&tile, x, tile.height - 1 - y), BPP) != 0;
            }
        }
        expect(bad_x == 0, "vertical-axis mirror is byte exact", "63 x 42, cell 21");
        expect(bad_y == 0, "horizontal-axis mirror is byte exact", "63 x 42, cell 21");
        rmgui_fb_free(&tile);
    }
}

/* Direct point-in-square OR point-in-diamond, independent of the renderer's
 * span rasterization. Coordinates are Q8; strict tests match the documented
 * 16 x 16 grid. Nearest periodic centre handles all four tile corners. */
static unsigned star_union_samples(int x, int y, int cell, int h, int rp)
{
    int period = cell * 256;
    unsigned samples = 0;
    for (int j = 0; j < 16; ++j) {
        int dy = y * 256 + j * 16 + 8;
        if (dy > period - dy)
            dy = period - dy;
        for (int i = 0; i < 16; ++i) {
            int dx = x * 256 + i * 16 + 8;
            if (dx > period - dx)
                dx = period - dx;
            samples += (dx < h && dy < h) || dx + dy < rp;
        }
    }
    return samples;
}

/* ADD saturates the overlapping outlines (pixel 4,1 in cell16/grout2
 * becomes 255 instead of 234); max of separately resolved coverages also
 * fails where each outline contributes samples outside the other.
 * Check every pixel, including concave joins, tips and wrapped corners,
 * against a sample-union oracle with opaque and two translucent palettes.
 * Non-star pieces match grout to isolate the star's weight and alpha. */
static void check_zellige_star_union(void)
{
    /* Inset half-side and tip distance in Q8, rounded from the public
     * geometry using sqrt(2)'s Q16 constants, not renderer span helpers. */
    static const struct { int cell, grout, h, rp; } cases[] = {
        {4, 1, 234, 331}, {7, 1, 506, 715}, {12, 1, 958, 1355},
        {16, 2, 1192, 1686}, {21, 2, 1645, 2326}, {20, 5, 1170, 1655},
        {40, 4, 3108, 4396}};
    static const struct { rmgui_color_t star, other; } palettes[] = {
        {{255, 255, 255, 255}, {0, 0, 0, 255}},
        {{223, 71, 19, 117}, {31, 149, 239, 53}},
        {{13, 211, 67, 37}, {229, 41, 157, 203}}};
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; ++c) {
        for (size_t p = 0; p < sizeof palettes / sizeof palettes[0]; ++p) {
            rmgui_color_t other = palettes[p].other;
            rmgui_pattern_zellige_colors_t colors = {other, palettes[p].star, other, other};
            int cell = cases[c].cell;
            rmgui_fb_t tile = zellige_tile(cell, cell, cell, cases[c].grout, colors);
            uint8_t star[4], grout[4];
            expected_premultiplied(colors.star, star);
            expected_premultiplied(other, grout);
            int bad = 0;
            for (int y = 0; y < cell; ++y) {
                for (int x = 0; x < cell; ++x) {
                    unsigned samples =
                        star_union_samples(x, y, cell, cases[c].h, cases[c].rp);
                    unsigned coverage = (samples * 255 + 128) / 256;
                    uint8_t want[4];
                    for (int ch = 0; ch < 4; ++ch)
                        want[ch] = (uint8_t)((coverage * star[ch] +
                                             (255 - coverage) * grout[ch] + 127) / 255);
                    bad += memcmp(fb_px(&tile, x, y), want, 4) != 0;
                }
            }
            char detail[80];
            snprintf(detail, sizeof detail, "cell %d, grout %d, palette %lu, %d mismatches",
                     cell, cases[c].grout, (unsigned long)p, bad);
            expect(bad == 0, "star coverage is the sample-area union", detail);
            rmgui_fb_free(&tile);
        }
    }
}

/* Cell 40, grout 4: the pieces sit where the doc comment puts them. Probes
 * (all in a 40 x 40 tile) are the star's centre and corner, the middle of
 * its axis arm and the inside of its diagonal tip, the cross's centre and
 * the middle of one arm, the point where two stars touch, and a point
 * beyond the diagonal tip. The wrong implementation scales a star by the
 * cell instead of cell / sqrt(2), or paints the cross over the stars. */
static void check_zellige_geometry(void)
{
    rmgui_pattern_zellige_colors_t colors = opaque_colors();
    rmgui_fb_t tile = zellige_tile(40, 40, 40, 4, colors);
    expect(pixel_is(&tile, 0, 0, STAR), "star centre", "(0, 0)");
    expect(pixel_is(&tile, 39, 39, STAR), "star centre of the next cell", "(39, 39)");
    expect(pixel_is(&tile, 10, 0, STAR), "star axis arm", "(10, 0)");
    expect(pixel_is(&tile, 9, 9, STAR), "star diagonal tip inside", "(9, 9)");
    expect(pixel_is(&tile, 14, 14, GROUT), "grout beyond the diagonal tip", "(14, 14)");
    expect(pixel_is(&tile, 20, 20, FIELD), "cross centre", "(20, 20)");
    expect(pixel_is(&tile, 20, 30, CROSS), "cross arm", "(20, 30)");
    expect(pixel_is(&tile, 20, 0, GROUT), "where two stars touch", "(20, 0)");
    rmgui_fb_free(&tile);
}

static int piece_of(const rmgui_fb_t *tile, int x, int y)
{
    if (pixel_is(tile, x, y, STAR))
        return 1;
    if (pixel_is(tile, x, y, CROSS))
        return 2;
    if (pixel_is(tile, x, y, FIELD))
        return 3;
    return 0;
}

/* No two pixels of different piece colours touch (4-neighbourhood), and
 * pure grout pixels exist: the grout separates every piece. The wrong
 * implementation paints the pieces edge to edge and the grout only as a
 * background, which would show where pieces meet at a shared edge. */
static void check_zellige_grout_separates(void)
{
    rmgui_pattern_zellige_colors_t colors = opaque_colors();
    rmgui_fb_t tile = zellige_tile(120, 120, 40, 4, colors);
    int touching = 0, grout_pixels = 0, wrapped = 0;
    for (int y = 0; y < tile.height; ++y) {
        for (int x = 0; x < tile.width; ++x) {
            int here = piece_of(&tile, x, y);
            grout_pixels += pixel_is(&tile, x, y, GROUT);
            if (here == 0)
                continue;
            if (x + 1 < tile.width) {
                int right = piece_of(&tile, x + 1, y);
                touching += right != 0 && right != here;
            }
            if (y + 1 < tile.height) {
                int below = piece_of(&tile, x, y + 1);
                touching += below != 0 && below != here;
            }
        }
    }
    /* Every pixel is a piece, grout, or an anti-aliased mix of neighbours. */
    for (int y = 0; y < tile.height; ++y)
        for (int x = 0; x < tile.width; ++x)
            wrapped += piece_of(&tile, x, y) == 0 && !pixel_is(&tile, x, y, GROUT);
    expect(touching == 0, "different pieces never touch", "cell 40, grout 4");
    expect(grout_pixels > 0 && wrapped > 0, "grout and anti-aliased edges are present",
           "cell 40, grout 4");
    rmgui_fb_free(&tile);
}

/* Down the column through a cross's centre, the grout between the centre
 * square and an arm is grout_px wide: the run of pure grout pixels is grout
 * or grout - 1 long (it starts mid-pixel). The wrong implementation insets
 * each piece by the whole grout width, doubling the line, or by none. */
static void check_zellige_grout_width(void)
{
    static const int grouts[] = {2, 4, 6};
    for (size_t g = 0; g < sizeof grouts / sizeof grouts[0]; ++g) {
        int grout = grouts[g], cell = 60;
        rmgui_pattern_zellige_colors_t colors = opaque_colors();
        rmgui_fb_t tile = zellige_tile(cell, cell, cell, grout, colors);
        int x = cell / 2, y = cell / 2;
        while (y < cell && pixel_is(&tile, x, y, FIELD))
            ++y;
        while (y < cell && !pixel_is(&tile, x, y, GROUT) && !pixel_is(&tile, x, y, CROSS))
            ++y; /* the anti-aliased pixel where the field ends */
        int run = 0;
        while (y < cell && pixel_is(&tile, x, y, GROUT)) {
            ++run;
            ++y;
        }
        expect(run >= grout - 1 && run <= grout, "grout width between pieces", "cell 60");
        rmgui_fb_free(&tile);
    }
}

/* With translucent colours, a pixel inside a whole piece holds exactly that
 * piece's premultiplied colour, and no pixel's alpha leaves the range of
 * the four colours' alphas (60..200). The wrong implementation paints the
 * pieces over a grout fill, so a whole piece shows its colour composited
 * over the grout and the alpha rises above the piece's own. */
static void check_zellige_translucent(void)
{
    rmgui_pattern_zellige_colors_t colors = translucent_colors();
    rmgui_fb_t tile = zellige_tile(40, 40, 40, 4, colors);
    expect(pixel_is(&tile, 0, 0, colors.star), "translucent star is its own colour", "(0, 0)");
    expect(pixel_is(&tile, 20, 20, colors.field), "translucent field is its own colour",
           "(20, 20)");
    expect(pixel_is(&tile, 20, 30, colors.cross), "translucent cross is its own colour",
           "(20, 30)");
    expect(pixel_is(&tile, 14, 14, colors.grout), "translucent grout is its own colour",
           "(14, 14)");
    int outside = 0;
    for (int y = 0; y < tile.height; ++y) {
        for (int x = 0; x < tile.width; ++x) {
            uint8_t a = fb_px(&tile, x, y)[3];
            outside += a < 60 || a > 200;
        }
    }
    expect(outside == 0, "alpha stays within the colours' alphas", "40 x 40");
    rmgui_fb_free(&tile);
}

static void expect_refused(int result, const rmgui_fb_t *tile, const rmgui_fb_t *before,
                           const char *what)
{
    expect(result == -1, what, "returns -1");
    if (tile != NULL)
        expect(fb_equal(tile, before), what, "tile unchanged");
}

/* A tile that cannot be rendered is refused with -1 and left byte for byte
 * as it was: a bad cell or grout, a tile that is not a whole number of cells
 * or is over the size limit, an empty or NULL tile, NULL colours. The wrong
 * implementation clears the tile before validating it. */
static void check_zellige_refusals(void)
{
    rmgui_pattern_zellige_colors_t colors = opaque_colors();
    rmgui_fb_t tile = fb_make(40, 40), before = fb_make(40, 40);
    rmgui_fb_t wide = fb_make(4100, 4);
    rmgui_fb_t wide_before = fb_make(4100, 4);
    rmgui_fb_t empty = {0, 0, NULL};
    fb_noise(&tile);
    fb_noise(&before);
    fb_noise(&wide);
    fb_noise(&wide_before);

    expect_refused(rmgui_pattern_zellige(&tile, 0, 2, &colors), &tile, &before, "cell 0");
    expect_refused(rmgui_pattern_zellige(&tile, 40, 0, &colors), &tile, &before, "grout 0");
    expect_refused(rmgui_pattern_zellige(&tile, 40, -1, &colors), &tile, &before,
                   "negative grout");
    expect_refused(rmgui_pattern_zellige(&tile, 40, 11, &colors), &tile, &before,
                   "cell below 4 * grout");
    expect_refused(rmgui_pattern_zellige(&tile, 24, 2, &colors), &tile, &before,
                   "tile not a whole number of cells");
    expect_refused(rmgui_pattern_zellige(&tile, 40, 2, NULL), &tile, &before, "NULL colours");
    expect_refused(rmgui_pattern_zellige(&empty, 40, 2, &colors), NULL, NULL, "empty tile");
    expect_refused(rmgui_pattern_zellige(NULL, 40, 2, &colors), NULL, NULL, "NULL tile");
    expect(rmgui_pattern_zellige(&wide, 4, 1, &colors) == 0,
           "zellige accepts a tile wider than 4096", "4100 x 4");
    memcpy(wide_before.pixels, wide.pixels, (size_t)4100 * 4 * 4);
    rmgui_fb_t excessive = {32768, 4, wide.pixels};
    expect_refused(rmgui_pattern_zellige(&excessive, 4, 1, &colors),
                   &wide, &wide_before, "Q16 coordinate overflow");
    rmgui_fb_free(&before);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&wide_before);
    rmgui_fb_free(&wide);
}

/* --------------------------------------------------------------- hatch */

static const rmgui_color_t BLACK = {0, 0, 0, 255};
static const rmgui_color_t WHITE = {255, 255, 255, 255};

static rmgui_fb_t hatch_tile(int w, int h, int spacing, int width, rmgui_color_t line,
                             rmgui_color_t field)
{
    rmgui_fb_t tile = fb_make(w, h);
    if (rmgui_pattern_hatch(&tile, spacing, width, line, field) != 0) {
        printf("FAIL rmgui_pattern_hatch(%d x %d, spacing %d, width %d) refused\n", w, h,
               spacing, width);
        exit(1);
    }
    return tile;
}

/* The hatch tiled 2 x 2 equals its double-size render, opaque and
 * translucent. The wrong implementation draws only the lines that start on
 * the tile's top edge, leaving the lower-left triangle empty. */
static void check_hatch_periodic(void)
{
    static const struct { int w, h, spacing, width; } cases[] = {{16, 16, 8, 3}, {12, 18, 6, 2}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        for (int translucent = 0; translucent < 2; ++translucent) {
            rmgui_color_t line = translucent ? (rmgui_color_t){200, 30, 30, 140} : BLACK;
            rmgui_color_t field = translucent ? (rmgui_color_t){30, 30, 200, 70} : WHITE;
            rmgui_fb_t small = hatch_tile(cases[i].w, cases[i].h, cases[i].spacing,
                                          cases[i].width, line, field);
            rmgui_fb_t big = hatch_tile(cases[i].w * 2, cases[i].h * 2, cases[i].spacing,
                                        cases[i].width, line, field);
            rmgui_fb_t laid = tiled(&small, cases[i].w * 2, cases[i].h * 2);
            expect(fb_equal(&laid, &big), "a 2 x 2 hatch tiling equals the double-size render",
                   translucent ? "translucent" : "opaque");
            rmgui_fb_free(&small);
            rmgui_fb_free(&big);
            rmgui_fb_free(&laid);
        }
    }
}

/* Lines run top-left to bottom-right, one through the origin, spacing_px
 * apart along a row, width_px wide across: along a row, one period of the
 * pattern holds line coverage of width * sqrt(2) px. The wrong
 * implementation runs the lines the other way, measures the width along the
 * row (coverage 3 px instead of 4.24), or anchors the family elsewhere. */
static void check_hatch_geometry(void)
{
    rmgui_fb_t tile = hatch_tile(32, 32, 8, 3, BLACK, WHITE);
    expect(pixel_is(&tile, 2, 2, BLACK), "line through the origin", "(2, 2)");
    expect(pixel_is(&tile, 20, 20, BLACK), "line through the origin, far", "(20, 20)");
    expect(pixel_is(&tile, 9, 1, BLACK), "second line of the family", "(9, 1)");
    expect(pixel_is(&tile, 6, 2, WHITE), "field between lines", "(6, 2)");
    expect(pixel_is(&tile, 3, 7, WHITE), "field between lines, other side", "(3, 7)");
    int coverage = 0;
    for (int x = 6; x < 14; ++x)
        coverage += 255 - fb_px(&tile, x, 10)[0];
    expect(coverage >= 1050 && coverage <= 1110, "line coverage per period is width * sqrt(2)",
           "row 10, one period");
    rmgui_fb_free(&tile);
}

/* Same refusal contract as the zellige: -1 and the tile untouched. */
static void check_hatch_refusals(void)
{
    rmgui_fb_t tile = fb_make(32, 32), before = fb_make(32, 32);
    rmgui_fb_t wide = fb_make(4100, 4);
    rmgui_fb_t wide_before = fb_make(4100, 4);
    rmgui_fb_t empty = {0, 0, NULL};
    fb_noise(&tile);
    fb_noise(&before);
    fb_noise(&wide);
    fb_noise(&wide_before);

    expect_refused(rmgui_pattern_hatch(&tile, 0, 1, BLACK, WHITE), &tile, &before, "spacing 0");
    expect_refused(rmgui_pattern_hatch(&tile, 8, 0, BLACK, WHITE), &tile, &before, "width 0");
    expect_refused(rmgui_pattern_hatch(&tile, 8, 6, BLACK, WHITE), &tile, &before,
                   "lines that would touch");
    expect_refused(rmgui_pattern_hatch(&tile, 12, 2, BLACK, WHITE), &tile, &before,
                   "tile not a whole number of periods");
    expect_refused(rmgui_pattern_hatch(&empty, 8, 2, BLACK, WHITE), NULL, NULL, "empty tile");
    expect_refused(rmgui_pattern_hatch(NULL, 8, 2, BLACK, WHITE), NULL, NULL, "NULL tile");
    expect(rmgui_pattern_hatch(&wide, 4, 1, BLACK, WHITE) == 0,
           "hatch accepts a tile wider than 4096", "4100 x 4");
    memcpy(wide_before.pixels, wide.pixels, (size_t)4100 * 4 * 4);
    rmgui_fb_t excessive = {32768, 4, wide.pixels};
    expect_refused(rmgui_pattern_hatch(&excessive, 4, 1, BLACK, WHITE),
                   &wide, &wide_before, "Q16 coordinate overflow");
    expect(rmgui_pattern_hatch(&tile, 8, 5, BLACK, WHITE) == 0, "the widest lines that fit",
           "spacing 8, width 5");
    rmgui_fb_free(&before);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&wide_before);
    rmgui_fb_free(&wide);
}

/* ------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_bytes(const uint8_t *bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        fnv ^= bytes[i];
        fnv *= 16777619u;
    }
}

/* A fixed scene: a gradient with a translucent zellige tile and a hatch
 * tile laid over it at offsets; both tiles and the framebuffer are hashed. */
static int print_digest(void)
{
    rmgui_fb_t fb = fb_make(200, 120);
    rmgui_draw_vgrad_stop_t grad[2] = {{0, {20, 24, 60, 255}}, {119, {90, 30, 70, 255}}};
    rmgui_draw_vgrad(&fb, (rmgui_rect_t){0, 0, 200, 120}, grad, 2);

    rmgui_pattern_zellige_colors_t colors = translucent_colors();
    rmgui_fb_t zellige = zellige_tile(72, 48, 24, 2, colors);
    rmgui_fb_t hatch = hatch_tile(16, 16, 8, 2, (rmgui_color_t){255, 220, 120, 160},
                                  (rmgui_color_t){0, 0, 0, 40});
    fnv = 2166136261u;
    hash_bytes(zellige.pixels, fb_bytes(&zellige));
    hash_bytes(hatch.pixels, fb_bytes(&hatch));
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){10, 10, 180, 100}, &zellige, 5, 7,
                        RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){0, 0, 100, 60}, &hatch, -3, 2,
                        RMGUI_DRAW_MODE_OVER);
    hash_bytes(fb.pixels, fb_bytes(&fb));
    rmgui_fb_free(&hatch);
    rmgui_fb_free(&zellige);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-pattern [--digest]\n");
        return 2;
    }
    check_zellige_periodic();
    check_zellige_symmetric();
    check_zellige_star_union();
    check_zellige_geometry();
    check_zellige_grout_separates();
    check_zellige_grout_width();
    check_zellige_translucent();
    check_zellige_refusals();
    check_hatch_periodic();
    check_hatch_geometry();
    check_hatch_refusals();
    if (failures != 0)
        return 1;
    printf("pattern: zellige and hatch periodicity, symmetry, star union, grout, translucency "
           "and refusal contract PASS\n");
    return 0;
}
