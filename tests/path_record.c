#include "rmgui/draw_target.h"
#include "rmgui/target_effects.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define W 29
#define H 23
#define Q 65536
#define BYTES (W * H * 4)
#define SCRATCH_BYTES (13 * sizeof(rmgui_draw_crossing_t) + _Alignof(rmgui_draw_crossing_t))

typedef struct {
    rmgui_draw_command_t commands[16];
    rmgui_draw_resource_t resources[4];
    unsigned char payload[4096];
    rmgui_draw_stream_t stream;
    rmgui_target_t target;
    unsigned char sheet_pixels[4 * 4 * 4];
    rmgui_fb_t sheet;
} fixture_t;

static const rmgui_rect_t clip = {3, 2, 21, 17};
static const rmgui_rect_t rect = {-2, -1, 29, 23};
static const rmgui_color_t color = {219, 81, 151, 173};
static const rmgui_color_t tint = {113, 229, 171, 189};

static void initialize(fixture_t *f)
{
    memset(f, 0, sizeof *f);
    f->stream = (rmgui_draw_stream_t){
        .commands = f->commands, .command_capacity = 16,
        .resources = f->resources, .resource_capacity = 4,
        .payload = f->payload + 1, .payload_capacity = sizeof f->payload - 1};
    f->target = rmgui_target_record(&f->stream, W, H);
    f->sheet = (rmgui_fb_t){4, 4, f->sheet_pixels};
    for (size_t i = 0; i < sizeof f->sheet_pixels; ++i)
        f->sheet_pixels[i] = (unsigned char)(i * 53 + 17);
}

static void pixels(unsigned char *p)
{
    for (size_t i = 0; i < BYTES; ++i) p[i] = (unsigned char)(i * 31 + i / 7);
}

/* An outer concave contour, same-winding hole, and self-crossing contour. */
static void vertices(rmgui_draw_vertex_t *v)
{
    const rmgui_draw_vertex_t source[] = {
        {{-Q, Q}, 1}, {{25 * Q, Q}, 0}, {{25 * Q, 19 * Q}, 0},
        {{12 * Q, 12 * Q}, 0}, {{-Q, 19 * Q}, 0},
        {{6 * Q, 5 * Q}, 1}, {{16 * Q, 5 * Q}, 0},
        {{16 * Q, 10 * Q}, 0}, {{6 * Q, 10 * Q}, 0},
        {{2 * Q, 3 * Q}, 1}, {{21 * Q, 17 * Q}, 0},
        {{21 * Q, 3 * Q}, 0}, {{2 * Q, 17 * Q}, 0}
    };
    memcpy(v, source, sizeof source);
}

static void contour_parity(void)
{
    for (int rule = 0; rule < 2; ++rule) for (int mode = 0; mode < 2; ++mode) {
        fixture_t f;
        initialize(&f);
        unsigned char a[BYTES], b[BYTES], before[BYTES], scratch[SCRATCH_BYTES];
        pixels(a); memcpy(b, a, sizeof a); memcpy(before, a, sizeof a);
        rmgui_fb_t direct = {W, H, a}, replay = {W, H, b};
        rmgui_draw_vertex_t v[13];
        rmgui_draw_crossing_t crossings[13];
        vertices(v);
        assert(rmgui_draw_aa_contours(&direct, clip, v, 13,
            (rmgui_draw_fill_rule_t)rule, color, (rmgui_draw_mode_t)mode, crossings, 13) == 0);
        assert(rmgui_draw_aa_contours_to(&f.target, clip, v, 13,
            (rmgui_draw_fill_rule_t)rule, color, (rmgui_draw_mode_t)mode, crossings, 13) == 0);
        assert(f.commands[0].op == RMGUI_CMD_PATH_FILL);
        /* Stroke replay must consume exactly the same generic payload. */
        if (mode != 0) f.commands[0].op = RMGUI_CMD_PATH_STROKE;
        memset(v, 0, sizeof v);
        memset(crossings, 0xa5, sizeof crossings);
        assert(rmgui_target_finish(&f.stream) == RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&f.stream, &replay, scratch + 1, sizeof scratch - 1) == RMGUI_TARGET_OK);
        assert(memcmp(a, b, sizeof a) == 0);
        assert(memcmp(a, before, sizeof a) != 0);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
            if (x < clip.x || x >= clip.x + clip.w || y < clip.y || y >= clip.y + clip.h)
                assert(memcmp(a + (y * W + x) * 4, before + (y * W + x) * 4, 4) == 0);
    }
}

