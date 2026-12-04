#include <rmgui/draw_target.h>
#include <rmgui/draw.h>
#include <rmgui/fb.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 37
#define H 31
#define SW 9
#define SH 7
#define BYTES (W * H * 4)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    const char *name;
    rmgui_target_op_t op;
    rmgui_rect_t rect;
    int value;
    rmgui_color_t color;
} primitive_t;

#define CASE(name, op, x, y, w, h, value) \
    {name, RMGUI_CMD_##op, {x, y, w, h}, value, {193, 47, 129, 137}}

static const primitive_t primitives[] = {
    CASE("replace-offset", REPLACE, 3, 4, 27, 21, 0),
    CASE("replace-negative", REPLACE, -6, -4, 31, 27, 0),
    {"replace-alpha-zero", RMGUI_CMD_REPLACE, {2, 3, 29, 25}, 0, {211, 73, 19, 0}},
    CASE("replace-empty", REPLACE, 4, 5, -2, 11, 0),
    CASE("rect-offset", RECT, 3, 4, 27, 21, 0),
    CASE("rect-negative", RECT, -6, -4, 31, 27, 0),
    {"rect-alpha-zero", RMGUI_CMD_RECT, {2, 3, 29, 25}, 0, {211, 73, 19, 0}},
    CASE("rect-empty", RECT, 4, 5, 11, 0, 0),
    CASE("pixel-inside", PIXEL, 9, 8, 1, 1, 0),
    CASE("pixel-origin", PIXEL, 0, 0, 1, 1, 0),
    CASE("pixel-last", PIXEL, W - 1, H - 1, 1, 1, 0),
    CASE("pixel-negative", PIXEL, -1, 8, 1, 1, 0),
    CASE("pixel-outside", PIXEL, W, H, 1, 1, 0),
    CASE("hline-offset", HLINE, 3, 8, 29, 0, 0),
    CASE("hline-negative", HLINE, -7, 8, 37, 0, 0),
    CASE("hline-last", HLINE, -3, H - 1, W + 7, 0, 0),
    CASE("hline-empty", HLINE, 3, 8, -7, 0, 0),
    CASE("vline-offset", VLINE, 9, 3, 25, 0, 0),
    CASE("vline-negative", VLINE, 9, -7, 37, 0, 0),
    CASE("vline-last", VLINE, W - 1, -3, H + 7, 0, 0),
    CASE("vline-empty", VLINE, 9, 3, 0, 0, 0),
    CASE("outline-offset", OUTLINE, 3, 4, 27, 21, 0),
    CASE("outline-negative", OUTLINE, -6, -4, 31, 27, 0),
    CASE("outline-one-column", OUTLINE, 9, 3, 1, 25, 0),
    CASE("outline-one-row", OUTLINE, 3, 8, 29, 1, 0),
    CASE("outline-point", OUTLINE, 9, 8, 1, 1, 0),
    CASE("outline-empty", OUTLINE, 3, 4, 0, 21, 0),
    CASE("rounded-offset", ROUNDED, 3, 4, 27, 21, 8),
    CASE("rounded-negative", ROUNDED, -6, -4, 31, 27, 11),
    CASE("rounded-clamped", ROUNDED, 3, 4, 27, 21, INT_MAX),
    CASE("rounded-square", ROUNDED, 3, 4, 27, 21, 0),
    CASE("rounded-negative-radius", ROUNDED, 3, 4, 27, 21, -3),
    CASE("rounded-empty", ROUNDED, 3, 4, 27, -1, 8),
    CASE("line-shallow", LINE, -5, 3, 36, 25, 0),
    CASE("line-reversed", LINE, 36, 25, -5, 3, 0),
    CASE("line-steep", LINE, 5, -7, 20, 37, 0),
    CASE("line-steep-reversed", LINE, 20, 37, 5, -7, 0),
    CASE("line-falling", LINE, -5, 27, 36, 2, 0),
    CASE("line-falling-reversed", LINE, 36, 2, -5, 27, 0),
    CASE("line-half", LINE, 2, 4, 30, 18, 0),
    CASE("line-half-reversed", LINE, 30, 18, 2, 4, 0),
    CASE("line-horizontal", LINE, -7, 8, 43, 8, 0),
    CASE("line-vertical", LINE, 9, 38, 9, -7, 0),
    CASE("line-point", LINE, 9, 8, 9, 8, 0),
    CASE("vgrad-offset", VGRAD, 3, 4, 27, 25, 0),
    CASE("vgrad-negative", VGRAD, -6, -7, 31, 37, 0),
    CASE("vgrad-empty", VGRAD, 3, 4, -1, 25, 0),
    CASE("blit-offset", BLIT, 4, 5, 0, 0, 0),
    CASE("blit-negative", BLIT, -3, -2, 0, 0, 0),
    CASE("blit-edge", BLIT, W - 4, H - 3, 0, 0, 0),
    CASE("scaled-offset", BLIT_SCALED, 3, 4, 0, 0, 3),
    CASE("scaled-negative", BLIT_SCALED, -5, -4, 0, 0, 4),
    CASE("scaled-unit", BLIT_SCALED, 4, 5, 0, 0, 1),
    CASE("scaled-empty", BLIT_SCALED, 3, 4, 0, 0, 0),
    CASE("scaled-negative-scale", BLIT_SCALED, 3, 4, 0, 0, -2),
    CASE("stretch-offset", BLIT_STRETCH, 3, 4, 27, 23, 0),
    CASE("stretch-negative", BLIT_STRETCH, -5, -4, 31, 29, 0),
    CASE("stretch-reduce", BLIT_STRETCH, 7, 6, 5, 4, 0),
    CASE("stretch-one-column", BLIT_STRETCH, 9, 3, 1, 25, 0),
    CASE("stretch-one-row", BLIT_STRETCH, 3, 8, 29, 1, 0),
    CASE("stretch-empty", BLIT_STRETCH, 3, 4, 27, 0, 0),
    CASE("rect-huge", RECT, -7, -5, INT_MAX, INT_MAX, 0),
    CASE("hline-huge", HLINE, -7, 8, INT_MAX, 0, 0),
    CASE("vline-huge", VLINE, 9, -5, INT_MAX, 0, 0),
    CASE("line-extreme", LINE, INT_MIN, INT_MIN, INT_MAX, INT_MAX, 0),
    CASE("line-extreme-reversed", LINE, INT_MAX, INT_MAX, INT_MIN, INT_MIN, 0)
};
#undef CASE

static const rmgui_rect_t clips[] = {
    {7, 6, 13, 11}, {9, 8, 1, 1}, {8, 7, 1, 1},
    {3, 4, 6, 7}, {24, 17, 6, 8}, {0, 0, 8, 7},
    {0, 0, W, H}, {-7, -5, W + 13, H + 11},
    {-5, 6, 17, 13}, {7, -4, 15, 17},
    {W - 4, H - 3, 17, 19}, {W + 2, H + 3, 7, 9},
    {7, 6, 0, 11}, {7, 6, 13, 0}, {7, 6, -1, 11}, {7, 6, 13, -1},
    {INT_MIN, INT_MIN, INT_MAX, INT_MAX},
    {INT_MIN, 0, INT_MAX, H}, {0, INT_MIN, W, INT_MAX},
    {INT_MAX, INT_MAX, INT_MAX, INT_MAX},
    {-7, -5, INT_MAX, INT_MAX}, {7, 6, INT_MAX, INT_MAX},
    {INT_MAX, 6, INT_MIN, 11}, {7, INT_MAX, 13, INT_MIN}
};

static const rmgui_draw_vgrad_stop_t stops[] = {
    {-3, {233, 17, 41, 0}}, {4, {19, 211, 67, 113}},
    {11, {79, 31, 241, 255}}, {19, {227, 179, 13, 59}},
    {29, {11, 83, 137, 0}}
};

static unsigned char source_bytes[SW * SH * 4];
static rmgui_fb_t source = {SW, SH, source_bytes};
static rmgui_draw_command_t commands[2];
static rmgui_draw_resource_t resources[1];
static union { max_align_t alignment; unsigned char bytes[512]; } payload;
static rmgui_draw_stream_t stream;
static uint32_t digest = UINT32_C(2166136261);

static void initial_pixels(unsigned char *pixels)
{
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            size_t i = ((size_t)y * W + (size_t)x) * 4;
            pixels[i] = (unsigned char)(x * 37 + y * 19 + 11);
            pixels[i + 1] = (unsigned char)(x * 13 + y * 47 + 23);
            pixels[i + 2] = (unsigned char)(x * 61 + y * 7 + 31);
            pixels[i + 3] = (unsigned char)(x * 29 + y * 43 + 53);
        }
    }
}

