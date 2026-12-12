/*
 * The shaped painters: rmgui_fb_blit_shaped (fb.h), rmgui_mask_fill (mask.h)
 * and rmgui_backdrop_tile_shaped (backdrop.h), through the installed headers
 * and the link contract only. Each check names the invariant it holds and,
 * in its comment, the wrong implementation that breaks it.
 *
 * usage: test-shape_paint            run every check; exit 1 on any failure
 *        test-shape_paint --digest   print digest=<fnv-1a 32, 8 hex digits>
 *                                    of a fixed scene of the three painters;
 *                                    the line must be equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/pattern.h"

#include <limits.h>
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

static rmgui_fb_t fb_copy(const rmgui_fb_t *fb)
{
    rmgui_fb_t out = fb_make(fb->width, fb->height);
    memcpy(out.pixels, fb->pixels, fb_bytes(fb));
    return out;
}

/* Source pixels that vary in every byte, alpha included. */
static void fb_noise(rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        fb->pixels[i] = (uint8_t)((i * 37u + 11u + (i >> 7) * 13u) & 255u);
}

/* A translucent background that is a function of (x - ox, y - oy). */
static void fb_background(rmgui_fb_t *fb, int ox, int oy)
{
    for (int y = 0; y < fb->height; ++y) {
        for (int x = 0; x < fb->width; ++x) {
            int u = x - ox + 1000, v = y - oy + 1000;
            uint8_t *p = fb_px(fb, x, y);
            p[0] = (uint8_t)((u * 7 + v * 3 + 11) & 255);
            p[1] = (uint8_t)((u * 5 + v * 11 + 3) & 255);
            p[2] = (uint8_t)((u * 13 + v * 2 + 90) & 255);
            p[3] = (uint8_t)(128 + (u + v) % 128);
        }
    }
}

static void fb_flat(rmgui_fb_t *fb, rmgui_color_t c)
{
    rmgui_fb_clear(fb, c);
}

/* A crop of `src` at (sx, sy) equals a crop of `dst` at (dx, dy). */
static int region_equal(const rmgui_fb_t *a, int ax, int ay, const rmgui_fb_t *b, int bx, int by,
                        int w, int h)
{
    for (int y = 0; y < h; ++y)
        if (memcmp(fb_px(a, ax, ay + y), fb_px(b, bx, by + y), (size_t)w * BPP) != 0)
            return 0;
    return 1;
}

static rmgui_mask_t mask_make(int w, int h, uint8_t value)
{
    rmgui_mask_t m = {0, 0, NULL};
    if (rmgui_mask_alloc(&m, w, h) != 0) {
        printf("FAIL rmgui_mask_alloc(%d, %d) refused\n", w, h);
        exit(1);
    }
    memset(m.coverage, value, (size_t)w * (size_t)h);
    return m;
}

/* 256 x 1, coverage x at column x. */
static rmgui_mask_t mask_ramp(void)
{
    rmgui_mask_t m = mask_make(256, 1, 0);
    for (int x = 0; x < 256; ++x)
        m.coverage[x] = (uint8_t)x;
    return m;
}

static rmgui_mask_t mask_ellipse(int w, int h)
{
    rmgui_mask_t m = mask_make(w, h, 0);
    if (rmgui_mask_ellipse(&m) != 0) {
        printf("FAIL rmgui_mask_ellipse refused\n");
        exit(1);
    }
    return m;
}

static const rmgui_rect_t EVERYWHERE = {-1000, -1000, 4000, 4000};

static rmgui_pattern_zellige_colors_t translucent_colors(void)
{
    rmgui_pattern_zellige_colors_t c = {{10, 20, 30, 60},
                                        {200, 40, 40, 128},
                                        {40, 200, 40, 100},
                                        {40, 40, 200, 200}};
    return c;
}

static rmgui_pattern_zellige_colors_t opaque_colors(void)
{
    rmgui_pattern_zellige_colors_t c = {{10, 20, 30, 255},
                                        {200, 40, 40, 255},
                                        {40, 200, 40, 255},
                                        {40, 40, 200, 255}};
    return c;
}

/* A zellige tile, 24 x 24, premultiplied. */
static rmgui_fb_t zellige_tile(rmgui_pattern_zellige_colors_t colors)
{
    rmgui_fb_t tile = fb_make(24, 24);
    if (rmgui_pattern_zellige(&tile, 12, 1, &colors) != 0) {
        printf("FAIL rmgui_pattern_zellige refused\n");
        exit(1);
    }
    return tile;
}

/* round(n / 255), halves up; derived here from the documented rule. */
static unsigned rnd255(unsigned n)
{
    return (n + 127) / 255;
}

/* ----------------------------------------------- full coverage: unshaped */

/* With coverage 255 everywhere a mask of any size paints exactly what the
 * unshaped painter paints, over offsets, a clip that cuts the rect, a rect
 * hanging off the fb and both resample filters. The wrong implementation
 * rounds coverage 255 to something other than the identity (c / 256), shifts
 * the resampling with the clip, or mishandles the rect's origin. */
