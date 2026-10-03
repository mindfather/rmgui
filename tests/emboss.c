/*
 * The emboss.h contract, through the installed headers and the link
 * contract only. Masks are built by hand in static arrays (no mask
 * allocator is linked). Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-emboss            run every check; exit 1 on any failure
 *        test-emboss --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                               fixed scene of every direction and relief;
 *                               the line must be equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/emboss.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BPP RMGUI_FB_BYTES_PER_PIXEL
#define DISC_SIZE 48
#define SMALL_SIZE 16

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* ------------------------------------------------------------ fixtures */

static const rmgui_color_t LIGHT = {255, 255, 255, 200};
static const rmgui_color_t DARK = {0, 0, 0, 200};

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

/* A background that varies in every byte with position, so a changed pixel
 * and a mis-placed pixel both show. (x, y) are in the reference frame. */
static void bg_pixel(uint8_t out[4], int x, int y)
{
    out[0] = (uint8_t)(90 + (x * 7 + y * 3) % 80);
    out[1] = (uint8_t)(90 + (x * 5 + y * 11) % 80);
    out[2] = (uint8_t)(90 + (x * 13 + y) % 80);
    out[3] = 255;
}

static void fb_background(rmgui_fb_t *fb, int origin_x, int origin_y)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x)
            bg_pixel(fb_px(fb, x, y), x + origin_x, y + origin_y);
}

static void fb_flat(rmgui_fb_t *fb, uint8_t grey)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        fb->pixels[i] = (i % 4 == 3) ? 255 : grey;
}

static uint8_t disc_cover[DISC_SIZE * DISC_SIZE];
static uint8_t small_cover[SMALL_SIZE * SMALL_SIZE];
static uint8_t slab_cover[8 * 8];

/* A filled disc: pixel (x, y) is inside when its centre is within radius
 * `radius_x2` / 2 of the mask's centre. */
static void fill_disc(uint8_t *cover, int size, int radius_x2)
{
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            int dx = 2 * x + 1 - size, dy = 2 * y + 1 - size;
            cover[y * size + x] = dx * dx + dy * dy <= radius_x2 * radius_x2 ? 255 : 0;
        }
}

/* The 48 x 48 disc of radius 20, the 16 x 16 disc of radius 7 and an 8 x 8
 * solid slab. */
static rmgui_mask_t disc_mask(void)
{
    fill_disc(disc_cover, DISC_SIZE, 40);
    rmgui_mask_t m = {DISC_SIZE, DISC_SIZE, disc_cover};
    return m;
}

static rmgui_mask_t small_mask(void)
{
    fill_disc(small_cover, SMALL_SIZE, 14);
    rmgui_mask_t m = {SMALL_SIZE, SMALL_SIZE, small_cover};
    return m;
}

static rmgui_mask_t slab_mask(void)
{
    memset(slab_cover, 255, sizeof slab_cover);
    rmgui_mask_t m = {8, 8, slab_cover};
    return m;
}

static const rmgui_rect_t DISC_RECT = {0, 0, DISC_SIZE, DISC_SIZE};
/* Everything in the clip arguments. */
static const rmgui_rect_t EVERYWHERE = {-1000, -1000, 4000, 4000};

static const rmgui_emboss_direction_t DIRECTIONS[8] = {
    RMGUI_EMBOSS_LIGHT_N, RMGUI_EMBOSS_LIGHT_NE, RMGUI_EMBOSS_LIGHT_E, RMGUI_EMBOSS_LIGHT_SE,
    RMGUI_EMBOSS_LIGHT_S, RMGUI_EMBOSS_LIGHT_SW, RMGUI_EMBOSS_LIGHT_W, RMGUI_EMBOSS_LIGHT_NW};

/* For each direction, the pixel just inside the disc's rim on that side: one
 * step toward the light leaves the disc, one step away stays inside. */
static const int RIM[8][2] = {{24, 4}, {37, 10}, {43, 24}, {37, 37},
                              {24, 43}, {10, 37}, {4, 24}, {10, 10}};

/* ---------------------------------------------------------------- tests */

/* Pixels outside the disc and pixels more than depth + 1 inside its rim are
 * byte-identical after the call; pixels inside the rim band changed. The
 * wrong implementation relieves a band on both sides of the edge (a central
 * difference), painting the exterior, or paints the whole interior. */
