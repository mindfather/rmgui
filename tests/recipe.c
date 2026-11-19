#include <rmgui/rmgui.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char pixels[2][96 * 64 * 4], payload[32768], source[4 * 4 * 4];
static rmgui_draw_command_t commands[64];
static rmgui_draw_resource_t resources[8];
static rmgui_style_ext_class_t classes[1];
static rmgui_style_ext_slot_t slots[2];
static rmgui_style_ext_resolved_property_t props[2];
static uint64_t digest = UINT64_C(14695981039346656037);
static const rmgui_rect_t bounds = {8, 8, 72, 40}, clip = {0, 0, 96, 64};
static const rmgui_gradient_stop_t stops[] = {{0, {255, 10, 60, 190}}, {32768, {20, 240, 180, 255}}, {65535, {10, 40, 240, 80}}};
static const rmgui_draw_vertex_t vertices[] = {
    {{12 * 65536, 12 * 65536}, 1}, {{70 * 65536, 15 * 65536}, 0},
    {{40 * 65536, 45 * 65536}, 0}
};
static void parity(rmgui_recipe_t *recipe, rmgui_style_resolved_t *style,
    rmgui_style_ext_resolved_t *properties)
{
    rmgui_fb_t a = {96, 64, pixels[0]}, b = {96, 64, pixels[1]};
    rmgui_draw_crossing_t crossings[8];
    rmgui_recipe_scratch_t scratch = {crossings, 8};
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 64,
        .resources = resources, .resource_capacity = 8, .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t cpu = rmgui_target_cpu(&a), record = rmgui_target_record(&stream, 96, 64);
    rmgui_color_t ink1, ink2;
    memset(pixels[0], 43, sizeof pixels[0]); memset(pixels[1], 43, sizeof pixels[1]);
    assert(rmgui_recipe_paint_to(&cpu, recipe, style, properties, bounds, clip, &scratch, &ink1) == 0);
    assert(rmgui_recipe_paint_to(&record, recipe, style, properties, bounds, clip, &scratch, &ink2) == 0);
    assert(memcmp(&ink1, &ink2, sizeof ink1) == 0);
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &b, crossings, sizeof crossings) == RMGUI_TARGET_OK);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    for (size_t i = 0; i < sizeof pixels[0]; ++i) digest = (digest ^ pixels[0][i]) * UINT64_C(1099511628211);
}
static void refusal_cases(rmgui_style_resolved_t *style)
{
    rmgui_fb_t fb = {96, 64, pixels[0]}, image = {4, 4, source};
    rmgui_target_t cpu = rmgui_target_cpu(&fb);
    rmgui_recipe_step_t steps[2] = {
        {.op = RMGUI_RECIPE_FILL, .color = {{{200, 80, 40, 255}, 0, 0}}, .image = &fb},
        {.op = RMGUI_RECIPE_IMAGE, .image = &fb, .require = RMGUI_STYLE_STATE_HOVER}
    };
    rmgui_recipe_t recipe = {steps, 2};
    rmgui_color_t ink = {1, 2, 3, 4}, unchanged = ink;
    style->states = 0;
    /* Unused and inactive image fields do not make a face alias its target. */
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, NULL) == 0);
    memcpy(pixels[1], pixels[0], sizeof pixels[0]);
    steps[1].require = 0;
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0 && memcmp(&ink, &unchanged, sizeof ink) == 0);
    steps[1].image = &image; steps[1].shade_count = 1;
    steps[1].source = (rmgui_rect_t){1, 0, 4, 4};
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0 && memcmp(&ink, &unchanged, sizeof ink) == 0);
    steps[1].source = (rmgui_rect_t){0, 0, 4, 4}; image.pixels = NULL;
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    recipe.count = 1; fb.pixels = NULL;
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(memcmp(&ink, &unchanged, sizeof ink) == 0);
    fb.pixels = pixels[0];
    steps[1] = steps[0]; recipe.count = 2;
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 1};
    rmgui_target_t record = rmgui_target_record(&stream, 96, 64);
    assert(rmgui_recipe_paint_to(&record, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(stream.status == RMGUI_TARGET_CAPACITY && memcmp(&ink, &unchanged, sizeof ink) == 0);
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_CAPACITY);
    assert(rmgui_target_submit(&stream, &fb, NULL, 0) != RMGUI_TARGET_OK);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    rmgui_target_discard(&stream);
    stream = (rmgui_draw_stream_t){.commands = commands, .command_capacity = 64};
    record = rmgui_target_record(&stream, 96, 64);
    image.pixels = source;
    steps[1] = (rmgui_recipe_step_t){.op = RMGUI_RECIPE_IMAGE, .image = &image,
        .source = {0, 0, 4, 4}, .shade_count = 1, .color = {{{255, 255, 255, 255}, 0, 0}}};
    assert(rmgui_recipe_paint_to(&record, &recipe, style, NULL, bounds, clip, NULL, &ink) == -1);
    assert(stream.status == RMGUI_TARGET_CAPACITY && memcmp(&ink, &unchanged, sizeof ink) == 0);
    assert(rmgui_target_submit(&stream, &fb, NULL, 0) != RMGUI_TARGET_OK);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    rmgui_target_discard(&stream);
    steps[1] = (rmgui_recipe_step_t){.op = RMGUI_RECIPE_CONTOURS,
        .vertices = vertices, .vertex_count = 3, .color = {{{255, 255, 255, 255}, 0, 0}}};
    rmgui_draw_crossing_t crossings[3];
    rmgui_recipe_scratch_t scratch = {crossings, 2};
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, &scratch, &ink) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0 && memcmp(&ink, &unchanged, sizeof ink) == 0);
    scratch.capacity = 3;
    stream = (rmgui_draw_stream_t){.commands = commands, .command_capacity = 64};
    record = rmgui_target_record(&stream, 96, 64);
    assert(rmgui_recipe_paint_to(&record, &recipe, style, NULL, bounds, clip, &scratch, &ink) == -1);
    assert(stream.status == RMGUI_TARGET_CAPACITY && memcmp(&ink, &unchanged, sizeof ink) == 0);
    assert(rmgui_target_submit(&stream, &fb, crossings, sizeof crossings) != RMGUI_TARGET_OK);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    rmgui_target_discard(&stream);
    recipe = (rmgui_recipe_t){NULL, 0};
    assert(rmgui_recipe_paint_to(&cpu, &recipe, style, NULL, bounds, clip, NULL, &ink) == 0);
    assert(memcmp(&ink, &style->text, sizeof ink) == 0 && memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
}