static void check_full_coverage_blit(void)
{
    rmgui_fb_t bg = fb_make(40, 30), src = fb_make(13, 9);
    rmgui_mask_t solid = mask_make(3, 3, 255);
    static const struct {
        rmgui_rect_t src_rect, rect, clip;
        rmgui_color_t tint;
    } cases[] = {
        {{1, 2, 10, 6}, {-3, 2, 30, 17}, {2, 0, 25, 19}, {255, 255, 255, 255}},
        {{0, 0, 13, 9}, {5, 4, 4, 3}, {-1000, -1000, 4000, 4000}, {200, 150, 255, 180}},
        {{0, 0, 13, 9}, {30, 20, 40, 30}, {-1000, -1000, 4000, 4000}, {255, 255, 255, 255}},
        {{3, 3, 5, 5}, {10, 10, 5, 5}, {-1000, -1000, 4000, 4000}, {90, 255, 17, 255}},
        {{0, 0, 13, 9}, {2, 2, 26, 18}, {-1000, -1000, 4000, 4000}, {255, 255, 255, 77}},
    };
    fb_background(&bg, 0, 0);
    fb_noise(&src);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_fb_t a = fb_copy(&bg), b = fb_copy(&bg);
        rmgui_fb_blit_masked(&a, &src, cases[i].src_rect, cases[i].rect, cases[i].clip,
                             cases[i].rect, 0, cases[i].tint);
        rmgui_fb_blit_shaped(&b, &src, cases[i].src_rect, cases[i].rect, cases[i].clip, &solid,
                             cases[i].tint);
        expect(!fb_equal(&a, &bg), "full coverage blit paints", "reference unchanged");
        expect(fb_equal(&a, &b), "full coverage blit equals rmgui_fb_blit_masked radius 0",
               "bytes differ");
        rmgui_fb_free(&a);
        rmgui_fb_free(&b);
    }
    rmgui_mask_free(&solid);
    rmgui_fb_free(&src);
    rmgui_fb_free(&bg);
}

static void check_full_coverage_fill(void)
{
    rmgui_fb_t bg = fb_make(40, 30);
    rmgui_mask_t solid = mask_make(2, 2, 255);
    static const struct {
        rmgui_rect_t rect, clip;
        rmgui_color_t color;
    } cases[] = {
        {{-3, 2, 30, 17}, {2, 0, 25, 19}, {200, 100, 50, 200}},
        {{5, 4, 4, 3}, {-1000, -1000, 4000, 4000}, {10, 20, 30, 255}},
        {{30, 20, 40, 30}, {25, 15, 100, 100}, {5, 5, 5, 1}},
        {{-10, -10, 80, 80}, {3, 3, 9, 9}, {255, 0, 0, 128}},
    };
    fb_background(&bg, 0, 0);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_fb_t a = fb_copy(&bg), b = fb_copy(&bg);
        rmgui_draw_fill_rect(&a, rmgui_rect_intersect(cases[i].rect, cases[i].clip),
                             cases[i].color);
        rmgui_mask_fill(&b, cases[i].rect, cases[i].clip, &solid, cases[i].color);
        expect(!fb_equal(&a, &bg), "full coverage fill paints", "reference unchanged");
        expect(fb_equal(&a, &b), "full coverage fill equals rmgui_draw_fill_rect of rect and clip",
               "bytes differ");
        rmgui_fb_free(&a);
        rmgui_fb_free(&b);
    }
    rmgui_mask_free(&solid);
    rmgui_fb_free(&bg);
}

static void check_full_coverage_tile(void)
{
    rmgui_fb_t bg = fb_make(40, 30);
    rmgui_fb_t tile = zellige_tile(translucent_colors());
    rmgui_mask_t solid = mask_make(5, 4, 255);
    static const struct {
        rmgui_rect_t rect;
        int offset_x, offset_y;
        rmgui_draw_mode_t mode;
    } cases[] = {
        {{-10, -6, 70, 50}, 5, -7, RMGUI_DRAW_MODE_OVER},
        {{-10, -6, 70, 50}, -30, 100, RMGUI_DRAW_MODE_ADD},
        {{3, 4, 9, 5}, 23, 1, RMGUI_DRAW_MODE_OVER},
        {{3, 4, 9, 5}, 0, 0, RMGUI_DRAW_MODE_ADD},
        {{20, 10, 40, 40}, -1, -1, RMGUI_DRAW_MODE_OVER},
    };
    fb_background(&bg, 0, 0);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_fb_t a = fb_copy(&bg), b = fb_copy(&bg);
        rmgui_backdrop_tile(&a, cases[i].rect, &tile, cases[i].offset_x, cases[i].offset_y,
                            cases[i].mode);
        rmgui_backdrop_tile_shaped(&b, cases[i].rect, &tile, cases[i].offset_x,
                                   cases[i].offset_y, &solid, cases[i].mode);
        expect(!fb_equal(&a, &bg), "full coverage tile paints", "reference unchanged");
        expect(fb_equal(&a, &b), "full coverage tile equals rmgui_backdrop_tile", "bytes differ");
        rmgui_fb_free(&a);
        rmgui_fb_free(&b);
    }
    rmgui_mask_free(&solid);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&bg);
}

