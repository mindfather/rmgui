#include "rmgui/rmgui.h"
#include "rmgui/target_layer.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 144
#define H 112
static unsigned char actual[W * H * 4], expected[W * H * 4], tiled[W * H * 4];
static unsigned char source_bytes[64 * 48 * 4];
static rmgui_fb_t dst = {W, H, actual}, oracle = {W, H, expected};
static const rmgui_rect_t full = {0, 0, W, H};
static uint32_t rng = 0x634e1a07u, hash = 2166136261u;

static unsigned next(void)
{
    rng = rng * 1664525u + 1013904223u;
    return rng;
}

static void digest(void)
{
    for (size_t i = 0; i < sizeof actual; ++i)
        hash = (hash ^ actual[i]) * 16777619u;
}

static void cast(rmgui_layer_t *layer, rmgui_rect_t rect,
                 const rmgui_layer_transform_t *transform,
                 const rmgui_layer_shadow_t *shadow)
{
    rmgui_fb_t source = {rect.w, rect.h, source_bytes};
    CHECK(rmgui_layer_composite(layer, &dst, &source, rect, full, transform, shadow) == 0);
}

/* A single radius substituted for four, or different fill sampling, changes
 * at least one byte of these independently rasterized asymmetric faces. */
static void silhouettes(rmgui_layer_t *layer)
{
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    for (unsigned i = 0; i < 240; ++i) {
        rmgui_rect_t rect = {20, 19, 3 + (int)(next() % 61), 3 + (int)(next() % 45)};
        rmgui_corner_radii_t radii = {(int)(next() % 100), (int)(next() % 100),
                                      (int)(next() % 100), (int)(next() % 100)};
        if (i % 4 == 0) radii.top_left = INT_MAX;
        rmgui_layer_shadow_t shadow = {0, 0, radii, 0, {255, 255, 255, 255}, RMGUI_DRAW_MODE_OVER};
        memset(actual, 0, sizeof actual);
        memset(expected, 0, sizeof expected);
        CHECK(rmgui_draw_fill_rounded_corners(&oracle, full, rect, radii,
            shadow.color, shadow.mode) == 0);
        cast(layer, rect, &transform, &shadow);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        rmgui_layer_target_t out;
        memset(actual, 0, sizeof actual);
        CHECK(rmgui_layer_begin(layer, &dst, rect, full, &transform, &shadow, &out) == 0);
        rmgui_layer_end(layer);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        digest();
    }
    for (int radius = 0; radius <= 40; ++radius) {
        rmgui_rect_t rect = {25, 21, 53, 37};
        rmgui_layer_shadow_t shadow = {0, 0, {radius, radius, radius, radius}, 0,
            {255, 255, 255, 255}, RMGUI_DRAW_MODE_OVER};
        memset(actual, 0, sizeof actual);
        memset(expected, 0, sizeof expected);
        rmgui_draw_fill_rounded(&oracle, rect, radius, shadow.color);
        cast(layer, rect, &transform, &shadow);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        digest();
    }
    rmgui_rect_t rect = {25, 21, 53, 37};
    rmgui_layer_shadow_t shadow = {0, 0, {1, 4, 9, 13}, 0,
        {255, 255, 255, 255}, RMGUI_DRAW_MODE_OVER};
    for (int corner = 0; corner < 5; ++corner) {
        if (corner == 1) shadow.radii.top_left += 5;
        if (corner == 2) shadow.radii.top_right += 5;
        if (corner == 3) shadow.radii.bottom_right += 5;
        if (corner == 4) shadow.radii.bottom_left += 5;
        memset(actual, 0, sizeof actual);
        memset(expected, 0, sizeof expected);
        CHECK(rmgui_draw_fill_rounded_corners(&oracle, full, rect, shadow.radii,
            shadow.color, shadow.mode) == 0);
        cast(layer, rect, &transform, &shadow);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        digest();
    }
}

/* Whole and tiled masks must agree, and bounds must include every written
 * pixel after rotation, fractional translation, opacity, and unequal scale. */
static void transformed(rmgui_layer_t *layer, rmgui_layer_t *small)
{
    rmgui_rect_t rect = {39, 29, 57, 39};
    for (unsigned i = 0; i < 48; ++i) {
        rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
        t.filter = (rmgui_layer_filter_t)(i % 2);
        t.scale_x_q16 = 48000 + (int32_t)(next() % 48000);
        t.scale_y_q16 = 42000 + (int32_t)(next() % 48000);
        t.rotation_turns_q16 = (int32_t)(next() % 16000) - 8000;
        t.offset_x_q16 = 17311;
        t.offset_y_q16 = -29473;
        t.opacity = 183;
        rmgui_layer_shadow_t shadow = {3, -2,
            {(int)(next() % 40), 0, 17, (int)(next() % 13)}, (int)(i % 9),
            {151, 213, 77, 229}, (rmgui_draw_mode_t)(i % 2)};
        memset(actual, 0, sizeof actual);
        cast(layer, rect, &t, &shadow);
        memcpy(tiled, actual, sizeof actual);
        memset(actual, 0, sizeof actual);
        cast(small, rect, &t, &shadow);
        CHECK(memcmp(actual, tiled, sizeof actual) == 0);
        rmgui_rect_t bounds = rmgui_layer_bounds(rect, &t, &shadow, 8);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (actual[((size_t)y * W + (size_t)x) * 4 + 3])
                    CHECK(x >= bounds.x && y >= bounds.y &&
                          x < bounds.x + bounds.w && y < bounds.y + bounds.h);
        digest();
    }
}

