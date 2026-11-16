/*
 * The backdrop.h contract, through the installed headers and the link
 * contract only. Each check names the invariant it holds and, in its
 * comment, the wrong implementation that breaks it.
 *
 * usage: test-backdrop            run every check; exit 1 on any failure
 *        test-backdrop --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                                 fixed scene of every backdrop function;
 *                                 the line must be equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/backdrop.h"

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

/* Allocates w x h or exits: every check needs its framebuffers. */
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

/* Every byte of every pixel varies, alpha included, so a blend rule that
 * rounds differently shows on some pixel. */
static void fb_pattern(rmgui_fb_t *fb, unsigned salt)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        fb->pixels[i] = (uint8_t)((i * 37u + salt * 101u + (i >> 7) * 13u) & 255u);
}

/* The palette whose entry i is (i, i, i, 255), so a pixel's red is the
 * index the field chose. */
static rmgui_backdrop_palette_t gray_palette(void)
{
    rmgui_backdrop_palette_t p;
    rmgui_backdrop_stop_t stops[2] = {{0, {0, 0, 0, 255}}, {255, {255, 255, 255, 255}}};
    if (rmgui_backdrop_palette(&p, stops, 2) != 0) {
        printf("FAIL the gray palette was refused\n");
        exit(1);
    }
    return p;
}

static rmgui_backdrop_palette_t flat_palette(rmgui_color_t color)
{
    rmgui_backdrop_palette_t p;
    rmgui_backdrop_stop_t stop = {128, color};
    if (rmgui_backdrop_palette(&p, &stop, 1) != 0) {
        printf("FAIL a one-stop palette was refused\n");
        exit(1);
    }
    return p;
}

static int color_equal(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static unsigned div255(unsigned n)
{
    return (n + 127u) / 255u;
}

/* ------------------------------------------------------------- palette */

/* Each stop's colour sits exactly at its `at`, the ends are flat, and the
 * span between stops truncates toward zero. Catches a segment chosen off by
 * one entry, rounding or flooring instead of C truncation, and an end entry
 * computed by the ramp instead of taken from the stop. */
static void check_palette_stops(void)
{
    rmgui_backdrop_stop_t stops[3] = {
        {20, {10, 200, 30, 255}}, {100, {250, 0, 90, 128}}, {200, {0, 60, 255, 0}}};
    rmgui_backdrop_palette_t p;
    expect(rmgui_backdrop_palette(&p, stops, 3) == 0, "a 3-stop palette is built",
           "returned -1");
    int ends_ok = 1;
    for (int i = 0; i <= 20; ++i)
        ends_ok &= color_equal(p.colors[i], stops[0].color);
    for (int i = 200; i < 256; ++i)
        ends_ok &= color_equal(p.colors[i], stops[2].color);
    expect(ends_ok, "entries up to the first stop and from the last take its colour",
           "0..20, 200..255");
    expect(color_equal(p.colors[100], stops[1].color), "a middle stop sits at its at",
           "entry 100");
    rmgui_color_t e150 = p.colors[150];
    expect(e150.r == 250 - 250 * 50 / 100 && e150.g == 60 * 50 / 100 &&
               e150.b == 90 + 165 * 50 / 100 && e150.a == 128 - 128 * 50 / 100,
           "an entry between stops follows the ramp", "entry 150");

    rmgui_backdrop_stop_t ends[2] = {{0, {7, 8, 9, 10}}, {255, {250, 251, 252, 253}}};
    expect(rmgui_backdrop_palette(&p, ends, 2) == 0 &&
               color_equal(p.colors[0], ends[0].color) &&
               color_equal(p.colors[255], ends[1].color),
           "palette endpoints are exact", "stops at 0 and 255");

    rmgui_backdrop_stop_t thirds[2] = {{0, {10, 0, 0, 0}}, {3, {0, 10, 0, 0}}};
    expect(rmgui_backdrop_palette(&p, thirds, 2) == 0 && p.colors[1].r == 7 &&
               p.colors[1].g == 3 && p.colors[2].r == 4 && p.colors[2].g == 6,
           "the ramp truncates toward zero", "10 -> 0 over 3 entries");

    rmgui_backdrop_stop_t one = {77, {1, 2, 3, 4}};
    int flat = rmgui_backdrop_palette(&p, &one, 1) == 0;
    for (int i = 0; i < 256; ++i)
        flat &= color_equal(p.colors[i], one.color);
    expect(flat, "one stop fills every entry", "at 77");
}

/* Every refusal returns -1 and leaves *out byte-identical. Catches a
 * builder that writes entries before validating the stops. */
static void check_palette_refusals(void)
{
    rmgui_backdrop_stop_t ok[2] = {{0, {1, 2, 3, 4}}, {255, {5, 6, 7, 8}}};
    rmgui_backdrop_stop_t equal[2] = {{9, {1, 2, 3, 4}}, {9, {5, 6, 7, 8}}};
    rmgui_backdrop_stop_t down[3] = {{1, {1, 2, 3, 4}}, {50, {5, 6, 7, 8}}, {40, {0, 0, 0, 0}}};
    rmgui_backdrop_stop_t many[257];
    for (int i = 0; i < 257; ++i)
        many[i] = (rmgui_backdrop_stop_t){(uint8_t)i, {(uint8_t)i, 9, 9, 255}};
    struct {
        const rmgui_backdrop_stop_t *stops;
        size_t count;
        const char *name;
    } cases[] = {
        {NULL, 2, "NULL stops"},
        {ok, 0, "count 0"},
        {many, 257, "count exceeds uint8_t index domain"},
        {equal, 2, "equal at"},
        {down, 3, "decreasing at"},
    };
    rmgui_backdrop_palette_t p, sentinel;
    memset(&sentinel, 0xA5, sizeof sentinel);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        p = sentinel;
        int rc = rmgui_backdrop_palette(&p, cases[i].stops, cases[i].count);
        expect(rc == -1 && memcmp(&p, &sentinel, sizeof p) == 0,
               "a refused palette returns -1 and leaves out unchanged", cases[i].name);
    }
    expect(rmgui_backdrop_palette(NULL, ok, 2) == -1, "a NULL out is refused", "NULL out");
    p = sentinel;
    expect(rmgui_backdrop_palette(&p, many, 256) == 0 &&
               color_equal(p.colors[128], many[128].color) &&
               color_equal(p.colors[255], many[255].color),
           "all 256 representable stops are accepted", "borrowed stop array");
}