/* ------------------------------------------------------ zero coverage */

/* Coverage 0 changes no byte, whatever the colour, tint and mode. The wrong
 * implementation blends at a minimum alpha or writes a zero source over the
 * pixel. */
static void check_zero_coverage(void)
{
    rmgui_fb_t bg = fb_make(40, 30), src = fb_make(13, 9);
    rmgui_fb_t tile = zellige_tile(opaque_colors());
    rmgui_mask_t none = mask_make(4, 4, 0);
    fb_background(&bg, 0, 0);
    fb_noise(&src);

    rmgui_fb_t a = fb_copy(&bg);
    rmgui_fb_blit_shaped(&a, &src, (rmgui_rect_t){0, 0, 13, 9}, (rmgui_rect_t){2, 2, 30, 20},
                         EVERYWHERE, &none, (rmgui_color_t){255, 255, 255, 255});
    expect(fb_equal(&a, &bg), "coverage 0 blit changes nothing", "bytes differ");
    rmgui_mask_fill(&a, (rmgui_rect_t){2, 2, 30, 20}, EVERYWHERE, &none,
                    (rmgui_color_t){255, 255, 255, 255});
    expect(fb_equal(&a, &bg), "coverage 0 fill changes nothing", "bytes differ");
    rmgui_backdrop_tile_shaped(&a, (rmgui_rect_t){2, 2, 30, 20}, &tile, 3, 4, &none,
                               RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&a, (rmgui_rect_t){2, 2, 30, 20}, &tile, 3, 4, &none,
                               RMGUI_DRAW_MODE_ADD);
    expect(fb_equal(&a, &bg), "coverage 0 tile changes nothing", "bytes differ");
    rmgui_fb_free(&a);
    rmgui_mask_free(&none);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&src);
    rmgui_fb_free(&bg);
}

/* ------------------------------------------------- partial coverage */

/* Over a 256 x 1 ramp mask stretched over a 256 x 3 rect, column x has
 * coverage x, and every pixel is exactly the documented value. The wrong
 * implementation truncates instead of rounding, divides by 256, applies the
 * coverage to the tint before the sample's alpha (a different rounding for
 * some x), or scales only the alpha of a tile pixel. */
static void check_ramp_fill(void)
{
    rmgui_fb_t fb = fb_make(256, 3), bg;
    rmgui_mask_t ramp = mask_ramp();
    const rmgui_color_t color = {200, 100, 50, 200};
    fb_background(&fb, 0, 0);
    bg = fb_copy(&fb);
    rmgui_mask_fill(&fb, (rmgui_rect_t){0, 0, 256, 3}, EVERYWHERE, &ramp, color);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 256; ++x) {
            const uint8_t *u = fb_px(&bg, x, y);
            rmgui_color_t want = rmgui_draw_blend(
                (rmgui_color_t){u[0], u[1], u[2], u[3]},
                (rmgui_color_t){color.r, color.g, color.b, (uint8_t)rnd255(color.a * (unsigned)x)});
            if (memcmp(fb_px(&fb, x, y), &want, 4) != 0) {
                expect(0, "ramp fill pixel equals the documented blend", "column differs");
                x = 256;
                y = 3;
            }
        }
    }
    rmgui_fb_free(&bg);
    rmgui_fb_free(&fb);
    rmgui_mask_free(&ramp);
}

static void check_ramp_blit(void)
{
    rmgui_fb_t fb = fb_make(256, 3), bg, src = fb_make(1, 1);
    rmgui_mask_t ramp = mask_ramp();
    const rmgui_color_t tint = {255, 128, 255, 100};
    const uint8_t sample[4] = {100, 200, 50, 180};
    memcpy(src.pixels, sample, 4);
    fb_background(&fb, 0, 0);
    bg = fb_copy(&fb);
    rmgui_fb_blit_shaped(&fb, &src, (rmgui_rect_t){0, 0, 1, 1}, (rmgui_rect_t){0, 0, 256, 3},
                         EVERYWHERE, &ramp, tint);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 256; ++x) {
            const uint8_t *u = fb_px(&bg, x, y);
            unsigned alpha = rnd255(rnd255(sample[3] * (unsigned)tint.a) * (unsigned)x);
            rmgui_color_t want = rmgui_draw_blend(
                (rmgui_color_t){u[0], u[1], u[2], u[3]},
                (rmgui_color_t){(uint8_t)rnd255(sample[0] * (unsigned)tint.r),
                                (uint8_t)rnd255(sample[1] * (unsigned)tint.g),
                                (uint8_t)rnd255(sample[2] * (unsigned)tint.b), (uint8_t)alpha});
            if (memcmp(fb_px(&fb, x, y), &want, 4) != 0) {
                expect(0, "ramp blit pixel equals the documented blend", "column differs");
                x = 256;
                y = 3;
            }
        }
    }
    rmgui_fb_free(&bg);
    rmgui_fb_free(&fb);
    rmgui_fb_free(&src);
    rmgui_mask_free(&ramp);
}

