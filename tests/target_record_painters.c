#include "button.h"
#include "field.h"
#include "window_frame.h"
#include "chart_plot.h"
#include "image.h"
#include "paint.h"
#include "skin.h"
#ifndef TARGET_RECORD_ORIGINAL
#include "draw_target.h"
#include "target_font.h"
#include "target_scroll.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 256
#define H 192
#define FRAME_BYTES ((size_t)W * H * 4)
#define COMMAND_CAP 65536
#define RESOURCE_CAP 4096

static int allocation_guard;
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void *__wrap_malloc(size_t n)
{
    CHECK(!allocation_guard);
    return __real_malloc(n);
}
void *__wrap_calloc(size_t n, size_t m)
{
    CHECK(!allocation_guard);
    return __real_calloc(n, m);
}
void *__wrap_realloc(void *p, size_t n)
{
    CHECK(!allocation_guard);
    return __real_realloc(p, n);
}

typedef struct {
    rmgui_fb_t *fb;
#ifndef TARGET_RECORD_ORIGINAL
    rmgui_target_t *target;
#endif
} paint_sink_t;

#ifdef TARGET_RECORD_ORIGINAL
#define PAINT(s, name, ...) name((s)->fb, __VA_ARGS__)
#else
#define PAINT(s, name, ...) do { \
    if ((s)->target != NULL) name##_to((s)->target, __VA_ARGS__); \
    else name((s)->fb, __VA_ARGS__); \
} while (0)
static rmgui_draw_command_t commands[COMMAND_CAP];
static rmgui_draw_resource_t resources[RESOURCE_CAP];
static union { max_align_t align; unsigned char bytes[16 * 1024 * 1024]; } payload;
static rmgui_draw_stream_t stream;

static rmgui_target_t reset(void)
{
    stream = (rmgui_draw_stream_t){.commands = commands, .command_capacity = COMMAND_CAP,
        .resources = resources, .resource_capacity = RESOURCE_CAP,
        .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
    return rmgui_target_record(&stream, W, H);
}
#endif

static rmgui_font_t font;
static const rmgui_rect_t all = {0, 0, W, H};
static unsigned char source_bytes[9 * 7 * 4], shape_bytes[5 * 6];
static rmgui_fb_t source = {9, 7, source_bytes};
static rmgui_mask_t shape = {5, 6, shape_bytes};
static char ascii[96];
static rmgui_skin_t skin_entry;
static rmgui_skin_bound_t skin_bound;
static rmgui_skin_binding_t skin_binding;

static unsigned char *load_font(const char *path, size_t *bytes)
{
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL && fseek(f, 0, SEEK_END) == 0);
    long n = ftell(f);
    CHECK(n > 0 && fseek(f, 0, SEEK_SET) == 0);
    unsigned char *data = malloc((size_t)n);
    CHECK(data != NULL && fread(data, 1, (size_t)n, f) == (size_t)n);
    CHECK(fclose(f) == 0);
    *bytes = (size_t)n;
    return data;
}

static rmgui_style_resolved_t style(rmgui_style_class_t class_id, int size)
{
    rmgui_style_resolved_t rs;
    CHECK(rmgui_style_resolve(rmgui_style_builtin(), class_id, 0, size, 100, &rs) == 0);
    return rs;
}

static void fixtures(void)
{
    for (size_t i = 0; i < sizeof source_bytes; ++i)
        source_bytes[i] = (unsigned char)(1 + (i * 41 + 3) % 255);
    for (size_t i = 0; i < sizeof shape_bytes; ++i)
        shape_bytes[i] = (unsigned char)(i * 29 + 11);
    for (int i = 0; i < 95; ++i) ascii[i] = (char)(32 + i);
    ascii[95] = '\0';
    skin_entry = (rmgui_skin_t){.sheet = "oracle", .source = {0, 0, 9, 7},
        .left = 2, .top = 1, .right = 2, .bottom = 2, .tier_percent = 100,
        .target = RMGUI_SKIN_TARGET_WINDOW, .part = RMGUI_SKIN_PART_CLOSE,
        .mode = RMGUI_SKIN_NINE_PATCH, .tint_kind = RMGUI_SKIN_TINT_LITERAL,
        .tint = {173, 229, 97, 181}};
    rmgui_skin_set_t set = {&skin_entry, 1};
    rmgui_skin_image_t image = {"oracle", &source};
    char error[256];
    CHECK(rmgui_skin_bind(&set, &image, 1, &skin_bound, 1, &skin_binding,
        error, sizeof error) == 0);
}

