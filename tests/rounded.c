/* Exact sample-count and nearest-boundary oracles for rounded.h. */
#include "rmgui/rmgui.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ONE 65536
#define W 100
#define H 88
static const rmgui_rect_t ALL = {0, 0, W, H};
static const rmgui_color_t INK = {59, 173, 241, 197};

static int radius_at(rmgui_corner_radii_t r, int i, rmgui_rect_t box)
{
    int values[4] = {r.top_left, r.top_right, r.bottom_right, r.bottom_left};
    int limit = (box.w < box.h ? box.w : box.h) / 2;
    return values[i] < 0 ? 0 : values[i] > limit ? limit : values[i];
}

/* Oracle: intersect the box with the four corner discs, applying each
 * disc only in its corner square. Units are 1/256 device pixel. */
static int contains(rmgui_rect_t box, rmgui_corner_radii_t radii,
                     int64_t inset, int64_t x, int64_t y)
{
    int64_t l = (int64_t)box.x * 256 + inset;
    int64_t t = (int64_t)box.y * 256 + inset;
    int64_t r = ((int64_t)box.x + box.w) * 256 - inset;
    int64_t b = ((int64_t)box.y + box.h) * 256 - inset;
    if (x <= l || x >= r || y <= t || y >= b)
        return 0;
    for (int k = 0; k < 4; ++k) {
        int right = k == 1 || k == 2, bottom = k >= 2;
        int64_t rad = (int64_t)radius_at(radii, k, box) * 256 - inset;
        if (rad <= 0)
            continue;
        int64_t cx = right ? r - rad : l + rad;
        int64_t cy = bottom ? b - rad : t + rad;
        if ((right ? x > cx : x < cx) && (bottom ? y > cy : y < cy)) {
            int64_t dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy >= rad * rad)
                return 0;
        }
    }
    return 1;
}

/* Restoring binary square root, independent of the painter's bounded
 * squared-distance search. Round the square root to nearest, halves up. */
static int root_round(uint64_t value)
{
    uint64_t remainder = value, root = 0, bit = UINT64_C(1) << 62;
    while (bit > remainder)
        bit >>= 2;
    while (bit != 0) {
        if (remainder >= root + bit) {
            remainder -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (int)(root + (4 * value >= (2 * root + 1) * (2 * root + 1)));
}

static int segment_distance(int64_t x, int64_t y, int64_t x0, int64_t y0,
                             int64_t x1, int64_t y1)
{
    int64_t px = x < x0 ? x0 : x > x1 ? x1 : x;
    int64_t py = y < y0 ? y0 : y > y1 ? y1 : y;
    int64_t dx = x - px, dy = y - py;
    return root_round((uint64_t)(dx * dx + dy * dy));
}

/* Oracle: the closest of four straight segments and four quarter-circle
 * arcs. Arc radial projection is eligible only in that arc's quadrant;
 * otherwise its endpoints belong to the adjacent straight segments. */
static int glow_distance(rmgui_rect_t box, rmgui_corner_radii_t radii, int x, int y)
{
    int64_t l = box.x * 256, t = box.y * 256;
    int64_t r = ((int64_t)box.x + box.w) * 256;
    int64_t b = ((int64_t)box.y + box.h) * 256;
    int64_t px = x * 256 + 128, py = y * 256 + 128;
    int64_t rad[4];
    for (int k = 0; k < 4; ++k)
        rad[k] = radius_at(radii, k, box) * 256;
    if (contains(box, radii, 0, px, py))
        return -1;
    int best = segment_distance(px, py, l + rad[0], t, r - rad[1], t);
    int values[3] = {
        segment_distance(px, py, r, t + rad[1], r, b - rad[2]),
        segment_distance(px, py, l + rad[3], b, r - rad[2], b),
        segment_distance(px, py, l, t + rad[0], l, b - rad[3])};
    for (int k = 0; k < 3; ++k)
        if (values[k] < best) best = values[k];
    for (int k = 0; k < 4; ++k) {
        int right = k == 1 || k == 2, bottom = k >= 2;
        int64_t cx = right ? r - rad[k] : l + rad[k];
        int64_t cy = bottom ? b - rad[k] : t + rad[k];
        int64_t dx = px - cx, dy = py - cy;
        if ((right ? dx >= 0 : dx <= 0) && (bottom ? dy >= 0 : dy <= 0)) {
            int distance = root_round((uint64_t)(dx * dx + dy * dy)) - (int)rad[k];
            if (distance < best) best = distance;
        }
    }
    return best > 0 ? best : -1;
}

static int in_rect(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
           x < (int64_t)r.x + r.w && y < (int64_t)r.y + r.h;
}

static void composite(uint8_t *p, rmgui_color_t color, unsigned a, int add)
{
    unsigned source[4] = {color.r, color.g, color.b, 255};
    for (int k = 0; k < 4; ++k) {
        unsigned v = add ? p[k] + (a * source[k] + 127) / 255 :
                          (a * source[k] + (255 - a) * p[k] + 127) / 255;
        p[k] = (uint8_t)(v > 255 ? 255 : v);
    }
}

static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            for (int k = 0; k < 4; ++k)
                p[k] = (uint8_t)(x * (17 + k * 11) + y * (23 - k * 3));
        }
}