static void mapping_cases(rmgui_style_resolved_t *style)
{
    rmgui_recipe_step_t steps[4] = {
        {.op = RMGUI_RECIPE_FILL, .color = {{{10, 20, 30, 255}, 0, 0}}},
        {.op = RMGUI_RECIPE_FILL, .color = {{{40, 50, 60, 255}, 0, 0}}},
        {.op = RMGUI_RECIPE_FILL, .color = {{{70, 80, 90, 255}, 0, 0}}},
        {.op = RMGUI_RECIPE_FILL, .color = {{{100, 110, 120, 255}, 0, 0}}}
    };
    rmgui_recipe_t recipes[4] = {{&steps[0], 1}, {&steps[1], 1}, {&steps[2], 1}, {&steps[3], 1}};
    rmgui_recipe_part_t parts[] = {
        {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, 0, &recipes[0]},
        {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_HOVER, &recipes[1]},
        {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_PRESSED, &recipes[2]},
        {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_DISABLED, &recipes[3]}
    };
    rmgui_recipe_set_t set = {parts, 4};
    rmgui_fb_t fb = {96, 64, pixels[0]};
    rmgui_target_t cpu = rmgui_target_cpu(&fb);
    const rmgui_style_states_t states[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_DISABLED};
    const unsigned selected[] = {0, 1, 2, 1, 3};
    style->recipes = &set;
    for (size_t i = 0; i < sizeof states / sizeof states[0]; ++i) {
        memset(pixels[0], 0, sizeof pixels[0]);
        assert(rmgui_skin_paint_to(&cpu, style, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
            states[i], bounds, clip, 0, 0) == 1);
        assert(memcmp(pixels[0] + ((size_t)20 * 96 + 20) * 4, &steps[selected[i]].color[0].literal, 4) == 0);
    }
    steps[0].op = RMGUI_RECIPE_CONTOURS;
    steps[0].vertices = vertices; steps[0].vertex_count = 3;
    rmgui_draw_crossing_t crossings[3];
    rmgui_recipe_scratch_t scratch = {crossings, 3};
    style->recipe_scratch = &scratch; style->states = 0;
    memset(pixels[0], 43, sizeof pixels[0]); memset(pixels[1], 43, sizeof pixels[1]);
    rmgui_paint_box_to(&cpu, bounds, style);
    rmgui_fb_t other = {96, 64, pixels[1]};
    rmgui_target_t direct = rmgui_target_cpu(&other);
    assert(rmgui_recipe_paint_to(&direct, &recipes[0], style, NULL, bounds, clip, &scratch, NULL) == 0);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    steps[0].op = RMGUI_RECIPE_INK; steps[0].require = RMGUI_STYLE_STATE_HOVER;
    steps[0].exclude = RMGUI_STYLE_STATE_DISABLED;
    for (int i = 0; i < 3; ++i) {
        style->states = i == 0 ? 0 : i == 1 ? RMGUI_STYLE_STATE_HOVER :
            RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_DISABLED;
        rmgui_color_t ink;
        assert(rmgui_recipe_paint_to(&cpu, &recipes[0], style, NULL, bounds, clip, NULL, &ink) == 0);
        assert(memcmp(&ink, i == 1 ? &steps[0].color[0].literal : &style->text, sizeof ink) == 0);
    }
    style->recipe_scratch = NULL; style->recipes = NULL; style->states = 0;
}