static void scene(fixture_t *f, rmgui_target_t *target, rmgui_draw_mode_t mode)
{
    rmgui_draw_vertex_t v[13];
    rmgui_draw_crossing_t crossings[13];
    vertices(v);
    rmgui_draw_fill_rect_to(target, (rmgui_rect_t){0, 0, 2, 2}, color);
    assert(rmgui_draw_aa_contours_to(target, clip, v, 13,
        RMGUI_DRAW_FILL_EVEN_ODD, color, mode, crossings, 13) == 0);
    assert(rmgui_draw_aa_contours_to(target, clip, v, 13,
        RMGUI_DRAW_FILL_NONZERO, tint, mode, crossings, 13) == 0);
    if (target->kind == RMGUI_TARGET_RECORD) f->commands[2].op = RMGUI_CMD_PATH_STROKE;
    rmgui_gradient_stop_t stops[20];
    for (unsigned i = 0; i < 20; ++i)
        stops[i] = (rmgui_gradient_stop_t){(uint16_t)(i * 65535 / 19),
            {(uint8_t)(i * 13), (uint8_t)(255 - i * 11), (uint8_t)(i * 7), (uint8_t)(i * 13)}};
    assert(rmgui_gradient_conic_to(target, clip, rect,
        (rmgui_draw_point_t){13 * Q + Q / 2, 11 * Q + Q / 2}, INT_MIN + 17213,
        stops, 20, mode) == 0);
    assert(rmgui_gradient_linear_to(target, clip, rect,
        (rmgui_draw_point_t){-2 * Q, Q}, (rmgui_draw_point_t){27 * Q, 19 * Q},
        stops, 20, mode) == 0);
    assert(rmgui_gradient_radial_to(target, clip, rect,
        (rmgui_draw_point_t){13 * Q, 11 * Q}, 15 * Q, 9 * Q,
        stops, 20, mode) == 0);
    assert(rmgui_draw_fill_rounded_corners_to(target, clip, rect,
        (rmgui_corner_radii_t){0, 7, INT_MAX, -1}, color, mode) == 0);
    assert(rmgui_draw_border_rect_to(target, clip, rect,
        (rmgui_insets_t){2, 3, 4, 1}, tint, mode) == 0);
    rmgui_nine_patch_t patch = {{1, 1, 1, 1}, 1, 1, 0};
    assert(rmgui_draw_nine_patch_filtered_to(target, clip, rect, &f->sheet,
        (rmgui_rect_t){0, 0, 4, 4}, &patch, 137, tint) == 0);
    assert(rmgui_draw_tile_filtered_to(target, clip, rect, &f->sheet,
        (rmgui_rect_t){0, 0, 4, 4}, -11, 7, 173, tint) == 0);
    memset(v, 0, sizeof v);
    memset(stops, 0, sizeof stops);
}

static void painter_parity(void)
{
    for (int mode = 0; mode < 2; ++mode) {
        fixture_t f;
        initialize(&f);
        unsigned char a[BYTES], b[BYTES], scratch[SCRATCH_BYTES];
        pixels(a); memcpy(b, a, sizeof a);
        rmgui_fb_t direct = {W, H, a}, replay = {W, H, b};
        rmgui_target_t cpu = rmgui_target_cpu(&direct);
        scene(&f, &cpu, (rmgui_draw_mode_t)mode);
        scene(&f, &f.target, (rmgui_draw_mode_t)mode);
        assert(f.stream.command_count == 10);
        assert(f.commands[3].op == RMGUI_CMD_CONIC_GRADIENT);
        assert(f.commands[6].op == RMGUI_CMD_FILL_ROUNDED_CORNERS);
        assert(f.commands[7].op == RMGUI_CMD_RECT_BORDER);
        assert(f.commands[8].op == RMGUI_CMD_NINE_FILTERED);
        assert(f.commands[9].op == RMGUI_CMD_TILE_FILTERED);
        assert(rmgui_target_finish(&f.stream) == RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&f.stream, &replay, scratch + 1, sizeof scratch - 1) == RMGUI_TARGET_OK);
        assert(memcmp(a, b, sizeof a) == 0);
    }
}

