/* Coverage behavior: each fixture separates its stated wrong implementation. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static void test_storage_and_sampling(void)
{
    rmgui_mask_t mask = {0, 0, NULL}, before;
    rmgui_rect_t rect = {-4, 6, 6, 4};
    const uint8_t bytes[] = {0, 127, 128, 255, 11, 99};
    size_t i;
    /* An allocator that partially changes an output on refusal loses state. */
    before = mask;
    assert(rmgui_mask_alloc(NULL, 1, 1) == -1);
    assert(rmgui_mask_alloc(&mask, 0, 2) == -1);
    assert(rmgui_mask_alloc(&mask, 2, -1) == -1);
    assert(memcmp(&mask, &before, sizeof mask) == 0);
    assert(rmgui_mask_sample(NULL, rect, -4, 6) == 0);
    assert(rmgui_mask_sample(&mask, rect, -4, 6) == 0);
    assert(!rmgui_mask_hit(&mask, rect, -4, 6));
    assert(rmgui_mask_alloc(&mask, 3, 2) == 0);
    for (i = 0; i < sizeof bytes; ++i) assert(mask.coverage[i] == 0);
    memcpy(mask.coverage, bytes, sizeof bytes);
    /* Corner-anchored or rounded resampling disagrees with floor(i*S/D). */
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 6; ++x)
            assert(rmgui_mask_sample(&mask, rect, x - 4, y + 6) == bytes[(y / 2) * 3 + x / 2]);
    assert(!rmgui_mask_hit(&mask, rect, -2, 6)); /* 127 is outside. */
    assert(rmgui_mask_hit(&mask, rect, 0, 6));   /* 128 is inside. */
    assert(rmgui_mask_sample(&mask, rect, -5, 6) == 0);
    assert(rmgui_mask_sample(&mask, rect, -4, 5) == 0);
    assert(rmgui_mask_sample(&mask, rect, 2, 6) == 0);
    assert(rmgui_mask_sample(&mask, rect, -4, 10) == 0);
    assert(rmgui_mask_sample(&mask, (rmgui_rect_t){0, 0, 0, 3}, 0, 0) == 0);
    assert(rmgui_mask_sample(&mask, (rmgui_rect_t){0, 0, 3, -1}, 0, 0) == 0);
    /* Int-only subtraction and products overflow on these legitimate rects. */
    assert(rmgui_mask_sample(&mask, (rmgui_rect_t){INT_MIN, INT_MIN, INT_MAX, INT_MAX},
                             -2, -2) == 99);
    assert(rmgui_mask_sample(&mask, (rmgui_rect_t){INT_MAX, 0, 2, 2}, INT_MAX, 1) == 255);
    rmgui_mask_free(NULL);
    rmgui_mask_free(&mask);
    assert(mask.width == 0 && mask.height == 0 && mask.coverage == NULL);
    rmgui_mask_free(&mask);
}

static void symmetric(const rmgui_mask_t *mask)
{
    /* Off-by-one centres create different bytes on opposite edges. */
    for (int y = 0; y < mask->height; ++y)
        for (int x = 0; x < mask->width; ++x) {
            uint8_t value = mask->coverage[y * mask->width + x];
            assert(value == mask->coverage[y * mask->width + mask->width - 1 - x]);
            assert(value == mask->coverage[(mask->height - 1 - y) * mask->width + x]);
        }
}

