#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t visits;
#define RMGUI_CONTOUR_VISIT() (++visits)
#include "../rmgui/core/draw/draw.c"

enum { WIDTH = 32, ROWS = 2048, EDGES = ROWS * 4 };
static uint8_t pixels[WIDTH * ROWS * 4];
static rmgui_draw_vertex_t vertices[EDGES];
static rmgui_draw_crossing_t scratch[EDGES];

static uint64_t scene(int rows)
{
    for (int y = 0; y < rows; ++y) {
        int32_t top = y * 65536 + 256;
        int32_t bottom = top + 65024;
        vertices[4 * y] = (rmgui_draw_vertex_t){{65536 + 256, top}, 1};
        vertices[4 * y + 1] = (rmgui_draw_vertex_t){{30 * 65536 + 256, top}, 0};
        vertices[4 * y + 2] = (rmgui_draw_vertex_t){{30 * 65536 + 256, bottom}, 0};
        vertices[4 * y + 3] = (rmgui_draw_vertex_t){{65536 + 256, bottom}, 0};
    }
    rmgui_fb_t fb = {WIDTH, rows, pixels};
    visits = 0;
    if (rmgui_draw_aa_contours(&fb, (rmgui_rect_t){0, 0, WIDTH, rows},
        vertices, (size_t)rows * 4, RMGUI_DRAW_FILL_NONZERO,
        (rmgui_color_t){213, 71, 149, 177}, RMGUI_DRAW_MODE_OVER,
        scratch, EDGES) != 0)
        return UINT64_MAX;
    return visits;
}

static int coherent_crossings(void)
{
    enum { COUNT = 1024, HEIGHT = 32 };
    for (int i = 0; i < COUNT; ++i) {
        int x = 65536 + (i * 7919 % (28 * 16)) * 4096 + 256;
        vertices[4 * i] = (rmgui_draw_vertex_t){{x, 256}, 1};
        vertices[4 * i + 1] = (rmgui_draw_vertex_t){{x + 65536, 256}, 0};
        vertices[4 * i + 2] = (rmgui_draw_vertex_t){{x + 65536, HEIGHT * 65536 - 256}, 0};
        vertices[4 * i + 3] = (rmgui_draw_vertex_t){{x, HEIGHT * 65536 - 256}, 0};
    }
    rmgui_fb_t fb = {WIDTH, HEIGHT, pixels};
    visits = 0;
    int status = rmgui_draw_aa_contours(&fb, (rmgui_rect_t){0, 0, WIDTH, HEIGHT},
        vertices, COUNT * 4, RMGUI_DRAW_FILL_NONZERO,
        (rmgui_color_t){213, 71, 149, 177}, RMGUI_DRAW_MODE_OVER, scratch, EDGES);
    /* Stable crossings require one evaluation per sample and bounded
     * scheduling/insertion work, not a fresh heap sort per sample row. */
    uint64_t budget = UINT64_C(4) * COUNT * (HEIGHT * 18 + 64);
    if (status || visits > budget) {
        fprintf(stderr, "coherent crossings: visits=%llu budget=%llu\n",
            (unsigned long long)visits, (unsigned long long)budget);
        return 0;
    }
    return 1;
}