/* -------------------------------------------------------------- radial */

/* The contract's entry: round(255 * sqrt(t / 4096)) with halves up, from
 * t = min(4096, floor(4096 * d2 / r2)) after the large-radius shift. */
static unsigned radial_expected(int64_t d2, int64_t r2)
{
    int shift = 0;
    while ((r2 >> shift) >= ((int64_t)1 << 25))
        ++shift;
    int64_t n = d2 >> shift, r = r2 >> shift;
    int64_t t = d2 >= r2 ? 4096 : (n * 4096) / r;
    if (t > 4096)
        t = 4096;
    unsigned k = 0;
    while (k < 255 && (int64_t)(64 * (k + 1) - 32) * (64 * (k + 1) - 32) <= 65025 * t)
        ++k;
    return k;
}

/* Paints the gray radial field over a black fb and compares every pixel
 * with the contract's formula. Returns the number of mismatches. */
static int radial_mismatches(int w, int h, int cx, int cy, int radius)
{
    rmgui_fb_t fb = fb_make(w, h);
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_backdrop_radial(&fb, (rmgui_rect_t){0, 0, w, h}, cx, cy, radius, &gray,
                          RMGUI_DRAW_MODE_OVER);
    int bad = 0;
    int64_t r2 = (int64_t)radius * radius;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int64_t dx = (int64_t)x - cx, dy = (int64_t)y - cy;
            int outside = dx >= radius || -dx >= radius || dy >= radius || -dy >= radius;
            unsigned want = outside ? 255 : radial_expected(dx * dx + dy * dy, r2);
            bad += fb_px(&fb, x, y)[0] != want || fb_px(&fb, x, y)[3] != 255;
        }
    }
    rmgui_fb_free(&fb);
    return bad;
}

/* Every pixel matches the contract's exact index, for tiny and ordinary
 * radii, the largest unshifted one (5792), the first shifted one and larger,
 * across the centre, the mid radius and the rim; and the extreme int domain
 * neither overflows (UBSan) nor mismatches. Catches the reciprocal
 * floor(2^32 / r2) >> 20, which lands d = r/2 on entry 127 instead of 128
 * and, at r = 20000, the rim on 246 instead of 255; a reciprocal rounded
 * down (exact quarters land one index low); and a disc span off by one
 * pixel at the rim. */