static void registry_cases(rmgui_style_ext_t *ext, size_t id,
    rmgui_style_ext_resolved_t *properties, rmgui_style_resolved_t *style)
{
    rmgui_style_ext_class_t copy_classes[1];
    rmgui_style_ext_slot_t copy_slots[2];
    rmgui_style_ext_t copy;
    assert(rmgui_style_ext_init(&copy, copy_classes, 1, copy_slots, 2) == 0);
    assert(rmgui_style_ext_copy(&copy, ext) == 0);
    assert(copy.classes[0].recipes == ext->classes[0].recipes);
    rmgui_style_resolved_t saved_style = *style;
    rmgui_style_ext_resolved_t saved_properties = *properties;
    rmgui_style_ext_resolved_property_t saved_values[2];
    memcpy(saved_values, properties->properties, sizeof saved_values);
    properties->capacity = 1;
    assert(rmgui_style_resolve_recipes(rmgui_style_builtin(), ext, id, RMGUI_STYLE_CLASS_BUTTON,
        0, 16, 100, properties, style) == -1);
    assert(memcmp(style, &saved_style, sizeof *style) == 0);
    assert(properties->count == saved_properties.count && properties->class_id == saved_properties.class_id);
    assert(memcmp(properties->properties, saved_values, sizeof saved_values) == 0);
    *properties = saved_properties;
    assert(rmgui_style_resolve_recipes(rmgui_style_builtin(), ext, id, RMGUI_STYLE_CLASS_BUTTON,
        RMGUI_STYLE_STATE_ALL + 1u, 16, 100, properties, style) == -1);
    assert(memcmp(style, &saved_style, sizeof *style) == 0);
    assert(memcmp(properties, &saved_properties, sizeof *properties) == 0);
    assert(memcmp(properties->properties, saved_values, sizeof saved_values) == 0);
    assert(rmgui_style_ext_bind_recipes(&copy, id, NULL) == 0 && copy.classes[0].recipes == NULL);
    assert(ext->classes[0].recipes != NULL);
}

