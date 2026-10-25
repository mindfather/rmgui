#include "button.h"
#include "field.h"
#include "target_font.h"
#include "target_layer.h"
#include "window_frame.h"
#include "chart_plot.h"
#include "image.h"
#include "paint.h"
#include "target_scroll.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

static unsigned char painter_replayed[W * H * 4];

static void painter_clone(recording_t *dst, const recording_t *src)
{
    dst->stream = src->stream;
    memcpy(dst->commands, src->commands, src->stream.command_count * sizeof *src->commands);
    memcpy(dst->resources, src->resources, src->stream.resource_count * sizeof *src->resources);
    memcpy(dst->payload.bytes, src->payload.bytes, src->stream.payload_bytes);
    dst->stream.commands = dst->commands;
    dst->stream.resources = dst->resources;
    dst->stream.payload = dst->payload.bytes;
}

static void painter_background(void)
{
    for (size_t i = 0; i < W * H; ++i)
        memcpy(expected + i * 4, &background, 4);
}

static unsigned char *painter_font_bytes(size_t *length)
{
    FILE *file = fopen("assets/fonts/NotoSans-Regular.ttf", "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    long bytes = ftell(file);
    CHECK(bytes > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *data = malloc((size_t)bytes);
    CHECK(data != NULL);
    CHECK(fread(data, 1, (size_t)bytes, file) == (size_t)bytes);
    CHECK(fclose(file) == 0);
    *length = (size_t)bytes;
    return data;
}

static size_t painter_coverage(const recording_t *record, size_t placements)
{
    const rmgui_draw_stream_t *stream = &record->stream;
    size_t keys = 0, glyph_commands = 0;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *glyph_resource = &record->resources[i];
        if (glyph_resource->kind != RMGUI_RESOURCE_GLYPH) continue;
        CHECK(glyph_resource->identity != 0 && glyph_resource->bytes != 0);
        CHECK(glyph_resource->bytes ==
            (size_t)glyph_resource->width * (size_t)glyph_resource->height);
        CHECK(glyph_resource->offset <= stream->payload_bytes);
        CHECK(glyph_resource->bytes <= stream->payload_bytes - glyph_resource->offset);
        for (size_t j = 0; j < i; ++j) {
            const rmgui_draw_resource_t *other = &record->resources[j];
            CHECK(other->kind != RMGUI_RESOURCE_GLYPH ||
                other->identity != glyph_resource->identity ||
                other->glyph != glyph_resource->glyph ||
                other->pixel_size != glyph_resource->pixel_size);
        }
        size_t uses = 0;
        for (size_t j = 0; j < stream->command_count; ++j)
            uses += record->commands[j].op == RMGUI_CMD_GLYPH &&
                record->commands[j].resource == i;
        CHECK(uses > 1);
        ++keys;
    }
    for (size_t i = 0; i < stream->command_count; ++i)
        glyph_commands += record->commands[i].op == RMGUI_CMD_GLYPH;
    CHECK(glyph_commands == placements && stream->glyph_placements == placements);
    printf("COVERAGE painter keys=%zu placements=%zu captured_once_per_key=PASS\n",
        keys, placements);
    return keys;
}

static int painter_compare(const char *name, const recording_t *child,
    unsigned class_id)
{
    rmgui_replay_stats_t previous=rmgui_replay_stats(replay);
    size_t commands = gpu_record.stream.command_count;
    size_t resources = gpu_record.stream.resource_count;
    size_t placements = gpu_record.stream.glyph_placements;
    size_t child_resources = child != NULL ? child->stream.resource_count : 0;
    if (child != NULL) {
        commands += child->stream.command_count;
        resources += child_resources;
        placements += child->stream.glyph_placements;
    }
    size_t parent_resources = gpu_record.stream.resource_count;
    painter_clone(&cpu_record, &gpu_record);
    if (child != NULL) {
        painter_clone(&cpu_child, child);
        for (size_t i = 0; i < cpu_record.stream.resource_count; ++i)
            if (cpu_record.resources[i].kind == RMGUI_RESOURCE_SUBSTREAM &&
                cpu_record.resources[i].borrowed == &child->stream)
                cpu_record.resources[i].borrowed = &cpu_child.stream;
    }
    for (size_t i = 0; i < W * H; ++i)
        memcpy(painter_replayed + i * 4, &background, 4);
    rmgui_fb_t cpu = {W, H, painter_replayed};
    CHECK(rmgui_target_finish(&cpu_record.stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_target_submit(&cpu_record.stream, &cpu, scratch, sizeof scratch) == RMGUI_TARGET_OK);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    rmgui_replay_result_t code = rmgui_replay_prepare(replay, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
    if (code != RMGUI_REPLAY_OK) {
        printf("FAIL %s prepare=%d (direct painter comparison not exercised)\n", name, (int)code);
        return 0;
    }
    CHECK(consume_output(replay) == RMGUI_REPLAY_OK);
    rmgui_replay_stats_t stats = rmgui_replay_stats(replay);
    printf("PAINTER %s commands=%zu resources=%zu placements=%zu instances=%zu/%zu "
        "uploads=%zu/%zu glyph_uploads=%zu resource_limit=%zu atlas=%dx%d glyph_limit=%zu "
        "draws=%zu state_changes=%zu draws_total=%zu submissions_total=%zu state_changes_total=%zu\n",
        name, commands, resources, placements,
        stats.instances, replay_capacity.instances, stats.upload_bytes,
        replay_capacity.upload_bytes, stats.glyph_upload_bytes, replay_capacity.resources,
        replay_capacity.atlas_width, replay_capacity.atlas_height, replay_capacity.glyphs,
        stats.draws-previous.draws,stats.state_changes-previous.state_changes,
        stats.draws, stats.submissions, stats.state_changes);
    CHECK(released(&gpu_record, parent_resources));
    if (child != NULL) CHECK(released(child, child_resources));
    char comparison[160];
    (void)snprintf(comparison, sizeof comparison, "%s/direct", name);
    int direct = compare_pixels(comparison, class_id);
    memcpy(expected, painter_replayed, sizeof expected);
    (void)snprintf(comparison, sizeof comparison, "%s/cpu-record-replay", name);
    int recorded = compare_pixels(comparison, class_id);
    return direct && recorded;
}

static rmgui_style_resolved_t painter_button_style(int size, rmgui_style_states_t states)
{
    rmgui_style_resolved_t style;
    CHECK(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_BUTTON,
        states, size, 100, &style) == 0);
    CHECK(style.skin == NULL && style.font_px == size && style.line_height > 0);
    return style;
}

static void painter_button(rmgui_font_t *font)
{
    static const char text[] = "GoGo";
    const rmgui_rect_t rect = {5, 9, 54, 34}, clip = {7, 11, 49, 29};
    for (int disabled = 0; disabled < 2; ++disabled) {
        rmgui_style_resolved_t style = painter_button_style(13,
            disabled ? RMGUI_STYLE_STATE_DISABLED : RMGUI_STYLE_STATE_PRESSED);
        painter_background();
        rmgui_fb_t oracle = {W, H, expected};
        rmgui_button_paint(&oracle, font, &style, rect, clip, text);
        rmgui_target_t target = reset(&gpu_record, W, H);
        CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, style.font_px) == 0);
        size_t bytes = gpu_record.stream.payload_bytes;
        CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, style.font_px) == 0);
        CHECK(gpu_record.stream.payload_bytes == bytes);
        rmgui_button_paint_to(&target, font, &style, rect, clip, text);
        CHECK(painter_coverage(&gpu_record, 4) == 2);
        result(disabled ? "painter/button-disabled-direct" : "painter/button-pressed-direct",
            painter_compare(disabled ? "painter/button-disabled-direct" :
                "painter/button-pressed-direct", NULL, TOL_PAINTER));
    }
}