typedef struct {
    char text[128];
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    rmgui_field_metrics_t metrics;
    rmgui_rect_t rect, content;
} field_fixture_t;

static void field_init(field_fixture_t *f, const char *text, int size, rmgui_rect_t rect,
    const rmgui_style_resolved_t *rs)
{
    memset(f, 0, sizeof *f);
    CHECK(strlen(text) < sizeof f->text);
    memcpy(f->text, text, strlen(text) + 1);
    CHECK(rmgui_field_bind(&f->field, f->text, sizeof f->text - 1) == 0);
    f->rect = rect;
    f->content = rmgui_paint_content_box(rect,
        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));
    f->metrics = (rmgui_field_metrics_t){.font = &font, .font_px = size,
        .line_height = rmgui_font_line_height(size), .min_rows = 1, .scale_percent = 100};
    CHECK(rmgui_field_layout(&f->field, &f->metrics, f->content, &f->layout) == 0);
    CHECK(!f->layout.has_bar && f->field.caret == f->field.anchor);
}

static void button_scene(paint_sink_t *sink)
{
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_BUTTON, 14);
    rs.background.a = 137;
    rs.border.a = 179;
    PAINT(sink, rmgui_button_paint, &font, &rs, ((rmgui_rect_t){-3, 7, 151, 81}),
        ((rmgui_rect_t){5, 11, 137, 67}), "Button Wg\nwrapped label");
    rs.states = RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_PRESSED;
    PAINT(sink, rmgui_button_paint, &font, &rs, ((rmgui_rect_t){107, 91, 144, 61}),
        all, "disabled");
}

static void field_scene(paint_sink_t *sink)
{
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_TEXT_FIELD, 14);
    rs.background.a = 113;
    field_fixture_t f;
    field_init(&f, "Field Wg", 14, (rmgui_rect_t){7, 9, 237, 48}, &rs);
    const rmgui_field_action_t action[] = {{"+", RMGUI_FIELD_SLOT_LEAD, 0},
        {"x", RMGUI_FIELD_SLOT_TRAIL, 1}};
    const rmgui_field_actions_t actions = {action, 2};
    f.field.actions = &actions;
    CHECK(rmgui_field_layout(&f.field, &f.metrics, f.content, &f.layout) == 0);
    CHECK(!f.layout.has_bar);
    PAINT(sink, rmgui_field_paint, &font, &rs, f.rect, all, &f.field, &f.layout,
        RMGUI_FIELD_CARET_SHOWN);
    field_init(&f, "", 14, (rmgui_rect_t){11, 79, 231, 43}, &rs);
    f.field.hint = "hint Wg";
    PAINT(sink, rmgui_field_paint, &font, &rs, f.rect, all, &f.field, &f.layout,
        RMGUI_FIELD_CARET_HIDDEN);
}

static void field_glyph_scene(paint_sink_t *sink)
{
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_TEXT_FIELD, 14);
    for (int mode = 0; mode < 2; ++mode) {
        field_fixture_t f;
        field_init(&f, "Wg", 14, (rmgui_rect_t){9, 9 + mode * 82, 231, 65}, &rs);
        rmgui_field_glyphs_t glyphs = {0};
        rmgui_input_t in = {0};
        in.kind = RMGUI_INPUT_KIND_TEXT;
        in.u.text.utf8 = "ab";
        in.u.text.length = 2;
        rmgui_input_result_t result = rmgui_field_glyphs_input(&glyphs, &f.field,
            &f.layout, f.rect, &in);
        CHECK(result.repaint != 0 && glyphs.count > 0);
        in.kind = RMGUI_INPUT_KIND_KEY;
        in.u.key.key = RMGUI_INPUT_KEY_BACKSPACE;
        in.u.key.mods = 0;
        result = rmgui_field_glyphs_input(&glyphs, &f.field, &f.layout, f.rect, &in);
        CHECK(result.repaint != 0 && glyphs.count > 0);
        CHECK(rmgui_field_glyphs_step(&glyphs, 43) == 1);
        CHECK(rmgui_field_layout(&f.field, &f.metrics, f.content, &f.layout) == 0);
        CHECK(!f.layout.has_bar && f.field.caret == f.field.anchor);
        PAINT(sink, rmgui_field_glyphs_paint, &font, &rs, f.rect, all, &f.field,
            &f.layout, RMGUI_FIELD_CARET_SHOWN, &glyphs, (rmgui_field_glyphs_mode_t)mode);
    }
}