struct recording {
    rmgui_draw_command_t commands[4];
    rmgui_draw_resource_t resources[2];
    union { max_align_t alignment; unsigned char bytes[512]; } payload;
    rmgui_draw_stream_t stream;
};

static rmgui_target_t record(struct recording *r, int w, int h)
{
    memset(r, 0, sizeof *r);
    r->stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 4,
        .resources = r->resources, .resource_capacity = 2,
        .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
    return rmgui_target_record(&r->stream, w, h);
}

static void record_parity(rmgui_layer_t *layer)
{
    const rmgui_rect_t rect = {37, 26, 57, 39};
    static unsigned char scratch[64 * 64 * 4];
    for (int mode = 0; mode < 2; ++mode) for (int filter = 0; filter < 2; ++filter) {
        struct recording parent_storage, child_storage;
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, rect.w, rect.h);
        rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
        t.filter = (rmgui_layer_filter_t)filter;
        t.rotation_turns_q16 = -2173;
        t.scale_x_q16 = t.scale_y_q16 = 71319;
        rmgui_layer_shadow_t shadow = {3, 4, {1, 18, 0, 7}, 5,
            {151, 213, 77, 229}, (rmgui_draw_mode_t)mode};
        memset(actual, 0, sizeof actual);
        cast(layer, rect, &t, &shadow);
        memcpy(expected, actual, sizeof actual);
        memset(actual, 0, sizeof actual);
        CHECK(rmgui_layer_composite_to(&parent, &child, rect, full, &t, &shadow) == 0);
        CHECK(rmgui_target_submit(&parent_storage.stream, &dst, scratch, sizeof scratch) == RMGUI_TARGET_OK);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        digest();
    }
}

static void invalid(rmgui_layer_t *layer)
{
    rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
    const rmgui_rect_t rect = {20, 20, 57, 39};
    rmgui_fb_t source = {rect.w, rect.h, source_bytes};
    for (int corner = 0; corner < 4; ++corner) {
        rmgui_layer_shadow_t s = {0, 0, {1, 2, 3, 4}, 0,
            {255, 255, 255, 255}, RMGUI_DRAW_MODE_OVER};
        if (corner == 0) s.radii.top_left = -1;
        if (corner == 1) s.radii.top_right = -1;
        if (corner == 2) s.radii.bottom_right = -1;
        if (corner == 3) s.radii.bottom_left = INT_MIN;
        rmgui_layer_t before = *layer;
        rmgui_layer_target_t out = {0}, saved = out;
        memset(actual, 0x37, sizeof actual);
        memcpy(expected, actual, sizeof actual);
        CHECK(rmgui_layer_begin(layer, &dst, rect, full, &t, &s, &out) == -1);
        CHECK(memcmp(&before, layer, sizeof before) == 0);
        CHECK(memcmp(&out, &saved, sizeof out) == 0);
        CHECK(rmgui_layer_composite(layer, &dst, &source, rect, full, &t, &s) == -1);
        CHECK(memcmp(actual, expected, sizeof actual) == 0);
        rmgui_rect_t bounds = rmgui_layer_bounds(rect, &t, &s, 8);
        CHECK(bounds.w == 0 && bounds.h == 0);
        struct recording parent_storage, child_storage;
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, rect.w, rect.h);
        CHECK(rmgui_layer_composite_to(&parent, &child, rect, full, &t, &s) == -1);
        CHECK(parent_storage.stream.command_count == 0 && child_storage.stream.phase == 0);
    }
}

int main(int argc, char **argv)
{
    rmgui_layer_t layer = {0}, small = {0};
    CHECK(rmgui_layer_alloc(&layer, 64, 48, 8) == 0);
    CHECK(rmgui_layer_alloc(&small, 2, 2, 0) == 0);
    small.max_blur_px = 8;
    silhouettes(&layer);
    transformed(&layer, &small);
    record_parity(&layer);
    invalid(&layer);
    rmgui_layer_free(&small);
    rmgui_layer_free(&layer);
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        printf("digest=%08x\n", hash);
    else
        puts("layer_corners: asymmetric silhouettes, bounds, tiles, uniform legacy, record parity and refusals PASS");
    return 0;
}