static void init_source(void)
{
    for (int y = 0; y < SH; ++y) {
        for (int x = 0; x < SW; ++x) {
            size_t i = ((size_t)y * SW + (size_t)x) * 4;
            source_bytes[i] = (unsigned char)(x * 29 + y * 53 + 17);
            source_bytes[i + 1] = (unsigned char)(x * 71 + y * 11 + 37);
            source_bytes[i + 2] = (unsigned char)(x * 7 + y * 97 + 59);
            source_bytes[i + 3] = (x + y) % 3 == 0 ? 0 :
                (unsigned char)(x * 31 + y * 47 + 83);
        }
    }
}

static int inside(rmgui_rect_t clip, int x, int y)
{
    return clip.w > 0 && clip.h > 0 && x >= clip.x && y >= clip.y &&
        (int64_t)x < (int64_t)clip.x + clip.w &&
        (int64_t)y < (int64_t)clip.y + clip.h;
}

static void legacy(const primitive_t *p, rmgui_fb_t *fb)
{
    rmgui_rect_t r = p->rect;
    switch (p->op) {
    case RMGUI_CMD_REPLACE: rmgui_fb_fill_rect(fb, r, p->color); break;
    case RMGUI_CMD_RECT: rmgui_draw_fill_rect(fb, r, p->color); break;
    case RMGUI_CMD_PIXEL: rmgui_draw_pixel(fb, r.x, r.y, p->color); break;
    case RMGUI_CMD_HLINE: rmgui_draw_hline(fb, r.x, r.y, r.w, p->color); break;
    case RMGUI_CMD_VLINE: rmgui_draw_vline(fb, r.x, r.y, r.w, p->color); break;
    case RMGUI_CMD_OUTLINE: rmgui_draw_rect(fb, r, p->color); break;
    case RMGUI_CMD_ROUNDED: rmgui_draw_fill_rounded(fb, r, p->value, p->color); break;
    case RMGUI_CMD_LINE: rmgui_draw_line(fb, r.x, r.y, r.w, r.h, p->color); break;
    case RMGUI_CMD_VGRAD: rmgui_draw_vgrad(fb, r, stops, (int)COUNT(stops)); break;
    case RMGUI_CMD_BLIT: rmgui_fb_blit(fb, &source, r.x, r.y); break;
    case RMGUI_CMD_BLIT_SCALED: rmgui_fb_blit_scaled(fb, &source, r.x, r.y, p->value); break;
    case RMGUI_CMD_BLIT_STRETCH: rmgui_fb_blit_stretch(fb, &source, r); break;
    default: CHECK(0);
    }
}

