#include "rmgui/rmgui.h"
#include "rmgui/target_effects.h"
#include "rmgui/target_font.h"
#include "rmgui/target_layer.h"
#include "image_fill_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 96
#define H 64
#define BYTES (W * H * 4)
#define Q 65536
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)

typedef struct {
    rmgui_draw_command_t commands[128];
    unsigned char payload[131072];
    rmgui_draw_resource_t resources[32];
    rmgui_draw_stream_t stream;
    rmgui_target_t target;
} storage_t;

typedef struct {
    storage_t root, child;
    unsigned char tile_pixels[9 * 9 * 4], coverage[9 * 7];
    unsigned char shade_pixels[BYTES];
    unsigned char child_pixels[17 * 13 * 4];
    rmgui_fb_t tile, sheet;
    rmgui_mask_t mask;
} fixture_t;

typedef enum {
    LAYER, LINEAR, RADIAL, STROKE, GLOW, FRAME_SHADOW, LAYER_SHADOW,
    LAYER_SHADOW_EMPTY,
    BACKDROP_RADIAL, BACKDROP_NOISE, BACKDROP_TILE, SHAPED_TILE,
    EMBOSS, PARTICLES, MASK_FILL, INVERT,
    NINE_TWO, NINE_THREE, TILE_TWO, TILE_THREE,
    BARS_GROUPED, BARS_STACKED, BAR_HORIZONTAL, LEGEND
} case_id_t;

typedef struct { const char *name; case_id_t id; rmgui_target_op_t op; } case_t;
static const case_t cases[] = {
    {"LAYER", LAYER, RMGUI_CMD_LAYER},
    {"GRADIENT_LINEAR", LINEAR, RMGUI_CMD_GRADIENT_LINEAR},
    {"GRADIENT_RADIAL", RADIAL, RMGUI_CMD_GRADIENT_RADIAL},
    {"STROKE", STROKE, RMGUI_CMD_STROKE_ROUNDED},
    {"GLOW", GLOW, RMGUI_CMD_GLOW_ROUNDED},
    {"FRAME_SHADOW", FRAME_SHADOW, RMGUI_CMD_FRAME_SHADOW},
    {"LAYER_SHADOW", LAYER_SHADOW, RMGUI_CMD_LAYER_SHADOW},
    {"LAYER_SHADOW_EMPTY", LAYER_SHADOW_EMPTY, RMGUI_CMD_LAYER_SHADOW},
    {"BACKDROP_RADIAL", BACKDROP_RADIAL, RMGUI_CMD_BACKDROP_RADIAL},
    {"BACKDROP_NOISE", BACKDROP_NOISE, RMGUI_CMD_BACKDROP_NOISE},
    {"BACKDROP_TILE", BACKDROP_TILE, RMGUI_CMD_BACKDROP_TILE},
    {"BACKDROP_TILE_SHAPED", SHAPED_TILE, RMGUI_CMD_BACKDROP_TILE},
    {"EMBOSS", EMBOSS, RMGUI_CMD_EMBOSS},
    {"PARTICLES", PARTICLES, RMGUI_CMD_PARTICLES},
    {"MASK_FILL", MASK_FILL, RMGUI_CMD_MASK_FILL},
    {"INVERT", INVERT, RMGUI_CMD_INVERT},
    {"NINE_SHADE_2", NINE_TWO, RMGUI_CMD_NINE_SHADE},
    {"NINE_SHADE_3", NINE_THREE, RMGUI_CMD_NINE_SHADE},
    {"TILE_SHADE_2", TILE_TWO, RMGUI_CMD_TILE_SHADE},
    {"TILE_SHADE_3", TILE_THREE, RMGUI_CMD_TILE_SHADE},
    {"CHART_BARS_GROUPED", BARS_GROUPED, RMGUI_CMD_RECT},
    {"CHART_BARS_STACKED", BARS_STACKED, RMGUI_CMD_RECT},
    {"CHART_BAR_HORIZONTAL", BAR_HORIZONTAL, RMGUI_CMD_RECT},
    {"CHART_LEGEND", LEGEND, RMGUI_CMD_GLYPH_RUN}
};
static const rmgui_rect_t clip = {5, 4, 78, 51};
static const rmgui_rect_t rect = {2, 1, 65, 47};
static const rmgui_rect_t overlay = {5, 4, 67, 44};
static const rmgui_color_t overlay_color = {21, 193, 87, 111};
static fixture_t fixture;
static unsigned char scratch[65536];
static rmgui_font_t font;