static void painter_label(rmgui_font_t *font)
{
    static const char text[] = "AgAg";
    const rmgui_label_run_t runs[] = {{2, {229, 91, 53, 173}}};
    const rmgui_label_text_t label = {text, sizeof text - 1, runs, 1, {47, 211, 173, 201}};
    const rmgui_rect_t clip = {5, 2, 49, 51};
    painter_background();
    rmgui_fb_t oracle = {W, H, expected};
    rmgui_target_t target = reset(&gpu_record, W, H);
    CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, 12) == 0);
    CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, 18) == 0);
    for (int row = 0; row < 2; ++row) {
        int size = row == 0 ? 12 : 18;
        rmgui_rect_t rect = {3, 3 + row * 24, 56, 25};
        rmgui_label_glyphs_paint(&oracle, font, rect, clip, size, 0,
            &label, NULL, RMGUI_FIELD_GLYPHS_WIPE);
        rmgui_label_glyphs_paint_to(&target, font, rect, clip, size, 0,
            &label, NULL, RMGUI_FIELD_GLYPHS_WIPE);
    }
    CHECK(painter_coverage(&gpu_record, 8) == 4);
    result("painter/label-multisize-runs-direct", painter_compare("painter/label-multisize-runs-direct", NULL, TOL_PAINTER));
}