static void record(const primitive_t *p, rmgui_rect_t clip)
{
    stream = (rmgui_draw_stream_t){.commands = commands, .command_capacity = COUNT(commands),
        .resources = resources, .resource_capacity = COUNT(resources),
        .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
    rmgui_target_t target = rmgui_target_record(&stream, W, H);
    target.antialias = RMGUI_ANTIALIAS_OFF; /* the legacy functions' pixels */
    rmgui_rect_t r = p->rect;
    switch (p->op) {
    case RMGUI_CMD_REPLACE: rmgui_fb_fill_rect_to(&target, r, p->color); break;
    case RMGUI_CMD_RECT: rmgui_draw_fill_rect_to(&target, r, p->color); break;
    case RMGUI_CMD_PIXEL: rmgui_draw_pixel_to(&target, r.x, r.y, p->color); break;
    case RMGUI_CMD_HLINE: rmgui_draw_hline_to(&target, r.x, r.y, r.w, p->color); break;
    case RMGUI_CMD_VLINE: rmgui_draw_vline_to(&target, r.x, r.y, r.w, p->color); break;
    case RMGUI_CMD_OUTLINE: rmgui_draw_rect_to(&target, r, p->color); break;
    case RMGUI_CMD_ROUNDED: rmgui_draw_fill_rounded_to(&target, r, p->value, p->color); break;
    case RMGUI_CMD_LINE: rmgui_draw_line_to(&target, r.x, r.y, r.w, r.h, p->color); break;
    case RMGUI_CMD_VGRAD: rmgui_draw_vgrad_to(&target, r, stops, (int)COUNT(stops)); break;
    case RMGUI_CMD_BLIT: rmgui_fb_blit_to(&target, &source, r.x, r.y); break;
    case RMGUI_CMD_BLIT_SCALED: rmgui_fb_blit_scaled_to(&target, &source, r.x, r.y, p->value); break;
    case RMGUI_CMD_BLIT_STRETCH: rmgui_fb_blit_stretch_to(&target, &source, r); break;
    default: CHECK(0);
    }
    CHECK(stream.status == RMGUI_TARGET_OK);
    CHECK(stream.command_count == 1 && commands[0].op == p->op);
    commands[0].clip = clip;
}

static void expected_pixels(const unsigned char *full, rmgui_rect_t clip,
                            unsigned char *expected)
{
    initial_pixels(expected);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (inside(clip, x, y)) {
                size_t i = ((size_t)y * W + (size_t)x) * 4;
                memcpy(expected + i, full + i, 4);
            }
}

static void hash_pixels(const unsigned char *pixels)
{
    for (size_t i = 0; i < BYTES; ++i)
        digest = (digest ^ pixels[i]) * UINT32_C(16777619);
}

static void compare(const primitive_t *p, size_t clip_index,
                    const unsigned char *expected, const unsigned char *actual)
{
    for (size_t i = 0; i < BYTES; ++i)
        if (expected[i] != actual[i]) {
            fprintf(stderr, "FAIL %s clip=%zu pixel=(%zu,%zu) channel=%zu expected=%u actual=%u\n",
                p->name, clip_index, (i / 4) % W, (i / 4) / W, i % 4,
                (unsigned)expected[i], (unsigned)actual[i]);
            exit(1);
        }
}

static void mismatch_signature(const unsigned char *expected,
    const unsigned char *actual, rmgui_rect_t clip, size_t *within, size_t *outside)
{
    *within = *outside = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            size_t i = ((size_t)y * W + (size_t)x) * 4;
            if (memcmp(expected + i, actual + i, 4) != 0) {
                if (inside(clip, x, y)) ++*within;
                else ++*outside;
            }
        }
}

