#include "rmgui/rmgui.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define Q16 65536

static const rmgui_color_t white = {255, 255, 255, 255};
static const rmgui_rect_t all = {0, 0, 19, 17};
static const rmgui_gradient_stop_t angular[] = {
    {0, {241, 19, 31, 255}}, {8192, {211, 97, 13, 255}},
    {16384, {131, 233, 17, 255}}, {24576, {17, 211, 73, 255}},
    {32768, {31, 127, 241, 255}}, {40960, {73, 31, 211, 255}},
    {49152, {173, 13, 197, 255}}, {57344, {229, 37, 113, 255}},
    {65535, {239, 71, 47, 255}}
};

static uint8_t *pixel(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x)
            for (int c = 0; c < 4; ++c)
                pixel(fb, x, y)[c] = (uint8_t)(x * 29 + y * 71 + c * 43);
}

static void over(uint8_t *p, rmgui_color_t c)
{
    const uint8_t source[4] = {c.r, c.g, c.b, 255};
    for (int channel = 0; channel < 4; ++channel)
        p[channel] = (uint8_t)((c.a * source[channel] + (255 - c.a) * p[channel] + 127) / 255);
}

static void expect_color(const uint8_t *p, rmgui_color_t c)
{
    assert(p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a);
}

static void conic_rays(void)
{
    rmgui_fb_t fb = {0};
    assert(rmgui_fb_alloc(&fb, 19, 17) == 0);
    const rmgui_draw_point_t centre = {9 * Q16 + Q16 / 2, 8 * Q16 + Q16 / 2};
    static const int rays[8][2] = {{3, 0}, {3, 3}, {0, 3}, {-3, 3},
                                  {-3, 0}, {-3, -3}, {0, -3}, {3, -3}};
    static const int32_t rotations[] = {0, 8192, -16384, INT_MIN, INT_MAX};
    for (size_t k = 0; k < sizeof rotations / sizeof rotations[0]; ++k) {
        assert(rmgui_gradient_conic(&fb, all, all, centre, rotations[k], angular, 9,
            RMGUI_DRAW_MODE_OVER) == 0);
        expect_color(pixel(&fb, 9, 8), angular[0].color);
        for (int i = 0; i < 8; ++i) {
            uint16_t position = (uint16_t)((uint32_t)i * 8192 - (uint16_t)rotations[k]);
            expect_color(pixel(&fb, 9 + rays[i][0], 8 + rays[i][1]),
                rmgui_gradient_color(angular, 9, position));
        }
    }
    const rmgui_gradient_stop_t slope[] = {
        {0, {1, 2, 3, 255}}, {4835, {17, 19, 23, 255}},
        {4836, {251, 13, 29, 255}}, {4837, {17, 19, 23, 255}},
        {11547, {31, 37, 41, 255}}, {11548, {11, 241, 47, 255}},
        {11549, {31, 37, 41, 255}}, {65535, {1, 2, 3, 255}}
    };
    assert(rmgui_gradient_conic(&fb, all, all, centre, 0, slope, 8, RMGUI_DRAW_MODE_OVER) == 0);
    expect_color(pixel(&fb, 11, 9), slope[2].color);
    expect_color(pixel(&fb, 10, 10), slope[5].color);
    rmgui_fb_free(&fb);
}