static void check_radial_exact(void)
{
    static const struct {
        int w, h, cx, cy, radius;
        const char *name;
    } cases[] = {
        {9, 9, 4, 4, 1, "r=1"},
        {9, 9, 4, 4, 3, "r=3"},
        {101, 101, 50, 50, 40, "r=40 centred"},
        {220, 30, 0, 5, 100, "r=100 through d=r/2 and the rim"},
        {120, 20, -5792 + 60, 7, 5792, "r=5792 rim"},
        {120, 20, -2896 + 60, 7, 5792, "r=5792 mid"},
        {120, 20, -5793 + 60, 7, 5793, "r=5793 rim (shifted)"},
        {120, 20, -20000 + 60, 7, 20000, "r=20000 rim (shifted)"},
        {120, 20, -32768 + 60, 7, 65536, "r=65536 mid (shifted)"},
        {120, 20, -100000 + 60, 7, 100000, "r=100000 rim (shifted)"},
        {120, 20, -50000 + 60, 7, 100000, "r=100000 mid (shifted)"},
        {64, 16, 0, 0, INT_MAX, "r=INT_MAX at the origin"},
        {64, 16, INT_MIN, INT_MIN, INT_MAX, "centre INT_MIN"},
        {64, 16, INT_MAX, 3, 1000, "centre INT_MAX"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        int bad = radial_mismatches(cases[i].w, cases[i].h, cases[i].cx, cases[i].cy,
                                    cases[i].radius);
        char detail[96];
        snprintf(detail, sizeof detail, "%s: %d pixel(s) differ", cases[i].name, bad);
        expect(bad == 0, "radial entry = round(255 sqrt(floor(4096 d2 / r2) / 4096))",
               detail);
    }

    rmgui_fb_t fb = fb_make(220, 30);
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_backdrop_radial(&fb, (rmgui_rect_t){0, 0, 220, 30}, 0, 5, 100, &gray,
                          RMGUI_DRAW_MODE_OVER);
    expect(fb_px(&fb, 0, 5)[0] == 0 && fb_px(&fb, 50, 5)[0] == 128 &&
               fb_px(&fb, 100, 5)[0] == 255 && fb_px(&fb, 99, 5)[0] < 255 &&
               fb_px(&fb, 219, 29)[0] == 255,
           "centre = entry 0, d = r/2 = entry 128, d >= r = entry 255", "r=100");
    rmgui_fb_free(&fb);
}

/* The field is symmetric under reflection through the centre and across
 * both axes and the diagonal through it. Catches a row span computed from
 * one side only, or d2 advanced from the wrong start. */
static void check_radial_symmetry(void)
{
    rmgui_fb_t fb = fb_make(121, 121);
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_backdrop_radial(&fb, (rmgui_rect_t){0, 0, 121, 121}, 60, 60, 47, &gray,
                          RMGUI_DRAW_MODE_OVER);
    int bad = 0;
    for (int y = 0; y < 121; ++y) {
        for (int x = 0; x < 121; ++x) {
            uint8_t v = fb_px(&fb, x, y)[0];
            bad += v != fb_px(&fb, 120 - x, 120 - y)[0];
            bad += v != fb_px(&fb, 120 - x, y)[0];
            bad += v != fb_px(&fb, x, 120 - y)[0];
            bad += v != fb_px(&fb, y, x)[0];
        }
    }
    char detail[64];
    snprintf(detail, sizeof detail, "%d mirrored pair(s) differ", bad);
    expect(bad == 0, "the radial field is symmetric about its centre", detail);
    rmgui_fb_free(&fb);
}

/* With entry 255 transparent, every pixel at or beyond the radius keeps
 * its bytes in both modes while the disc is painted. Catches a rim painted
 * with a transparent colour through a rule that still rounds the
 * destination. */
static void check_radial_transparent_rim(void)
{
    rmgui_backdrop_stop_t stops[2] = {{0, {255, 40, 0, 200}}, {255, {0, 0, 255, 0}}};
    rmgui_backdrop_palette_t glow;
    if (rmgui_backdrop_palette(&glow, stops, 2) != 0) {
        expect(0, "the glow palette is built", "returned -1");
        return;
    }
    rmgui_draw_mode_t modes[2] = {RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD};
    for (int m = 0; m < 2; ++m) {
        rmgui_fb_t fb = fb_make(64, 48), before = fb_make(64, 48);
        fb_pattern(&fb, 3);
        memcpy(before.pixels, fb.pixels, fb_bytes(&fb));
        rmgui_backdrop_radial(&fb, (rmgui_rect_t){0, 0, 64, 48}, 30, 20, 15, &glow, modes[m]);
        int outside_kept = 1, inside_changed = 0;
        for (int y = 0; y < 48; ++y) {
            for (int x = 0; x < 64; ++x) {
                int d2 = (x - 30) * (x - 30) + (y - 20) * (y - 20);
                int same = memcmp(fb_px(&fb, x, y), fb_px(&before, x, y), BPP) == 0;
                if (d2 >= 15 * 15)
                    outside_kept &= same;
                else
                    inside_changed += !same;
            }
        }
        expect(outside_kept && inside_changed > 0,
               "a transparent entry 255 leaves every pixel outside the disc untouched",
               m == 0 ? "OVER" : "ADD");
        rmgui_fb_free(&fb);
        rmgui_fb_free(&before);
    }
}

/* --------------------------------------------------------------- modes */

/* OVER is draw.h's straight-over rule, byte-equal to rmgui_draw_fill_rect
 * of the same colour, and ADD is min(255, dst + round(a * c / 255)) with
 * alpha min(255, dst_a + a), for both fields over a destination whose every
 * byte varies. Catches OVER through premul_over (off by up to 2 per
 * channel), and ADD of the straight instead of the premultiplied colour. */
static void check_modes(void)
{
    rmgui_color_t color = {200, 100, 30, 77};
    rmgui_backdrop_palette_t flat = flat_palette(color);
    rmgui_rect_t rect = {3, 2, 50, 31};
    for (int field = 0; field < 2; ++field) {
        rmgui_fb_t fb = fb_make(60, 40), want = fb_make(60, 40);
        fb_pattern(&fb, 7);
        memcpy(want.pixels, fb.pixels, fb_bytes(&fb));
        if (field == 0)
            rmgui_backdrop_radial(&fb, rect, 20, 20, 9, &flat, RMGUI_DRAW_MODE_OVER);
        else
            rmgui_backdrop_noise(&fb, rect, 5, 3, 0, 0, &flat, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_fill_rect(&want, rect, color);
        expect(fb_equal(&fb, &want), "OVER equals rmgui_draw_fill_rect of the colour",
               field == 0 ? "radial" : "noise");

        fb_pattern(&fb, 11);
        memcpy(want.pixels, fb.pixels, fb_bytes(&fb));
        if (field == 0)
            rmgui_backdrop_radial(&fb, rect, 20, 20, 9, &flat, RMGUI_DRAW_MODE_ADD);
        else
            rmgui_backdrop_noise(&fb, rect, 5, 3, 0, 0, &flat, RMGUI_DRAW_MODE_ADD);
        const uint8_t add[4] = {(uint8_t)div255(color.r * color.a),
                                (uint8_t)div255(color.g * color.a),
                                (uint8_t)div255(color.b * color.a), color.a};
        for (int y = rect.y; y < rect.y + rect.h; ++y) {
            for (int x = rect.x; x < rect.x + rect.w; ++x) {
                uint8_t *px = fb_px(&want, x, y);
                for (int c = 0; c < 4; ++c)
                    px[c] = (uint8_t)(px[c] + add[c] > 255 ? 255 : px[c] + add[c]);
            }
        }
        expect(fb_equal(&fb, &want), "ADD adds the premultiplied colour, saturating",
               field == 0 ? "radial" : "noise");
        rmgui_fb_free(&fb);
        rmgui_fb_free(&want);
    }
}

/* --------------------------------------------------------------- noise */

static void paint_noise(rmgui_fb_t *fb, rmgui_rect_t rect, uint32_t seed, int cell_log2,
                        int ox, int oy)
{
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_fb_clear(fb, (rmgui_color_t){0, 0, 0, 0});
    rmgui_backdrop_noise(fb, rect, seed, cell_log2, ox, oy, &gray, RMGUI_DRAW_MODE_OVER);
}

/* The same seed and offsets (the time a host scrolls by) repeat to the
 * byte; another seed or another offset differs. Catches hidden state
 * carried between calls, or a seed or offset that is ignored. */
static void check_noise_deterministic(void)
{
    rmgui_fb_t a = fb_make(96, 64), b = fb_make(96, 64);
    rmgui_rect_t all = {0, 0, 96, 64};
    paint_noise(&a, all, 1234, 4, 37, -91);
    paint_noise(&b, all, 1234, 4, 37, -91);
    expect(fb_equal(&a, &b), "noise repeats for the same seed and time", "seed 1234");
    paint_noise(&b, all, 1235, 4, 37, -91);
    expect(!fb_equal(&a, &b), "noise differs for another seed", "1235 vs 1234");
    paint_noise(&b, all, 1234, 4, 38, -91);
    expect(!fb_equal(&a, &b), "noise differs at another time", "offset_x 38 vs 37");
    paint_noise(&b, all, 1234, 4, 37, -91);
    expect(fb_equal(&a, &b), "noise returns to the same bytes at the same time",
           "offset 37, -91 again");
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* Pixel (x, y) samples (x + offset_x, y + offset_y): an offset larger by
 * dx, dy paints what the smaller one paints dx, dy pixels further, across
 * zero and in negative cells; and a rect painted in two parts equals it
 * painted whole. Catches truncating instead of floor division for negative
 * coordinates, and a lattice anchored at the rect instead of the fb. */
static void check_noise_offset(void)
{
    rmgui_fb_t a = fb_make(128, 80), b = fb_make(128, 80);
    rmgui_rect_t all = {0, 0, 128, 80};
    static const int shifts[][2] = {{16, 0}, {0, 16}, {5, 3}, {16, 16}};
    for (size_t i = 0; i < sizeof shifts / sizeof shifts[0]; ++i) {
        int ox = -3 * 16 - 5, oy = -2 * 16 - 9;
        paint_noise(&a, all, 99, 4, ox + shifts[i][0], oy + shifts[i][1]);
        paint_noise(&b, all, 99, 4, ox, oy);
        int bad = 0;
        for (int y = 0; y + shifts[i][1] < 80; ++y) {
            for (int x = 0; x + shifts[i][0] < 128; ++x)
                bad += memcmp(fb_px(&a, x, y), fb_px(&b, x + shifts[i][0], y + shifts[i][1]),
                              BPP) != 0;
        }
        char detail[64];
        snprintf(detail, sizeof detail, "shift (%d, %d): %d pixel(s) differ", shifts[i][0],
                 shifts[i][1], bad);
        expect(bad == 0, "the noise lattice follows the offset", detail);
    }
    paint_noise(&a, all, 7, 5, -1000, 333);
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_fb_clear(&b, (rmgui_color_t){0, 0, 0, 0});
    rmgui_backdrop_noise(&b, (rmgui_rect_t){0, 0, 51, 80}, 7, 5, -1000, 333, &gray,
                         RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_noise(&b, (rmgui_rect_t){51, 0, 77, 80}, 7, 5, -1000, 333, &gray,
                         RMGUI_DRAW_MODE_OVER);
    expect(fb_equal(&a, &b), "noise painted in two rects equals it painted whole",
           "split at x = 51");
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* Neighbouring pixels differ by at most the steepest smoothstep slope,
 * 1.5 * 255 / cell, plus rounding, including across every cell boundary.
 * Catches a lattice value fetched for the wrong cell at a boundary (a jump
 * up to 255) or a smoothstep with the wrong coefficients. */
static void check_noise_smooth(void)
{
    rmgui_fb_t fb = fb_make(200, 120);
    paint_noise(&fb, (rmgui_rect_t){0, 0, 200, 120}, 0xC0FFEEu, 4, -77, 13);
    int worst = 0;
    for (int y = 0; y < 120; ++y) {
        for (int x = 0; x < 200; ++x) {
            int v = fb_px(&fb, x, y)[0];
            int right = x + 1 < 200 ? abs(v - fb_px(&fb, x + 1, y)[0]) : 0;
            int down = y + 1 < 120 ? abs(v - fb_px(&fb, x, y + 1)[0]) : 0;
            worst = right > worst ? right : worst;
            worst = down > worst ? down : worst;
        }
    }
    char detail[48];
    snprintf(detail, sizeof detail, "steepest step %d, bound 26", worst);
    expect(worst <= 26 && worst > 0, "noise is continuous across cells", detail);
    rmgui_fb_free(&fb);
}

/* ---------------------------------------------------------------- tile */

/* A 7 x 5 premultiplied tile: transparent, opaque and translucent pixels. */
static rmgui_fb_t star_tile(void)
{
    rmgui_fb_t tile = fb_make(7, 5);
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 7; ++x) {
            uint8_t *px = fb_px(&tile, x, y);
            unsigned a = (unsigned)((x * 3 + y * 5) % 4) * 85u;
            px[0] = (uint8_t)(a * (unsigned)(x + 1) / 7u);
            px[1] = (uint8_t)(a * (unsigned)(y + 1) / 5u);
            px[2] = (uint8_t)(a / 2u);
            px[3] = (uint8_t)a;
        }
    }
    return tile;
}

/* The contract's pixel of the tile painted with these arguments. */
static void tile_expected(uint8_t out[4], const uint8_t dst[4], const rmgui_fb_t *tile,
                          rmgui_rect_t rect, int x, int y, int ox, int oy,
                          rmgui_draw_mode_t mode)
{
    int64_t tx = ((int64_t)x - rect.x + ox) % tile->width;
    int64_t ty = ((int64_t)y - rect.y + oy) % tile->height;
    tx += tx < 0 ? tile->width : 0;
    ty += ty < 0 ? tile->height : 0;
    const uint8_t *s = fb_px(tile, (int)tx, (int)ty);
    for (int c = 0; c < 4; ++c) {
        unsigned v = mode == RMGUI_DRAW_MODE_ADD ? dst[c] + s[c]
                                                 : s[c] + div255(dst[c] * (255u - s[3]));
        out[c] = (uint8_t)(v > 255 ? 255 : v);
    }
}

/* Every pixel of rect and fb is the contract's tile pixel composited in the
 * mode, every other pixel keeps its bytes, and offsetting by whole tile
 * periods (either sign) is byte-identical to offset 0. Catches a
 * truncating mod for negative positions, OVER through the straight rule,
 * a wrap that restarts at the rect's clipped edge, and a run that spills
 * past the rect. */
static void check_tile(void)
{
    rmgui_fb_t tile = star_tile();
    rmgui_rect_t rect = {-4, 3, 40, 30};
    rmgui_draw_mode_t modes[2] = {RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD};
    static const int periods[][2] = {{1, 1}, {-1, -1}, {3, -2}, {-5, 4}};
    for (int m = 0; m < 2; ++m) {
        rmgui_fb_t fb = fb_make(33, 29), before = fb_make(33, 29), again = fb_make(33, 29);
        fb_pattern(&before, 5);
        memcpy(fb.pixels, before.pixels, fb_bytes(&fb));
        rmgui_backdrop_tile(&fb, rect, &tile, 2, -3, modes[m]);
        int bad = 0;
        for (int y = 0; y < 29; ++y) {
            for (int x = 0; x < 33; ++x) {
                uint8_t want[4];
                const uint8_t *dst = fb_px(&before, x, y);
                int inside = x >= rect.x && x < rect.x + rect.w && y >= rect.y &&
                             y < rect.y + rect.h;
                if (inside)
                    tile_expected(want, dst, &tile, rect, x, y, 2, -3, modes[m]);
                else
                    memcpy(want, dst, BPP);
                bad += memcmp(fb_px(&fb, x, y), want, BPP) != 0;
            }
        }
        char detail[64];
        snprintf(detail, sizeof detail, "%s: %d pixel(s) differ",
                 m == 0 ? "OVER" : "ADD", bad);
        expect(bad == 0, "the tile lands where the contract puts it, composited", detail);
        for (size_t p = 0; p < sizeof periods / sizeof periods[0]; ++p) {
            memcpy(again.pixels, before.pixels, fb_bytes(&again));
            rmgui_backdrop_tile(&again, rect, &tile, 2 + periods[p][0] * 7,
                                -3 + periods[p][1] * 5, modes[m]);
            snprintf(detail, sizeof detail, "%s, (%d, %d) periods", m == 0 ? "OVER" : "ADD",
                     periods[p][0], periods[p][1]);
            expect(fb_equal(&fb, &again),
                   "a tile offset by whole periods is byte-identical to offset 0", detail);
        }
        rmgui_fb_free(&fb);
        rmgui_fb_free(&before);
        rmgui_fb_free(&again);
    }
    rmgui_fb_free(&tile);
}

/* A nine-slice shape over a rect equals the one mask it describes: corners
 * at their own size, each edge's line repeated along its side, the centre
 * whole. So does every clip of it, and a rect the bands do not fit paints
 * nothing. Catches a piece that restarts the tile at its own corner, a
 * corner or edge stretched with the rect, an edge laid across its band, a
 * clip that moves the shape, and a centre left open under an empty mask. */
static void check_tile_nine(void)
{
    enum { W = 41, H = 33, L = 3, T = 2, R = 4, B = 5 };
    rmgui_fb_t tile = star_tile();
    rmgui_rect_t rect = {-2, 4, 38, 25}, all = {0, 0, W, H}, clip = {6, 1, 22, 27};
    rmgui_mask_nine_t nine = {L, T, R, B, {{0, 0, NULL}}, {{0, 0, NULL}}};
    rmgui_mask_t whole = {0, 0, NULL};
    static const int corner_w[4] = {L, R, L, R}, corner_h[4] = {T, T, B, B};
    static const int edge_w[4] = {1, 1, L, R}, edge_h[4] = {T, B, 1, 1};
    rmgui_draw_mode_t modes[2] = {RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD};
    int ok = rmgui_mask_alloc(&whole, rect.w, rect.h) == 0;
    for (int i = 0; i < 4 && ok; ++i) {
        /* The bottom edge stays empty: coverage 0 along the whole side. */
        ok = rmgui_mask_alloc(&nine.corner[i], corner_w[i], corner_h[i]) == 0 &&
             (i == 1 || rmgui_mask_alloc(&nine.edge[i], edge_w[i], edge_h[i]) == 0);
        for (int p = 0; ok && p < corner_w[i] * corner_h[i]; ++p)
            nine.corner[i].coverage[p] = (uint8_t)(17 + 61 * i + 43 * p);
        for (int p = 0; ok && i != 1 && p < edge_w[i] * edge_h[i]; ++p)
            nine.edge[i].coverage[p] = (uint8_t)(90 + 37 * i + 71 * p);
    }
    if (!ok) {
        fprintf(stderr, "backdrop: out of memory building the nine-slice fixture\n");
        exit(2);
    }
    for (int y = 0; y < rect.h; ++y)
        for (int x = 0; x < rect.w; ++x) {
            int col = x < L ? 0 : x >= rect.w - R ? 2 : 1;
            int row = y < T ? 0 : y >= rect.h - B ? 2 : 1;
            int cx = col == 2 ? x - (rect.w - R) : x, cy = row == 2 ? y - (rect.h - B) : y;
            uint8_t c = 255;
            if (row != 1 && col != 1) {
                const rmgui_mask_t *m = &nine.corner[(row == 2) * 2 + (col == 2)];
                c = m->coverage[cy * m->width + cx];
            } else if (row == 0) {
                c = nine.edge[0].coverage[cy];
            } else if (row == 2) {
                c = 0;
            } else if (col != 1) {
                c = nine.edge[col == 0 ? 2 : 3].coverage[cx];
            }
            whole.coverage[y * rect.w + x] = c;
        }
    for (int m = 0; m < 2; ++m) {
        rmgui_fb_t before = fb_make(W, H), want = fb_make(W, H), got = fb_make(W, H);
        int outside = 0, inside = 0;
        fb_pattern(&before, 9);
        memcpy(want.pixels, before.pixels, fb_bytes(&want));
        memcpy(got.pixels, before.pixels, fb_bytes(&got));
        rmgui_backdrop_tile_shaped(&want, rect, &tile, 5, -7, &whole, modes[m]);
        rmgui_backdrop_tile_nine(&got, rect, all, &tile, 5, -7, &nine, modes[m]);
        expect(fb_equal(&got, &want),
               "a nine-slice shape paints the one mask it describes", m == 0 ? "OVER" : "ADD");
        expect(!fb_equal(&got, &before), "the nine-slice tile paints", m == 0 ? "OVER" : "ADD");
        memcpy(got.pixels, before.pixels, fb_bytes(&got));
        rmgui_backdrop_tile_nine(&got, rect, clip, &tile, 5, -7, &nine, modes[m]);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int in = x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h;
                const uint8_t *ref = fb_px(in ? &want : &before, x, y);
                if (memcmp(fb_px(&got, x, y), ref, BPP) != 0)
                    ++*(in ? &inside : &outside);
            }
        expect(inside == 0, "a clip never shifts the nine-slice tile or shape",
               m == 0 ? "OVER" : "ADD");
        expect(outside == 0, "a nine-slice tile writes nothing outside its clip",
               m == 0 ? "OVER" : "ADD");
        memcpy(got.pixels, before.pixels, fb_bytes(&got));
        rmgui_backdrop_tile_nine(&got, (rmgui_rect_t){3, 3, L + R - 1, 20}, all, &tile, 0, 0,
                                 &nine, modes[m]);
        rmgui_backdrop_tile_nine(&got, (rmgui_rect_t){3, 3, 20, T + B - 1}, all, &tile, 0, 0,
                                 &nine, modes[m]);
        rmgui_backdrop_tile_nine(&got, rect, all, &tile, 0, 0, NULL, modes[m]);
        rmgui_backdrop_tile_nine(&got, rect, all, NULL, 0, 0, &nine, modes[m]);
        rmgui_backdrop_tile_nine(NULL, rect, all, &tile, 0, 0, &nine, modes[m]);
        expect(fb_equal(&got, &before), "refused nine-slice tiles paint nothing",
               m == 0 ? "OVER" : "ADD");
        memcpy(want.pixels, before.pixels, fb_bytes(&want));
        rmgui_backdrop_tile(&want, rect, &tile, 5, -7, modes[m]);
        rmgui_backdrop_tile_nine(&got, rect, all, &tile, 5, -7, &(rmgui_mask_nine_t){0},
                                 modes[m]);
        expect(fb_equal(&got, &want), "a zero nine-slice shape is the whole rect",
               m == 0 ? "OVER" : "ADD");
        rmgui_fb_free(&before);
        rmgui_fb_free(&want);
        rmgui_fb_free(&got);
    }
    rmgui_mask_free(&whole);
    rmgui_mask_nine_free(&nine);
    expect(nine.left == 0 && nine.bottom == 0 && nine.corner[3].coverage == NULL &&
               nine.edge[3].coverage == NULL,
           "freeing a nine-slice shape leaves the whole rect", "bands or masks remain");
    rmgui_fb_free(&tile);
}

/* An opaque tile at rect = the tile's own rect and offset 0 equals
 * rmgui_fb_blit, and an ADD tile never darkens a channel. Catches an
 * opaque pixel blended instead of copied. */
static void check_tile_blit(void)
{
    rmgui_fb_t tile = fb_make(9, 6);
    fb_pattern(&tile, 1);
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 9; ++x)
            fb_px(&tile, x, y)[3] = 255;
    }
    rmgui_fb_t fb = fb_make(30, 20), want = fb_make(30, 20);
    fb_pattern(&fb, 2);
    memcpy(want.pixels, fb.pixels, fb_bytes(&fb));
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){4, 7, 9, 6}, &tile, 0, 0, RMGUI_DRAW_MODE_OVER);
    rmgui_fb_blit(&want, &tile, 4, 7);
    expect(fb_equal(&fb, &want), "an opaque tile over its own rect equals rmgui_fb_blit",
           "9x6 at (4, 7)");

    memcpy(want.pixels, fb.pixels, fb_bytes(&fb));
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){0, 0, 30, 20}, &tile, 3, 1, RMGUI_DRAW_MODE_ADD);
    int darker = 0;
    for (size_t i = 0; i < fb_bytes(&fb); ++i)
        darker += fb.pixels[i] < want.pixels[i];
    expect(darker == 0, "an ADD tile never darkens a channel", "whole fb");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&want);
    rmgui_fb_free(&tile);
}