static void initial(unsigned char *pixels)
{
    for (size_t i = 0; i < BYTES; ++i)
        pixels[i] = (unsigned char)(i * 29 + i / 17 + 31);
}

static uint64_t digest(const unsigned char *pixels, size_t bytes)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < bytes; ++i)
        hash = (hash ^ pixels[i]) * UINT64_C(1099511628211);
    return hash;
}

static void reset_storage(storage_t *s, int width, int height)
{
    memset(s, 0, sizeof *s);
    s->stream.commands = s->commands;
    s->stream.command_capacity = sizeof s->commands / sizeof s->commands[0];
    s->stream.payload = s->payload;
    s->stream.payload_capacity = sizeof s->payload;
    s->stream.resources = s->resources;
    s->stream.resource_capacity = sizeof s->resources / sizeof s->resources[0];
    s->target = rmgui_target_record(&s->stream, width, height);
}

static void reset_fixture(void)
{
    fixture_t *f = &fixture;
    reset_storage(&f->root, W, H);
    reset_storage(&f->child, 17, 13);
    f->tile = (rmgui_fb_t){9, 9, f->tile_pixels};
    f->sheet = (rmgui_fb_t){9, 9, f->shade_pixels};
    memset(f->shade_pixels, 0, sizeof f->shade_pixels);
    f->mask = (rmgui_mask_t){9, 7, f->coverage};
    for (size_t i = 0; i < sizeof f->coverage; ++i)
        f->coverage[i] = (unsigned char)(i * 37 + 19);
    for (size_t i = 0; i < sizeof f->tile_pixels; i += 4) {
        unsigned char value = (unsigned char)(i * 17 + i / 4);
        f->tile_pixels[i] = value / 2;
        f->tile_pixels[i + 1] = value / 3;
        f->tile_pixels[i + 2] = value / 4;
        f->tile_pixels[i + 3] = 177;
        f->shade_pixels[i] = value;
        f->shade_pixels[i + 1] = value;
        f->shade_pixels[i + 2] = value;
        f->shade_pixels[i + 3] = (unsigned char)(73 + value / 2);
    }
}

static void restore_outside_clip(unsigned char *pixels)
{
    unsigned char before[BYTES];
    initial(before);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (x < clip.x || y < clip.y || x >= clip.x + clip.w || y >= clip.y + clip.h) {
                size_t offset = ((size_t)y * W + (size_t)x) * 4;
                memcpy(pixels + offset, before + offset, 4);
            }
}

static void layer_paint(rmgui_fb_t *cpu, int shadowed, int empty)
{
    fixture_t *f = &fixture;
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    transform.offset_x_q16 = Q / 3;
    transform.offset_y_q16 = -Q / 4;
    transform.scale_x_q16 = Q + Q / 3;
    transform.scale_y_q16 = Q - Q / 7;
    transform.rotation_turns_q16 = 2700;
    transform.opacity = 173;
    rmgui_layer_shadow_t shadow = {3, 2, {4, 4, 4, 4}, 3, {171, 42, 112, 159}, RMGUI_DRAW_MODE_OVER};
    rmgui_rect_t destination = {11, 9, 17, 13};
    rmgui_rect_t child_rect = {0, 0, 17, 13};
    rmgui_color_t color = {230, 90, 40, 181};
    if (cpu != NULL) {
        unsigned char mask[64 * 64 * 4];
        rmgui_layer_t layer = {0};
        rmgui_fb_t child = {17, 13, f->child_pixels};
        memset(f->child_pixels, 0, sizeof f->child_pixels);
        if (!empty)
            rmgui_draw_fill_rect(&child, child_rect, color);
        layer.mask = (rmgui_fb_t){64, 64, mask};
        layer.max_blur_px = 64;
        CHECK(rmgui_layer_composite(&layer, cpu, &child, destination, clip,
            &transform, shadowed ? &shadow : NULL) == 0);
    } else {
        if (!empty)
            rmgui_draw_fill_rect_to(&f->child.target, child_rect, color);
        CHECK(rmgui_layer_composite_to(&f->root.target, &f->child.target,
            destination, clip, &transform, shadowed ? &shadow : NULL) == 0);
    }
}

