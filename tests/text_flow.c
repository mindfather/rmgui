#include <rmgui/rmgui.h>
#include "font_internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static rmgui_font_t font, other;
static rmgui_font_metrics_t metrics;
static rmgui_layout_t layout;
static RMGUI_LAYOUT_STORAGE(storage, 8, 0, 0, 0, 512, 32768, 16);
static rmgui_text_line_t lines[2][128];
static unsigned char pixels[320 * 512 * 4], reference[sizeof pixels];
static unsigned flows, kerns, tokens, advances;
int __real_rmgui_text_flow_line_prefix(const char *, size_t, size_t, int, int,
    rmgui_text_measure_fn, rmgui_text_prefix_fn, const void *, char *, size_t, rmgui_text_line_t *);
int __wrap_rmgui_text_flow_line_prefix(const char *text, size_t length,
    size_t offset, int px, int width, rmgui_text_measure_fn measure,
    rmgui_text_prefix_fn prefix, const void *ud, char *scratch,
    size_t scratch_capacity, rmgui_text_line_t *line)
{
    ++flows;
    return __real_rmgui_text_flow_line_prefix(text, length, offset, px, width,
                                             measure, prefix, ud, scratch, scratch_capacity, line);
}
int __real_rmgui__font_face_kern(const rmgui_font_face_t *, int, int);
int __wrap_rmgui__font_face_kern(const rmgui_font_face_t *face, int first, int second)
{
    ++kerns;
    return __real_rmgui__font_face_kern(face, first, second);
}
unsigned __real_rmgui__font_face_token(const rmgui_font_face_t *, unsigned);
unsigned __wrap_rmgui__font_face_token(const rmgui_font_face_t *face, unsigned cp)
{
    ++tokens;
    return __real_rmgui__font_face_token(face, cp);
}
int __real_rmgui__font_face_advance(const rmgui_font_face_t *, unsigned);
int __wrap_rmgui__font_face_advance(const rmgui_font_face_t *face, unsigned token)
{
    ++advances;
    return __real_rmgui__font_face_advance(face, token);
}
static unsigned char *load(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    assert(size > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *bytes = malloc((size_t)size);
    assert(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    assert(fclose(file) == 0);
    *length = (size_t)size;
    return bytes;
}
static int cached(const char *text, int px, int width)
{
    int w = -1, h = -1, expected_w, expected_h;
    assert(rmgui_font_measure_layout(metrics.font, text, px, width,
                                    &expected_w, &expected_h) == 0);
    assert(rmgui_font_metrics_measure_layout(&metrics, text, px, width, &w, &h) == 0);
    assert(w == expected_w && h == expected_h);
    return w;
}
static void cache_contract(void)
{
    rmgui_font_metrics_init(&metrics, &font);
    /* ASCII pairs kern from the face's table; a Latin-1 pair queries the face. */
    cached("\xc3\x80VATAR To W\xc3\x80", 24, 0);
    unsigned first = kerns;
    assert(first > 0);
    int w, h;
    assert(rmgui_font_metrics_measure_layout(&metrics, "\xc3\x80VATAR To W\xc3\x80", 24, 0,
                                            &w, &h) == 0);
    assert(kerns == first);
    cached("AVATAR To WA", 13, 0);
    assert(metrics.font_px == 13);
    metrics.font = &other;
    cached("AVATAR To WA", 13, 0);
    assert(metrics.cached_font == &other);
    metrics.font = &font;
    for (unsigned a = 32; a < 127; ++a)
        for (unsigned b = 32; b < 127; ++b) {
            char pair[] = {(char)a, (char)b, 0};
            cached(pair, 24, 0);
        }
    unsigned occupied = 0;
    for (unsigned i = 0; i < RMGUI_FONT_METRICS_PAIRS; ++i)
        occupied += metrics.pairs[i].valid != 0;
    assert(occupied <= RMGUI_FONT_METRICS_PAIRS && occupied > 0);
    cached("AVATAR To WA", 24, 0);
    cached("\xc3\x80V \xe2\x80\xa6\xf0\x9f\x98\x80\xe2\x80\x8d", 17, 15);
    cached("one\ntwo\n", 17, 0);
    cached("", 17, 100);
    rmgui_font_metrics_init(&metrics, &font);
    for (unsigned i = 0; i < RMGUI_FONT_METRICS_PAIRS; ++i)
        assert(metrics.pairs[i].valid == 0);
}
static void flow_contract(void)
{
    static char text[] = "AVATAR words wrap at blanks.\n\nA longer paragraph tests retained lines, "
        "spaces and trailing blanks. A_very_long_token_without_any_blank.\n";
    rmgui_layout_node_t node = {0}, got;
    assert(rmgui_layout_init(&layout, &storage.storage) == 0);
    rmgui_font_metrics_init(&metrics, &font);
    rmgui_layout_set_font_metrics(&layout, &metrics);
    node.id = 1;
    node.kind = RMGUI_LAYOUT_NODE_KIND_TEXT;
    node.text = text;
    node.font_px = 17;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    node.text_lines[0] = lines[0];
    node.text_lines[1] = lines[1];
    node.text_line_capacity = 128;
    size_t index;
    assert(rmgui_layout_add_root(&layout, &node, &index) == 0);
    assert(rmgui_layout_node_get(&layout, index, &got) == 0);
    assert(got.text_lines[0] == lines[0] && got.text_lines[1] == lines[1]);
    rmgui_fb_t fb = {320, 512, pixels};
    for (int width = 80; width <= 300; width += 11) {
        flows = 0;
        assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, width, 512}) == 0);
        const rmgui_layout_snapshot_node_t *snapshot = rmgui_layout_snapshot_node(&layout, index);
        assert(flows == snapshot->text_line_count);
        assert(snapshot->text_metrics == &metrics);
        int w, h;
        assert(rmgui_font_measure_layout(&font, text, 17, width, &w, &h) == 0);
        assert(snapshot->text_w == w && snapshot->text_h == h);
        assert(snapshot->text_line_count == (size_t)h / 19u);
        memset(pixels, 0, sizeof pixels);
        unsigned measured = flows;
        rmgui_paint_paragraph(&fb, &font, snapshot, text, 17, (rmgui_color_t){255, 255, 255, 255});
        assert(flows == measured);
        memcpy(reference, pixels, sizeof pixels);
        memset(pixels, 0, sizeof pixels);
        rmgui_layout_snapshot_node_t legacy = *snapshot;
        legacy.text_lines = NULL;
        legacy.text_metrics = NULL;
        rmgui_paint_paragraph(&fb, &font, &legacy, text, 17, (rmgui_color_t){255, 255, 255, 255});
        assert(flows > measured && memcmp(pixels, reference, sizeof pixels) == 0);
        flows = 0;
        assert(rmgui_layout_arrange(&layout, index,
                                    (rmgui_rect_t){3, 2, width, 512}) == 0);
        assert(flows == 0);
    }
    const rmgui_layout_snapshot_node_t *snapshot = rmgui_layout_snapshot_node(&layout, index);
    rmgui_layout_snapshot_node_t saved = *snapshot;
    rmgui_text_line_t saved_lines[128];
    memcpy(saved_lines, snapshot->text_lines, snapshot->text_line_count * sizeof saved_lines[0]);
    node.text_line_capacity = 1;
    assert(rmgui_layout_update(&layout, index, &node) == 0);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == -1);
    assert(memcmp(snapshot, &saved, sizeof saved) == 0);
    assert(memcmp(snapshot->text_lines, saved_lines,
                  snapshot->text_line_count * sizeof saved_lines[0]) == 0);
    node.text_line_capacity = 128;
    node.font_px = 13;
    text[0] = 'W';
    assert(rmgui_layout_update(&layout, index, &node) == 0);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    int expected_w = snapshot->text_w, expected_h = snapshot->text_h;
    rmgui_layout_set_text_binding(&layout, &(rmgui_layout_text_binding_t){
        .measure = rmgui_font_metrics_measure_layout, .userdata = &metrics, .metrics = &metrics});
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_w == expected_w && snapshot->text_h == expected_h);
    assert(snapshot->text_metrics == &metrics);
    rmgui_layout_set_font_metrics(&layout, &metrics);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_line_count > 1 && snapshot->text_h % 15 == 0);
    node.text_lines[1] = node.text_lines[0];
    assert(rmgui_layout_update(&layout, index, &node) == -1);
}