static void painter_transformed_layer(rmgui_font_t *font)
{
    enum { CHILD_W = 44, CHILD_H = 26 };
    static const char text[] = "GoGo";
    unsigned char pixels[CHILD_W * CHILD_H * 4] = {0};
    rmgui_fb_t surface = {CHILD_W, CHILD_H, pixels}, oracle = {W, H, expected};
    const rmgui_rect_t child_rect = {1, 1, CHILD_W - 2, CHILD_H - 2};
    const rmgui_rect_t child_clip = {0, 0, CHILD_W, CHILD_H};
    const rmgui_rect_t rect = {9, 14, CHILD_W, CHILD_H}, clip = {4, 5, 55, 46};
    rmgui_style_resolved_t style = painter_button_style(11, RMGUI_STYLE_STATE_HOVER);
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    transform.scale_x_q16 = 73728;
    transform.scale_y_q16 = 57344;
    transform.rotation_turns_q16 = 4096;
    transform.offset_x_q16 = 16384;
    transform.offset_y_q16 = -24576;
    transform.opacity = 187;
    transform.filter = RMGUI_LAYER_FILTER_NEAREST;
    painter_background();
    rmgui_button_paint(&surface, font, &style, child_rect, child_clip, text);
    rmgui_layer_t layer = {0};
    CHECK(rmgui_layer_composite(&layer, &oracle, &surface, rect, clip, &transform, NULL) == 0);
    rmgui_target_t parent = reset(&gpu_record, W, H);
    rmgui_target_t child = reset(&gpu_child, CHILD_W, CHILD_H);
    CHECK(rmgui_font_prepare_to(font, &child, text, sizeof text - 1, style.font_px) == 0);
    rmgui_button_paint_to(&child, font, &style, child_rect, child_clip, text);
    CHECK(painter_coverage(&gpu_child, 4) == 2);
    CHECK(rmgui_layer_composite_to(&parent, &child, rect, clip, &transform, NULL) == 0);
    CHECK(gpu_record.stream.command_count == 1 && gpu_record.commands[0].op == RMGUI_CMD_LAYER);
    CHECK(gpu_record.stream.resource_count == 1 &&
        gpu_record.resources[0].kind == RMGUI_RESOURCE_SUBSTREAM &&
        gpu_record.resources[0].borrowed == &gpu_child.stream);
    result("painter/transformed-button-layer-direct",
        painter_compare("painter/transformed-button-layer-direct", &gpu_child, TOL_PAINTER));
}