static int reference_samples(void)
{
    enum { SIDE = 8, COUNT = 24 };
    uint8_t actual[SIDE * SIDE * 4], expected[SIDE * SIDE * 4];
    uint32_t random = 17;
    const rmgui_color_t color = {213, 71, 149, 177};
    for (int trial = 0; trial < 12; ++trial) {
        for (int i = 0; i < COUNT; ++i) {
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            int32_t x = ((int32_t)(random % 161) - 16) * 4096 + 256;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            int32_t y = ((int32_t)(random % 161) - 16) * 4096 + 256;
            vertices[i] = (rmgui_draw_vertex_t){{x, y}, i % 6 == 0};
        }
        memset(actual, 53, sizeof actual);
        memset(expected, 53, sizeof expected);
        rmgui_fb_t a = {SIDE, SIDE, actual}, b = {SIDE, SIDE, expected};
        rmgui_draw_fill_rule_t rule = (rmgui_draw_fill_rule_t)(trial % 2);
        if (rmgui_draw_aa_contours(&a, (rmgui_rect_t){0, 0, SIDE, SIDE},
            vertices, COUNT, rule, color, RMGUI_DRAW_MODE_OVER, scratch, EDGES))
            return 0;
        for (int y = 0; y < SIDE; ++y) for (int x = 0; x < SIDE; ++x) {
            unsigned coverage = 0;
            for (int sy = 0; sy < 16; ++sy) for (int sx = 0; sx < 16; ++sx) {
                int64_t px = x * 256 + sx * 16 + 8, py = y * 256 + sy * 16 + 8;
                int total = 0;
                for (int first = 0; first < COUNT; first += 6) {
                    int winding = 0, boundary = 0;
                    for (int i = first; i < first + 6; ++i) {
                        int j = i + 1 < first + 6 ? i + 1 : first;
                        int64_t ax = cover_q8(vertices[i].point.x_q16);
                        int64_t ay = cover_q8(vertices[i].point.y_q16);
                        int64_t bx = cover_q8(vertices[j].point.x_q16);
                        int64_t by = cover_q8(vertices[j].point.y_q16);
                        int64_t cross = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
                        boundary |= cross == 0 && px >= (ax < bx ? ax : bx) &&
                            px <= (ax > bx ? ax : bx) && py >= (ay < by ? ay : by) &&
                            py <= (ay > by ? ay : by);
                        winding += ay <= py && by > py && cross > 0;
                        winding -= by <= py && ay > py && cross < 0;
                    }
                    if (!boundary) total += winding;
                }
                coverage += (unsigned)(rule == RMGUI_DRAW_FILL_NONZERO ? total != 0 : total % 2 != 0);
            }
            rmgui_color_t sample = color;
            sample.a = (uint8_t)((color.a * coverage + 128) / 256);
            rmgui_draw_pixel(&b, x, y, sample);
        }
        if (memcmp(actual, expected, sizeof actual)) {
            fprintf(stderr, "contour sample oracle: trial=%d\n", trial);
            return 0;
        }
    }
    return 1;
}

static int aligned_boundaries(void)
{
    uint32_t random = 17, hash = UINT32_C(2166136261);
    rmgui_fb_t fb = {8, 8, pixels};
    for (int trial = 0; trial < 128; ++trial) {
        for (int i = 0; i < 24; ++i) {
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            int32_t x = ((int32_t)(random % 161) - 16) * 4096 + 2048;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            int32_t y = ((int32_t)(random % 161) - 16) * 4096 + 2048;
            vertices[i] = (rmgui_draw_vertex_t){{x, y}, i % 6 == 0};
        }
        memset(pixels, 53, 8 * 8 * 4);
        if (rmgui_draw_aa_contours(&fb, (rmgui_rect_t){0, 0, 8, 8}, vertices, 24,
            (rmgui_draw_fill_rule_t)(trial % 2), (rmgui_color_t){213, 71, 149, 177},
            (rmgui_draw_mode_t)(trial / 2 % 2), scratch, EDGES))
            return 0;
        for (size_t i = 0; i < 8 * 8 * 4; ++i)
            hash = (hash ^ pixels[i]) * UINT32_C(16777619);
    }
    if (hash != UINT32_C(0x2cd01b30)) {
        fprintf(stderr, "aligned contour boundaries: digest=%08x\n", hash);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    uint64_t small = scene(ROWS / 2), large = scene(ROWS);
    /* Each edge meets one pixel row: 16 sample visits, one expiry visit,
     * and fewer than 2*log2(EDGES) heap levels. The 64-per-edge budget
     * includes scheduling; rescanning all edges per sample exceeds it. */
    if (small == 0 || large > UINT64_C(64) * EDGES || large > small * 9 / 4) {
        fprintf(stderr, "path cost: visits=%llu/%llu budget=%u growth<=9/4\n",
            (unsigned long long)small, (unsigned long long)large, 64u * EDGES);
        return 1;
    }
    if (!coherent_crossings() || !reference_samples() || !aligned_boundaries())
        return 1;
    if (argc > 1 && strcmp(argv[1], "--digest") == 0) {
        uint32_t hash = UINT32_C(2166136261);
        for (size_t i = 0; i < sizeof pixels; ++i)
            hash = (hash ^ pixels[i]) * UINT32_C(16777619);
        printf("digest=%08x\n", hash);
    } else {
        printf("path cost: visits=%llu/%llu budget=%u growth<=9/4 PASS\n",
            (unsigned long long)small, (unsigned long long)large, 64u * EDGES);
    }
    return 0;
}