static void check_scene(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
                         rmgui_corner_radii_t radii, int width, int blur, int add)
{
    uint8_t expected[W * H * 4];
    assert(fb->width == W && fb->height == H);
    ground(fb);
    memcpy(expected, fb->pixels, sizeof expected);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            unsigned alpha = 0;
            if (!in_rect(clip, x, y)) continue;
            if (blur != 0) {
                int d = glow_distance(box, radii, x, y);
                int64_t b = blur * 256;
                if (d >= 0 && d < b) {
                    int64_t total = b * b * b;
                    int64_t weight = (b - d) * (b - d) * (b + 2 * d);
                    alpha = (unsigned)((INK.a * weight + total / 2) / total);
                }
            } else {
                if (!in_rect(box, x, y))
                    continue;
                int count = 0;
                int64_t inset = ((int64_t)width + 128) / 256;
                for (int j = 0; j < 16; ++j)
                    for (int i = 0; i < 16; ++i) {
                        int64_t px = x * 256 + 16 * i + 8;
                        int64_t py = y * 256 + 16 * j + 8;
                        count += contains(box, radii, 0, px, py) &&
                                 !contains(box, radii, inset, px, py);
                    }
                alpha = (INK.a * (unsigned)count + 128) / 256;
            }
            composite(expected + ((size_t)y * W + (size_t)x) * 4, INK, alpha, add);
        }
    rmgui_draw_mode_t mode = add ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
    int result = blur ? rmgui_draw_glow_rounded(fb, clip, box, radii, blur, INK, mode) :
                       rmgui_draw_stroke_rounded(fb, clip, box, radii, width, INK, mode);
    assert(result == 0);
    assert(memcmp(expected, fb->pixels, sizeof expected) == 0);
}