static void fill_lowering_cases(void)
{
    const rmgui_rect_t shapes[] = {{8, 8, 1, 1}, {8, 8, 7, 5},
        {8, 8, 40, 24}, {8, 8, 31, 33}};
    const rmgui_rect_t clips[] = {{0, 0, 96, 64}, {14, 12, 25, 17}, {0, 0, 0, 0}};
    const int radii[] = {-1, 0, 1, 8, 200};
    const unsigned char alphas[] = {0, 93, 255};
    rmgui_fb_t expected = {96, 64, pixels[0]}, actual = {96, 64, pixels[1]};
    rmgui_target_t cpu = rmgui_target_cpu(&actual);
    rmgui_style_resolved_t style = {0};
    rmgui_recipe_step_t step = {.op = RMGUI_RECIPE_FILL};
    rmgui_recipe_t recipe = {&step, 1};
    for (int scale = 100; scale <= 200; scale += 100)
    for (size_t shape = 0; shape < sizeof shapes / sizeof shapes[0]; ++shape)
    for (size_t radius = 0; radius < sizeof radii / sizeof radii[0]; ++radius)
    for (size_t crop = 0; crop < sizeof clips / sizeof clips[0]; ++crop)
    for (size_t alpha = 0; alpha < sizeof alphas / sizeof alphas[0]; ++alpha)
    for (int mode = RMGUI_DRAW_MODE_OVER; mode <= RMGUI_DRAW_MODE_ADD; ++mode) {
        style.scale_percent = scale;
        step.mode = (rmgui_draw_mode_t)mode;
        step.color[0].literal = (rmgui_color_t){80, 160, 240, alphas[alpha]};
        for (int i = 0; i < 4; ++i) step.radius[i].literal = radii[radius];
        int value = radii[radius] * scale / 100;
        rmgui_corner_radii_t corners = {value, value, value, value};
        memset(pixels[0], 43, sizeof pixels[0]); memset(pixels[1], 43, sizeof pixels[1]);
        assert(rmgui_draw_fill_rounded_corners(&expected, clips[crop], shapes[shape],
            corners, step.color[0].literal, step.mode) == 0);
        assert(rmgui_recipe_paint_to(&cpu, &recipe, &style, NULL, shapes[shape], clips[crop], NULL, NULL) == 0);
        assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
        memset(pixels[1], 43, sizeof pixels[1]);
        rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 64,
            .payload = payload, .payload_capacity = sizeof payload};
        rmgui_target_t record = rmgui_target_record(&stream, 96, 64);
        assert(rmgui_recipe_paint_to(&record, &recipe, &style, NULL, shapes[shape], clips[crop], NULL, NULL) == 0);
        assert(stream.command_count == 1 && commands[0].op == (mode == RMGUI_DRAW_MODE_OVER ?
            RMGUI_CMD_STROKE_ROUNDED : RMGUI_CMD_FILL_ROUNDED_CORNERS));
        assert(rmgui_target_submit(&stream, &actual, NULL, 0) == RMGUI_TARGET_OK);
        assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
    }
    style.scale_percent = 100; step.mode = RMGUI_DRAW_MODE_OVER;
    step.radius[0].literal = 2;
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 64,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t record = rmgui_target_record(&stream, 96, 64);
    assert(rmgui_recipe_paint_to(&record, &recipe, &style, NULL, bounds, clip, NULL, NULL) == 0);
    assert(stream.command_count == 1 && commands[0].op == RMGUI_CMD_FILL_ROUNDED_CORNERS);
    rmgui_target_discard(&stream);
    for (int i = 0; i < 4; ++i) step.radius[i].literal = 8;
    for (int extent = 65535; extent <= 65536; ++extent) {
        record = rmgui_target_record(&stream, 96, 64);
        assert(rmgui_recipe_paint_to(&record, &recipe, &style, NULL,
            (rmgui_rect_t){0, 0, extent, extent}, (rmgui_rect_t){0}, NULL, NULL) == 0);
        assert(stream.command_count == 1 && commands[0].op == (extent == 65535 ?
            RMGUI_CMD_STROKE_ROUNDED : RMGUI_CMD_FILL_ROUNDED_CORNERS));
        rmgui_target_discard(&stream);
    }
    record = rmgui_target_record(&stream, 96, 64);
    assert(rmgui_recipe_paint_to(&record, &recipe, &style, NULL,
        (rmgui_rect_t){0, 0, 0, 1}, clip, NULL, NULL) == 0);
    assert(stream.command_count == 1 && commands[0].op == RMGUI_CMD_FILL_ROUNDED_CORNERS);
    rmgui_target_discard(&stream);
}