/* An adapter's userdata need not be (or contain) its snapshot paint cache. */
static int wrapped_measure(const void *ud, const char *text, int px, int width,
                           int *w, int *h)
{
    return rmgui_font_measure_layout(&font, text, px + *(const int *)ud, width, w, h);
}

static int wrapped_prefix(const void *ud, const char *text, size_t length,
                          size_t start, size_t end, int px, void *cursor,
                          int *w, int *h)
{
    return rmgui_font_measure_prefix(&font, text, length, start, end,
                                     px + *(const int *)ud, cursor, w, h);
}

static void explicit_binding_contract(void)
{
    static const char text[] = "AVAVAV AVAVAV AVAVAV AVAVAV";
    const int default_adjust = 0, node_adjust = 5;
    const rmgui_rect_t box = {0, 0, 80, 512};
    rmgui_layout_storage_t no_scratch = storage.storage;
    no_scratch.text_scratch = NULL;
    no_scratch.text_scratch_capacity = 0;
    assert(rmgui_layout_init(&layout, &no_scratch) == 0);
    rmgui_font_metrics_init(&metrics, &font);
    rmgui_layout_set_text_binding(&layout, &(rmgui_layout_text_binding_t){
        .measure = wrapped_measure, .prefix = wrapped_prefix,
        .userdata = &default_adjust, .metrics = &metrics});
    rmgui_layout_node_t node = {.id = 1, .kind = RMGUI_LAYOUT_NODE_KIND_TEXT,
        .text = text, .font_px = 17, .overflow = RMGUI_LAYOUT_OVERFLOW_WRAP,
        .text_measure_userdata = &node_adjust,
        .text_lines = {lines[0], lines[1]}, .text_line_capacity = 128};
    size_t index;
    assert(rmgui_layout_add_root(&layout, &node, &index) == 0);
    assert(rmgui_layout_arrange(&layout, index, box) == 0);
    const rmgui_layout_snapshot_node_t *published = rmgui_layout_snapshot_node(&layout, index);
    int w, h;
    assert(rmgui_font_measure_layout(&font, text, 22, box.w, &w, &h) == 0);
    assert(published->text_w == w && published->text_h == h);
    assert(published->text_metrics == &metrics && published->text_line_count > 1);
    const rmgui_text_line_t first = published->text_lines[0];

    /* Without a prefix provider, retained breaking needs caller scratch.
     * Rebinding and a refused pass must both preserve the published result. */
    rmgui_layout_set_text_binding(&layout, &(rmgui_layout_text_binding_t){
        .measure = wrapped_measure, .userdata = &default_adjust});
    assert(published->text_metrics == &metrics);
    assert(rmgui_layout_arrange(&layout, index, box) == -1);
    assert(rmgui_layout_snapshot_node(&layout, index) == published &&
           published->text_metrics == &metrics && published->text_h == h);
    assert(published->text_lines[0].end == first.end &&
           published->text_lines[0].height == first.height);

    /* Without retained lines, alignment uses the measure callback directly. */
    node.text_lines[0] = node.text_lines[1] = NULL;
    node.text_line_capacity = 0;
    node.text = "AV";
    node.text_align = RMGUI_LAYOUT_ALIGN_END;
    assert(rmgui_layout_update(&layout, index, &node) == 0);
    assert(rmgui_layout_arrange(&layout, index, box) == 0);
    published = rmgui_layout_snapshot_node(&layout, index);
    assert(!published->text_lines && !published->text_metrics);
    assert(rmgui_font_measure_layout(&font, node.text, 22, box.w, &w, &h) == 0);
    assert(published->text_x == box.w - w);
    rmgui_layout_reset(&layout);
}