static void check_oracles(rmgui_fb_t *fb)
{
    const rmgui_corner_radii_t cases[] = {
        {0, 0, 0, 0}, {7, 7, 7, 7}, {0, 3, 7, 11},
        {INT_MAX, 80, -8, 13}, {1, 2, 3, 4}};
    const int widths[] = {ONE, ONE + ONE / 2, 2 * ONE, 1, 127, 128, 384, 65537};
    for (int add = 0; add < 2; ++add)
        for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
            for (unsigned n = 0; n < sizeof widths / sizeof widths[0]; ++n)
                check_scene(fb, (rmgui_rect_t){7, 9, 37, 29},
                    n % 2 ? ALL : (rmgui_rect_t){13, 4, 26, 24}, cases[k], widths[n], 0, add);
            for (int blur = 1; blur <= 64; blur *= 4)
                check_scene(fb, (rmgui_rect_t){-3, 8, 41, 33},
                    (rmgui_rect_t){2, 3, 91, 79}, cases[k], 0, blur, add);
            const int large_blurs[] = {65, 256, 1024};
            for (unsigned n = 0; n < sizeof large_blurs / sizeof large_blurs[0]; ++n)
                check_scene(fb, (rmgui_rect_t){-3, 8, 41, 33},
                    (rmgui_rect_t){2, 3, 91, 79}, cases[k], 0, large_blurs[n], add);
        }
    for (int scale = 1; scale <= 4; scale *= 2) {
        rmgui_corner_radii_t r = {scale, 2 * scale, 3 * scale, 4 * scale};
        for (int add = 0; add < 2; ++add) {
            check_scene(fb, (rmgui_rect_t){-scale, 2 * scale, 20 * scale, 17 * scale},
                         ALL, r, scale * ONE, 0, add);
            check_scene(fb, (rmgui_rect_t){2 * scale, scale, 20 * scale, 17 * scale},
                         ALL, r, 2 * scale * ONE, 0, add);
            check_scene(fb, (rmgui_rect_t){2 * scale, scale, 20 * scale, 17 * scale},
                         ALL, r, 0, 4 * scale, add);
        }
    }
    check_scene(fb, (rmgui_rect_t){4, 4, 3, 3}, ALL,
                 (rmgui_corner_radii_t){4, 4, 4, 4}, ONE + ONE / 2, 0, 0);
}