/* ------------------------------------------------------------ clipping */

enum { PAINT_RADIAL, PAINT_NOISE, PAINT_TILE, PAINT_COUNT };

static const char *const PAINTER_NAMES[PAINT_COUNT] = {"radial", "noise", "tile"};

/* Paints `which` with an opaque palette or tile over `rect` of fb. */
static void paint_opaque(int which, rmgui_fb_t *fb, rmgui_rect_t rect,
                         const rmgui_backdrop_palette_t *palette, const rmgui_fb_t *tile)
{
    if (which == PAINT_RADIAL)
        rmgui_backdrop_radial(fb, rect, 11, 9, 13, palette, RMGUI_DRAW_MODE_OVER);
    else if (which == PAINT_NOISE)
        rmgui_backdrop_noise(fb, rect, 3, 2, -5, 6, palette, RMGUI_DRAW_MODE_OVER);
    else
        rmgui_backdrop_tile(fb, rect, tile, -2, 9, RMGUI_DRAW_MODE_OVER);
}

/* Every painter writes every pixel of rect and fb and nothing else, for
 * rects hanging off each edge and ones whose extent overflows int. Catches
 * a row or run clipped to fb but not to the rect (or the reverse), and an
 * edge computed as x + w in int. */
static void check_clipping(void)
{
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_fb_t tile = fb_make(5, 3);
    for (size_t i = 0; i < fb_bytes(&tile); ++i)
        tile.pixels[i] = (uint8_t)(i % 4 == 3 ? 255 : 40 + i);
    static const rmgui_rect_t rects[] = {
        {-5, -7, 20, 25}, {30, 20, 50, 50}, {7, 4, 1, 1}, {INT_MAX - 3, 2, 10, 5},
        {-10, INT_MIN + 5, 25, INT_MAX}, {3, 3, 0, 9}, {3, 3, -4, 9}, {100, 100, 5, 5},
    };
    for (int which = 0; which < PAINT_COUNT; ++which) {
        for (size_t r = 0; r < sizeof rects / sizeof rects[0]; ++r) {
            rmgui_fb_t fb = fb_make(40, 30);
            for (size_t i = 0; i < fb_bytes(&fb); ++i)
                fb.pixels[i] = (uint8_t)(i % 4 == 3 ? 7 : 0xA5);
            paint_opaque(which, &fb, rects[r], &gray, &tile);
            rmgui_rect_t in = rmgui_rect_intersect(rects[r], (rmgui_rect_t){0, 0, 40, 30});
            int bad = 0;
            for (int y = 0; y < 30; ++y) {
                for (int x = 0; x < 40; ++x) {
                    int inside = x >= in.x && x < in.x + in.w && y >= in.y && y < in.y + in.h;
                    bad += (fb_px(&fb, x, y)[3] == 255) != inside;
                }
            }
            char detail[80];
            snprintf(detail, sizeof detail, "%s, rect %zu: %d pixel(s) wrong",
                     PAINTER_NAMES[which], r, bad);
            expect(bad == 0, "a painter writes exactly rect and fb", detail);
            rmgui_fb_free(&fb);
        }
    }
    rmgui_fb_free(&tile);
}