static void painter_pressure_fixture(rmgui_font_t *font)
{
    static const char text[] = "ABCABC";
    const rmgui_label_text_t label = {text, sizeof text - 1, NULL, 0, {237, 193, 43, 211}};
    const rmgui_rect_t clip = {0, 0, W, H};
    const rmgui_rect_t prefix = {0, 0, W, H};
    const rmgui_color_t prefix_color = {37, 19, 113, 83};
    painter_background();
    rmgui_fb_t oracle = {W, H, expected};
    rmgui_draw_fill_rect(&oracle, prefix, prefix_color);
    rmgui_target_t target = reset(&gpu_record, W, H);
    for (int row = 0; row < 3; ++row) {
        int size = 9 + row * 4;
        CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, size) == 0);
        size_t bytes = gpu_record.stream.payload_bytes;
        CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, size) == 0);
        CHECK(gpu_record.stream.payload_bytes == bytes);
    }
    rmgui_draw_fill_rect_to(&target, prefix, prefix_color);
    for (int row = 0; row < 3; ++row) {
        int size = 9 + row * 4;
        rmgui_rect_t rect = {1, 1 + row * 16, W - 2, 23};
        rmgui_label_glyphs_paint(&oracle, font, rect, clip, size, 0,
            &label, NULL, RMGUI_FIELD_GLYPHS_WIPE);
        rmgui_label_glyphs_paint_to(&target, font, rect, clip, size, 0,
            &label, NULL, RMGUI_FIELD_GLYPHS_WIPE);
    }
    CHECK(painter_coverage(&gpu_record, 18) == 9);
    CHECK(gpu_record.commands[0].op == RMGUI_CMD_RECT);
}

static void painter_pressure(rmgui_font_t *font)
{
    rmgui_replay_t *saved = replay, *small = NULL;
    rmgui_replay_desc_t saved_capacity = replay_capacity;
    rmgui_replay_desc_t desc = {.instances = 128, .resources = 16,
        .upload_bytes = 65536, .atlas_width = 128, .atlas_height = 128, .glyphs = 8,
        .resource_width = 128, .resource_height = 128};
    CHECK(rmgui_replay_create(&small, &desc) == RMGUI_REPLAY_OK);
    replay = small;
    replay_capacity = desc;
    painter_label(font);
    painter_pressure_fixture(font);
    size_t resources = gpu_record.stream.resource_count;
    CHECK(resources > desc.glyphs);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    rmgui_replay_stats_t before = rmgui_replay_stats(small);
    size_t draws = traced_draws;
    rmgui_replay_result_t code = rmgui_replay_prepare(small, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
    printf("PAINTER painter/same-frame-pressure commands=%zu resources=%zu placements=%zu "
        "instances_limit=%zu uploads_limit=%zu resources_limit=%zu atlas=%dx%d glyph_limit=%zu "
        "prepare=%d expected=%d\n", gpu_record.stream.command_count, resources,
        gpu_record.stream.glyph_placements, desc.instances, desc.upload_bytes, desc.resources,
        desc.atlas_width, desc.atlas_height, desc.glyphs, (int)code,
        (int)RMGUI_REPLAY_STORAGE_EXHAUSTED);
    result("painter/same-frame-pressure-rejected", code == RMGUI_REPLAY_STORAGE_EXHAUSTED);
    result("painter/pressure-zero-GPU-prefix", traced_draws == draws);
    result("painter/pressure-committed-counters-unchanged", stats_equal(before, rmgui_replay_stats(small)));
    result("painter/pressure-resources-released", released(&gpu_record, resources));
    CHECK(consume_output(small) == RMGUI_REPLAY_STATE);
    result("painter/pressure-failed-consume-zero-draws", traced_draws == draws);
    result("painter/pressure-failed-consume-counters-unchanged", stats_equal(before, rmgui_replay_stats(small)));
    rmgui_replay_release(small);
    desc.glyphs = 9;
    CHECK(rmgui_replay_create(&small, &desc) == RMGUI_REPLAY_OK);
    replay = small;
    replay_capacity = desc;
    painter_pressure_fixture(font);
    result("painter/same-frame-fitting-direct", painter_compare("painter/same-frame-fitting-direct", NULL, TOL_PAINTER_AA));
    painter_pressure_fixture(font);
    gpu_record.stream.command_count=1;
    size_t negative_draws=traced_draws;
    int match=painter_compare("negative/painter-fitting-drop-text",NULL,TOL_PAINTER_AA);
    result("negative/painter-fitting-drop-text",match==0 && traced_draws>negative_draws);
    rmgui_replay_release(small);
    replay = saved;
    replay_capacity = saved_capacity;
}

static rmgui_style_resolved_t painter_style(rmgui_style_class_t class_id, int size)
{
    rmgui_style_resolved_t style;
    CHECK(rmgui_style_resolve(rmgui_style_builtin(), class_id, 0, size, 100, &style) == 0);
    return style;
}

static void painter_window(rmgui_font_t *font)
{
    static const char title[] = "GoGo window";
    rmgui_style_resolved_t style = painter_style(RMGUI_STYLE_CLASS_WINDOW, 10);
    rmgui_window_frame_window_t window;
    int width = rmgui_font_measure(font, title, sizeof title - 1, style.font_px);
    CHECK(rmgui_window_frame_arrange(&style, (rmgui_rect_t){1, 1, 62, 54}, width,
        RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
        RMGUI_WINDOW_FRAME_MAXIMIZABLE | RMGUI_WINDOW_FRAME_RESIZABLE, 0, &window) == 0);
    CHECK(window.close_button.w > 0 && window.minimize_button.w > 0);
    painter_background();
    rmgui_fb_t cpu = {W, H, expected};
    rmgui_target_t target = reset(&gpu_record, W, H);
    CHECK(rmgui_font_prepare_to(font, &target, title, sizeof title - 1, style.font_px) == 0);
    CHECK(rmgui_font_prepare_to(font, &target, "...", 3, style.font_px) == 0);
    rmgui_window_frame_paint(&cpu, font, &style, &window, (rmgui_rect_t){0, 0, W, H}, title, NULL);
    rmgui_window_frame_paint_to(&target, font, &style, &window,
        (rmgui_rect_t){0, 0, W, H}, title, NULL);
    result("painter/window-caption-controls", painter_compare("painter/window-caption-controls", NULL, TOL_PAINTER));
}

static void painter_field(rmgui_font_t *font)
{
    char text[32] = "GoGo";
    rmgui_field_t field = {0};
    CHECK(rmgui_field_bind(&field, text, sizeof text - 1) == 0);
    rmgui_style_resolved_t style = painter_style(RMGUI_STYLE_CLASS_TEXT_FIELD, 11);
    rmgui_rect_t rect = {2, 4, 60, 46}, clip = {0, 0, W, H};
    rmgui_rect_t content = rmgui_paint_content_box(rect,
        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &style));
    rmgui_field_metrics_t metrics = {.font = font, .font_px = style.font_px,
        .line_height = rmgui_font_line_height(style.font_px), .min_rows = 1, .scale_percent = 100};
    rmgui_field_layout_t layout;
    CHECK(rmgui_field_layout(&field, &metrics, content, &layout) == 0);
    CHECK(!layout.has_bar);
    painter_background();
    rmgui_fb_t cpu = {W, H, expected};
    rmgui_target_t target = reset(&gpu_record, W, H);
    CHECK(rmgui_font_prepare_to(font, &target, text, strlen(text), style.font_px) == 0);
    rmgui_field_paint(&cpu, font, &style, rect, clip, &field, &layout, RMGUI_FIELD_CARET_SHOWN);
    rmgui_field_paint_to(&target, font, &style, rect, clip, &field, &layout, RMGUI_FIELD_CARET_SHOWN);
    result("painter/text-field", painter_compare("painter/text-field", NULL, TOL_PAINTER));
}