static void check_ramp_tile(void)
{
    static const rmgui_draw_mode_t modes[2] = {RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD};
    rmgui_fb_t tile = fb_make(1, 1);
    rmgui_mask_t ramp = mask_ramp();
    const uint8_t premultiplied[4] = {40, 80, 120, 160};
    memcpy(tile.pixels, premultiplied, 4);
    for (int m = 0; m < 2; ++m) {
        rmgui_fb_t fb = fb_make(256, 3), bg;
        fb_background(&fb, 0, 0);
        bg = fb_copy(&fb);
        rmgui_backdrop_tile_shaped(&fb, (rmgui_rect_t){0, 0, 256, 3}, &tile, 0, 0, &ramp,
                                   modes[m]);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 256; ++x) {
                const uint8_t *u = fb_px(&bg, x, y);
                uint8_t want[4];
                unsigned scaled_alpha = rnd255(premultiplied[3] * (unsigned)x);
                for (int c = 0; c < 4; ++c) {
                    unsigned s = rnd255(premultiplied[c] * (unsigned)x);
                    unsigned v = modes[m] == RMGUI_DRAW_MODE_OVER
                                     ? s + rnd255(u[c] * (255u - scaled_alpha))
                                     : (u[c] + s > 255u ? 255u : u[c] + s);
                    want[c] = (uint8_t)v;
                }
                if (memcmp(fb_px(&fb, x, y), want, 4) != 0) {
                    expect(0, "ramp tile pixel equals the documented composite",
                           modes[m] == RMGUI_DRAW_MODE_OVER ? "OVER differs" : "ADD differs");
                    x = 256;
                    y = 3;
                }
            }
        }
        rmgui_fb_free(&bg);
        rmgui_fb_free(&fb);
    }
    rmgui_fb_free(&tile);
    rmgui_mask_free(&ramp);
}

/* ----------------------------------------------------- nearest stretch */

/* Whether rect pixel (dx, dy) reads coverage 255 of the mask
 * [[0, 255], [255, 0]] under mask.h's rule. */
static int diagonal_covered(int dx, int dy)
{
    return ((dy * 2 / 3) ^ (dx * 2 / 5)) == 1;
}

static const rmgui_color_t PLAIN_BG = {50, 60, 70, 255};

/* A 2 x 2 mask [[0, 255], [255, 0]] stretched over a 5 x 3 rect reads
 * column (dx * 2 / 5) and row (dy * 2 / 3): in the top row pixel 2 is
 * uncovered and pixel 3 covered, and in the first column the second row is
 * uncovered and the third covered. The wrong implementation rounds to the
 * nearest mask pixel and flips both pairs. Under a clip starting at rect
 * column 3 (blit and fill) the visible pixels read the same bytes: the
 * wrong implementation stretches the mask over the clipped part. */
static void check_nearest_stretch(void)
{
    static const uint8_t RED[4] = {255, 0, 0, 255}, BLUE[4] = {0, 0, 255, 255},
                         GREEN[4] = {0, 255, 0, 255};
    static const char *const NAMES[3] = {"rmgui_fb_blit_shaped", "rmgui_mask_fill",
                                         "rmgui_backdrop_tile_shaped"};
    const uint8_t background[4] = {PLAIN_BG.r, PLAIN_BG.g, PLAIN_BG.b, PLAIN_BG.a};
    const rmgui_rect_t rect = {2, 1, 5, 3};
    rmgui_mask_t diagonal = mask_make(2, 2, 0);
    rmgui_fb_t src = fb_make(1, 1), tile = fb_make(1, 1);
    diagonal.coverage[1] = 255;
    diagonal.coverage[2] = 255;
    memcpy(src.pixels, RED, 4);
    memcpy(tile.pixels, GREEN, 4);

    for (int painter = 0; painter < 3; ++painter) {
        for (int clipped = 0; clipped < (painter == 2 ? 1 : 2); ++clipped) {
            rmgui_fb_t fb = fb_make(10, 6);
            rmgui_rect_t clip = clipped ? (rmgui_rect_t){rect.x + 3, 0, 100, 100} : EVERYWHERE;
            const uint8_t *ink = painter == 0 ? RED : painter == 1 ? BLUE : GREEN;
            int ok = 1;
            fb_flat(&fb, PLAIN_BG);
            if (painter == 0)
                rmgui_fb_blit_shaped(&fb, &src, (rmgui_rect_t){0, 0, 1, 1}, rect, clip, &diagonal,
                                     (rmgui_color_t){255, 255, 255, 255});
            else if (painter == 1)
                rmgui_mask_fill(&fb, rect, clip, &diagonal, (rmgui_color_t){0, 0, 255, 255});
            else
                rmgui_backdrop_tile_shaped(&fb, rect, &tile, 0, 0, &diagonal, RMGUI_DRAW_MODE_OVER);
            for (int y = 0; y < fb.height; ++y) {
                for (int x = 0; x < fb.width; ++x) {
                    int dx = x - rect.x, dy = y - rect.y;
                    int inside = dx >= 0 && dx < rect.w && dy >= 0 && dy < rect.h;
                    int covered = inside && diagonal_covered(dx, dy) && (!clipped || dx >= 3);
                    ok = ok && memcmp(fb_px(&fb, x, y), covered ? ink : background, 4) == 0;
                }
            }
            expect(ok, "mask stretched by the nearest-pixel rule", NAMES[painter]);
            rmgui_fb_free(&fb);
        }
    }
    rmgui_mask_free(&diagonal);
    rmgui_fb_free(&src);
    rmgui_fb_free(&tile);
}