static void check_flat_regions(void)
{
    rmgui_mask_t mask = disc_mask();
    rmgui_fb_t fb = fb_make(DISC_SIZE, DISC_SIZE), before = fb_make(DISC_SIZE, DISC_SIZE);
    fb_background(&fb, 0, 0);
    fb_background(&before, 0, 0);
    rmgui_draw_emboss(&fb, DISC_RECT, &mask, 3, RMGUI_EMBOSS_LIGHT_N, RMGUI_EMBOSS_RAISED, LIGHT,
                      DARK, EVERYWHERE);
    int bad_outside = 0, bad_inside = 0, changed_rim = 0;
    for (int y = 0; y < DISC_SIZE; ++y) {
        for (int x = 0; x < DISC_SIZE; ++x) {
            double dx = x + 0.5 - 24, dy = y + 0.5 - 24, d = sqrt(dx * dx + dy * dy);
            int changed = memcmp(fb_px(&fb, x, y), fb_px(&before, x, y), BPP) != 0;
            if (d > 20.8)
                bad_outside += changed;
            else if (d <= 15)
                bad_inside += changed;
            else if (d > 17 && d <= 19.5)
                changed_rim += changed;
        }
    }
    expect(bad_outside == 0, "exterior bytes unchanged", "disc 48, depth 3");
    expect(bad_inside == 0, "flat interior bytes unchanged", "disc 48, depth 3");
    expect(changed_rim > 0, "the rim band is painted", "disc 48, depth 3");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
}

static int red_vs_flat(const rmgui_fb_t *fb, const int *at)
{
    return (int)fb_px(fb, at[0], at[1])[0] - 128;
}

/* For every direction, on a flat mid-grey surface, the rim pixel on the
 * light's side is lighter than the surface and the rim pixel on the opposite
 * side is darker (RAISED), and the other way round for RECESSED. The wrong
 * implementation takes a compass letter for the direction the light travels
 * (or a diagonal for the wrong corner), swapping the sides for some
 * directions. */
static void check_light_sides(void)
{
    rmgui_mask_t mask = disc_mask();
    for (int d = 0; d < 8; ++d) {
        for (int relief = 0; relief < 2; ++relief) {
            rmgui_fb_t fb = fb_make(DISC_SIZE, DISC_SIZE);
            fb_flat(&fb, 128);
            rmgui_draw_emboss(&fb, DISC_RECT, &mask, 3, DIRECTIONS[d],
                              relief ? RMGUI_EMBOSS_RECESSED : RMGUI_EMBOSS_RAISED, LIGHT, DARK,
                              EVERYWHERE);
            int toward = red_vs_flat(&fb, RIM[d]);
            int away = red_vs_flat(&fb, RIM[(d + 4) % 8]);
            char detail[40];
            snprintf(detail, sizeof detail, "direction %d, %s", d, relief ? "recessed" : "raised");
            expect(relief ? toward < 0 && away > 0 : toward > 0 && away < 0,
                   "the edge facing the light and the edge turned from it", detail);
            rmgui_fb_free(&fb);
        }
    }
}

/* RECESSED with (light, dark) paints exactly what RAISED paints with the
 * two colours exchanged, and differs from RAISED with the same colours; the
 * opposite axis light direction with the colours exchanged paints the same
 * pixels. The wrong implementation flips only the sign of the amount, or
 * ignores the relief. */