static void label_glyph_scene(paint_sink_t *sink)
{
    const rmgui_label_run_t runs[] = {{2, {211, 53, 99, 173}}, {4, {31, 229, 137, 181}}};
    rmgui_label_text_t before = {"Wg delete", 9, runs, 2, {173, 91, 233, 151}};
    rmgui_label_text_t after = {"Wg added", 8, runs, 2, {173, 91, 233, 151}};
    for (int mode = 0; mode < 2; ++mode) {
        rmgui_label_glyphs_t glyphs = {0};
        CHECK(rmgui_label_glyphs_note(&glyphs, &before, &after) == 0);
        CHECK(glyphs.count > 0 && rmgui_label_glyphs_step(&glyphs, 47) == 1);
        PAINT(sink, rmgui_label_glyphs_paint, &font,
            ((rmgui_rect_t){7, 13 + mode * 79, 231, 71}), all, 14, 97,
            &after, &glyphs, (rmgui_field_glyphs_mode_t)mode);
    }
}

static void window_scene(paint_sink_t *sink)
{
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_WINDOW, 14);
    rmgui_window_frame_window_t window;
    const char *title = "Window Wg title that must ellipsize";
    int width = rmgui_font_measure(&font, title, strlen(title), rs.font_px);
    CHECK(rmgui_window_frame_arrange(&rs, (rmgui_rect_t){3, 5, 248, 177}, width,
        RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
        RMGUI_WINDOW_FRAME_MAXIMIZABLE | RMGUI_WINDOW_FRAME_RESIZABLE, 0, &window) == 0);
    CHECK(window.card_radius == 0 && window.title.w > 0 && window.close_button.w > 0);
    rs.skin = &skin_binding;
    PAINT(sink, rmgui_window_frame_paint, &font, &rs, &window,
        ((rmgui_rect_t){6, 8, 242, 170}), title, NULL);
}

static void chart_scene(paint_sink_t *sink)
{
    rmgui_chart_sample_t slots[16];
    rmgui_chart_series_t series;
    rmgui_chart_series_init(&series, slots, 16);
    const int values[] = {9, 87, 31, 72, 12, 93, 51, 21};
    for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i)
        CHECK(rmgui_chart_series_push(&series, (uint32_t)i * 13, values[i]) == 0);
    rmgui_chart_view_t view = {0, 100, 0, 90};
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_CHART, 14);
    rs.series[0] = (rmgui_color_t){219, 43, 151, 131};
    for (unsigned mode = 1; mode <= 3; ++mode)
        PAINT(sink, rmgui_chart_plot_samples, ((rmgui_rect_t){3, 4 + (int)mode * 44, 247, 40}),
            ((rmgui_rect_t){9, 3, 231, 181}), &view, &rs, &series, 0, mode);
}

static void image_scene(paint_sink_t *sink)
{
    for (int nearest = 0; nearest < 2; ++nearest) {
        rmgui_layout_snapshot_node_t node = {0};
        node.visible = 1;
        node.rect = (rmgui_rect_t){5 + nearest * 119, 7, 119, 171};
        node.clip = (rmgui_rect_t){9, 11, 231, 163};
        node.image_rect = (rmgui_rect_t){1 + nearest * 119, 3, 129, 181};
        node.image_clip = (rmgui_rect_t){7, 9, 239, 169};
        node.image_scale = nearest ? 2 : 0;
        node.corner_radius = 29;
        node.shape = &shape;
        PAINT(sink, rmgui_image_paint, &source, &node,
            ((rmgui_rect_t){11, 13, 229, 157}), ((rmgui_color_t){173, 229, 97, 181}));
    }
}