static void differential(void)
{
    unsigned char full[BYTES], expected[BYTES], actual[BYTES];
    unsigned char drop_seen[RMGUI_CMD_COMPOSITE + 1] = {0};
    for (size_t p = 0; p < COUNT(primitives); ++p) {
        rmgui_fb_t oracle = {W, H, full};
        initial_pixels(full);
        legacy(&primitives[p], &oracle);
        for (size_t c = 0; c < COUNT(clips); ++c) {
            rmgui_fb_t destination = {W, H, actual};
            expected_pixels(full, clips[c], expected);
            initial_pixels(actual);
            record(&primitives[p], clips[c]);
            CHECK(rmgui_target_submit(&stream, &destination, NULL, 0) == RMGUI_TARGET_OK);
            compare(&primitives[p], c, expected, actual);
            hash_pixels(actual);
            if (!drop_seen[primitives[p].op] && memcmp(full, expected, BYTES) != 0) {
                size_t within, outside;
                initial_pixels(actual);
                record(&primitives[p], clips[c]);
                commands[0].clip = (rmgui_rect_t){0, 0, W, H};
                CHECK(rmgui_target_submit(&stream, &destination, NULL, 0) == RMGUI_TARGET_OK);
                compare(&primitives[p], c, full, actual);
                mismatch_signature(expected, actual, clips[c], &within, &outside);
                CHECK(within == 0 && outside > 0);
                drop_seen[primitives[p].op] = 1;
            }
        }
    }
    for (size_t p = 0; p < COUNT(primitives); ++p)
        CHECK(drop_seen[primitives[p].op]);
}