static void conic_clipping(void)
{
    rmgui_fb_t full = {0}, cut = {0};
    const rmgui_rect_t clip = {3, 2, 11, 9};
    const rmgui_gradient_stop_t stops[] = {
        {0, {253, 7, 31, 91}}, {20000, {7, 251, 37, 0}},
        {20000, {19, 43, 241, 197}}, {65535, {83, 97, 11, 151}}
    };
    const rmgui_draw_point_t centers[] = {{9 * Q16 + 37, 8 * Q16 - 71},
                                         {INT_MIN, INT_MAX}, {INT_MAX, INT_MIN}};
    assert(rmgui_fb_alloc(&full, 19, 17) == 0);
    assert(rmgui_fb_alloc(&cut, 19, 17) == 0);
    for (int mode = RMGUI_DRAW_MODE_OVER; mode <= RMGUI_DRAW_MODE_ADD; ++mode)
        for (size_t k = 0; k < sizeof centers / sizeof centers[0]; ++k) {
            ground(&full); ground(&cut);
            assert(rmgui_gradient_conic(&full, all, all, centers[k], -13579,
                stops, 4, (rmgui_draw_mode_t)mode) == 0);
            assert(rmgui_gradient_conic(&cut, clip, all, centers[k], -13579,
                stops, 4, (rmgui_draw_mode_t)mode) == 0);
            for (int y = 0; y < 17; ++y)
                for (int x = 0; x < 19; ++x)
                    if (x >= 3 && x < 14 && y >= 2 && y < 11)
                        assert(memcmp(pixel(&full, x, y), pixel(&cut, x, y), 4) == 0);
                    else
                        for (int c = 0; c < 4; ++c)
                            assert(pixel(&cut, x, y)[c] == (uint8_t)(x * 29 + y * 71 + c * 43));
        }
    rmgui_fb_free(&full); rmgui_fb_free(&cut);
}

static void many_stops(void)
{
    rmgui_gradient_stop_t stops[257];
    for (int i = 0; i < 257; ++i)
        stops[i] = (rmgui_gradient_stop_t){(uint16_t)(i == 256 ? 65535 : i * 256),
            {(uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i * 7), 255}};
    rmgui_fb_t fb = {0};
    assert(rmgui_fb_alloc(&fb, 19, 17) == 0);
    for (int i = 0; i < 257; ++i)
        expect_color((const uint8_t *)&stops[i].color,
            rmgui_gradient_color(stops, 257, stops[i].pos));
    const rmgui_draw_point_t from = {Q16 / 2, Q16 / 2}, to = {18 * Q16 + Q16 / 2, Q16 / 2};
    assert(rmgui_gradient_linear(&fb, all, all, from, to, stops, 257, RMGUI_DRAW_MODE_OVER) == 0);
    for (int x = 0; x < 19; ++x)
        expect_color(pixel(&fb, x, 0), rmgui_gradient_color(stops, 257,
            (uint16_t)(((uint32_t)x * 65535 + 9) / 18)));
    assert(rmgui_gradient_radial(&fb, all, all, from, 18 * Q16, 16 * Q16,
        stops, 257, RMGUI_DRAW_MODE_OVER) == 0);
    expect_color(pixel(&fb, 0, 0), stops[0].color);
    expect_color(pixel(&fb, 18, 0), stops[256].color);
    assert(rmgui_gradient_conic(&fb, all, all, from, 0, stops, 257, RMGUI_DRAW_MODE_OVER) == 0);
    expect_color(pixel(&fb, 0, 1), rmgui_gradient_color(stops, 257, 16384));
    rmgui_fb_free(&fb);
}

/* An axis oracle retains the rational coordinate until the Q16 fraction. */
static void axis(int position, int start, int extent, int source, int count,
                 int tiled, int64_t origin, int scale, int neighbors[2], uint32_t weights[2])
{
    int64_t denominator = extent > 1 ? extent - 1 : 1;
    int64_t offset = extent > 1 ? (int64_t)position - start : 0;
    if (tiled) {
        denominator = ((int64_t)count * scale + 50) / 100;
        if (denominator < 1) denominator = 1;
        offset = ((int64_t)position - origin) % denominator;
        if (offset < 0) offset += denominator;
    }
    uint64_t numerator = (uint64_t)offset * (unsigned)(tiled ? count : count - 1);
    int index = (int)(numerator / (uint64_t)denominator);
    uint32_t fraction = (uint32_t)(numerator % (uint64_t)denominator * 65536 / (uint64_t)denominator);
    neighbors[0] = source + index;
    neighbors[1] = source + (index + 1 < count ? index + 1 : tiled ? 0 : index);
    weights[0] = 65536 - fraction; weights[1] = fraction;
}