static void stress_scene(paint_sink_t *sink, int field)
{
    for (int size = 12; size <= 32; ++size)
        for (int i = 1; i < 95; ++i) {
            char text[2] = {ascii[i], '\0'};
            rmgui_rect_t rect = {3 + i * 17 % 137, 2 + i * 11 % 83, 103, 73};
            if (field) {
                rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_TEXT_FIELD, size);
                rs.background.a = 7;
                field_fixture_t f;
                field_init(&f, text, size, rect, &rs);
                rmgui_field_glyphs_t glyphs = {0};
                PAINT(sink, rmgui_field_glyphs_paint, &font, &rs, f.rect, all,
                    &f.field, &f.layout, RMGUI_FIELD_CARET_HIDDEN, &glyphs,
                    RMGUI_FIELD_GLYPHS_LAND);
            } else {
                rmgui_label_text_t label = {text, 1, NULL, 0, {173, 41, 229, 139}};
                PAINT(sink, rmgui_label_glyphs_paint, &font, rect, all, size, 0,
                    &label, NULL, RMGUI_FIELD_GLYPHS_LAND);
            }
        }
    for (int i = 0; i < 2; ++i) {
        char text[2] = {"Wg"[i], '\0'};
        if (field) {
            rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_TEXT_FIELD, 600);
            rs.background.a = 7;
            field_fixture_t f;
            field_init(&f, text, 600, (rmgui_rect_t){-95, -185, 1000, 1000}, &rs);
            rmgui_field_glyphs_t glyphs = {0};
            PAINT(sink, rmgui_field_glyphs_paint, &font, &rs, f.rect, all,
                &f.field, &f.layout, RMGUI_FIELD_CARET_HIDDEN, &glyphs, RMGUI_FIELD_GLYPHS_WIPE);
        } else {
            rmgui_label_text_t large = {text, 1, NULL, 0, {213, 99, 47, 193}};
            PAINT(sink, rmgui_label_glyphs_paint, &font, ((rmgui_rect_t){-95, -185, 1000, 1000}),
                all, 600, 0, &large, NULL, RMGUI_FIELD_GLYPHS_WIPE);
        }
    }
}

static void field_stress_scene(paint_sink_t *sink) { stress_scene(sink, 1); }
static void label_stress_scene(paint_sink_t *sink) { stress_scene(sink, 0); }

typedef struct { const char *name; void (*paint)(paint_sink_t *); int stress, animated; } scene_t;
static const scene_t scenes[] = {
    {"button", button_scene, 0, 0},
    {"field", field_scene, 0, 0},
    {"field_glyphs", field_glyph_scene, 0, 1},
    {"label_glyphs", label_glyph_scene, 0, 1},
    {"window_frame", window_scene, 0, 0},
    {"chart_plot_samples", chart_scene, 0, 0},
    {"image_nearest_filtered", image_scene, 0, 0},
    {"field_glyphs_eviction", field_stress_scene, 1, 0},
    {"label_glyphs_eviction", label_stress_scene, 1, 0}
};

static void save_frame(const char *dir, const char *name, const unsigned char *bytes)
{
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/%s.rgba", dir, name);
    CHECK(n > 0 && (size_t)n < sizeof path);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL && fwrite(bytes, 1, FRAME_BYTES, f) == FRAME_BYTES);
    CHECK(fclose(f) == 0);
}

#ifndef TARGET_RECORD_ORIGINAL
static void released(size_t count)
{
    for (size_t i = 0; i < count; ++i) CHECK(resources[i].borrowed == NULL);
}

static size_t op_count(rmgui_target_op_t op)
{
    size_t n = 0;
    for (size_t i = 0; i < stream.command_count; ++i) n += commands[i].op == op;
    return n;
}