/* NULL and empty arguments, an out-of-enum mode, cell_log2 outside 1..8,
 * radius <= 0, an empty tile and tile == fb paint nothing and never crash.
 * Catches an argument read before it is checked. */
static void check_refusals(void)
{
    rmgui_backdrop_palette_t gray = gray_palette();
    rmgui_fb_t fb = fb_make(16, 12), before = fb_make(16, 12), tile = fb_make(3, 3);
    rmgui_fb_t empty = {0, 0, NULL};
    fb_pattern(&before, 9);
    fb_pattern(&tile, 4);
    rmgui_rect_t all = {0, 0, 16, 12};
    rmgui_draw_mode_t bad_mode = (rmgui_draw_mode_t)2;
    for (int step = 0; step < 14; ++step) {
        memcpy(fb.pixels, before.pixels, fb_bytes(&fb));
        switch (step) {
        case 0: rmgui_backdrop_radial(NULL, all, 3, 3, 5, &gray, RMGUI_DRAW_MODE_OVER); break;
        case 1: rmgui_backdrop_radial(&fb, all, 3, 3, 5, NULL, RMGUI_DRAW_MODE_OVER); break;
        case 2: rmgui_backdrop_radial(&fb, all, 3, 3, 0, &gray, RMGUI_DRAW_MODE_OVER); break;
        case 3: rmgui_backdrop_radial(&fb, all, 3, 3, -5, &gray, RMGUI_DRAW_MODE_ADD); break;
        case 4: rmgui_backdrop_radial(&fb, all, 3, 3, 5, &gray, bad_mode); break;
        case 5: rmgui_backdrop_noise(NULL, all, 1, 3, 0, 0, &gray, RMGUI_DRAW_MODE_OVER); break;
        case 6: rmgui_backdrop_noise(&fb, all, 1, 3, 0, 0, NULL, RMGUI_DRAW_MODE_OVER); break;
        case 7: rmgui_backdrop_noise(&fb, all, 1, 0, 0, 0, &gray, RMGUI_DRAW_MODE_OVER); break;
        case 8: rmgui_backdrop_noise(&fb, all, 1, 9, 0, 0, &gray, RMGUI_DRAW_MODE_OVER); break;
        case 9: rmgui_backdrop_noise(&fb, all, 1, 3, 0, 0, &gray, bad_mode); break;
        case 10: rmgui_backdrop_tile(&fb, all, NULL, 0, 0, RMGUI_DRAW_MODE_OVER); break;
        case 11: rmgui_backdrop_tile(&fb, all, &empty, 0, 0, RMGUI_DRAW_MODE_OVER); break;
        case 12: rmgui_backdrop_tile(&fb, all, &fb, 0, 0, RMGUI_DRAW_MODE_ADD); break;
        default: rmgui_backdrop_tile(&fb, all, &tile, 0, 0, bad_mode); break;
        }
        char detail[32];
        snprintf(detail, sizeof detail, "case %d", step);
        expect(fb_equal(&fb, &before), "a refused paint leaves fb unchanged", detail);
    }
    rmgui_backdrop_radial(&empty, all, 3, 3, 5, &gray, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_noise(&empty, all, 1, 3, 0, 0, &gray, RMGUI_DRAW_MODE_ADD);
    rmgui_backdrop_tile(&empty, all, &tile, 0, 0, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_tile(NULL, all, &tile, 0, 0, RMGUI_DRAW_MODE_OVER);
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
    rmgui_fb_free(&tile);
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

/* A fixed scene of every function: a gradient, a 3-stop palette, ADD
 * nebula noise, an OVER vignette, a transparent-rim ADD glow, OVER and ADD
 * tiles at negative offsets and a shifted-radius field; the palette and
 * framebuffer bytes are hashed. */
static int print_digest(void)
{
    rmgui_fb_t fb = fb_make(320, 200);
    rmgui_rect_t all = {0, 0, 320, 200};
    rmgui_draw_vgrad_stop_t grad[2] = {{0, {20, 24, 60, 255}}, {199, {90, 30, 70, 255}}};
    rmgui_draw_vgrad(&fb, all, grad, 2);

    rmgui_backdrop_stop_t base[3] = {
        {0, {30, 30, 40, 0}}, {150, {120, 180, 255, 90}}, {255, {255, 240, 200, 160}}};
    rmgui_backdrop_stop_t vignette_stops[2] = {{90, {0, 0, 0, 0}}, {255, {0, 0, 0, 200}}};
    rmgui_backdrop_stop_t glow_stops[2] = {{0, {255, 200, 120, 180}}, {255, {255, 0, 0, 0}}};
    rmgui_backdrop_palette_t nebula, vignette, glow;
    if (rmgui_backdrop_palette(&nebula, base, 3) != 0 ||
        rmgui_backdrop_palette(&vignette, vignette_stops, 2) != 0 ||
        rmgui_backdrop_palette(&glow, glow_stops, 2) != 0) {
        printf("FAIL the digest scene's palettes were refused\n");
        return 1;
    }
    fnv = 2166136261u;
    hash_bytes((const uint8_t *)nebula.colors, sizeof nebula.colors);

    rmgui_backdrop_noise(&fb, all, 0x5EED, 5, -37, 1000, &nebula, RMGUI_DRAW_MODE_ADD);
    rmgui_backdrop_radial(&fb, all, 160, 66, 200, &vignette, RMGUI_DRAW_MODE_OVER);
    rmgui_backdrop_radial(&fb, all, 250, 150, 60, &glow, RMGUI_DRAW_MODE_ADD);
    rmgui_backdrop_radial(&fb, (rmgui_rect_t){0, 180, 320, 20}, -70000, 190, 70300, &glow,
                          RMGUI_DRAW_MODE_OVER);
    rmgui_fb_t tile = star_tile();
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){10, 10, 300, 90}, &tile, -123, 45,
                        RMGUI_DRAW_MODE_ADD);
    rmgui_backdrop_tile(&fb, (rmgui_rect_t){-3, 120, 400, 50}, &tile, 17, -8,
                        RMGUI_DRAW_MODE_OVER);
    hash_bytes(fb.pixels, fb_bytes(&fb));
    rmgui_fb_free(&tile);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-backdrop [--digest]\n");
        return 2;
    }
    check_palette_stops();
    check_palette_refusals();
    check_radial_exact();
    check_radial_symmetry();
    check_radial_transparent_rim();
    check_modes();
    check_noise_deterministic();
    check_noise_offset();
    check_noise_smooth();
    check_tile();
    check_tile_nine();
    check_tile_blit();
    check_clipping();
    check_refusals();
    if (failures != 0)
        return 1;
    printf("backdrop: palette, radial, noise, tile, modes and clipping contract PASS\n");
    return 0;
}
