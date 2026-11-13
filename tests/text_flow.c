#include <rmgui/rmgui.h>
#include "../rmgui/core/font_internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static rmgui_font_t font, other;
static rmgui_font_metrics_t metrics;
static rmgui_layout_t layout;
static rmgui_text_line_t lines[2][128];
static unsigned char pixels[320 * 512 * 4], reference[sizeof pixels];
static unsigned flows, kerns;
int __real_rmgui_text_flow_line_prefix(const char *, size_t, size_t, int, int,
    rmgui_text_measure_fn, rmgui_text_prefix_fn, const void *, rmgui_text_line_t *);
int __wrap_rmgui_text_flow_line_prefix(const char *text, size_t length,
    size_t offset, int px, int width, rmgui_text_measure_fn measure,
    rmgui_text_prefix_fn prefix, const void *ud, rmgui_text_line_t *line)
{
    ++flows;
    return __real_rmgui_text_flow_line_prefix(text, length, offset, px, width,
                                             measure, prefix, ud, line);
}
int __real_rmgui__font_face_kern(const rmgui_font_face_t *, int, int);
int __wrap_rmgui__font_face_kern(const rmgui_font_face_t *face, int first, int second)
{
    ++kerns;
    return __real_rmgui__font_face_kern(face, first, second);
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
    cached("AVATAR To WA", 24, 0);
    unsigned first = kerns;
    assert(first > 0);
    int w, h;
    assert(rmgui_font_metrics_measure_layout(&metrics, "AVATAR To WA", 24, 0, &w, &h) == 0);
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
    rmgui_layout_init(&layout);
    rmgui_font_metrics_init(&metrics, &font);
    rmgui_layout_set_text_measure(&layout, rmgui_font_metrics_measure_layout, &metrics);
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
    rmgui_layout_set_text_prefix(&layout, NULL);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_w == expected_w && snapshot->text_h == expected_h);
    rmgui_layout_set_text_prefix(&layout, rmgui_font_metrics_measure_prefix);
    assert(rmgui_layout_arrange(&layout, index, (rmgui_rect_t){0, 0, 60, 512}) == 0);
    snapshot = rmgui_layout_snapshot_node(&layout, index);
    assert(snapshot->text_line_count > 1 && snapshot->text_h % 15 == 0);
    node.text_lines[1] = node.text_lines[0];
    assert(rmgui_layout_update(&layout, index, &node) == -1);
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
    rmgui_font_fini(&font);
    assert(rmgui_font_init(&font, other_bytes, other_length) == 0);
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