static int contains(rmgui_rect_t rect, int x, int y)
{
    int64_t dx = (int64_t)x - rect.x, dy = (int64_t)y - rect.y;
    return dx >= 0 && dx < rect.w && dy >= 0 && dy < rect.h;
}

/* Compare each pixel to the floor rule at the original origin. Splitting
 * the clip leaves holes, and the widest span crosses the blit's column
 * window. The huge rect crosses a mask boundary inside the small fb. */
static void check_clipped_sampling(void)
{
    enum { W = 97, H = 11, MW = 7, MH = 9 };
    static const struct {
        rmgui_rect_t rect, spans[2];
    } cases[] = {
        {{-11, -2, 111, 7}, {{2, 0, 17, H}, {27, 1, 69, H}}},
        {{-1, -2, 6, 7}, {{0, 1, 5, 2}, {1, 4, 3, 1}}},
        {{-(INT_MAX / MW) * 3, -(INT_MAX / MH) * 4, INT_MAX, INT_MAX},
         {{0, 0, 23, H}, {41, 0, W - 41, H}}},
        {{3, 2, INT_MAX, INT_MAX}, {{0, 0, W, H}, {INT_MAX, 2, INT_MAX, H}}},
        {{INT_MIN, INT_MIN, INT_MAX, INT_MAX}, {{0, 0, W, H}, {1, 2, 3, 4}}},
    };
    static const char *const names[] = {"blit", "fill", "tile"};
    const rmgui_color_t white = {255, 255, 255, 255};
    rmgui_mask_t mask = mask_make(MW, MH, 0);
    rmgui_fb_t fb = fb_make(W, H), ink = fb_make(1, 1);
    fb_flat(&ink, white);
    for (int i = 0; i < MW * MH; ++i)
        mask.coverage[i] = (uint8_t)(i % 6 == 0 ? 0 : 3 + i * 4);

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_rect_t rect = cases[i].rect;
        const rmgui_rect_t *spans = cases[i].spans;
        for (int painter = 0; painter < 3; ++painter) {
            fb_flat(&fb, (rmgui_color_t){0, 0, 0, 0});
            if (painter == 2) {
                rmgui_backdrop_tile_shaped(&fb, rect, &ink, INT_MAX, INT_MIN, &mask,
                                           RMGUI_DRAW_MODE_OVER);
            } else {
                for (int s = 0; s < 2; ++s)
                    if (painter == 0)
                        rmgui_fb_blit_shaped(&fb, &ink, (rmgui_rect_t){0, 0, 1, 1},
                                             rect, spans[s], &mask, white);
                    else
                        rmgui_mask_fill(&fb, rect, spans[s], &mask, white);
            }
            int ok = 1;
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    uint8_t a = 0;
                    if (contains(rect, x, y) &&
                        (painter == 2 || contains(spans[0], x, y) || contains(spans[1], x, y))) {
                        int64_t mx = ((int64_t)x - rect.x) * MW / rect.w;
                        int64_t my = ((int64_t)y - rect.y) * MH / rect.h;
                        a = mask.coverage[my * MW + mx];
                    }
                    const uint8_t want[] = {a, a, a, a};
                    ok &= memcmp(fb_px(&fb, x, y), want, BPP) == 0;
                }
            }
            char detail[32];
            snprintf(detail, sizeof detail, "%s, case %zu", names[painter], i);
            expect(ok, "clipped mask positions follow the exact floor ratio", detail);
        }
    }
    rmgui_fb_free(&ink);
    rmgui_fb_free(&fb);
    rmgui_mask_free(&mask);
}

/* ------------------------------------------------------------ clipping */

/* A rect hanging off the fb paints the same bytes as the same call on a
 * larger fb with everything moved by (10, 10): the part inside is a crop.
 * The wrong implementation restarts the mask or tile at the first visible
 * pixel. */