static void check_refusals(rmgui_fb_t *fb)
{
    uint8_t before[W * H * 4];
    rmgui_corner_radii_t r = {4, 9, 2, 0};
    rmgui_rect_t box = {5, 5, 20, 20};
    rmgui_fb_t empty = {0};
    ground(fb);
    memcpy(before, fb->pixels, sizeof before);
    assert(rmgui_draw_stroke_rounded(NULL, ALL, box, r, ONE, INK, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_draw_glow_rounded(NULL, ALL, box, r, 4, INK, RMGUI_DRAW_MODE_ADD) == -1);
    int widths[] = {0, -1, INT_MIN, 10 * ONE + 1, INT_MAX};
    for (unsigned i = 0; i < sizeof widths / sizeof widths[0]; ++i)
        assert(rmgui_draw_stroke_rounded(fb, ALL, box, r, widths[i], INK, RMGUI_DRAW_MODE_OVER) == -1);
    int blurs[] = {0, -1, INT_MIN};
    for (unsigned i = 0; i < sizeof blurs / sizeof blurs[0]; ++i)
        assert(rmgui_draw_glow_rounded(fb, ALL, box, r, blurs[i], INK, RMGUI_DRAW_MODE_ADD) == -1);
    assert(rmgui_draw_stroke_rounded(fb, ALL, box, r, ONE, INK, (rmgui_draw_mode_t)99) == -1);
    assert(rmgui_draw_glow_rounded(fb, ALL, box, r, 4, INK, (rmgui_draw_mode_t)-1) == -1);
    rmgui_rect_t empties[] = {{0, 0, 0, 5}, {0, 0, 5, -1}, {INT_MAX, INT_MIN, INT_MIN, INT_MAX}};
    for (unsigned i = 0; i < sizeof empties / sizeof empties[0]; ++i) {
        assert(rmgui_draw_stroke_rounded(fb, ALL, empties[i], r, ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_draw_glow_rounded(fb, ALL, empties[i], r, 4, INK, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_draw_stroke_rounded(fb, empties[i], box, r, ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_draw_glow_rounded(fb, empties[i], box, r, 4, INK, RMGUI_DRAW_MODE_OVER) == 0);
    }
    rmgui_color_t clear = {255, 0, 20, 0};
    assert(rmgui_draw_stroke_rounded(fb, ALL, box, r, ONE, clear, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_glow_rounded(fb, ALL, box, r, 4, clear, RMGUI_DRAW_MODE_ADD) == 0);
    assert(rmgui_draw_stroke_rounded(&empty, ALL, box, r, ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_glow_rounded(&empty, ALL, box, r, 4, INK, RMGUI_DRAW_MODE_ADD) == 0);
    assert(empty.width == 0 && empty.height == 0 && empty.pixels == NULL);
    assert(memcmp(before, fb->pixels, sizeof before) == 0);
}

static void check_extremes(rmgui_fb_t *fb)
{
    uint8_t before[W * H * 4];
    rmgui_corner_radii_t giant = {INT_MAX, INT_MAX, INT_MAX, INT_MAX};
    const rmgui_rect_t boxes[] = {{INT_MIN, INT_MIN, INT_MAX, INT_MAX},
        {INT_MAX - 2, INT_MAX - 2, INT_MAX, INT_MAX},
        {0, 0, INT_MAX, INT_MAX}, {-1000000, -1000000, 2000000, 2000000}};
    ground(fb);
    memcpy(before, fb->pixels, sizeof before);
    for (unsigned i = 0; i < sizeof boxes / sizeof boxes[0]; ++i) {
        assert(rmgui_draw_stroke_rounded(fb, ALL, boxes[i], giant, 2 * ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_draw_glow_rounded(fb, ALL, boxes[i], giant, 64, INK, RMGUI_DRAW_MODE_ADD) == 0);
        assert(memcmp(before, fb->pixels, sizeof before) == 0);
    }
    rmgui_rect_t huge_clip = {INT_MIN, INT_MIN, INT_MAX, INT_MAX};
    assert(rmgui_draw_stroke_rounded(fb, huge_clip, ALL, giant, ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_glow_rounded(fb, huge_clip, ALL, giant, 1, INK, RMGUI_DRAW_MODE_ADD) == 0);
    assert(memcmp(before, fb->pixels, sizeof before) == 0);
    /* A huge square-corner box has exactly the same top edge as this small
     * one. This catches overflowing right/bottom sums even with visible ink. */
    rmgui_corner_radii_t zero = {0, 0, 0, 0};
    assert(rmgui_draw_stroke_rounded(fb, ALL, (rmgui_rect_t){-5, 5, INT_MAX, INT_MAX},
                                     zero, ONE, INK, RMGUI_DRAW_MODE_OVER) == 0);
    for (int x = 0; x < W; ++x)
        composite(before + ((size_t)5 * W + (size_t)x) * 4, INK, INK.a, 0);
    assert(memcmp(before, fb->pixels, sizeof before) == 0);
}

static int digest(rmgui_fb_t *fb)
{
    uint32_t hash = 2166136261u;
    ground(fb);
    for (int k = 0; k < 9; ++k) {
        rmgui_rect_t box = {3 + k * 8, 5 + k * 6, 29, 23};
        rmgui_corner_radii_t radii = {k, 11 - k, k * 2, 0};
        rmgui_draw_mode_t mode = k % 2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
        assert(rmgui_draw_glow_rounded(fb, (rmgui_rect_t){4, 3, 89, 79}, box,
                                       radii, k + 1, INK, mode) == 0);
        assert(rmgui_draw_stroke_rounded(fb, ALL, box, radii, ONE + k * 8192, INK, mode) == 0);
    }
    for (size_t i = 0; i < (size_t)W * H * 4; ++i) {
        hash ^= fb->pixels[i];
        hash *= 16777619u;
    }
    printf("digest=%08lx\n", (unsigned long)hash);
    return 0;
}

int main(int argc, char **argv)
{
    rmgui_fb_t fb = {0};
    assert(rmgui_fb_alloc(&fb, W, H) == 0);
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        int status = digest(&fb);
        rmgui_fb_free(&fb);
        return status;
    }
    if (argc != 1) {
        fprintf(stderr, "usage: test-rounded [--digest]\n");
        rmgui_fb_free(&fb);
        return 2;
    }
    check_oracles(&fb);
    check_refusals(&fb);
    check_extremes(&fb);
    rmgui_fb_free(&fb);
    puts("rounded: exact stroke and glow pixels");
    return 0;
}