static void metadata(const scene_t *scene)
{
    size_t glyphs = 0, glyph_bytes = 0, pinned = 0;
    for (size_t i = 0; i < stream.resource_count; ++i) {
        if (resources[i].kind == RMGUI_RESOURCE_GLYPH) {
            ++glyphs;
            glyph_bytes += resources[i].bytes;
        } else if (resources[i].kind == RMGUI_RESOURCE_PINNED_RGBA ||
                   resources[i].kind == RMGUI_RESOURCE_PINNED_MASK) ++pinned;
    }
    CHECK(stream.command_count > 0 && stream.status == RMGUI_TARGET_OK);
    if (scene->stress) {
        CHECK(glyphs > 1536 && stream.glyph_placements > 1536);
        size_t oversized = 0;
        for (size_t i = 0; i < stream.resource_count; ++i) {
            if (resources[i].kind != RMGUI_RESOURCE_GLYPH || resources[i].pixel_size != 600)
                continue;
            int seen = 0;
            for (size_t j = 0; j < stream.command_count && !seen; ++j) {
                if (commands[j].op != RMGUI_CMD_GLYPH_RUN) continue;
                rmgui_target_array_args_t run;
                memcpy(&run, commands[j].data, sizeof run);
                const rmgui_target_glyph_t *placed = (const void *)(stream.payload + run.offset);
                for (int k = 0; k < run.count; ++k) seen |= placed[k].resource == i;
            }
            CHECK(seen);
            ++oversized;
        }
        CHECK(oversized == 2);
    }
    if (strcmp(scene->name, "window_frame") == 0) {
        CHECK(op_count(RMGUI_CMD_VGRAD) > 0 && op_count(RMGUI_CMD_GLYPH_RUN) > 0);
        CHECK(op_count(RMGUI_CMD_NINE) > 0 && op_count(RMGUI_CMD_PIXEL) > 0);
    }
    if (strcmp(scene->name, "chart_plot_samples") == 0)
        CHECK(op_count(RMGUI_CMD_AA_LINE) > 0 && op_count(RMGUI_CMD_VLINE) > 0);
    if (strcmp(scene->name, "image_nearest_filtered") == 0)
        CHECK(op_count(RMGUI_CMD_COMPOSITE) == 2 && pinned == 2);
    printf("%s commands=%zu command_bytes=%zu payload_bytes=%zu resources=%zu "
        "resource_metadata_bytes=%zu pinned=%zu unique_glyphs=%zu glyph_bytes=%zu placements=%zu\n",
        scene->name, stream.command_count, stream.command_count * sizeof commands[0],
        stream.payload_bytes, stream.resource_count, stream.resource_count * sizeof resources[0],
        pinned, glyphs, glyph_bytes, stream.glyph_placements);
}

static void refusals(void)
{
    rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_TEXT_FIELD, 14);
    for (int animated = 0; animated < 2; ++animated) {
        field_fixture_t f;
        field_init(&f, "Selection Wg", 14, (rmgui_rect_t){9, 7, 229, 61}, &rs);
        rmgui_input_t in = {0};
        in.kind = RMGUI_INPUT_KIND_KEY;
        in.u.key.key = RMGUI_INPUT_KEY_HOME;
        in.u.key.mods = RMGUI_INPUT_MOD_SHIFT;
        rmgui_input_result_t result = rmgui_field_input(&f.field, &f.layout, f.rect, &in);
        CHECK(result.repaint != 0 && f.field.caret != f.field.anchor);
        CHECK(rmgui_field_layout(&f.field, &f.metrics, f.content, &f.layout) == 0);
        rmgui_target_t target = reset();
        CHECK(rmgui_font_prepare_to(&font, &target, ascii, 95, 14) == 0);
        rmgui_fb_blit_to(&target, &source, 1, 1);
        unsigned char bytes[FRAME_BYTES], expected[FRAME_BYTES];
        memset(bytes, 53, sizeof bytes);
        memcpy(expected, bytes, sizeof bytes);
        rmgui_fb_t fb = {W, H, bytes}, oracle = {W, H, expected};
        rmgui_fb_blit(&oracle, &source, 1, 1);
        if (animated) {
            rmgui_field_glyphs_t glyphs = {0};
            rmgui_field_glyphs_paint(&oracle, &font, &rs, f.rect, all,
                &f.field, &f.layout, RMGUI_FIELD_CARET_SHOWN, &glyphs, RMGUI_FIELD_GLYPHS_LAND);
        } else rmgui_field_paint(&oracle, &font, &rs, f.rect, all,
            &f.field, &f.layout, RMGUI_FIELD_CARET_SHOWN);
        allocation_guard = 1;
        if (animated) {
            rmgui_field_glyphs_t glyphs = {0};
            rmgui_field_glyphs_paint_to(&target, &font, &rs, f.rect, all,
                &f.field, &f.layout, RMGUI_FIELD_CARET_SHOWN, &glyphs, RMGUI_FIELD_GLYPHS_LAND);
        } else rmgui_field_paint_to(&target, &font, &rs, f.rect, all,
            &f.field, &f.layout, RMGUI_FIELD_CARET_SHOWN);
        CHECK(stream.status == RMGUI_TARGET_OK);
        CHECK(op_count(RMGUI_CMD_INVERT) > 0);
        size_t count = stream.resource_count;
        CHECK(rmgui_target_submit(&stream, &fb, NULL, 0) == RMGUI_TARGET_OK);
        allocation_guard = 0;
        CHECK(memcmp(bytes, expected, sizeof bytes) == 0);
        released(count);
        rmgui_target_discard(&stream);
        CHECK(stream.resource_count == 0 && stream.command_count == 0);
    }
    rmgui_target_t target = reset();
    allocation_guard = 1;
    rmgui_font_draw_to(&font, &target, all, 1, 1, "W", 1, 14, (rmgui_color_t){1, 2, 3, 255});
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_REFUSED);
    CHECK(strcmp(stream.operation, "glyph coverage not prepared") == 0);
    rmgui_target_discard(&stream);
    rmgui_scroll_t scroll = {0};
    target = reset();
    rmgui_scroll_paint_styled_to(&target, &scroll, all, &rs);
    CHECK(stream.status == RMGUI_TARGET_OK && stream.command_count == 0);
    rmgui_target_discard(&stream);
    allocation_guard = 0;
    puts("selection inversion static/animated byte_exact, atomic release, unprepared glyph and absent scrollbar PASS");
}
#endif