static void check_fb_edge(void)
{
    rmgui_fb_t small = fb_make(40, 30), big = fb_make(60, 50), src = fb_make(7, 5);
    rmgui_fb_t tile = zellige_tile(translucent_colors());
    rmgui_mask_t shape = mask_ellipse(16, 12);
    const rmgui_rect_t at_small = {-5, -4, 52, 20}, at_big = {5, 6, 52, 20};
    fb_noise(&src);

    for (int painter = 0; painter < 3; ++painter) {
        fb_background(&small, 0, 0);
        fb_background(&big, 10, 10);
        if (painter == 0) {
            rmgui_fb_blit_shaped(&small, &src, (rmgui_rect_t){0, 0, 7, 5}, at_small, EVERYWHERE,
                                 &shape, (rmgui_color_t){255, 255, 255, 255});
            rmgui_fb_blit_shaped(&big, &src, (rmgui_rect_t){0, 0, 7, 5}, at_big, EVERYWHERE,
                                 &shape, (rmgui_color_t){255, 255, 255, 255});
        } else if (painter == 1) {
            rmgui_mask_fill(&small, at_small, EVERYWHERE, &shape, (rmgui_color_t){9, 200, 99, 230});
            rmgui_mask_fill(&big, at_big, EVERYWHERE, &shape, (rmgui_color_t){9, 200, 99, 230});
        } else {
            rmgui_backdrop_tile_shaped(&small, at_small, &tile, 7, 3, &shape,
                                       RMGUI_DRAW_MODE_OVER);
            rmgui_backdrop_tile_shaped(&big, at_big, &tile, 7, 3, &shape, RMGUI_DRAW_MODE_OVER);
        }
        expect(region_equal(&small, 0, 0, &big, 10, 10, 40, 30),
               "a rect hanging off the fb paints the crop of the unclipped paint",
               painter == 0 ? "rmgui_fb_blit_shaped"
                            : painter == 1 ? "rmgui_mask_fill" : "rmgui_backdrop_tile_shaped");
    }
    rmgui_mask_free(&shape);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&src);
    rmgui_fb_free(&big);
    rmgui_fb_free(&small);
}

/* A clip restricts painting only: inside it the pixels equal the unclipped
 * paint, outside they are untouched. The wrong implementation re-stretches
 * the mask or resamples the source over the clip. */
static void check_clip(void)
{
    rmgui_fb_t bg = fb_make(40, 30), src = fb_make(7, 5);
    rmgui_mask_t shape = mask_ellipse(16, 12);
    const rmgui_rect_t rect = {4, 3, 30, 22}, clip = {9, 7, 14, 10};
    fb_background(&bg, 0, 0);
    fb_noise(&src);

    for (int painter = 0; painter < 2; ++painter) {
        rmgui_fb_t whole = fb_copy(&bg), cut = fb_copy(&bg);
        int ok = 1;
        if (painter == 0) {
            rmgui_fb_blit_shaped(&whole, &src, (rmgui_rect_t){0, 0, 7, 5}, rect, EVERYWHERE,
                                 &shape, (rmgui_color_t){255, 255, 255, 255});
            rmgui_fb_blit_shaped(&cut, &src, (rmgui_rect_t){0, 0, 7, 5}, rect, clip, &shape,
                                 (rmgui_color_t){255, 255, 255, 255});
        } else {
            rmgui_mask_fill(&whole, rect, EVERYWHERE, &shape, (rmgui_color_t){9, 200, 99, 230});
            rmgui_mask_fill(&cut, rect, clip, &shape, (rmgui_color_t){9, 200, 99, 230});
        }
        expect(!fb_equal(&whole, &bg), "unclipped paint changes pixels", "vacuous clip check");
        for (int y = 0; y < bg.height; ++y) {
            for (int x = 0; x < bg.width; ++x) {
                int in = x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h;
                const rmgui_fb_t *want = in ? &whole : &bg;
                ok = ok && memcmp(fb_px(&cut, x, y), fb_px(want, x, y), 4) == 0;
            }
        }
        expect(ok, "clip restricts painting without shifting it",
               painter == 0 ? "rmgui_fb_blit_shaped" : "rmgui_mask_fill");
        rmgui_fb_free(&whole);
        rmgui_fb_free(&cut);
    }
    rmgui_mask_free(&shape);
    rmgui_fb_free(&src);
    rmgui_fb_free(&bg);
}

/* ------------------------------------------------------------- refusals */

/* Each refusal leaves every byte unchanged, and the good call it is a
 * variation of does paint. The wrong implementation dereferences a NULL or
 * empty shape, or paints at tint alpha 0. */