static rmgui_color_t sample(const rmgui_fb_t *sheet, int x[2], int y[2],
                            uint32_t wx[2], uint32_t wy[2], rmgui_color_t tint)
{
    uint64_t sums[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i) {
        const uint8_t *p = pixel(sheet, x[i % 2], y[i / 2]);
        uint64_t w = (uint64_t)wx[i % 2] * wy[i / 2];
        sums[3] += w * p[3];
        for (int c = 0; c < 3; ++c) sums[c] += w * p[3] * p[c];
    }
    if (sums[3] == 0) return (rmgui_color_t){0, 0, 0, 0};
    uint8_t channels[4], t[4] = {tint.r, tint.g, tint.b, tint.a};
    for (int c = 0; c < 4; ++c) {
        uint64_t divisor = c == 3 ? UINT64_C(4294967296) : sums[3];
        unsigned value = (unsigned)((sums[c] + divisor / 2) / divisor);
        channels[c] = (uint8_t)((value * t[c] + 127) / 255);
    }
    return (rmgui_color_t){channels[0], channels[1], channels[2], channels[3]};
}

static int inside(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
        (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}

static void borders(int extent, int near, int far, int scale, int widths[3])
{
    int64_t a = ((int64_t)near * scale + 50) / 100;
    int64_t b = ((int64_t)far * scale + 50) / 100;
    if (a + b > extent) { a = extent * a / (a + b); b = extent - a; }
    widths[0] = (int)a; widths[1] = extent - (int)a - (int)b; widths[2] = (int)b;
}

static void compare_fill(rmgui_fb_t *actual, rmgui_fb_t *expected,
    const rmgui_fb_t *sheet, rmgui_rect_t src, rmgui_rect_t dst, rmgui_rect_t clip,
    const rmgui_nine_patch_t *patch, int scale, int ox, int oy, rmgui_color_t tint)
{
    ground(actual); ground(expected);
    int result = patch ? rmgui_draw_nine_patch_filtered(actual, clip, dst, sheet, src, patch, scale, tint) :
        rmgui_draw_tile_filtered(actual, clip, dst, sheet, src, ox, oy, scale, tint);
    assert(result == 0);
    for (int y = 0; y < expected->height; ++y)
        for (int x = 0; x < expected->width; ++x) {
            if (!inside(dst, x, y) || !inside(clip, x, y)) continue;
            int starts[2] = {dst.x, dst.y}, extents[2] = {dst.w, dst.h};
            int sources[2] = {src.x, src.y}, counts[2] = {src.w, src.h}, tiled[2] = {1, 1};
            int64_t origins[2] = {ox, oy};
            if (patch) {
                int dw[3], dh[3], row = 0, col = 0;
                borders(dst.w, patch->insets.left, patch->insets.right, scale, dw);
                borders(dst.h, patch->insets.top, patch->insets.bottom, scale, dh);
                int sw[3] = {patch->insets.left, src.w - patch->insets.left - patch->insets.right, patch->insets.right};
                int sh[3] = {patch->insets.top, src.h - patch->insets.top - patch->insets.bottom, patch->insets.bottom};
                while (col < 2 && x >= starts[0] + dw[col]) { starts[0] += dw[col]; sources[0] += sw[col++]; }
                while (row < 2 && y >= starts[1] + dh[row]) { starts[1] += dh[row]; sources[1] += sh[row++]; }
                if (col == 1 && row == 1 && patch->skip_center) continue;
                counts[0] = sw[col]; counts[1] = sh[row];
                if (counts[0] == 0 || counts[1] == 0) continue;
                extents[0] = dw[col]; extents[1] = dh[row];
                int repeat = col == 1 && row == 1 ? patch->tile_center : patch->tile_edges;
                tiled[0] = col == 1 && repeat; tiled[1] = row == 1 && repeat;
                origins[0] = starts[0]; origins[1] = starts[1];
            }
            int nx[2], ny[2]; uint32_t wx[2], wy[2];
            axis(x, starts[0], extents[0], sources[0], counts[0], tiled[0], origins[0], scale, nx, wx);
            axis(y, starts[1], extents[1], sources[1], counts[1], tiled[1], origins[1], scale, ny, wy);
            over(pixel(expected, x, y), sample(sheet, nx, ny, wx, wy, tint));
        }
    assert(memcmp(actual->pixels, expected->pixels, (size_t)actual->width * (size_t)actual->height * 4) == 0);
}

static void filtered_scenes(void)
{
    uint8_t bytes[7 * 6 * 4];
    rmgui_fb_t sheet = {7, 6, bytes}, actual = {0}, expected = {0};
    for (size_t i = 0; i < sizeof bytes; ++i) bytes[i] = (uint8_t)(i * 73 + i / 7);
    for (int y = 0; y < 6; ++y) for (int x = 0; x < 7; ++x)
        if ((x + y) % 3 == 0) pixel(&sheet, x, y)[3] = 0;
    assert(rmgui_fb_alloc(&actual, 19, 17) == 0);
    assert(rmgui_fb_alloc(&expected, 19, 17) == 0);
    static const int scales[] = {1, 50, 100, 125, 150, 200, 400};
    static const rmgui_nine_patch_t patches[] = {
        {{1, 1, 1, 1}, 0, 0, 0}, {{1, 1, 1, 1}, 1, 1, 0},
        {{1, 1, 1, 1}, 1, 0, 1}, {{0, 0, 0, 0}, 0, 0, 0},
        {{2, 0, 3, 0}, 1, 1, 0}
    };
    for (size_t k = 0; k < sizeof scales / sizeof scales[0]; ++k) {
        compare_fill(&actual, &expected, &sheet, (rmgui_rect_t){1, 1, 5, 4},
            (rmgui_rect_t){-3, -2, 27, 23}, (rmgui_rect_t){2, 1, 15, 13}, NULL,
            scales[k], k % 2 ? INT_MIN : -7, k % 2 ? INT_MAX : -11,
            (rmgui_color_t){117, 203, 71, 191});
        for (size_t p = 0; p < sizeof patches / sizeof patches[0]; ++p) {
            compare_fill(&actual, &expected, &sheet, (rmgui_rect_t){1, 1, 5, 4},
                (rmgui_rect_t){-2, -1, 23, 19}, (rmgui_rect_t){1, 2, 15, 12},
                &patches[p], scales[k], 0, 0, white);
            compare_fill(&actual, &expected, &sheet, (rmgui_rect_t){1, 1, 5, 4},
                (rmgui_rect_t){4, 5, 2, 1}, all, &patches[p], scales[k], 0, 0, white);
        }
    }
    rmgui_fb_free(&actual); rmgui_fb_free(&expected);
}

static void transparent_bleed(void)
{
    uint8_t bytes[] = {255, 0, 0, 0, 0, 255, 0, 255};
    rmgui_fb_t sheet = {2, 1, bytes}, fb = {0};
    const rmgui_nine_patch_t patch = {{0, 0, 0, 0}, 0, 0, 0};
    const rmgui_rect_t rect = {0, 0, 3, 1};
    assert(rmgui_fb_alloc(&fb, 3, 1) == 0);
    assert(rmgui_draw_nine_patch_filtered(&fb, rect, rect, &sheet, (rmgui_rect_t){0, 0, 2, 1},
        &patch, 100, white) == 0);
    expect_color(pixel(&fb, 1, 0), (rmgui_color_t){0, 128, 0, 128});
    rmgui_fb_clear(&fb, (rmgui_color_t){0, 0, 0, 0});
    assert(rmgui_draw_tile_filtered(&fb, rect, rect, &sheet, (rmgui_rect_t){0, 0, 2, 1},
        -2, 0, 200, white) == 0);
    expect_color(pixel(&fb, 1, 0), (rmgui_color_t){0, 128, 0, 128});
    rmgui_fb_free(&fb);
}

static void refusals(void)
{
    rmgui_fb_t fb = {0}, empty = {0};
    uint8_t bytes[] = {19, 31, 47, 255};
    rmgui_fb_t sheet = {1, 1, bytes};
    const rmgui_rect_t src = {0, 0, 1, 1};
    const rmgui_nine_patch_t patch = {{0, 0, 0, 0}, 0, 0, 0};
    assert(rmgui_fb_alloc(&fb, 19, 17) == 0);
    ground(&fb);
    uint8_t saved[19 * 17 * 4]; memcpy(saved, fb.pixels, sizeof saved);
    assert(rmgui_gradient_conic(NULL, all, all, (rmgui_draw_point_t){0, 0}, 0, angular, 9, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_conic(&fb, all, all, (rmgui_draw_point_t){0, 0}, 0, angular, 0, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_gradient_conic(&fb, all, all, (rmgui_draw_point_t){0, 0}, 0, angular, 9, (rmgui_draw_mode_t)99) == -1);
    assert(rmgui_draw_tile_filtered(NULL, all, all, &sheet, src, 0, 0, 100, white) == -1);
    assert(rmgui_draw_tile_filtered(&fb, all, all, &sheet, src, 0, 0, 0, white) == -1);
    assert(rmgui_draw_tile_filtered(&fb, all, all, &fb, src, 0, 0, 100, white) == -1);
    assert(rmgui_draw_nine_patch_filtered(&fb, all, all, &sheet, src, NULL, 100, white) == -1);
    assert(rmgui_draw_nine_patch_filtered(&fb, all, all, &sheet, src, &patch, 401, white) == -1);
    assert(rmgui_draw_nine_patch_filtered(&fb, all, all, &sheet, (rmgui_rect_t){-1, 0, 1, 1}, &patch, 100, white) == -1);
    assert(memcmp(saved, fb.pixels, sizeof saved) == 0);
    assert(rmgui_draw_tile_filtered(&empty, all, all, &sheet, src, 0, 0, 100, white) == 0);
    assert(rmgui_draw_nine_patch_filtered(&empty, all, all, &sheet, src, &patch, 100, white) == 0);
    assert(rmgui_gradient_conic(&empty, all, all, (rmgui_draw_point_t){0, 0}, 0, angular, 9, RMGUI_DRAW_MODE_OVER) == 0);
    rmgui_fb_free(&fb);
}

static void digest(void)
{
    rmgui_fb_t fb = {0};
    uint8_t bytes[] = {255, 0, 19, 0, 31, 241, 73, 197, 91, 43, 229, 255, 17, 83, 127, 61};
    rmgui_fb_t sheet = {2, 2, bytes};
    const rmgui_nine_patch_t patch = {{0, 0, 0, 0}, 0, 0, 0};
    assert(rmgui_fb_alloc(&fb, 19, 17) == 0);
    ground(&fb);
    assert(rmgui_gradient_conic(&fb, all, all, (rmgui_draw_point_t){7 * Q16 + 17, 9 * Q16 - 113},
        -13917, angular, 9, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_nine_patch_filtered(&fb, all, (rmgui_rect_t){2, 1, 13, 11}, &sheet,
        (rmgui_rect_t){0, 0, 2, 2}, &patch, 125, (rmgui_color_t){197, 113, 239, 151}) == 0);
    assert(rmgui_draw_tile_filtered(&fb, all, (rmgui_rect_t){-2, 7, 23, 10}, &sheet,
        (rmgui_rect_t){0, 0, 2, 2}, INT_MIN, INT_MAX, 150, white) == 0);
    uint32_t hash = UINT32_C(2166136261);
    for (size_t i = 0; i < 19 * 17 * 4; ++i) hash = (hash ^ fb.pixels[i]) * UINT32_C(16777619);
    printf("digest=%08x\n", (unsigned)hash);
    rmgui_fb_free(&fb);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) { digest(); return 0; }
    conic_rays(); conic_clipping(); many_stops(); filtered_scenes(); transparent_bleed(); refusals();
    puts("render_fills: ok");
    return 0;
}