static void shade_paint(case_id_t id, rmgui_target_t *target)
{
    fixture_t *f = &fixture;
    rmgui_nine_patch_t patch = {{2, 1, 2, 2}, 1, 1, 0};
    rmgui_rect_t source = {1, 1, 7, 7};
    rmgui_color_t low = {13, 70, 240, 151};
    rmgui_color_t middle = {210, 53, 19, 219};
    rmgui_color_t high = {250, 232, 119, 187};
    int result;
    if (id == NINE_TWO)
        result = rmgui__draw_nine_patch_ramp_to(target, clip, rect, &f->sheet,
            source, &patch, 150, low, high);
    else if (id == NINE_THREE)
        result = rmgui__draw_nine_patch_bevel_to(target, clip, rect, &f->sheet,
            source, &patch, 125, low, middle, high);
    else if (id == TILE_TWO)
        result = rmgui__draw_tile_ramp_to(target, clip, rect, &f->sheet,
            source, -11, 13, 150, low, high);
    else
        result = rmgui__draw_tile_bevel_to(target, clip, rect, &f->sheet,
            source, 17, -9, 125, low, middle, high);
    CHECK(result == 0);
}

static void chart_paint(case_id_t id, rmgui_fb_t *cpu)
{
    rmgui_style_resolved_t style = {0};
    style.padding_x = 2;
    style.padding_y = 3;
    style.text = (rmgui_color_t){231, 217, 190, 219};
    for (unsigned i = 0; i < 6; ++i)
        style.series[i] = (rmgui_color_t){(uint8_t)(231 - i * 27),
            (uint8_t)(37 + i * 31), (uint8_t)(71 + i * 23), 179};
    const int32_t values[] = {22, 51, 37, 81, 109, 49};
    const char *names[] = {"A", "B"};
    const uint32_t lengths[] = {1, 1};
    rmgui_target_t *target = &fixture.root.target;
    if (id == LEGEND) {
        if (cpu != NULL)
            rmgui_chart_legend_paint(cpu, rect, clip, &style, &font, 14, names, lengths, 2);
        else
            rmgui_chart_legend_paint_to(target, rect, clip, &style, &font, 14, names, lengths, 2);
    } else if (id == BAR_HORIZONTAL) {
        if (cpu != NULL)
            rmgui_chart_bar_h(cpu, rect, clip, &style, 71, 100, style.series[0]);
        else
            rmgui_chart_bar_h_to(target, rect, clip, &style, 71, 100, style.series[0]);
    } else if (cpu != NULL) {
        rmgui_chart_bars_paint(cpu, rect, clip, &style, values, 3, 2, 100, id == BARS_STACKED);
    } else {
        rmgui_chart_bars_paint_to(target, rect, clip, &style, values, 3, 2, 100, id == BARS_STACKED);
    }
}