static void draw_contract(void)
{
    static const char text[] = "AV To WA \xc3\x80V \xe2\x86\x90 "
        "\xf0\x9f\x98\x80\xe2\x80\x8d\xef\xb8\x8f \xf0\x80\x80Z";
    rmgui_rect_t clip = {3, 2, 300, 510};
    rmgui_color_t color = {240, 210, 190, 137};
    rmgui_fb_t fb = {320, 512, pixels};
    for (unsigned face = 0; face < 2; ++face) {
        rmgui_font_t *selected = face ? &other : &font;
        for (int px = 9; px <= 24; px += 3) {
            memset(pixels, 31, sizeof pixels);
            rmgui_font_draw(selected, &fb, clip, -2, 3, text,
                             sizeof text - 1u, px, color);
            memcpy(reference, pixels, sizeof pixels);
            memset(pixels, 31, sizeof pixels);
            rmgui_font_draw_with_metrics(selected, &metrics, &fb, clip, -2, 3,
                                         text, sizeof text - 1u, px, color);
            assert(memcmp(pixels, reference, sizeof pixels) == 0);
            assert(metrics.cached_font == selected && metrics.font_px == px);
            assert(metrics.font == &font);
        }
    }
    /* More codepoints than token slots: eviction must not change shaping. */
    const rmgui_font_face_t *face = rmgui__font_face(&font);
    float scale = rmgui__font_face_scale(face, 17.0f);
    rmgui__font_metrics_bind(&metrics, &font, face, 17);
    for (unsigned cp = 0x2190; cp < 0x2490; ++cp) {
        char utf8[] = {(char)(0xe0u | cp >> 12),
            (char)(0x80u | ((cp >> 6) & 63u)), (char)(0x80u | (cp & 63u))};
        rmgui_font_shaper_t plain, cached_shaper;
        rmgui_font_step_t a, b;
        rmgui__font_shaper_init(&plain, face, utf8, 0, sizeof utf8, scale);
        cached_shaper = plain;
        cached_shaper.metrics = &metrics;
        assert(rmgui__font_shaper_step(&plain, &a));
        assert(rmgui__font_shaper_step(&cached_shaper, &b));
        assert(a.slot == b.slot && a.advance == b.advance && a.next == b.next);
    }
    /* A fully warmed run performs no kern, cmap or hmetrics table lookup. */
    static const char warm[] = "AVAVAV\xe2\x86\x90";
    rmgui_font_metrics_init(&metrics, &font);
    int w, h;
    assert(rmgui_font_metrics_measure_layout(&metrics, warm, 17, 0, &w, &h) == 0);
    unsigned old_kerns = kerns, old_tokens = tokens, old_advances = advances;
    rmgui_font_draw_with_metrics(&font, &metrics, &fb, clip, 4, 4,
                                 warm, sizeof warm - 1u, 17, color);
    assert(kerns == old_kerns && tokens == old_tokens && advances == old_advances);

    static rmgui_draw_command_t commands[2][128];
    static rmgui_draw_resource_t resources[2][64];
    static unsigned char payload[2][32768];
    rmgui_draw_stream_t streams[2] = {{0}};
    for (unsigned i = 0; i < 2; ++i) {
        streams[i] = (rmgui_draw_stream_t){
            .commands = commands[i], .command_capacity = 128,
            .resources = resources[i], .resource_capacity = 64,
            .payload = payload[i], .payload_capacity = sizeof payload[i]};
        rmgui_target_t target = rmgui_target_record(&streams[i], 320, 512);
        assert(rmgui_font_prepare_to(&font, &target, text, sizeof text - 1u, 17) == 0);
        if (i == 0)
            rmgui_font_draw_to(&font, &target, clip, -2, 3, text,
                               sizeof text - 1u, 17, color);
        else
            rmgui_font_draw_with_metrics_to(&font, &metrics, &target, clip,
                -2, 3, text, sizeof text - 1u, 17, color);
        assert(rmgui_target_finish(&streams[i]) == RMGUI_TARGET_OK);
    }
    assert(streams[0].command_count == streams[1].command_count);
    assert(streams[0].payload_bytes == streams[1].payload_bytes);
    assert(memcmp(commands[0], commands[1],
                  streams[0].command_count * sizeof commands[0][0]) == 0);
    assert(memcmp(payload[0], payload[1], streams[0].payload_bytes) == 0);
    rmgui_target_discard(&streams[0]);
    rmgui_target_discard(&streams[1]);
}