static void check_refusals(void)
{
    rmgui_fb_t bg = fb_make(40, 30), src = fb_make(7, 5), empty = {0, 0, NULL};
    rmgui_fb_t tile = zellige_tile(opaque_colors());
    rmgui_mask_t solid = mask_make(3, 3, 255), no_mask = {0, 0, NULL};
    const rmgui_rect_t rect = {2, 2, 30, 20}, src_rect = {0, 0, 7, 5};
    const rmgui_color_t white = {255, 255, 255, 255};
    fb_background(&bg, 0, 0);
    fb_noise(&src);

    rmgui_fb_t fb = fb_copy(&bg);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, EVERYWHERE, &solid, white);
    expect(!fb_equal(&fb, &bg), "good blit paints", "vacuous refusal checks");
    rmgui_fb_free(&fb);
    fb = fb_copy(&bg);
    rmgui_mask_fill(&fb, rect, EVERYWHERE, &solid, white);
    expect(!fb_equal(&fb, &bg), "good fill paints", "vacuous refusal checks");
    rmgui_fb_free(&fb);
    fb = fb_copy(&bg);
    rmgui_backdrop_tile_shaped(&fb, rect, &tile, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    expect(!fb_equal(&fb, &bg), "good tile paints", "vacuous refusal checks");
    rmgui_fb_free(&fb);

    fb = fb_copy(&bg);
    rmgui_fb_blit_shaped(NULL, &src, src_rect, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&empty, &src, src_rect, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, NULL, src_rect, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, &empty, src_rect, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, &fb, src_rect, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, EVERYWHERE, NULL, white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, EVERYWHERE, &no_mask, white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, EVERYWHERE, &solid,
                         (rmgui_color_t){255, 255, 255, 0});
    rmgui_fb_blit_shaped(&fb, &src, (rmgui_rect_t){0, 0, 0, 5}, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, &src, (rmgui_rect_t){3, 0, 7, 5}, rect, EVERYWHERE, &solid, white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, (rmgui_rect_t){2, 2, 0, 20}, EVERYWHERE, &solid,
                         white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, (rmgui_rect_t){2, 2, 30, -4}, EVERYWHERE, &solid,
                         white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, (rmgui_rect_t){5, 5, 0, 10}, &solid, white);
    rmgui_fb_blit_shaped(&fb, &src, src_rect, rect, (rmgui_rect_t){100, 100, 10, 10}, &solid,
                         white);
    expect(fb_equal(&fb, &bg), "rmgui_fb_blit_shaped refusals paint nothing", "bytes changed");

    rmgui_mask_fill(NULL, rect, EVERYWHERE, &solid, white);
    rmgui_mask_fill(&empty, rect, EVERYWHERE, &solid, white);
    rmgui_mask_fill(&fb, rect, EVERYWHERE, NULL, white);
    rmgui_mask_fill(&fb, rect, EVERYWHERE, &no_mask, white);
    rmgui_mask_fill(&fb, rect, EVERYWHERE, &solid, (rmgui_color_t){255, 255, 255, 0});
    rmgui_mask_fill(&fb, (rmgui_rect_t){2, 2, 0, 20}, EVERYWHERE, &solid, white);
    rmgui_mask_fill(&fb, (rmgui_rect_t){2, 2, -3, -3}, EVERYWHERE, &solid, white);
    rmgui_mask_fill(&fb, rect, (rmgui_rect_t){5, 5, 10, 0}, &solid, white);
    rmgui_mask_fill(&fb, rect, (rmgui_rect_t){100, 100, 10, 10}, &solid, white);
    expect(fb_equal(&fb, &bg), "rmgui_mask_fill refusals paint nothing", "bytes changed");

    rmgui_backdrop_tile_shaped(NULL, rect, &tile, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&empty, rect, &tile, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, NULL, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, &empty, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, &fb, 0, 0, &solid, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, &tile, 0, 0, NULL, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, &tile, 0, 0, &no_mask, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, rect, &tile, 0, 0, &solid, (rmgui_draw_mode_t)7);
    rmgui_backdrop_tile_shaped(&fb, (rmgui_rect_t){2, 2, 0, 20}, &tile, 0, 0, &solid,
                               RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, (rmgui_rect_t){100, 100, 10, 10}, &tile, 0, 0, &solid,
                               RMGUI_DRAW_MODE_OVER);
    expect(fb_equal(&fb, &bg), "rmgui_backdrop_tile_shaped refusals paint nothing",
           "bytes changed");
    rmgui_fb_free(&fb);

    rmgui_mask_free(&solid);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&src);
    rmgui_fb_free(&bg);
}

/* -------------------------------------------------------------- hexagon */

#define HEX_SIZE 48

/* A flat-topped hexagon of circumradius 22 about the centre of a 48 x 48
 * mask, Q16. */
static rmgui_mask_t hexagon_mask(void)
{
    static const rmgui_draw_point_t HEXAGON[6] = {
        {46 * 65536, 24 * 65536},         {35 * 65536, 43 * 65536 + 3277},
        {13 * 65536, 43 * 65536 + 3277},  {2 * 65536, 24 * 65536},
        {13 * 65536, 4 * 65536 + 62259},  {35 * 65536, 4 * 65536 + 62259}};
    rmgui_mask_t m = mask_make(HEX_SIZE, HEX_SIZE, 0);
    if (rmgui_mask_polygon(&m, HEXAGON, 6) != 0) {
        printf("FAIL rmgui_mask_polygon refused\n");
        exit(1);
    }
    return m;
}

/* A zellige tile painted through a hexagon: outside the hexagon the fb is
 * untouched, where the hexagon covers fully the pixels equal the unshaped
 * tiling, and the edge band holds the documented composite of the scaled
 * tile over the background (an opaque tile channel t at coverage c over a
 * background channel d gives round(t * c / 255) + round(d * (255 - c) /
 * 255)): intermediate values that are neither. The wrong implementation
 * thresholds the mask (no intermediate pixel), paints the rect's whole
 * bounding box, or misplaces the tile against the hexagon. */