static void focal_paint(case_id_t id, rmgui_fb_t *cpu, rmgui_draw_mode_t mode)
{
    fixture_t *f = &fixture;
    rmgui_target_t *target = &f->root.target;
    rmgui_gradient_stop_t stops[] = {
        {0, {240, 19, 37, 190}}, {23000, {23, 213, 47, 111}},
        {23000, {91, 43, 211, 179}}, {65535, {207, 131, 71, 231}}
    };
    rmgui_draw_point_t from = {7 * Q, 8 * Q}, to = {59 * Q, 37 * Q};
    rmgui_corner_radii_t radii = {2, 8, 5, 11};
    rmgui_color_t color = {221, 51, 141, 157};
    rmgui_color_t light = {251, 231, 201, 169}, dark = {21, 31, 41, 197};
    rmgui_backdrop_palette_t palette;
    for (unsigned i = 0; i < 256; ++i)
        palette.colors[i] = (rmgui_color_t){(uint8_t)(i / 2),
            (uint8_t)((255 - i) / 2), (uint8_t)((i * 7) % 128), 177};
    rmgui_particle_t pool[3] = {0};
    for (unsigned i = 0; i < 3; ++i) {
        pool[i].x_q16 = (int32_t)(13 + i * 12) * Q + Q / 3;
        pool[i].y_q16 = (int32_t)(12 + i * 7) * Q;
        pool[i].vx_q16 = -90 * Q;
        pool[i].vy_q16 = 21 * Q;
        pool[i].spin_turns_q16 = (int32_t)i * 12000;
        pool[i].age_ms = (uint16_t)(i * 31);
        pool[i].life_ms = 200;
        pool[i].w = 9;
        pool[i].h = 5;
        pool[i].shape = (uint8_t)i;
        pool[i].color = color;
    }
    if (id == LAYER || id == LAYER_SHADOW || id == LAYER_SHADOW_EMPTY) {
        layer_paint(cpu, id != LAYER, id == LAYER_SHADOW_EMPTY);
    } else if (id >= NINE_TWO && id <= TILE_THREE) {
        rmgui_target_t direct = rmgui_target_cpu(cpu);
        shade_paint(id, cpu != NULL ? &direct : target);
    } else if (id >= BARS_GROUPED) {
        chart_paint(id, cpu);
    } else if (cpu != NULL) {
        switch (id) {
        case LINEAR:
            CHECK(rmgui_gradient_linear(cpu, clip, rect, from, to, stops, 4, mode) == 0); break;
        case RADIAL:
            CHECK(rmgui_gradient_radial(cpu, clip, rect, from, 41 * Q, 29 * Q, stops, 4, mode) == 0); break;
        case STROKE:
            CHECK(rmgui_draw_stroke_rounded(cpu, clip, rect, radii, 3 * Q + Q / 3, color, mode) == 0); break;
        case GLOW:
            CHECK(rmgui_draw_glow_rounded(cpu, clip, (rmgui_rect_t){11, 9, 33, 23}, radii, 7, color, mode) == 0); break;
        case FRAME_SHADOW: {
            rmgui_target_t direct = rmgui_target_cpu(cpu);
            rmgui_draw_frame_shadow_to(&direct, (rmgui_rect_t){11, 9, 33, 23}, clip, 5, 7, color); break;
        }
        case BACKDROP_RADIAL: rmgui_backdrop_radial(cpu, rect, 23, 19, 41, &palette, mode); break;
        case BACKDROP_NOISE: rmgui_backdrop_noise(cpu, rect, UINT32_C(0xf1234567), 2, -13, 21, &palette, mode); break;
        case BACKDROP_TILE: rmgui_backdrop_tile(cpu, rect, &f->tile, -16, 23, mode); break;
        case SHAPED_TILE: rmgui_backdrop_tile_shaped(cpu, rect, &f->tile, 11, -13, &f->mask, mode); break;
        case EMBOSS: rmgui_draw_emboss(cpu, rect, &f->mask, 2, RMGUI_EMBOSS_LIGHT_SW, RMGUI_EMBOSS_RECESSED, light, dark, clip); break;
        case PARTICLES: rmgui_particle_paint(cpu, clip, pool, 3, mode, RMGUI_MOTION_EASE_OUT_BACK, 41); break;
        case MASK_FILL: rmgui_mask_fill(cpu, rect, clip, &f->mask, color); break;
        case INVERT:
            for (int y = clip.y; y < 43; ++y)
                for (int x = clip.x; x < 61; ++x) {
                    unsigned char *p = cpu->pixels + ((size_t)y * W + (size_t)x) * 4;
                    p[0] ^= 255; p[1] ^= 255; p[2] ^= 255;
                }
            break;
        default: CHECK(0);
        }
    } else {
        switch (id) {
        case LINEAR: CHECK(rmgui_gradient_linear_to(target, clip, rect, from, to, stops, 4, mode) == 0); break;
        case RADIAL: CHECK(rmgui_gradient_radial_to(target, clip, rect, from, 41 * Q, 29 * Q, stops, 4, mode) == 0); break;
        case STROKE: CHECK(rmgui_draw_stroke_rounded_to(target, clip, rect, radii, 3 * Q + Q / 3, color, mode) == 0); break;
        case GLOW: CHECK(rmgui_draw_glow_rounded_to(target, clip, (rmgui_rect_t){11, 9, 33, 23}, radii, 7, color, mode) == 0); break;
        case FRAME_SHADOW: rmgui_draw_frame_shadow_to(target, (rmgui_rect_t){11, 9, 33, 23}, clip, 5, 7, color); break;
        case BACKDROP_RADIAL: rmgui_backdrop_radial_to(target, rect, 23, 19, 41, &palette, mode); break;
        case BACKDROP_NOISE: rmgui_backdrop_noise_to(target, rect, UINT32_C(0xf1234567), 2, -13, 21, &palette, mode); break;
        case BACKDROP_TILE: rmgui_backdrop_tile_to(target, rect, &f->tile, -16, 23, mode); break;
        case SHAPED_TILE: rmgui_backdrop_tile_shaped_to(target, rect, &f->tile, 11, -13, &f->mask, mode); break;
        case EMBOSS: rmgui_draw_emboss_to(target, rect, &f->mask, 2, RMGUI_EMBOSS_LIGHT_SW, RMGUI_EMBOSS_RECESSED, light, dark, clip); break;
        case PARTICLES: rmgui_particle_paint_to(target, clip, pool, 3, mode, RMGUI_MOTION_EASE_OUT_BACK, 41); break;
        case MASK_FILL: rmgui_mask_fill_to(target, rect, clip, &f->mask, color); break;
        case INVERT: rmgui_invert_to(target, (rmgui_rect_t){2, 1, 59, 42}, clip); break;
        default: CHECK(0);
        }
    }
}