static void painter_scrollbar(void)
{
    rmgui_scroll_t scroll = {.axes = RMGUI_SCROLL_AXES_BOTH,
        .scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS, .scale_percent = 100};
    rmgui_scroll_layout(&scroll, 192, 224, (rmgui_rect_t){2, 2, 59, 51});
    CHECK(rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_Y, 73) == 1);
    rmgui_style_resolved_t style = painter_style(RMGUI_STYLE_CLASS_SCROLLBAR, 11);
    painter_background();
    rmgui_fb_t cpu = {W, H, expected};
    rmgui_target_t target = reset(&gpu_record, W, H);
    rmgui_scroll_paint_styled(&cpu, &scroll, (rmgui_rect_t){4, 3, 54, 48}, &style);
    rmgui_scroll_paint_styled_to(&target, &scroll, (rmgui_rect_t){4, 3, 54, 48}, &style);
    result("painter/scrollbar", painter_compare("painter/scrollbar", NULL, TOL_PAINTER));
}

static void painter_ramp(void)
{
    rmgui_nine_patch_t patch = {{2, 1, 2, 2}, 1, 1, 0};
    painter_background();
    rmgui_fb_t cpu = {W, H, expected};
    rmgui_target_t direct = rmgui_target_cpu(&cpu), target = reset(&gpu_record, W, H);
    rmgui_rect_t clip = {3, 2, 58, 51}, src = {0, 0, 8, 7};
    CHECK(rmgui__draw_nine_patch_ramp_to(&direct, clip, (rmgui_rect_t){-2, 4, 61, 23},
        &source, src, &patch, 125, color, tint) == 0);
    CHECK(rmgui__draw_nine_patch_ramp_to(&target, clip, (rmgui_rect_t){-2, 4, 61, 23},
        &source, src, &patch, 125, color, tint) == 0);
    CHECK(rmgui__draw_nine_patch_bevel_to(&direct, clip, (rmgui_rect_t){7, 29, 56, 23},
        &source, src, &patch, 150, color, background, tint) == 0);
    CHECK(rmgui__draw_nine_patch_bevel_to(&target, clip, (rmgui_rect_t){7, 29, 56, 23},
        &source, src, &patch, 150, color, background, tint) == 0);
    result("painter/ninepatch-ramp", painter_compare("painter/ninepatch-ramp", NULL, TOL_PAINTER_IMAGE));
}