static void mutation_controls(void)
{
    static const primitive_t controls[] = {
        {"altered-color", RMGUI_CMD_RECT, {3, 4, 27, 21}, 0, {193, 47, 129, 137}},
        {"rebased-vgrad", RMGUI_CMD_VGRAD, {3, -4, 27, 33}, 0, {0, 0, 0, 0}},
        {"rebased-blit", RMGUI_CMD_BLIT, {4, 5, 0, 0}, 0, {0, 0, 0, 0}},
        {"rebased-scaled", RMGUI_CMD_BLIT_SCALED, {3, 4, 0, 0}, 3, {0, 0, 0, 0}},
        {"rebased-stretch", RMGUI_CMD_BLIT_STRETCH, {3, 4, 27, 23}, 0, {0, 0, 0, 0}},
        {"rebased-rounded", RMGUI_CMD_ROUNDED, {3, 4, 27, 21}, 8, {193, 47, 129, 137}},
        {"rebased-outline", RMGUI_CMD_OUTLINE, {3, 4, 27, 21}, 0, {193, 47, 129, 137}},
        {"rebased-line", RMGUI_CMD_LINE, {-5, 3, 36, 25}, 0, {193, 47, 129, 137}}
    };
    rmgui_rect_t clip = {7, 6, 13, 11};
    unsigned char full[BYTES], expected[BYTES], actual[BYTES];
    for (size_t i = 0; i < COUNT(controls); ++i) {
        rmgui_fb_t oracle = {W, H, full}, destination = {W, H, actual};
        initial_pixels(full);
        legacy(&controls[i], &oracle);
        expected_pixels(full, clip, expected);
        initial_pixels(actual);
        record(&controls[i], clip);
        if (i == 0) {
            rmgui_target_basic_args_t args;
            memcpy(&args, commands[0].data, sizeof args);
            args.color.r ^= 127;
            memcpy(commands[0].data, &args, sizeof args);
        } else if (controls[i].op == RMGUI_CMD_BLIT ||
                   controls[i].op == RMGUI_CMD_BLIT_SCALED ||
                   controls[i].op == RMGUI_CMD_LINE) {
            commands[0].rect.x = clip.x;
            commands[0].rect.y = clip.y;
        } else {
            commands[0].rect = clip;
        }
        CHECK(rmgui_target_submit(&stream, &destination, NULL, 0) == RMGUI_TARGET_OK);
        size_t within, outside;
        mismatch_signature(expected, actual, clip, &within, &outside);
        if (within == 0 || outside != 0) {
            fprintf(stderr, "FAIL mutation=%s within=%zu outside=%zu\n",
                controls[i].name, within, outside);
            exit(1);
        }
        hash_pixels(actual);
    }
}

static void unknown_is_atomic(void)
{
    unsigned char actual[BYTES], before[BYTES];
    rmgui_fb_t destination = {W, H, actual};
    initial_pixels(actual);
    memcpy(before, actual, sizeof before);
    record(&primitives[0], clips[0]);
    commands[1] = commands[0];
    commands[1].op = UINT16_MAX;
    stream.command_count = 2;
    CHECK(rmgui_target_submit(&stream, &destination, NULL, 0) == RMGUI_TARGET_INVALID);
    CHECK(memcmp(before, actual, sizeof before) == 0);
    hash_pixels(actual);
}

int main(int argc, char **argv)
{
    if (argc != 1 && !(argc == 2 && strcmp(argv[1], "--digest") == 0)) {
        fprintf(stderr, "usage: test-target_clip [--digest]\n");
        return 2;
    }
    init_source();
    differential();
    mutation_controls();
    unknown_is_atomic();
    if (argc == 1)
        printf("target_clip: %zu exact cases; clip-dropped, altered/rebased and atomic controls PASS\n",
            COUNT(primitives) * COUNT(clips));
    printf("digest=%08lx\n", (unsigned long)digest);
    return 0;
}
