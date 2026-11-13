/* Exact gradient sampling and compositing against per-pixel definitions. */
#include "rmgui/rmgui.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ONE 65536

static const rmgui_gradient_stop_t rainbow[] = {
    {3000, {240, 30, 10, 255}}, {22000, {30, 220, 80, 150}},
    {50000, {30, 70, 240, 220}}, {62000, {200, 100, 240, 255}}
};
static const rmgui_gradient_stop_t cap[] = {
    {0, {255, 255, 255, 210}}, {18000, {240, 255, 255, 110}},
    {34000, {255, 0, 0, 0}}, {65535, {0, 255, 0, 0}}
};
static const rmgui_gradient_stop_t edge[] = {
    {9000, {200, 20, 40, 255}}, {32768, {200, 20, 40, 255}},
    {32768, {10, 200, 220, 255}}, {60000, {10, 200, 220, 255}}
};

static uint64_t rounded(uint64_t n, uint64_t d)
{
    return n / d + (n % d >= (d + 1) / 2);
}

/* Barycentric premultiplied interpolation, independently per channel. */
static rmgui_color_t oracle_color(const rmgui_gradient_stop_t *s, int count,
                                  uint16_t pos)
{
    int lo = -1, hi = count;
    for (int i = 0; i < count; ++i) {
        if (s[i].pos <= pos) lo = i;
        if (s[i].pos > pos && hi == count) hi = i;
    }
    if (lo < 0) return s[0].color;
    if (hi == count || s[lo].pos == pos) return s[lo].color;
    uint64_t w[2] = {s[hi].pos - pos, pos - s[lo].pos};
    uint64_t sum = w[0] + w[1];
    uint64_t alpha = w[0] * s[lo].color.a + w[1] * s[hi].color.a;
    uint8_t a[3] = {s[lo].color.r, s[lo].color.g, s[lo].color.b};
    uint8_t b[3] = {s[hi].color.r, s[hi].color.g, s[hi].color.b};
    uint8_t c[3] = {0};
    for (int k = 0; k < 3 && alpha != 0; ++k)
        c[k] = (uint8_t)rounded(w[0] * s[lo].color.a * a[k] +
                                w[1] * s[hi].color.a * b[k], alpha);
    return (rmgui_color_t){c[0], c[1], c[2], (uint8_t)rounded(alpha, sum)};
}

static void oracle_blend(uint8_t *p, rmgui_color_t c, rmgui_draw_mode_t mode)
{
    uint8_t rgb[3] = {c.r, c.g, c.b};
    for (int k = 0; k < 4; ++k) {
        unsigned value;
        unsigned source = k == 3 ? 255 : rgb[k];
        if (mode == RMGUI_DRAW_MODE_OVER)
            value = (unsigned)rounded(c.a * source + (255u - c.a) * p[k], 255);
        else {
            value = p[k] + (unsigned)rounded(c.a * source, 255);
            if (value > 255) value = 255;
        }
        p[k] = (uint8_t)value;
    }
}