int main(int argc, char **argv)
{
    CHECK(argc == 4 && strcmp(argv[1], "--direct") == 0);
    fixtures();
    for (size_t scene_index = 0; scene_index < sizeof scenes / sizeof scenes[0]; ++scene_index) {
        const scene_t *scene = &scenes[scene_index];
        size_t font_bytes;
        unsigned char *font_data = load_font(argv[3], &font_bytes);
        CHECK(rmgui_font_init(&font, font_data, font_bytes) == 0);
        unsigned char a[FRAME_BYTES], b[FRAME_BYTES];
        for (size_t i = 0; i < sizeof a; ++i) a[i] = (unsigned char)(1 + (i * 37 + 13) % 255);
        memcpy(b, a, sizeof a);
        rmgui_fb_t direct = {W, H, a};
        paint_sink_t cpu = {.fb = &direct};
#ifndef TARGET_RECORD_ORIGINAL
        rmgui_target_t target = reset();
        int first = scene->stress ? 12 : 14;
        int last = scene->stress ? 32 : scene->animated ? 21 : 14;
        if (strcmp(scene->name, "chart_plot_samples") != 0 &&
            strcmp(scene->name, "image_nearest_filtered") != 0)
            for (int size = first; size <= last; ++size)
                CHECK(rmgui_font_prepare_to(&font, &target, ascii, 95, size) == 0);
        if (scene->stress) CHECK(rmgui_font_prepare_to(&font, &target, "Wg", 2, 600) == 0);
        size_t prepared_resources = stream.resource_count;
        size_t prepared_bytes = stream.payload_bytes;
#endif
        scene->paint(&cpu);
        CHECK(rmgui_font_dropped_glyphs(&font) == 0);
        save_frame(argv[2], scene->name, a);
#ifndef TARGET_RECORD_ORIGINAL
        paint_sink_t record = {.target = &target};
        allocation_guard = 1;
        scene->paint(&record);
        CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
        allocation_guard = 0;
        if (scene->stress) {
            /* Recording captures nothing: payload grows only by run placements. */
            size_t placed = prepared_bytes + stream.glyph_placements * sizeof(rmgui_target_glyph_t);
            CHECK(stream.resource_count == prepared_resources && stream.payload_bytes >= placed &&
                stream.payload_bytes < placed + _Alignof(rmgui_target_glyph_t));
        }
        metadata(scene);
        size_t count = stream.resource_count;
#endif
        rmgui_font_fini(&font);
        free(font_data);
#ifndef TARGET_RECORD_ORIGINAL
        rmgui_fb_t replay = {W, H, b};
        allocation_guard = 1;
        CHECK(rmgui_target_submit(&stream, &replay, NULL, 0) == RMGUI_TARGET_OK);
        allocation_guard = 0;
        CHECK(memcmp(a, b, sizeof a) == 0);
        released(count);
        printf("%s direct=record_replay byte_exact PASS (font/cache invalidated)\n", scene->name);
#endif
    }
#ifndef TARGET_RECORD_ORIGINAL
    size_t font_bytes;
    unsigned char *font_data = load_font(argv[3], &font_bytes);
    CHECK(rmgui_font_init(&font, font_data, font_bytes) == 0);
    refusals();
    rmgui_font_fini(&font);
    free(font_data);
#endif
    return 0;
}