static void check_relief_and_direction_swap(void)
{
    rmgui_mask_t mask = disc_mask();
    for (int d = 0; d < 8; ++d) {
        rmgui_fb_t raised = fb_make(DISC_SIZE, DISC_SIZE), recessed = fb_make(DISC_SIZE, DISC_SIZE);
        rmgui_fb_t exchanged = fb_make(DISC_SIZE, DISC_SIZE), opposite = fb_make(DISC_SIZE, DISC_SIZE);
        fb_background(&raised, 0, 0);
        fb_background(&recessed, 0, 0);
        fb_background(&exchanged, 0, 0);
        fb_background(&opposite, 0, 0);
        rmgui_draw_emboss(&raised, DISC_RECT, &mask, 3, DIRECTIONS[d], RMGUI_EMBOSS_RAISED, LIGHT,
                          DARK, EVERYWHERE);
        rmgui_draw_emboss(&recessed, DISC_RECT, &mask, 3, DIRECTIONS[d], RMGUI_EMBOSS_RECESSED,
                          LIGHT, DARK, EVERYWHERE);
        rmgui_draw_emboss(&exchanged, DISC_RECT, &mask, 3, DIRECTIONS[d], RMGUI_EMBOSS_RAISED,
                          DARK, LIGHT, EVERYWHERE);
        rmgui_draw_emboss(&opposite, DISC_RECT, &mask, 3, DIRECTIONS[(d + 4) % 8],
                          RMGUI_EMBOSS_RAISED, DARK, LIGHT, EVERYWHERE);
        char detail[24];
        snprintf(detail, sizeof detail, "direction %d", d);
        expect(fb_equal(&recessed, &exchanged), "recessed is raised with the colours exchanged",
               detail);
        expect(!fb_equal(&recessed, &raised), "recessed differs from raised", detail);
        /* Diagonal lights leave pixels at the disc's tangent points where both
         * the toward and the away amount are non-zero, so the order the two
         * colours are blended in shows; the axis lights have none. */
        if (d % 2 == 0)
            expect(fb_equal(&raised, &opposite),
                   "the opposite direction with exchanged colours paints the same", detail);
        rmgui_fb_free(&raised);
        rmgui_fb_free(&recessed);
        rmgui_fb_free(&exchanged);
        rmgui_fb_free(&opposite);
    }
}

/* The painted alpha is the colour's alpha times the coverage difference over
 * 255, rounded, and is blended once: a 3 x 1 mask [255, 128, 0] lit from the
 * east at depth 1 gives pixel 0 amount 127 (its east neighbour holds 128)
 * and pixel 1 amount 128; shaded, only pixel 0 (nothing west of it) is
 * darkened and the partial pixel, which has 255 behind it, is not. The wrong
 * implementation uses the difference as an on/off edge test, or scales by
 * the pixel's own coverage rather than the difference. */
static void check_amount(void)
{
    static uint8_t cover[3] = {255, 128, 0};
    rmgui_mask_t mask = {3, 1, cover};
    rmgui_color_t white = {255, 255, 255, 255}, none = {0, 0, 0, 0};
    rmgui_color_t black = {0, 0, 0, 255};
    rmgui_fb_t fb = fb_make(3, 1);
    fb_flat(&fb, 100);
    rmgui_draw_emboss(&fb, (rmgui_rect_t){0, 0, 3, 1}, &mask, 1, RMGUI_EMBOSS_LIGHT_E,
                      RMGUI_EMBOSS_RAISED, white, none, EVERYWHERE);
    /* round((a * 255 + (255 - a) * 100) / 255) for a = 127 and a = 128 */
    expect(fb_px(&fb, 0, 0)[0] == (127 * 255 + 128 * 100 + 127) / 255, "lit amount 127", "pixel 0");
    expect(fb_px(&fb, 1, 0)[0] == (128 * 255 + 127 * 100 + 127) / 255, "lit amount 128", "pixel 1");
    expect(fb_px(&fb, 2, 0)[0] == 100, "no coverage, no paint", "pixel 2");
    fb_flat(&fb, 100);
    rmgui_draw_emboss(&fb, (rmgui_rect_t){0, 0, 3, 1}, &mask, 1, RMGUI_EMBOSS_LIGHT_E,
                      RMGUI_EMBOSS_RAISED, none, black, EVERYWHERE);
    expect(fb_px(&fb, 0, 0)[0] == 0 && fb_px(&fb, 0, 0)[1] == 0, "shaded fully", "pixel 0");
    expect(fb_px(&fb, 1, 0)[0] == 100, "a partial pixel with cover behind it is not shaded",
           "pixel 1");
    rmgui_fb_free(&fb);
}

/* Nothing changes for depth 0 or a negative depth, a NULL or empty fb or
 * mask, an empty rect, or an enumerator outside its enum. The wrong
 * implementation takes the absolute value of depth, or reads mask->coverage
 * before checking it. */