static size_t record_scene(const case_t *test, rmgui_draw_mode_t mode)
{
    reset_fixture();
    storage_t *root = &fixture.root;
    if (test->id == LEGEND)
        CHECK(rmgui_font_prepare_to(&font, &root->target, "AB", 2, 14) == 0);
    focal_paint(test->id, NULL, mode);
    size_t focal = SIZE_MAX;
    for (size_t i = 0; i < root->stream.command_count; ++i) {
        root->commands[i].clip = rmgui_rect_intersect(root->commands[i].clip, clip);
        if (root->commands[i].op == test->op && focal == SIZE_MAX)
            focal = i;
    }
    CHECK(focal != SIZE_MAX);
    if (test->id < BARS_GROUPED)
        CHECK(root->stream.command_count == 1);
    if (test->id == LAYER_SHADOW_EMPTY)
        CHECK(root->commands[focal].flags == 1);
    if (test->id == LEGEND) {
        size_t glyphs = 0;
        for (size_t i = 0; i < root->stream.command_count; ++i)
            glyphs += root->commands[i].op == RMGUI_CMD_GLYPH_RUN;
        CHECK(glyphs >= 1);
    }
    rmgui_draw_fill_rect_to(&root->target, overlay, overlay_color);
    CHECK(root->stream.status == RMGUI_TARGET_OK);
    return focal;
}

static void alter_focal(const case_t *test, rmgui_draw_command_t *command)
{
    if (test->id >= NINE_TWO && test->id <= TILE_THREE) {
        rmgui_target_blit_args_t blit;
        rmgui_target_shade_args_t shade;
        memcpy(&blit, command->data, sizeof blit);
        memcpy(&shade, fixture.root.stream.payload + blit.extra, sizeof shade);
        shade.low = (rmgui_color_t){249, 3, 17, 251};
        shade.middle = shade.low;
        shade.high = shade.low;
        memcpy(fixture.root.stream.payload + blit.extra, &shade, sizeof shade);
    } else if (test->id >= BARS_GROUPED && test->id <= BAR_HORIZONTAL) {
        command->rect.w = 1;
    } else {
        command->clip.w = 1;
    }
}