static void painter_emoji(rmgui_font_t *font, const unsigned char *data)
{
    static const char text[] = "\xe2\x98\x83 \xf0\x9f\x98\x80\xe2\x80\x8d\xef\xb8\x8f ok";
    static const unsigned codepoints[] = {0x2603, 0x1f600};
    stbtt_fontinfo face;
    CHECK(stbtt_InitFont(&face, data, stbtt_GetFontOffsetForIndex(data, 0)));
    for (size_t i = 0; i < sizeof codepoints / sizeof *codepoints; ++i) {
        int glyph_id = stbtt_FindGlyphIndex(&face, (int)codepoints[i]);
        int outline = glyph_id != 0 && !stbtt_IsGlyphEmpty(&face, glyph_id);
        printf("FONT shipping=assets/fonts/NotoSans-Regular.ttf codepoint=U+%04X cmap=%d outline=%d rendering=%s\n",
            codepoints[i], glyph_id, outline, outline ? "face-outline" : "shipping-missing-glyph-fallback");
    }
    painter_background();
    rmgui_fb_t cpu = {W, H, expected};
    rmgui_target_t target = reset(&gpu_record, W, H);
    CHECK(rmgui_font_prepare_to(font, &target, text, sizeof text - 1, 12) == 0);
    uint64_t generation = 0;
    for (size_t i = 0; i < gpu_record.stream.resource_count; ++i) {
        const rmgui_draw_resource_t *resource = &gpu_record.resources[i];
        if (resource->kind != RMGUI_RESOURCE_GLYPH) continue;
        CHECK(resource->identity != 0);
        if (generation == 0) generation = resource->identity;
        CHECK(resource->identity == generation);
    }
    CHECK(generation != 0);
    printf("FONT shipping-face-generation=%llu\n", (unsigned long long)generation);
    rmgui_font_draw(font, &cpu, (rmgui_rect_t){0, 0, W, H}, 3, 14, text, sizeof text - 1, 12, color);
    rmgui_font_draw_to(font, &target, (rmgui_rect_t){0, 0, W, H}, 3, 14, text, sizeof text - 1, 12, color);
    result("painter/emoji-shipping-face", painter_compare("painter/emoji-shipping-face", NULL, TOL_PAINTER));
}

static void painter_tests(void)
{
    size_t length;
    unsigned char *data = painter_font_bytes(&length);
    rmgui_font_t font;
    CHECK(rmgui_font_init(&font, data, length) == 0);
    painter_button(&font);
    painter_label(&font);
    painter_transformed_layer(&font);
    painter_pressure(&font);
    painter_window(&font);
    painter_field(&font);
    painter_scrollbar();
    painter_ramp();
    painter_emoji(&font, data);
    rmgui_font_fini(&font);
    free(data);
}