static void premul_tile_cases(rmgui_style_resolved_t *style, rmgui_style_ext_resolved_t *properties)
{
    static unsigned char tile_px[4 * 4 * 4];
    rmgui_fb_t tile = {4, 4, tile_px}, a = {96, 64, pixels[0]}, b = {96, 64, pixels[1]};
    rmgui_target_t ta = rmgui_target_cpu(&a), tb = rmgui_target_cpu(&b);
    rmgui_recipe_step_t step = {.op = RMGUI_RECIPE_TILE_PREMUL, .image = &tile,
        .mode = RMGUI_DRAW_MODE_OVER, .origin_x = 1, .origin_y = 2};
    rmgui_recipe_t recipe = {&step, 1};
    const rmgui_rect_t part = {20, 14, 30, 20};
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        unsigned alpha = (unsigned)(x + 1) * 40, i = (unsigned)(y * 4 + x) * 4;
        tile_px[i] = (unsigned char)(200 * alpha / 255); tile_px[i + 1] = (unsigned char)(60 * alpha / 255);
        tile_px[i + 2] = (unsigned char)(30 * alpha / 255); tile_px[i + 3] = (unsigned char)alpha;
    }
    parity(&recipe, style, properties);
    /* Clipped phase equals the unclipped phase; outside the clip is untouched. */
    memset(pixels[0], 43, sizeof pixels[0]); memset(pixels[1], 43, sizeof pixels[1]);
    assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, clip, NULL, NULL) == 0);
    assert(rmgui_recipe_paint_to(&tb, &recipe, style, properties, bounds, part, NULL, NULL) == 0);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 96; ++x) {
        int in = x >= part.x && x < part.x + part.w && y >= part.y && y < part.y + part.h;
        const unsigned char *pa = pixels[0] + ((size_t)y * 96 + x) * 4, *pb = pixels[1] + ((size_t)y * 96 + x) * 4;
        if (in) assert(memcmp(pa, pb, 4) == 0);
        else assert(pb[0] == 43 && pb[1] == 43 && pb[2] == 43 && pb[3] == 43);
    }
    assert(memcmp(pixels[0] + ((size_t)20 * 96 + 24) * 4, (unsigned char[]){43, 43, 43, 43}, 4) != 0);
    {
        rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 64,
            .resources = resources, .resource_capacity = 8, .payload = payload, .payload_capacity = sizeof payload};
        rmgui_target_t record = rmgui_target_record(&stream, 96, 64);
        memcpy(pixels[0], pixels[1], sizeof pixels[0]);
        memset(pixels[1], 43, sizeof pixels[1]);
        assert(rmgui_recipe_paint_to(&record, &recipe, style, properties, bounds, part, NULL, NULL) == 0);
        assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&stream, &b, NULL, 0) == RMGUI_TARGET_OK);
        memset(pixels[0], 43, sizeof pixels[0]);
        assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, part, NULL, NULL) == 0);
        assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
        memset(pixels[0], 43, sizeof pixels[0]);
        assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, clip, NULL, NULL) == 0);
    }
    /* Same bytes as the premultiplied backdrop primitive with the anchored phase. */
    memset(pixels[1], 43, sizeof pixels[1]);
    rmgui_backdrop_tile(&b, bounds, &tile, 1, 2, RMGUI_DRAW_MODE_OVER);
    for (int y = bounds.y; y < bounds.y + bounds.h; ++y)
        assert(memcmp(pixels[0] + ((size_t)y * 96 + bounds.x) * 4,
            pixels[1] + ((size_t)y * 96 + bounds.x) * 4, (size_t)bounds.w * 4) == 0);
    /* Refusals leave the destination untouched. */
    memset(pixels[0], 43, sizeof pixels[0]); memcpy(pixels[1], pixels[0], sizeof pixels[0]);
    step.mode = (rmgui_draw_mode_t)99;
    assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, clip, NULL, NULL) == -1);
    step.mode = RMGUI_DRAW_MODE_OVER; step.source = (rmgui_rect_t){0, 0, 2, 2};
    assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, clip, NULL, NULL) == -1);
    step.source = (rmgui_rect_t){0}; step.image = NULL;
    assert(rmgui_recipe_paint_to(&ta, &recipe, style, properties, bounds, clip, NULL, NULL) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
}
int main(void)
{
    rmgui_style_ext_t ext;
    rmgui_style_resolved_t style;
    rmgui_style_ext_resolved_t properties = {.properties = props, .capacity = 2};
    size_t id;
    const rmgui_style_ext_property_t descriptors[] = {
        {"face", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}, {"radius", RMGUI_STYLE_EXT_LENGTH, 0, 100, NULL, 0}};
    const rmgui_style_ext_value_t defaults[] = {
        {.kind = RMGUI_STYLE_EXT_COLOR, .color = {99, 180, 240, 220}}, {.kind = RMGUI_STYLE_EXT_LENGTH, .integer = 6}};
    rmgui_fb_t image = {4, 4, source};
    memset(source, 180, sizeof source);
    rmgui_recipe_step_t step = {.color = {{{80, 180, 240, 200}, 0, 0}},
        .from = {32768, 32768}, .to = {65536, 65536}, .width = {2, 0, 0}, .blur = {7, 0, 0},
        .stops = stops, .stop_count = 3, .image = &image, .source = {0, 0, 4, 4},
        .patch = {{1, 1, 1, 1}, 1, 1, 0}, .shade_count = 1, .vertices = vertices, .vertex_count = 3};
    for (int i = 0; i < 4; ++i) step.radius[i].literal = i + 2;
    rmgui_recipe_t recipe = {&step, 1};
    rmgui_recipe_part_t part = {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, 0, &recipe};
    rmgui_recipe_set_t set = {&part, 1};
    assert(rmgui_style_ext_init(&ext, classes, 1, slots, 2) == 0);
    assert(rmgui_style_ext_register(&ext, "quest-card", descriptors, defaults, 2, &id) == 0);
    assert(rmgui_style_ext_bind_recipes(&ext, id, &set) == 0);
    assert(rmgui_style_resolve_recipes(rmgui_style_builtin(), &ext, id, RMGUI_STYLE_CLASS_BUTTON,
        0, 16, 100, &properties, &style) == 0);
    assert(style.recipes == &set && style.recipe_properties == &properties);
    for (int op = RMGUI_RECIPE_FILL; op <= RMGUI_RECIPE_INK; ++op) {
        step.op = (rmgui_recipe_op_t)op;
        parity(&recipe, &style, &properties);
    }
    step.op = RMGUI_RECIPE_FILL; step.color[0].use_property = 1;
    for (int i = 0; i < 4; ++i) { step.radius[i].use_property = 1; step.radius[i].property = 1; }
    parity(&recipe, &style, &properties);
    rmgui_fb_t fb = {96, 64, pixels[0]}; rmgui_target_t cpu = rmgui_target_cpu(&fb);
    memset(pixels[0], 0, sizeof pixels[0]);
    rmgui_paint_box_to(&cpu, bounds, &style);
    assert(pixels[0][((size_t)20 * 96 + 20) * 4] != 0);
    rmgui_recipe_step_t bad[2] = {step, step}; bad[1].width.literal = -1; bad[1].op = RMGUI_RECIPE_STROKE;
    rmgui_recipe_t invalid = {bad, 2};
    memcpy(pixels[1], pixels[0], sizeof pixels[0]);
    rmgui_color_t ink = {1, 2, 3, 4}, unchanged = ink;
    assert(rmgui_recipe_paint_to(&cpu, &invalid, &style, &properties, bounds, clip, NULL, &ink) == -1);
    assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0 && memcmp(&ink, &unchanged, sizeof ink) == 0);
    rmgui_recipe_part_t duplicates[] = {part, part}; rmgui_recipe_set_t duplicate = {duplicates, 2};
    assert(rmgui_style_ext_bind_recipes(&ext, id, &duplicate) == -1 && classes[0].recipes == &set);
    registry_cases(&ext, id, &properties, &style);
    refusal_cases(&style);
    mapping_cases(&style);
    premul_tile_cases(&style, &properties);
    for (int scale = 100; scale <= 200; scale += 50) {
        assert(rmgui_style_resolve_recipes(rmgui_style_builtin(), &ext, id, RMGUI_STYLE_CLASS_BUTTON,
            RMGUI_STYLE_STATE_DISABLED, 16, scale, &properties, &style) == 0);
        assert(rmgui_style_ext_get(&properties, 1)->integer == 6 * scale / 100);
        parity(&recipe, &style, &properties);
    }
    for (size_t i = 0; i < rmgui_skin_builtin_count(); ++i) for (int scale = 100; scale <= 200; scale += 100) {
        rmgui_skin_builtin_t *skin = rmgui_skin_builtin_create_scaled(rmgui_skin_builtin_name(i), rmgui_style_builtin(), scale, NULL, 0);
        assert(skin);
        assert(rmgui_style_resolve_with_skins(rmgui_style_builtin(), rmgui_skin_builtin_binding(skin), RMGUI_STYLE_CLASS_BUTTON, 0, 16, scale, &style) == 0);
        assert(rmgui_skin_recipe(&style, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, 0, 0, &step) == 0);
        memset(pixels[0], 43, sizeof pixels[0]); memset(pixels[1], 43, sizeof pixels[1]);
        rmgui_fb_t other = {96, 64, pixels[1]}; rmgui_target_t other_target = rmgui_target_cpu(&other);
        assert(rmgui_skin_paint_to(&cpu, &style, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, bounds, clip, 0, 0) == 1);
        assert(rmgui_recipe_paint_to(&other_target, &recipe, &style, NULL, bounds, clip, NULL, NULL) == 0);
        assert(memcmp(pixels[0], pixels[1], sizeof pixels[0]) == 0);
        parity(&recipe, &style, NULL);
        rmgui_skin_builtin_destroy(skin);
    }
    fill_lowering_cases();
    printf("recipe: %016llx\n", (unsigned long long)digest);
    return 0;
}