static void independent_oracle(const case_t *test, rmgui_draw_mode_t mode)
{
    unsigned char expected[BYTES], actual[BYTES], unpainted[BYTES];
    rmgui_fb_t cpu = {W, H, expected}, destination = {W, H, actual};
    reset_fixture();
    initial(expected);
    focal_paint(test->id, &cpu, mode);
    restore_outside_clip(expected);
    initial(unpainted);
    CHECK(memcmp(expected, unpainted, BYTES) != 0);
    rmgui_draw_fill_rect(&cpu, overlay, overlay_color);
    uint64_t hash = digest(expected, BYTES);
    for (int mutation = 0; mutation < 4; ++mutation) {
        size_t focal = record_scene(test, mode);
        storage_t *root = &fixture.root;
        if (mutation == 1) {
            memmove(root->commands + focal, root->commands + focal + 1,
                (root->stream.command_count - focal - 1) * sizeof root->commands[0]);
            --root->stream.command_count;
        } else if (mutation == 2) {
            alter_focal(test, root->commands + focal);
        } else if (mutation == 3) {
            size_t last = root->stream.command_count - 1;
            rmgui_draw_command_t saved = root->commands[focal];
            root->commands[focal] = root->commands[last];
            root->commands[last] = saved;
        }
        initial(actual);
        CHECK(rmgui_target_submit(&root->stream, &destination, scratch, sizeof scratch) == RMGUI_TARGET_OK);
        if (mutation == 0)
            CHECK(memcmp(expected, actual, BYTES) == 0);
        else
            CHECK(memcmp(expected, actual, BYTES) != 0);
    }
    printf("target mutations %s mode=%d rgba=%016llx PASS direct=replay drop=differ alter=differ order=differ\n",
        test->name, (int)mode, (unsigned long long)hash);
}

static void capture_oracle(void)
{
    unsigned char expected[BYTES], actual[BYTES];
    unsigned char captured[19 * 13 * 4], output[sizeof captured];
    rmgui_fb_t cpu = {W, H, expected}, destination = {W, H, actual};
    rmgui_fb_t source = {19, 13, captured}, out = {19, 13, output};
    rmgui_rect_t region = {-2, 3, 19, 13};
    rmgui_rect_t mark = {5, 4, 12, 9};
    rmgui_color_t color = {211, 39, 141, 177};
    initial(expected);
    rmgui_draw_fill_rect(&cpu, mark, color);
    for (int y = 0; y < region.h; ++y)
        for (int x = 0; x < region.w; ++x) {
            unsigned char *p = captured + ((size_t)y * region.w + (size_t)x) * 4;
            int sx = region.x + x, sy = region.y + y;
            if (sx < 0 || sy < 0 || sx >= W || sy >= H)
                memset(p, 0, 4);
            else
                memcpy(p, expected + ((size_t)sy * W + (size_t)sx) * 4, 4);
        }
    rmgui_fb_blit(&cpu, &source, 42, 16);
    for (int mutation = 0; mutation < 4; ++mutation) {
        reset_fixture();
        storage_t *root = &fixture.root;
        memset(output, 0xa5, sizeof output);
        rmgui_draw_fill_rect_to(&root->target, mark, color);
        rmgui_capture_to(&root->target, region, &out);
        rmgui_fb_blit_to(&root->target, &out, 42, 16);
        CHECK(root->stream.command_count == 3);
        CHECK(root->commands[1].op == RMGUI_CMD_CAPTURE);
        for (size_t i = 0; i < 3; ++i)
            root->commands[i].clip = clip;
        for (size_t i = 0; i < sizeof output; ++i)
            CHECK(output[i] == 0xa5);
        if (mutation == 1) {
            root->commands[1] = root->commands[0];
        } else if (mutation == 2) {
            root->commands[1].rect.x += 4;
        } else if (mutation == 3) {
            rmgui_draw_command_t saved = root->commands[0];
            root->commands[0] = root->commands[1];
            root->commands[1] = saved;
            root->resources[root->commands[0].resource].offset = 0;
        }
        initial(actual);
        rmgui_target_status_t status = rmgui_target_submit(&root->stream, &destination, scratch, sizeof scratch);
        if (mutation == 1) {
            unsigned char before[BYTES];
            initial(before);
            CHECK(status == RMGUI_TARGET_INVALID);
            CHECK(memcmp(before, actual, BYTES) == 0);
            for (size_t i = 0; i < sizeof output; ++i)
                CHECK(output[i] == 0xa5);
        } else {
            CHECK(status == RMGUI_TARGET_OK);
            CHECK((memcmp(expected, actual, BYTES) == 0) == (mutation == 0));
            CHECK((memcmp(captured, output, sizeof output) == 0) == (mutation == 0));
        }
    }
    printf("target mutations CAPTURE rgba=%016llx capture=%016llx PASS direct=replay drop=rejected-atomic alter=differ order=differ\n",
        (unsigned long long)digest(expected, BYTES),
        (unsigned long long)digest(captured, sizeof captured));
}