static void check_hexagon(void)
{
    rmgui_fb_t bg = fb_make(60, 60), shaped, plain;
    rmgui_fb_t tile = zellige_tile(opaque_colors());
    rmgui_mask_t hexagon = hexagon_mask();
    const rmgui_rect_t rect = {6, 6, HEX_SIZE, HEX_SIZE};
    int outside = 0, inside = 0, edge = 0, intermediate = 0;
    int edge_ok = 1, outside_ok = 1, inside_ok = 1;
    fb_flat(&bg, (rmgui_color_t){12, 34, 56, 255});
    shaped = fb_copy(&bg);
    plain = fb_copy(&bg);
    rmgui_backdrop_tile_shaped(&shaped, rect, &tile, 5, 9, &hexagon, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile(&plain, rect, &tile, 5, 9, RMGUI_DRAW_MODE_OVER);

    for (int y = 0; y < bg.height; ++y) {
        for (int x = 0; x < bg.width; ++x) {
            unsigned c = rmgui_mask_sample(&hexagon, rect, x, y);
            const uint8_t *got = fb_px(&shaped, x, y), *back = fb_px(&bg, x, y),
                          *full = fb_px(&plain, x, y);
            if (c == 0) {
                ++outside;
                outside_ok = outside_ok && memcmp(got, back, 4) == 0;
            } else if (c == 255) {
                ++inside;
                inside_ok = inside_ok && memcmp(got, full, 4) == 0;
            } else {
                ++edge;
                intermediate += memcmp(got, back, 4) != 0 && memcmp(got, full, 4) != 0;
                for (int k = 0; k < 4; ++k)
                    edge_ok = edge_ok && got[k] == rnd255(full[k] * c) +
                                                       rnd255(back[k] * (255 - c));
            }
        }
    }
    expect(outside > 0 && inside > 0 && edge > 0, "hexagon has outside, inside and edge pixels",
           "mask degenerate");
    expect(outside_ok, "pixels outside the hexagon are untouched", "a pixel changed");
    expect(inside_ok, "pixels inside the hexagon equal the unshaped tiling", "a pixel differs");
    expect(edge_ok, "edge pixels composite the scaled tile by coverage", "a pixel differs");
    expect(intermediate > 0, "the edge band holds intermediate values",
           "every edge pixel is background or tile");

    rmgui_mask_free(&hexagon);
    rmgui_fb_free(&plain);
    rmgui_fb_free(&shaped);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&bg);
}

/* --------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_bytes(const uint8_t *bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        fnv ^= bytes[i];
        fnv *= 16777619u;
    }
}

/* A fixed scene: a hexagon-shaped zellige tile, an ellipse-shaped image blit
 * and a soft-edged fill on a varying background; the framebuffer is hashed. */
static int print_digest(void)
{
    rmgui_fb_t fb = fb_make(120, 90), src = fb_make(13, 9);
    rmgui_fb_t tile = zellige_tile(translucent_colors());
    rmgui_mask_t hexagon = hexagon_mask(), ellipse = mask_ellipse(24, 16);
    fb_background(&fb, 0, 0);
    fb_noise(&src);
    rmgui_backdrop_tile_shaped(&fb, (rmgui_rect_t){5, 5, HEX_SIZE, HEX_SIZE}, &tile, 5, 9,
                               &hexagon, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile_shaped(&fb, (rmgui_rect_t){60, 20, 70, 60}, &tile, -3, 4, &hexagon,
                               RMGUI_DRAW_MODE_ADD);
    rmgui_fb_blit_shaped(&fb, &src, (rmgui_rect_t){1, 1, 11, 7}, (rmgui_rect_t){10, 50, 50, 36},
                         (rmgui_rect_t){0, 0, 120, 80}, &ellipse,
                         (rmgui_color_t){255, 220, 200, 230});
    rmgui_mask_fill(&fb, (rmgui_rect_t){70, 60, 60, 40}, EVERYWHERE, &ellipse,
                    (rmgui_color_t){30, 200, 120, 200});
    fnv = 2166136261u;
    hash_bytes(fb.pixels, fb_bytes(&fb));
    rmgui_mask_free(&ellipse);
    rmgui_mask_free(&hexagon);
    rmgui_fb_free(&tile);
    rmgui_fb_free(&src);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-shape_paint [--digest]\n");
        return 2;
    }
    check_full_coverage_blit();
    check_full_coverage_fill();
    check_full_coverage_tile();
    check_zero_coverage();
    check_ramp_fill();
    check_ramp_blit();
    check_ramp_tile();
    check_nearest_stretch();
    check_clipped_sampling();
    check_fb_edge();
    check_clip();
    check_refusals();
    check_hexagon();
    if (failures != 0)
        return 1;
    printf("shape_paint: shaped blit, fill and tile full/zero/partial coverage, stretch, "
           "clipping, refusal and hexagon contract PASS\n");
    return 0;
}