static int inside(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
           (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static uint16_t oracle_linear(int x, int y, rmgui_draw_point_t a,
                               rmgui_draw_point_t b)
{
    int64_t dx = (int64_t)b.x_q16 - a.x_q16;
    int64_t dy = (int64_t)b.y_q16 - a.y_q16;
    int64_t dot = ((int64_t)x * ONE + ONE / 2 - a.x_q16) * dx +
                  ((int64_t)y * ONE + ONE / 2 - a.y_q16) * dy;
    int64_t length = dx * dx + dy * dy;
    if (dot <= 0) return 0;
    if (dot >= length) return 65535;
    /* Multiplying by 65535 is avoided so the reference remains exact for
     * long test axes: binary long division of the rational dot/length. */
    uint64_t n = (uint64_t)dot, d = (uint64_t)length;
    uint64_t q = 0, rem = 0;
    for (int bit = 15; bit >= 0; --bit) {
        rem = 2 * rem + n;
        q *= 2;
        q += rem / d;
        rem %= d;
    }
    return (uint16_t)(q + (rem >= (d + 1) / 2));
}

static uint16_t oracle_radial(int x, int y, rmgui_draw_point_t c, int rx, int ry)
{
    int64_t dx = (int64_t)x * ONE + ONE / 2 - c.x_q16;
    int64_t dy = (int64_t)y * ONE + ONE / 2 - c.y_q16;
    if (dx <= -rx || dx >= rx || dy <= -ry || dy >= ry)
        return 65535;
    int64_t d[2] = {dx, dy}, r[2] = {rx, ry}, n[2];
    for (int k = 0; k < 2; ++k) {
        uint64_t magnitude = (uint64_t)(d[k] < 0 ? -d[k] : d[k]) * ONE;
        int64_t q = (int64_t)(magnitude / (uint64_t)r[k]);
        uint64_t rem = magnitude % (uint64_t)r[k];
        if (d[k] >= 0)
            n[k] = q + (2 * rem >= (uint64_t)r[k]);
        else
            n[k] = -q - (2 * rem > (uint64_t)r[k]);
    }
    uint64_t square = (uint64_t)(n[0] * n[0] + n[1] * n[1]);
    /* Restoring binary square root, not the library's binary search. */
    uint64_t root = 0, bit = UINT64_C(1) << 32;
    while (bit != 0) {
        if (square >= root + bit) {
            square -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    if (root >= ONE) return 65535;
    return (uint16_t)rounded(root * 65535, ONE);
}

static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            p[0] = (uint8_t)(25 + x * 7);
            p[1] = (uint8_t)(40 + y * 11);
            p[2] = (uint8_t)(70 + x + y);
            p[3] = (uint8_t)(x * 17 + y * 31);
        }
}

static void compare_scene(int scale, int radial, rmgui_draw_point_t a,
                           rmgui_draw_point_t b, int rx, int ry,
                           const rmgui_gradient_stop_t *stops, int count,
                           rmgui_draw_mode_t mode, int clipped)
{
    rmgui_fb_t actual = {0}, expected = {0};
    int w = 31 * scale, h = 23 * scale;
    rmgui_rect_t rect = {-3 * scale, 2 * scale, 39 * scale, 25 * scale};
    rmgui_rect_t clip = clipped ? (rmgui_rect_t){4 * scale, -2, 20 * scale, 18 * scale}
                                : (rmgui_rect_t){-10, -10, w + 20, h + 20};
    assert(rmgui_fb_alloc(&actual, w, h) == 0);
    assert(rmgui_fb_alloc(&expected, w, h) == 0);
    ground(&actual);
    size_t bytes = (size_t)w * (size_t)h * 4;
    memcpy(expected.pixels, actual.pixels, bytes);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (inside(rect, x, y) && inside(clip, x, y)) {
                uint16_t pos = radial ? oracle_radial(x, y, a, rx, ry)
                                      : oracle_linear(x, y, a, b);
                oracle_blend(expected.pixels + ((size_t)y * (size_t)w + (size_t)x) * 4,
                             oracle_color(stops, count, pos), mode);
            }
    int result = radial ? rmgui_gradient_radial(&actual, clip, rect, a, rx, ry, stops, count, mode)
                        : rmgui_gradient_linear(&actual, clip, rect, a, b, stops, count, mode);
    assert(result == 0);
    assert(memcmp(actual.pixels, expected.pixels, bytes) == 0);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
}

static void colors(void)
{
    const rmgui_gradient_stop_t *sets[] = {rainbow, cap, edge, rainbow};
    const int counts[] = {4, 4, 4, 1};
    for (int k = 0; k < 4; ++k)
        for (unsigned p = 0; p <= 65535; ++p) {
            rmgui_color_t actual = rmgui_gradient_color(sets[k], counts[k], (uint16_t)p);
            rmgui_color_t expected = oracle_color(sets[k], counts[k], (uint16_t)p);
            assert(actual.r == expected.r && actual.g == expected.g &&
                   actual.b == expected.b && actual.a == expected.a);
        }
    rmgui_color_t highlight = rmgui_gradient_color(cap, 4, 30000);
    assert(highlight.r == 240 && highlight.g == 255 && highlight.b == 255);
    assert(rmgui_gradient_color(edge, 4, 32767).r == 200);
    assert(rmgui_gradient_color(edge, 4, 32768).r == 10);
    rmgui_gradient_stop_t full[16];
    for (int i = 0; i < 16; ++i)
        full[i] = (rmgui_gradient_stop_t){(uint16_t)(i * 4000),
            {(uint8_t)(i * 17), (uint8_t)(255 - i * 17), 90, (uint8_t)(i * 13)}};
    for (unsigned p = 0; p <= 65535; ++p) {
        rmgui_color_t a = rmgui_gradient_color(full, 16, (uint16_t)p);
        rmgui_color_t b = oracle_color(full, 16, (uint16_t)p);
        assert(a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a);
    }
    const rmgui_gradient_stop_t transparent[] = {
        {0, {255, 0, 0, 0}}, {65535, {0, 255, 0, 0}}
    };
    rmgui_color_t zero = rmgui_gradient_color(transparent, 2, 12345);
    assert(zero.r == 0 && zero.g == 0 && zero.b == 0 && zero.a == 0);
}

static void solid_panel(void)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t all = {0, 0, 19, 11}, panel = {2, 2, 15, 7};
    rmgui_draw_point_t a = {0, 2 * ONE}, b = {0, 9 * ONE};
    assert(rmgui_fb_alloc(&fb, all.w, all.h) == 0);
    rmgui_fb_clear(&fb, (rmgui_color_t){20, 50, 110, 255});
    assert(rmgui_gradient_linear(&fb, all, panel, a, b, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
    for (int y = 0; y < all.h; ++y)
        for (int x = 0; x < all.w; ++x) {
            uint8_t expected[4] = {20, 50, 110, 255};
            if (inside(panel, x, y))
                oracle_blend(expected, oracle_color(cap, 4, oracle_linear(x, y, a, b)),
                             RMGUI_DRAW_MODE_OVER);
            assert(memcmp(fb.pixels + (y * all.w + x) * 4, expected, 4) == 0);
        }
    rmgui_fb_free(&fb);
}

static void refusals(void)
{
    rmgui_fb_t fb = {0}, empty = {0};
    rmgui_rect_t r = {0, 0, 8, 7};
    rmgui_draw_point_t a = {0, 0}, b = {ONE, ONE};
    rmgui_gradient_stop_t bad[17];
    uint8_t saved[8 * 7 * 4];
    assert(rmgui_fb_alloc(&fb, 8, 7) == 0);
    ground(&fb);
    memcpy(saved, fb.pixels, sizeof saved);
    for (int i = 0; i < 17; ++i) bad[i] = (rmgui_gradient_stop_t){0, {1, 2, 3, 4}};
    assert(rmgui_gradient_linear(NULL, r, r, a, b, cap, 4, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_radial(NULL, r, r, a, ONE, ONE, cap, 4, RMGUI_DRAW_MODE_OVER) == -1);
    for (int count = -1; count <= 17; ++count) {
        if (count >= 1 && count <= 16) continue;
        assert(rmgui_gradient_linear(&fb, r, r, a, b, bad, count, RMGUI_DRAW_MODE_OVER) == -1);
        assert(rmgui_gradient_radial(&fb, r, r, a, ONE, ONE, bad, count, RMGUI_DRAW_MODE_OVER) == -1);
        assert(rmgui_gradient_color(bad, count, 100).a == 0);
    }
    bad[0].pos = 2; bad[1].pos = 1;
    assert(rmgui_gradient_color(bad, 2, 1).a == 0);
    assert(rmgui_gradient_color(NULL, 1, 1).a == 0);
    assert(rmgui_gradient_linear(&fb, r, r, a, b, bad, 2, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_radial(&fb, r, r, a, ONE, ONE, bad, 2, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_linear(&fb, r, r, a, b, NULL, 1, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_radial(&fb, r, r, a, ONE, ONE, NULL, 1, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_linear(&fb, r, r, a, a, cap, 4, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_linear(&fb, r, r, a, b, cap, 4, (rmgui_draw_mode_t)9) == -1);
    assert(rmgui_gradient_radial(&fb, r, r, a, ONE, ONE, cap, 4, (rmgui_draw_mode_t)-1) == -1);
    for (int radius = -1; radius <= 0; ++radius) {
        assert(rmgui_gradient_radial(&fb, r, r, a, radius, ONE, cap, 4, RMGUI_DRAW_MODE_OVER) == -1);
        assert(rmgui_gradient_radial(&fb, r, r, a, ONE, radius, cap, 4, RMGUI_DRAW_MODE_OVER) == -1);
    }
    const rmgui_rect_t nothing[] = {{0, 0, 0, 7}, {0, 0, 8, -1},
        {INT_MIN, INT_MIN, INT_MAX, INT_MAX}, {INT_MAX, INT_MAX, INT_MAX, INT_MAX}};
    for (unsigned i = 0; i < sizeof nothing / sizeof nothing[0]; ++i) {
        assert(rmgui_gradient_linear(&fb, r, nothing[i], a, b, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_gradient_linear(&fb, nothing[i], r, a, b, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_gradient_radial(&fb, r, nothing[i], a, ONE, ONE, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_gradient_radial(&fb, nothing[i], r, a, ONE, ONE, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
    }
    assert(rmgui_gradient_linear(&empty, r, r, a, b, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_gradient_radial(&empty, r, r, a, ONE, ONE, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
    assert(memcmp(saved, fb.pixels, sizeof saved) == 0);
    rmgui_fb_free(&fb);
}

static void extremes(void)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t r = {0, 0, 8, 7};
    const rmgui_gradient_stop_t bw[] = {{0, {0, 0, 0, 255}}, {65535, {255, 255, 255, 255}}};
    assert(rmgui_fb_alloc(&fb, 8, 7) == 0);
    /* Equal diagonal components cancel one factor of the enormous axis.
     * The independent rational fits uint64 even though |axis|^2 does not. */
    for (int reverse = 0; reverse < 2; ++reverse) {
        rmgui_draw_point_t a = {INT32_MIN, INT32_MIN}, b = {INT32_MAX, INT32_MAX};
        if (reverse) { rmgui_draw_point_t swap = a; a = b; b = swap; }
        assert(rmgui_gradient_linear(&fb, r, r, a, b, bw, 2, RMGUI_DRAW_MODE_OVER) == 0);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 8; ++x) {
                uint64_t sum = (uint64_t)((int64_t)(x + y) * ONE + ONE - 2 * (int64_t)INT32_MIN);
                uint16_t pos = (uint16_t)rounded(sum * 65535, 2 * UINT64_C(4294967295));
                if (reverse) pos = (uint16_t)(65535 - pos);
                rmgui_color_t c = oracle_color(bw, 2, pos);
                uint8_t *p = fb.pixels + (y * 8 + x) * 4;
                assert(p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == 255);
            }
    }
    for (int reverse = 0; reverse < 2; ++reverse) {
        rmgui_draw_point_t a = {INT32_MAX, INT32_MIN}, b = {INT32_MIN, INT32_MAX};
        if (reverse) { rmgui_draw_point_t swap = a; a = b; b = swap; }
        assert(rmgui_gradient_linear(&fb, r, r, a, b, edge, 4, RMGUI_DRAW_MODE_OVER) == 0);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 8; ++x) {
                uint64_t n = (uint64_t)(INT64_C(4294967295) + (int64_t)(y - x) * ONE);
                uint64_t d = 2 * UINT64_C(4294967295);
                if (reverse) n = d - n;
                uint16_t pos = (uint16_t)rounded(n * 65535, d);
                rmgui_color_t c = oracle_color(edge, 4, pos);
                uint8_t *p = fb.pixels + (y * 8 + x) * 4;
                assert(p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a);
            }
    }
    rmgui_draw_point_t centre = {INT32_MIN, INT32_MAX};
    assert(rmgui_gradient_radial(&fb, r, r, centre, INT32_MAX, 1, bw, 2, RMGUI_DRAW_MODE_OVER) == 0);
    for (int i = 0; i < 8 * 7 * 4; ++i) assert(fb.pixels[i] == 255);
    rmgui_fb_free(&fb);
}

static void scenes(void)
{
    for (int scale = 1; scale <= 4; scale *= 2) {
        int u = scale * ONE;
        rmgui_draw_point_t a = {2 * u + 123, 3 * u - 41};
        const rmgui_draw_point_t ends[] = {{27 * u, 3 * u - 41},
            {2 * u + 123, 20 * u}, {20 * u + 123, 21 * u - 41},
            {29 * u, 2 * u}, {-4 * u, 21 * u}, {2 * u + 124, 3 * u - 40}};
        for (unsigned k = 0; k < sizeof ends / sizeof ends[0]; ++k)
            for (int reverse = 0; reverse < 2; ++reverse)
                for (int clipped = 0; clipped < 2; ++clipped)
                    compare_scene(scale, 0, reverse ? ends[k] : a, reverse ? a : ends[k],
                                  0, 0, rainbow, 4, RMGUI_DRAW_MODE_OVER, clipped);
        compare_scene(scale, 0, a, ends[1], 0, 0, cap, 4, RMGUI_DRAW_MODE_OVER, 1);
        compare_scene(scale, 0, a, ends[0], 0, 0, edge, 4, RMGUI_DRAW_MODE_OVER, 0);
        compare_scene(scale, 0, a, ends[2], 0, 0, rainbow, 1, RMGUI_DRAW_MODE_ADD, 1);
        compare_scene(scale, 0, a, ends[2], 0, 0, cap, 4, RMGUI_DRAW_MODE_ADD, 0);
        rmgui_draw_point_t c = {16 * u + 555, 11 * u - 999};
        for (int mode = 0; mode < 2; ++mode) {
            compare_scene(scale, 1, c, a, 10 * u, 10 * u, cap, 4, (rmgui_draw_mode_t)mode, 0);
            compare_scene(scale, 1, c, a, 13 * u + 3, 6 * u + 7, rainbow, 4, (rmgui_draw_mode_t)mode, 1);
            compare_scene(scale, 1, c, a, 1, 127, edge, 4, (rmgui_draw_mode_t)mode, 0);
        }
    }
}

static void digest(void)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t all = {0, 0, 73, 49}, clip = {3, 2, 67, 45};
    rmgui_draw_point_t a = {-2 * ONE, 3 * ONE}, b = {70 * ONE, 42 * ONE};
    assert(rmgui_fb_alloc(&fb, all.w, all.h) == 0);
    ground(&fb);
    assert(rmgui_gradient_linear(&fb, clip, all, a, b, rainbow, 4, RMGUI_DRAW_MODE_OVER) == 0);
    rmgui_rect_t panel = {8, 5, 56, 15};
    assert(rmgui_gradient_linear(&fb, clip, panel, (rmgui_draw_point_t){0, 5 * ONE},
        (rmgui_draw_point_t){0, 20 * ONE}, cap, 4, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_gradient_radial(&fb, clip, all, (rmgui_draw_point_t){23 * ONE, 28 * ONE},
        19 * ONE + 211, 11 * ONE + 17, cap, 4, RMGUI_DRAW_MODE_ADD) == 0);
    assert(rmgui_gradient_linear(&fb, clip, (rmgui_rect_t){45, 25, 27, 23},
        b, a, edge, 4, RMGUI_DRAW_MODE_OVER) == 0);
    uint32_t hash = UINT32_C(2166136261);
    for (size_t i = 0; i < (size_t)all.w * (size_t)all.h * 4; ++i)
        hash = (hash ^ fb.pixels[i]) * UINT32_C(16777619);
    printf("digest=%08x\n", (unsigned)hash);
    rmgui_fb_free(&fb);
}

static uint32_t random_state = UINT32_C(0x138cafe);

static uint32_t random_word(void)
{
    random_state = random_state * UINT32_C(1664525) + UINT32_C(1013904223);
    return random_state;
}

/* The old per-pixel definition remains the oracle: 64-bit barycentric
 * colour divisions and independent rational coordinate division, not the
 * new reciprocal or incremental single-word implementation. */
static void randomized(void)
{
    for (int trial = 0; trial < 256; ++trial) {
        rmgui_gradient_stop_t stops[16];
        int count = 1 + (int)(random_word() % 16);
        unsigned position = random_word() % 3000;
        uint8_t alpha = (uint8_t)random_word();
        for (int i = 0; i < count; ++i) {
            if (i != 0)
                position += random_word() % ((65535u - position) / (unsigned)(count - i) + 1);
            stops[i] = (rmgui_gradient_stop_t){(uint16_t)position,
                {(uint8_t)random_word(), (uint8_t)random_word(), (uint8_t)random_word(),
                 trial % 3 == 0 ? alpha : (uint8_t)random_word()}};
        }
        for (unsigned p = 0; p <= 65535; p += 127) {
            rmgui_color_t a = rmgui_gradient_color(stops, count, (uint16_t)p);
            rmgui_color_t b = oracle_color(stops, count, (uint16_t)p);
            assert(memcmp(&a, &b, sizeof a) == 0);
        }
        rmgui_draw_point_t a = {(int32_t)(random_word() % (60 * ONE)) - 20 * ONE,
                                 (int32_t)(random_word() % (60 * ONE)) - 20 * ONE};
        rmgui_draw_point_t b = {(int32_t)(random_word() % (60 * ONE)) - 20 * ONE,
                                 (int32_t)(random_word() % (60 * ONE)) - 20 * ONE};
        /* Exercise exact power-of-two reduction, zero components, either
         * sign, tiny axes, clamp crossings and fractions below one Q8. */
        if (trial % 4 == 0) {
            a.x_q16 = a.x_q16 / ONE * ONE;
            a.y_q16 = a.y_q16 / ONE * ONE;
            b.x_q16 = b.x_q16 / ONE * ONE;
            b.y_q16 = b.y_q16 / ONE * ONE;
        }
        if (trial % 7 == 0) b.x_q16 = a.x_q16;
        if (trial % 11 == 0) b.y_q16 = a.y_q16;
        if (trial % 13 == 0) b = (rmgui_draw_point_t){a.x_q16 + 1, a.y_q16 - 1};
        if (a.x_q16 == b.x_q16 && a.y_q16 == b.y_q16) ++b.y_q16;
        compare_scene(1, 0, a, b, 0, 0, stops, count,
                      trial % 2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER, trial % 2);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        digest();
        return 0;
    }
    colors();
    refusals();
    solid_panel();
    extremes();
    scenes();
    randomized();
    puts("gradient: ok");
    return 0;
}