static void shade_refusals(void)
{
    unsigned char pixels[BYTES], before[BYTES];
    rmgui_fb_t destination = {W, H, pixels};
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; ++c) {
        const case_t *test = cases + c;
        if (test->id < NINE_TWO || test->id > TILE_THREE)
            continue;
        for (int mutation = 0; mutation < 11; ++mutation) {
            size_t focal = record_scene(test, RMGUI_DRAW_MODE_OVER);
            storage_t *root = &fixture.root;
            rmgui_draw_command_t *command = root->commands + focal;
            rmgui_target_blit_args_t blit;
            rmgui_target_shade_args_t shade;
            memcpy(&blit, command->data, sizeof blit);
            memcpy(&shade, root->stream.payload + blit.extra, sizeof shade);
            switch (mutation) {
            case 0: blit.extra = UINT32_MAX; break;
            case 1: ++blit.extra; break;
            case 2: shade.stops = 1; break;
            case 3: shade.stops = 4; break;
            case 4: command->flags = 1; break;
            case 5:
                command->resource = rmgui_target_mask(&root->target, &fixture.mask);
                CHECK(command->resource != UINT32_MAX);
                break;
            case 6: shade.scale = 0; break;
            case 7: shade.scale = 401; break;
            case 8: blit.src.w = 99; break;
            case 9:
                if (test->id == NINE_TWO || test->id == NINE_THREE)
                    shade.patch.insets.left = 99;
                else
                    blit.src.x = -1;
                break;
            case 10: break;
            }
            if (mutation != 0 && mutation != 1)
                memcpy(root->stream.payload + blit.extra, &shade, sizeof shade);
            memcpy(command->data, &blit, sizeof blit);
            initial(pixels);
            memcpy(before, pixels, BYTES);
            unsigned char sheet_before[sizeof fixture.shade_pixels];
            memcpy(sheet_before, fixture.shade_pixels, sizeof sheet_before);
            if (mutation == 10) {
                /* Keep target extent valid while aliasing the pinned sheet. */
                destination = (rmgui_fb_t){W, H, fixture.shade_pixels};
            } else {
                destination = (rmgui_fb_t){W, H, pixels};
            }
            CHECK(rmgui_target_submit(&root->stream, &destination, scratch, sizeof scratch) == RMGUI_TARGET_INVALID);
            CHECK(memcmp(before, pixels, BYTES) == 0);
            CHECK(memcmp(sheet_before, fixture.shade_pixels, sizeof sheet_before) == 0);
        }
        printf("target mutations %s malformed=11 PASS rejected-atomic\n", test->name);
    }
}

static unsigned char *load_font(const char *path, size_t *bytes)
{
    FILE *file = fopen(path, "rb");
    CHECK(file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && length <= 16 * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    unsigned char *data = malloc((size_t)length);
    CHECK(data != NULL);
    CHECK(fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    *bytes = (size_t)length;
    return data;
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    if (argc == 2)
        path = argv[1];
    else if (argc == 3 && strcmp(argv[1], "--digest") == 0)
        path = argv[2];
    else {
        fprintf(stderr, "usage: %s [--digest] FONT.ttf\n", argv[0]);
        return 2;
    }
    size_t bytes;
    unsigned char *data = load_font(path, &bytes);
    CHECK(rmgui_font_init(&font, data, bytes) == 0);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        independent_oracle(cases + i, RMGUI_DRAW_MODE_OVER);
        case_id_t id = cases[i].id;
        if ((id >= LINEAR && id <= GLOW) || (id >= BACKDROP_RADIAL && id <= SHAPED_TILE) || id == PARTICLES)
            independent_oracle(cases + i, RMGUI_DRAW_MODE_ADD);
    }
    capture_oracle();
    shade_refusals();
    CHECK(rmgui_font_dropped_glyphs(&font) == 0);
    rmgui_font_fini(&font);
    free(data);
    puts("target mutations: PASS");
    return 0;
}