static void test_generators(void)
{
    rmgui_mask_t mask = {0, 0, NULL}, empty = {0, 0, NULL};
    rmgui_fb_t fb = {0, 0, NULL};
    uint8_t saved[140];
    uint8_t *storage;
    const rmgui_draw_point_t triangle[] = {{0, 0}, {10 * 65536, 0}, {0, 10 * 65536}};
    rmgui_draw_point_t reversed[3] = {triangle[2], triangle[1], triangle[0]};
    assert(rmgui_mask_alloc(&mask, 10, 14) == 0);
    storage = mask.coverage;
    /* Rect-only and binary edge fills cannot reproduce the partial corner. */
    assert(rmgui_mask_rounded_rect(&mask, 4) == 0);
    assert(mask.coverage[0] == 0 && mask.coverage[4] == 255);
    assert(mask.coverage[1 * 10 + 1] > 0 && mask.coverage[1 * 10 + 1] < 255);
    symmetric(&mask);
    assert(rmgui_mask_rounded_rect(&mask, INT_MAX) == 0);
    memcpy(saved, mask.coverage, sizeof saved);
    assert(rmgui_mask_rounded_rect(&mask, 5) == 0);
    assert(memcmp(saved, mask.coverage, sizeof saved) == 0);
    assert(rmgui_mask_rounded_rect(&mask, -1) == 0);
    for (size_t i = 0; i < sizeof saved; ++i) assert(mask.coverage[i] == 255);
    /* A disc using only the shorter extent misses the ellipse's long axis. */
    assert(rmgui_mask_ellipse(&mask) == 0);
    assert(mask.coverage[0] == 0 && mask.coverage[7 * 10 + 5] == 255);
    assert(mask.coverage[4] > 128 && mask.coverage[7 * 10] > 128);
    symmetric(&mask);
    /* A bounding-rect fill hits the lower-right corner; winding-dependent
     * rasterization changes the reversed triangle. */
    assert(rmgui_mask_polygon(&mask, triangle, 3) == 0);
    assert(mask.coverage[1 * 10 + 1] == 255 && mask.coverage[8 * 10 + 8] == 0);
    assert(mask.coverage[4 * 10 + 5] > 0 && mask.coverage[4 * 10 + 5] < 255);
    memcpy(saved, mask.coverage, sizeof saved);
    assert(rmgui_mask_polygon(&mask, reversed, 3) == 0);
    assert(memcmp(saved, mask.coverage, sizeof saved) == 0);
    assert(rmgui_mask_polygon(&mask, triangle, 2) == 0);
    for (size_t i = 0; i < sizeof saved; ++i) assert(mask.coverage[i] == 0);
    /* Reading RGB or using corner-anchored interpolation gives wrong alpha. */
    assert(rmgui_fb_alloc(&fb, 2, 2) == 0);
    for (int i = 0; i < 4; ++i) {
        fb.pixels[i * 4] = 212;
        fb.pixels[i * 4 + 3] = (uint8_t)(i * 71);
    }
    assert(rmgui_mask_from_alpha(&mask, &fb) == 0);
    for (int y = 0; y < 14; ++y)
        for (int x = 0; x < 10; ++x)
            assert(mask.coverage[y * 10 + x] == ((y / 7) * 2 + x / 5) * 71);
    memcpy(saved, mask.coverage, sizeof saved);
    assert(rmgui_mask_polygon(&mask, NULL, 3) == -1);
    assert(rmgui_mask_polygon(&mask, triangle, -1) == -1);
    assert(rmgui_mask_from_alpha(&mask, NULL) == -1);
    assert(memcmp(saved, mask.coverage, sizeof saved) == 0);
    assert(rmgui_mask_rounded_rect(NULL, 1) == -1);
    assert(rmgui_mask_rounded_rect(&empty, 1) == -1);
    assert(rmgui_mask_ellipse(NULL) == -1 && rmgui_mask_ellipse(&empty) == -1);
    assert(rmgui_mask_polygon(&empty, triangle, 3) == -1);
    assert(rmgui_mask_from_alpha(&empty, &fb) == -1);
    assert(mask.coverage == storage);
    rmgui_fb_free(&fb);
    rmgui_mask_free(&mask);
    /* Odd and single-pixel extents detect a centre rounded to whole pixels. */
    assert(rmgui_mask_alloc(&mask, 7, 9) == 0);
    assert(rmgui_mask_ellipse(&mask) == 0);
    symmetric(&mask);
    assert(rmgui_mask_rounded_rect(&mask, 3) == 0);
    symmetric(&mask);
    rmgui_mask_free(&mask);
    assert(rmgui_mask_alloc(&mask, 1, 1) == 0);
    assert(rmgui_mask_ellipse(&mask) == 0 && mask.coverage[0] == 207);
    rmgui_mask_free(&mask);
}

/* Clamping only to half the extent instead of also to 64 changes coverage
 * in a large mask. Collinear polygon input must clear, not retain old bytes. */
static void test_radius_limit_and_degenerate_polygon(void)
{
    rmgui_mask_t large = {0, 0, NULL}, reference = {0, 0, NULL};
    const rmgui_draw_point_t line[] = {{0, 0}, {65536, 65536}, {2 * 65536, 2 * 65536}};
    assert(rmgui_mask_alloc(&large, 140, 140) == 0);
    assert(rmgui_mask_alloc(&reference, 140, 140) == 0);
    assert(rmgui_mask_rounded_rect(&large, INT_MAX) == 0);
    assert(rmgui_mask_rounded_rect(&reference, 64) == 0);
    assert(memcmp(large.coverage, reference.coverage, 140 * 140) == 0);
    assert(rmgui_mask_polygon(&large, line, 3) == 0);
    for (int i = 0; i < 140 * 140; ++i) assert(large.coverage[i] == 0);
    rmgui_mask_free(&large);
    rmgui_mask_free(&reference);
}

static void digest(void)
{
    rmgui_mask_t mask = {0, 0, NULL};
    unsigned hash = 2166136261u;
    assert(rmgui_mask_alloc(&mask, 31, 19) == 0);
    assert(rmgui_mask_ellipse(&mask) == 0);
    for (int i = 0; i < 31 * 19; ++i) hash = (hash ^ mask.coverage[i]) * 16777619u;
    assert(rmgui_mask_rounded_rect(&mask, 7) == 0);
    for (int i = 0; i < 31 * 19; ++i) hash = (hash ^ mask.coverage[i]) * 16777619u;
    rmgui_mask_free(&mask);
    printf("digest=%08x\n", hash);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        digest();
        return 0;
    }
    test_storage_and_sampling();
    test_generators();
    test_radius_limit_and_degenerate_polygon();
    puts("mask: all tests passed");
    return 0;
}