static void check_noops(void)
{
    rmgui_mask_t mask = disc_mask();
    rmgui_mask_t no_cover = {DISC_SIZE, DISC_SIZE, NULL}, zero_width = {0, DISC_SIZE, disc_cover};
    rmgui_mask_t zero_height = {DISC_SIZE, 0, disc_cover}, empty_mask = {0, 0, NULL};
    rmgui_fb_t fb = fb_make(DISC_SIZE, DISC_SIZE), before = fb_make(DISC_SIZE, DISC_SIZE);
    rmgui_fb_t empty = {0, 0, NULL};
    fb_background(&fb, 0, 0);
    fb_background(&before, 0, 0);
    const rmgui_emboss_direction_t north = RMGUI_EMBOSS_LIGHT_N;
    const rmgui_emboss_relief_t raised = RMGUI_EMBOSS_RAISED;

    rmgui_draw_emboss(&fb, DISC_RECT, &mask, 0, north, raised, LIGHT, DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "depth 0 paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, &mask, -3, north, raised, LIGHT, DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "negative depth paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, NULL, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "NULL mask paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, &no_cover, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "mask without coverage paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, &zero_width, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    rmgui_draw_emboss(&fb, DISC_RECT, &zero_height, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    rmgui_draw_emboss(&fb, DISC_RECT, &empty_mask, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "empty mask paints nothing", "");
    rmgui_draw_emboss(&fb, (rmgui_rect_t){0, 0, 0, DISC_SIZE}, &mask, 3, north, raised, LIGHT,
                      DARK, EVERYWHERE);
    rmgui_draw_emboss(&fb, (rmgui_rect_t){0, 0, DISC_SIZE, -4}, &mask, 3, north, raised, LIGHT,
                      DARK, EVERYWHERE);
    expect(fb_equal(&fb, &before), "empty rect paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, &mask, 3, (rmgui_emboss_direction_t)8, raised, LIGHT, DARK,
                      EVERYWHERE);
    rmgui_draw_emboss(&fb, DISC_RECT, &mask, 3, north, (rmgui_emboss_relief_t)2, LIGHT, DARK,
                      EVERYWHERE);
    expect(fb_equal(&fb, &before), "an enumerator out of range paints nothing", "");
    rmgui_draw_emboss(&fb, DISC_RECT, &mask, 3, north, raised, LIGHT, DARK,
                      (rmgui_rect_t){0, 0, 0, 0});
    expect(fb_equal(&fb, &before), "empty clip paints nothing", "");
    rmgui_draw_emboss(NULL, DISC_RECT, &mask, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    rmgui_draw_emboss(&empty, DISC_RECT, &mask, 3, north, raised, LIGHT, DARK, EVERYWHERE);
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
}

/* A clip restricts painting only: inside it the pixels equal the unclipped
 * render, outside it they are untouched, and a rect hanging off the
 * framebuffer renders the visible part of the same relief (the mask is
 * mapped over the whole rect, not the visible part). The wrong
 * implementation samples the mask relative to the clipped rectangle, or
 * stops sampling beyond the clip so the edge fades at the clip. */
static void check_clipping(void)
{
    rmgui_mask_t mask = disc_mask();
    rmgui_fb_t full = fb_make(DISC_SIZE, DISC_SIZE), clipped = fb_make(DISC_SIZE, DISC_SIZE);
    rmgui_fb_t original = fb_make(DISC_SIZE, DISC_SIZE);
    fb_background(&full, 0, 0);
    fb_background(&clipped, 0, 0);
    fb_background(&original, 0, 0);
    rmgui_rect_t clip = {12, 7, 19, 26};
    rmgui_draw_emboss(&full, DISC_RECT, &mask, 3, RMGUI_EMBOSS_LIGHT_NW, RMGUI_EMBOSS_RAISED,
                      LIGHT, DARK, EVERYWHERE);
    rmgui_draw_emboss(&clipped, DISC_RECT, &mask, 3, RMGUI_EMBOSS_LIGHT_NW, RMGUI_EMBOSS_RAISED,
                      LIGHT, DARK, clip);
    int bad = 0, painted_inside = 0;
    for (int y = 0; y < DISC_SIZE; ++y) {
        for (int x = 0; x < DISC_SIZE; ++x) {
            int inside = x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h;
            const rmgui_fb_t *want = inside ? &full : &original;
            bad += memcmp(fb_px(&clipped, x, y), fb_px(want, x, y), BPP) != 0;
            painted_inside += inside && memcmp(fb_px(&full, x, y), fb_px(&original, x, y), BPP) != 0;
        }
    }
    expect(bad == 0, "clip restricts painting only", "clip 12,7 19x26");
    expect(painted_inside > 0, "the clip holds some relief", "clip 12,7 19x26");

    /* The rect hangs 10 px off the left and 6 px off the top of a 30 x 30 fb. */
    rmgui_fb_t edge = fb_make(30, 30);
    fb_background(&edge, 10, 6);
    rmgui_draw_emboss(&edge, (rmgui_rect_t){-10, -6, DISC_SIZE, DISC_SIZE}, &mask, 3,
                      RMGUI_EMBOSS_LIGHT_NW, RMGUI_EMBOSS_RAISED, LIGHT, DARK, EVERYWHERE);
    int bad_edge = 0;
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 30; ++x)
            bad_edge += memcmp(fb_px(&edge, x, y), fb_px(&full, x + 10, y + 6), BPP) != 0;
    expect(bad_edge == 0, "a rect hanging off the framebuffer renders its visible part", "30 x 30");
    rmgui_fb_free(&edge);
    rmgui_fb_free(&full);
    rmgui_fb_free(&clipped);
    rmgui_fb_free(&original);
}

/* A mask stretched over a larger rect reads exactly the nearest-pixel
 * mapping, keeps its relief band depth_px wide in rect pixels, and still
 * outlines the whole shape: the 16 x 16 disc stretched 4 times equals the
 * relief of the same disc pre-stretched by hand, the union of the relief of
 * the four axis lights leaves no gap along any of 72 rays from the centre,
 * and no changed pixel lies deeper than the band. The wrong implementation
 * reads the mask unscaled (wrong place), applies the depth in mask pixels
 * (a band 4 times too wide), or rounds the mapping differently. */
static void check_stretched_outline(void)
{
    rmgui_mask_t small = small_mask();
    static uint8_t big_cover[64 * 64];
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            big_cover[y * 64 + x] = small_cover[(y * SMALL_SIZE / 64) * SMALL_SIZE + x * SMALL_SIZE / 64];
    rmgui_mask_t big = {64, 64, big_cover};
    rmgui_rect_t rect = {0, 0, 64, 64};
    rmgui_fb_t a = fb_make(64, 64), b = fb_make(64, 64);
    fb_background(&a, 0, 0);
    fb_background(&b, 0, 0);
    rmgui_draw_emboss(&a, rect, &small, 3, RMGUI_EMBOSS_LIGHT_NE, RMGUI_EMBOSS_RECESSED, LIGHT,
                      DARK, EVERYWHERE);
    rmgui_draw_emboss(&b, rect, &big, 3, RMGUI_EMBOSS_LIGHT_NE, RMGUI_EMBOSS_RECESSED, LIGHT,
                      DARK, EVERYWHERE);
    expect(fb_equal(&a, &b), "stretching equals the pre-stretched mask", "16 -> 64");

    static const rmgui_emboss_direction_t axes[4] = {RMGUI_EMBOSS_LIGHT_N, RMGUI_EMBOSS_LIGHT_E,
                                                     RMGUI_EMBOSS_LIGHT_S, RMGUI_EMBOSS_LIGHT_W};
    static uint8_t changed[64 * 64];
    memset(changed, 0, sizeof changed);
    for (int k = 0; k < 4; ++k) {
        rmgui_fb_t flat = fb_make(64, 64);
        fb_flat(&flat, 128);
        rmgui_draw_emboss(&flat, rect, &small, 3, axes[k], RMGUI_EMBOSS_RAISED, LIGHT, DARK,
                          EVERYWHERE);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                changed[y * 64 + x] |= fb_px(&flat, x, y)[0] != 128;
        rmgui_fb_free(&flat);
    }
    int gaps = 0, strays = 0;
    for (int ray = 0; ray < 72; ++ray) {
        double angle = ray * 5.0 * 3.14159265358979 / 180.0;
        int hit = 0;
        for (double r = 20; r <= 33; r += 0.25) {
            int x = (int)floor(32 + r * cos(angle)), y = (int)floor(32 + r * sin(angle));
            if (x >= 0 && x < 64 && y >= 0 && y < 64)
                hit |= changed[y * 64 + x];
        }
        gaps += !hit;
    }
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            double dx = x + 0.5 - 32, dy = y + 0.5 - 32;
            strays += changed[y * 64 + x] && (dx * dx + dy * dy < 20 * 20 || dx * dx + dy * dy > 33 * 33);
        }
    expect(gaps == 0, "the stretched outline is closed", "72 rays");
    expect(strays == 0, "the relief band is depth_px wide in rect pixels", "rim 28, depth 3");
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* A mask that fills its rect is relieved along the rect's own border:
 * pixels beyond the rect count as uncovered. With the light from the north
 * west the top and left rows are lit, the bottom and right rows shaded, and
 * the middle untouched. The wrong implementation treats off-rect as covered,
 * so the border gets no relief. */
static void check_slab_border(void)
{
    rmgui_mask_t slab = slab_mask();
    rmgui_fb_t fb = fb_make(48, 48);
    fb_flat(&fb, 128);
    rmgui_draw_emboss(&fb, (rmgui_rect_t){4, 4, 40, 40}, &slab, 2, RMGUI_EMBOSS_LIGHT_NW,
                      RMGUI_EMBOSS_RAISED, LIGHT, DARK, EVERYWHERE);
    expect(fb_px(&fb, 4, 20)[0] > 128, "left border lit", "(4, 20)");
    expect(fb_px(&fb, 20, 4)[0] > 128, "top border lit", "(20, 4)");
    expect(fb_px(&fb, 43, 20)[0] < 128, "right border shaded", "(43, 20)");
    expect(fb_px(&fb, 20, 43)[0] < 128, "bottom border shaded", "(20, 43)");
    expect(fb_px(&fb, 20, 20)[0] == 128, "middle untouched", "(20, 20)");
    expect(fb_px(&fb, 2, 20)[0] == 128 && fb_px(&fb, 45, 20)[0] == 128, "beyond the rect untouched",
           "(2, 20), (45, 20)");
    rmgui_fb_free(&fb);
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

/* A fixed scene: the disc relieved in each of the 8 directions and both
 * reliefs on a varying background, a stretched disc and a slab; the
 * framebuffer is hashed. */
static int print_digest(void)
{
    rmgui_mask_t disc = disc_mask(), small = small_mask(), slab = slab_mask();
    rmgui_fb_t fb = fb_make(4 * DISC_SIZE, 5 * DISC_SIZE);
    fb_background(&fb, 0, 0);
    for (int d = 0; d < 8; ++d) {
        rmgui_rect_t rect = {(d % 4) * DISC_SIZE, (d / 4) * DISC_SIZE, DISC_SIZE, DISC_SIZE};
        rmgui_draw_emboss(&fb, rect, &disc, 1 + d % 4, DIRECTIONS[d],
                          d % 3 == 0 ? RMGUI_EMBOSS_RECESSED : RMGUI_EMBOSS_RAISED, LIGHT, DARK,
                          EVERYWHERE);
    }
    rmgui_draw_emboss(&fb, (rmgui_rect_t){3, 2 * DISC_SIZE + 5, 130, 90}, &small, 4,
                      RMGUI_EMBOSS_LIGHT_SE, RMGUI_EMBOSS_RAISED, LIGHT, DARK, EVERYWHERE);
    rmgui_draw_emboss(&fb, (rmgui_rect_t){140, 2 * DISC_SIZE, 60, 60}, &slab, 3,
                      RMGUI_EMBOSS_LIGHT_NW, RMGUI_EMBOSS_RECESSED, LIGHT, DARK,
                      (rmgui_rect_t){150, 100, 40, 40});
    rmgui_draw_emboss(&fb, (rmgui_rect_t){-20, 3 * DISC_SIZE, 60, 60}, &disc, 5,
                      RMGUI_EMBOSS_LIGHT_W, RMGUI_EMBOSS_RAISED, LIGHT, DARK, EVERYWHERE);
    fnv = 2166136261u;
    hash_bytes(fb.pixels, fb_bytes(&fb));
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-emboss [--digest]\n");
        return 2;
    }
    check_flat_regions();
    check_light_sides();
    check_relief_and_direction_swap();
    check_amount();
    check_noops();
    check_clipping();
    check_stretched_outline();
    check_slab_border();
    if (failures != 0)
        return 1;
    printf("emboss: relief, direction, relief swap, stretch, clipping and no-op contract PASS\n");
    return 0;
}