static void retained_draw_contract(void)
{
    static const char text[] = "AVAVAV AVAVAV AVAVAV AVAVAV";
    assert(rmgui_layout_init(&layout, &storage.storage) == 0);
    rmgui_font_metrics_init(&metrics, &font);
    rmgui_font_metrics_t override;
    rmgui_font_metrics_init(&override, &other);
    rmgui_layout_set_font_metrics(&layout, &metrics);
    rmgui_layout_node_t node = {.id = 1, .kind = RMGUI_LAYOUT_NODE_KIND_TEXT,
        .text = text, .font_px = 17, .overflow = RMGUI_LAYOUT_OVERFLOW_WRAP,
        .text_measure_userdata = &override,
        .text_lines = {lines[0], lines[1]}, .text_line_capacity = 128};
    size_t index;
    assert(rmgui_layout_add_root(&layout, &node, &index) == 0);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 80, 512}) == 0);
    const rmgui_layout_snapshot_node_t *snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_metrics == &override);
    unsigned old_kerns = kerns, old_tokens = tokens, old_advances = advances;
    unsigned old_flows = flows;
    rmgui_fb_t fb = {320, 512, pixels};
    rmgui_paint_paragraph(&fb, &other, snapshot, text, 17,
                         (rmgui_color_t){255, 255, 255, 255});
    assert(flows == old_flows && kerns == old_kerns &&
           tokens == old_tokens && advances == old_advances);
    node.text_measure_userdata = NULL;
    assert(rmgui_layout_update(&layout, index, &node) == 0);
    rmgui_layout_set_font(&layout, &font);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 80, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_metrics == NULL);
}
static void uncapped_flow_contract(void)
{
    enum { LENGTH = 12000 };
    char *text = malloc(LENGTH + 1), *scratch = malloc(LENGTH + 1);
    rmgui_text_line_t exact, fallback, sentinel;
    assert(text && scratch);
    for (size_t i = 0; i < LENGTH; ++i)
        text[i] = i % 13 == 12 ? ' ' : 'A';
    text[LENGTH] = '\0';
    assert(rmgui_text_flow_line_prefix(text, LENGTH, 0, 17, 180,
        rmgui_font_measure_layout, rmgui_font_measure_prefix, &font,
        NULL, 0, &exact) == 0);
    assert(rmgui_text_flow_line(text, LENGTH, 0, 17, 180,
        rmgui_font_measure_layout, &font, scratch, LENGTH + 1, &fallback) == 0);
    assert(exact.end == fallback.end && exact.next == fallback.next && exact.width == fallback.width);
    memset(&sentinel, 0x5a, sizeof sentinel);
    fallback = sentinel;
    assert(rmgui_text_flow_line(text, LENGTH, 0, 17, 180,
        rmgui_font_measure_layout, &font, scratch, LENGTH, &fallback) == -1);
    assert(memcmp(&sentinel, &fallback, sizeof sentinel) == 0);
    assert(rmgui_layout_init(&layout, &storage.storage) == 0);
    rmgui_layout_set_font(&layout, &font);
    rmgui_layout_node_t node = {0};
    size_t index;
    node.id = 1; node.kind = RMGUI_LAYOUT_NODE_KIND_TEXT;
    node.text = text; node.font_px = 17; node.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    assert(rmgui_layout_add_root(&layout, &node, &index) == 0);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 180, 40}) == 0);
    const rmgui_layout_snapshot_node_t *snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_truncated && snapshot->text_ellipsis);
    size_t prefix_bytes = snapshot->text_bytes;
    rmgui_layout_set_text_binding(&layout, &(rmgui_layout_text_binding_t){
        .measure = rmgui_font_measure_layout, .userdata = &font});
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 180, 40}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_ellipsis && snapshot->text_bytes == prefix_bytes);
    rmgui_layout_reset(&layout);
    free(scratch);
    free(text);
}