static void corrupt(fixture_t *f, unsigned which)
{
    rmgui_target_contour_args_t c;
    memcpy(&c, f->commands[1].data, sizeof c);
    if (which < 6) {
        if (which == 0) c.offset = UINT32_MAX;
        if (which == 1) c.count = UINT64_MAX;
        if (which == 2) c.rule = 2;
        if (which == 3) {
            rmgui_draw_vertex_t *v = (void *)(f->stream.payload + c.offset);
            v[0].move = 0;
        }
        if (which == 4) f->commands[1].flags = 2;
        if (which == 5) f->commands[2].resource = 0;
        memcpy(f->commands[1].data, &c, sizeof c);
        return;
    }
    unsigned command = which == 6 || which == 7 ? 3 : which - 2;
    rmgui_target_array_args_t a;
    memcpy(&a, f->commands[command].data, sizeof a);
    if (which == 6) a.offset = UINT32_MAX;
    if (which == 7) {
        rmgui_target_gradient_args_t p;
        memcpy(&p, f->stream.payload + a.offset, sizeof p);
        p.stops_offset = UINT32_MAX;
        memcpy(f->stream.payload + a.offset, &p, sizeof p);
    }
    if (which == 8) {
        rmgui_target_rounded_args_t p;
        memcpy(&p, f->stream.payload + a.offset, sizeof p);
        p.value = 1;
        memcpy(f->stream.payload + a.offset, &p, sizeof p);
    }
    if (which == 9) {
        rmgui_target_border_args_t p;
        memcpy(&p, f->stream.payload + a.offset, sizeof p);
        p.widths.left = -1;
        memcpy(f->stream.payload + a.offset, &p, sizeof p);
    }
    if (which == 10 || which == 11) {
        rmgui_target_blit_args_t b;
        memcpy(&b, f->commands[command].data, sizeof b);
        b.extra = UINT32_MAX;
        memcpy(f->commands[command].data, &b, sizeof b);
    } else memcpy(f->commands[command].data, &a, sizeof a);
}

static void atomic_refusal(void)
{
    for (unsigned which = 0; which < 13; ++which) {
        fixture_t f;
        initialize(&f);
        scene(&f, &f.target, RMGUI_DRAW_MODE_OVER);
        unsigned char dst[BYTES], before[BYTES], scratch[SCRATCH_BYTES];
        pixels(dst); memcpy(before, dst, sizeof dst);
        rmgui_fb_t fb = {W, H, dst};
        assert(rmgui_target_finish(&f.stream) == RMGUI_TARGET_OK);
        if (which < 12) corrupt(&f, which);
        assert(rmgui_target_submit(&f.stream, &fb, scratch,
            which == 12 ? 0 : sizeof scratch) ==
            (which == 12 ? RMGUI_TARGET_CAPACITY : RMGUI_TARGET_INVALID));
        assert(memcmp(dst, before, sizeof dst) == 0);
    }
}

static void empty_and_invalid(void)
{
    fixture_t f;
    initialize(&f);
    unsigned char bytes[BYTES], before[BYTES];
    pixels(bytes); memcpy(before, bytes, sizeof bytes);
    rmgui_fb_t fb = {W, H, bytes};
    assert(rmgui_draw_aa_contours_to(&f.target, clip, NULL, 0,
        RMGUI_DRAW_FILL_NONZERO, color, RMGUI_DRAW_MODE_OVER, NULL, 0) == 0);
    assert(rmgui_target_finish(&f.stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&f.stream, &fb, NULL, 0) == RMGUI_TARGET_OK);
    assert(memcmp(bytes, before, sizeof bytes) == 0);
    initialize(&f);
    rmgui_draw_vertex_t v[13];
    rmgui_draw_crossing_t crossings[13];
    vertices(v);
    rmgui_draw_fill_rect_to(&f.target, rect, color);
    assert(rmgui_draw_aa_contours_to(&f.target, (rmgui_rect_t){0, 0, 0, 0}, v, 13,
        RMGUI_DRAW_FILL_NONZERO, color, RMGUI_DRAW_MODE_OVER, crossings, 12) == -1);
    assert(rmgui_target_finish(&f.stream) == RMGUI_TARGET_INVALID);
    assert(memcmp(bytes, before, sizeof bytes) == 0);
}

int main(int argc, char **argv)
{
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "--digest") != 0)) return 2;
    contour_parity();
    painter_parity();
    atomic_refusal();
    empty_and_invalid();
    if (argc == 2) {
        fixture_t f;
        initialize(&f);
        unsigned char bytes[BYTES];
        pixels(bytes);
        rmgui_fb_t fb = {W, H, bytes};
        rmgui_target_t target = rmgui_target_cpu(&fb);
        scene(&f, &target, RMGUI_DRAW_MODE_ADD);
        uint32_t hash = UINT32_C(2166136261);
        for (size_t i = 0; i < sizeof bytes; ++i)
            hash = (hash ^ bytes[i]) * UINT32_C(16777619);
        printf("digest=%08x\n", (unsigned)hash);
    } else puts("path_record: ok");
    return 0;
}