static void field_font_replacement(const unsigned char *replacement, size_t length)
{
    char text[] = "AVATAR To WA";
    rmgui_field_t field = {0};
    rmgui_field_layout_t retained = {0}, fresh = {0};
    const rmgui_field_metrics_t field_metrics = {&font, 24, 28, 1, 100, 0, NULL};
    int old_width = rmgui_font_measure(&font, text, sizeof text - 1u, field_metrics.font_px);
    int new_width = rmgui_font_measure(&other, text, sizeof text - 1u, field_metrics.font_px);
    rmgui_rect_t box = {0, 0, old_width < new_width ? old_width : new_width, 12 * 28};

    assert(rmgui_field_bind(&field, text, sizeof text - 1u) == 0);
    assert(rmgui_field_layout(&field, &field_metrics, box, &retained) == 0);
    assert((retained.rows == 1) == (old_width <= box.w));
    unsigned laid_out = flows;
    assert(rmgui_field_layout(&field, &field_metrics, box, &retained) == 0);
    assert(flows == laid_out);

    rmgui_font_fini(&font);
    assert(rmgui_font_init(&font, replacement, length) == 0);
    rmgui_field_layout_invalidate(&retained);
    assert(rmgui_field_layout(&field, &field_metrics, box, &retained) == 0);
    assert(flows > laid_out && (retained.rows == 1) == (new_width <= box.w));
    assert(rmgui_field_layout(&field, &field_metrics, box, &fresh) == 0);
    assert(retained.rows == fresh.rows && retained.caret_in_view == fresh.caret_in_view &&
           retained.caret_x == fresh.caret_x && retained.caret_y == fresh.caret_y);
    laid_out = flows;
    assert(rmgui_field_layout(&field, &field_metrics, box, &retained) == 0);
    assert(flows == laid_out);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    size_t length, other_length;
    unsigned char *bytes = load(argv[1], &length);
    unsigned char *other_bytes = load(argv[2], &other_length);
    assert(rmgui_font_init(&font, bytes, length) == 0);
    assert(rmgui_font_init(&other, other_bytes, other_length) == 0);
    cache_contract();
    flow_contract();
    explicit_binding_contract();
    uncapped_flow_contract();
    draw_contract();
    retained_draw_contract();
    field_font_replacement(other_bytes, other_length);
    rmgui_font_metrics_init(&metrics, &font);
    cached("AVATAR To WA", 17, 100);
    rmgui_font_fini(&font);
    assert(rmgui_font_init(&font, bytes, length) == 0);
    rmgui_font_fini(&font);
    rmgui_font_fini(&other);
    free(bytes);
    free(other_bytes);
    puts("text flow: retained breaks, extents, bounded pair cache and pixels agree");
    return 0;
}
