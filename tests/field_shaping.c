/* Actual field events exercise the opt-in seam, not just the shaping helpers.
 * A host adapter uses real face glyphs with deterministic advances and an fi
 * cluster, so legacy measurement/painting cannot accidentally satisfy it. */
#include <rmgui/field.h>
#include <rmgui/draw_target.h>
#include <rmgui/text_shape.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP 128u
#define PX 14
#define LINE 21
#define W 240
#define H 120

typedef struct {
    uint32_t codepoints[CAP];
    size_t offsets[CAP + 1], clusters[CAP + 1], visual[CAP];
    uint8_t levels[CAP];
    rmgui_bidi_work_t bidi[CAP];
    const rmgui_font_t *fonts[CAP];
    rmgui_fallback_run_t runs[CAP];
    rmgui_shaped_glyph_t shaped[CAP], scratch[CAP];
    rmgui_text_glyph_t glyphs[CAP];
    rmgui_text_shaped_line_t lines[CAP];
    rmgui_text_shape_storage_t storage;
    rmgui_text_options_t options;
} workspace_t;

static rmgui_font_t font, alternate;
static workspace_t main_work, auxiliary_work, reference_work;
static rmgui_field_t field;
static rmgui_field_layout_t layout;
static rmgui_field_metrics_t metrics;
static rmgui_rect_t box, selected[CAP], candidate;
static char bytes[256], preedit[64];
static unsigned host_calls;
static uint32_t digest = UINT32_C(2166136261);

static int host_shape(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count)
{
    rmgui_shaped_glyph_t glyphs[CAP];
    size_t n, used = 0;
    (void)user;
    ++host_calls;
    if (rmgui_shaper_simple(NULL, run, glyphs, CAP, &n) != 0) return -1;
    for (size_t i = 0; i < n; ++i) {
        rmgui_shaped_glyph_t g = glyphs[i];
        g.advance_x = 10;
        if (i + 1 < n && g.codepoint == 'f' && glyphs[i + 1].codepoint == 'i') {
            g.end = glyphs[++i].end;
            g.codepoint = 0; /* Keep the real f glyph, with a host cluster. */
            g.advance_x = 13;
        }
        glyphs[used++] = g;
    }
    if (output != NULL) {
        if (capacity < used) return -1;
        memcpy(output, glyphs, used * sizeof *output);
    }
    *count = used;
    return 0;
}

static const rmgui_shaper_t shaper = {host_shape, NULL};

static void setup_workspace(workspace_t *w)
{
    memset(w, 0, sizeof *w);
    w->storage = (rmgui_text_shape_storage_t){
        .codepoints = w->codepoints, .offsets = w->offsets,
        .clusters = w->clusters, .visual = w->visual, .levels = w->levels,
        .bidi = w->bidi, .fonts = w->fonts, .runs = w->runs, .capacity = CAP,
        .shaped = w->shaped, .scratch = w->scratch, .glyphs = w->glyphs,
        .glyph_capacity = CAP, .lines = w->lines, .line_capacity = CAP
    };
    w->options = (rmgui_text_options_t){.paragraph = RMGUI_BIDI_AUTO,
        .shaper = &shaper, .storage = &w->storage};
}

static void candidate_rect(void *context, rmgui_rect_t rect)
{
    (void)context;
    candidate = rect;
}

static const rmgui_host_t host = {.text_input_rect = candidate_rect};

static void init(const char *text, int width, int height)
{
    setup_workspace(&main_work);
    setup_workspace(&auxiliary_work);
    setup_workspace(&reference_work);
    memset(&field, 0, sizeof field);
    memset(&layout, 0, sizeof layout);
    strcpy(bytes, text);
    field.text_options = &main_work.options;
    field.auxiliary_text_options = &auxiliary_work.options;
    field.selection_rects = selected;
    field.selection_rect_capacity = CAP;
    field.preedit = preedit;
    field.preedit_capacity = sizeof preedit;
    field.multiline = 1;
    field.host = &host;
    metrics = (rmgui_field_metrics_t){&font, PX, LINE, 1, 100, 5, NULL};
    box = (rmgui_rect_t){8, 7, width, height};
    assert(rmgui_field_bind(&field, bytes, sizeof bytes - 1) == 0);
    assert(field.text_options == &main_work.options);
    assert(field.auxiliary_text_options == &auxiliary_work.options);
    assert(field.selection_rects == selected && field.affinity == RMGUI_TEXT_AFFINITY_AFTER);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
}

static rmgui_input_result_t send(rmgui_input_t in)
{
    return rmgui_field_input(&field, &layout, box, &in);
}

static void key(rmgui_input_key_t value, unsigned mods)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = value;
    in.u.key.mods = mods;
    assert(send(in).consumed);
}

static void click(int x, int y, unsigned mods)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    in.u.pointer.mods = mods;
    in.u.pointer.clicks = 1;
    assert(send(in).consumed);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(send(in).consumed);
}

static void hash_number(unsigned value)
{
    for (unsigned i = 0; i < 4; ++i) {
        digest = (digest ^ (value & 255u)) * UINT32_C(16777619);
        value >>= 8;
    }
}

static void caret_and_input(void)
{
    init("fiX", 180, 2 * LINE);
    key(RMGUI_INPUT_KEY_HOME, 0);
    key(RMGUI_INPUT_KEY_RIGHT, 0);
    assert(field.caret == 2 && field.anchor == 2 && layout.caret_x == 13);
    key(RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_SHIFT);
    assert(field.caret == 3 && field.anchor == 2 && layout.selection_rect_count == 1);
    assert(selected[0].x == 13 && selected[0].w == 10);
    key(RMGUI_INPUT_KEY_LEFT, 0);
    assert(field.caret == 2 && field.anchor == 2);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_TEXT};
    in.u.text.utf8 = "!"; in.u.text.length = 1;
    assert(send(in).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(strcmp(bytes, "fi!X") == 0 && field.caret == 3 && layout.valid);
    assert(layout.shaped.glyph_count == 3 && layout.caret_x == 23);
    assert(candidate.x == box.x + 23 && candidate.h == LINE);
    key(RMGUI_INPUT_KEY_BACKSPACE, 0);
    assert(strcmp(bytes, "fiX") == 0 && layout.shaped.glyph_count == 2);
    hash_number(field.caret); hash_number((unsigned)layout.shaped.width);

    init("\xd7\x90\xd7\x91", 180, LINE);
    key(RMGUI_INPUT_KEY_HOME, 0);
    assert(layout.caret_x == 20);
    key(RMGUI_INPUT_KEY_LEFT, 0); /* AUTO is visual in the RTL run. */
    assert(field.caret == 2 && layout.caret_x == 10);
    key(RMGUI_INPUT_KEY_RIGHT, 0);
    assert(field.caret == 0 && layout.caret_x == 20);
    main_work.options.caret_policy = RMGUI_TEXT_CARET_LOGICAL;
    rmgui_field_layout_invalidate(&layout);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    key(RMGUI_INPUT_KEY_RIGHT, 0);
    assert(field.caret == 2 && layout.caret_x == 10);
    key(RMGUI_INPUT_KEY_LEFT, 0);
    assert(field.caret == 0 && layout.caret_x == 20);
    hash_number(field.caret); hash_number((unsigned)layout.caret_x);
}

static void selection_and_click(void)
{
    init("ab \xd7\x90\xd7\x91 cd", 180, 2 * LINE);
    main_work.options.caret_policy = RMGUI_TEXT_CARET_LOGICAL;
    rmgui_field_layout_invalidate(&layout);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    key(RMGUI_INPUT_KEY_HOME, 0);
    for (unsigned i = 0; i < 4; ++i) key(RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_SHIFT);
    assert(field.anchor == 0 && field.caret == 5);
    assert(layout.selection_rect_count == 2);
    assert(selected[0].x == 0 && selected[0].w == 30);
    assert(selected[1].x == 40 && selected[1].w == 10);
    size_t a, b;
    assert(rmgui_field_selection(&field, &a, &b) == 0 && a == 0 && b == 5);
    size_t expected;
    rmgui_text_affinity_t affinity;
    assert(rmgui_text_hit(&layout.shaped, 39, 0, &expected, &affinity) == 0);
    click(box.x + 39, box.y + 3, 0);
    assert(field.caret == expected && field.affinity == affinity && field.anchor == expected);
    int x, y;
    assert(rmgui_text_caret(&layout.shaped, expected, affinity, &x, &y) == 0);
    assert(layout.caret_x == x && layout.caret_y == 0);
    click(box.x + 1, box.y + 3, RMGUI_INPUT_MOD_SHIFT);
    assert(field.anchor == expected && field.caret == 0 && layout.selection_rect_count != 0);
    rmgui_input_t drag = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS};
    drag.u.pointer.x = box.x + 1; drag.u.pointer.y = box.y + 3;
    assert(send(drag).captured);
    drag.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    drag.u.pointer.x = box.x + 49;
    assert(send(drag).captured && field.anchor == 0);
    assert(field.caret == 3 || field.caret == 5);
    drag.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    (void)send(drag);
    hash_number((unsigned)layout.selection_rect_count);
}

static void wrapping_and_scroll(void)
{
    init("fi fi fi fi fi fi fi fi", 31, 2 * LINE);
    assert(layout.rows > 2 && layout.has_bar && layout.caret_in_view && layout.first > 0);
    rmgui_text_shaped_t reference;
    assert(rmgui_text_shape(&font, bytes, strlen(bytes), PX, layout.wrap_w,
        &reference_work.options, &reference) == 0);
    assert(layout.rows == reference.line_count);
    for (unsigned i = 0; i < layout.count; ++i) {
        const rmgui_text_shaped_line_t *line = &reference.lines[layout.base + i];
        assert(layout.row[i].start == line->start && layout.row[i].end == line->end);
        assert(layout.row[i].width == line->width);
    }
    key(RMGUI_INPUT_KEY_HOME, 0);
    assert(layout.first == 0 && layout.caret_row == 0);
    key(RMGUI_INPUT_KEY_DOWN, 0);
    assert(layout.caret_row == 1 && field.nav_set && layout.caret_x == field.nav_x);
    key(RMGUI_INPUT_KEY_UP, 0);
    assert(layout.caret_row == 0 && layout.caret_x == field.nav_x);
    rmgui_input_t wheel = {.kind = RMGUI_INPUT_KIND_WHEEL};
    wheel.u.wheel.x = box.x + 2; wheel.u.wheel.y = box.y + 2;
    wheel.u.wheel.notches_y = 1;
    assert(send(wheel).consumed && field.view_explicit && layout.first > 0);
    size_t offset;
    rmgui_text_affinity_t affinity;
    assert(rmgui_text_hit(&layout.shaped, 2, layout.shaped.lines[layout.first].y,
        &offset, &affinity) == 0);
    click(box.x + 2, box.y + 2, 0);
    assert(field.caret == offset && field.affinity == affinity && !field.view_explicit);
    hash_number(layout.rows); hash_number(layout.first); hash_number(field.caret);
}

static void retained_window(void)
{
    char text[121];
    for (unsigned i = 0; i < 40; ++i) memcpy(text + i * 3, "fi\n", 3);
    text[120] = '\0';
    init(text, 31, 2 * LINE);
    assert(layout.rows == 41 && layout.rows > RMGUI_FIELD_ROWS_CAP);
    assert(layout.caret_row == 40 && layout.first == 39 && layout.base > 0);
    key(RMGUI_INPUT_KEY_HOME, 0);
    assert(layout.first == 0 && layout.base == 0 && layout.count == RMGUI_FIELD_ROWS_CAP);
    for (unsigned i = 0; i < 38; ++i) key(RMGUI_INPUT_KEY_DOWN, 0);
    assert(layout.caret_row == 38 && layout.first == 37 && layout.base == 36);
    assert(field.caret == 114 && layout.caret_x == 0);
    key(RMGUI_INPUT_KEY_HOME, 0);
    key(RMGUI_INPUT_KEY_END, RMGUI_INPUT_MOD_SHIFT);
    assert(field.anchor == 0 && field.caret == 120 && layout.selection_rect_count == 40);
    assert(layout.caret_row == 40 && layout.first == 39);
    hash_number(layout.rows); hash_number((unsigned)layout.selection_rect_count);
}

static void capacities(void)
{
    init("fi fi fi", 31, 2 * LINE);
    main_work.storage.capacity = 2;
    rmgui_field_layout_invalidate(&layout);
    rmgui_field_layout_t before = layout;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == -1);
    assert(memcmp(&layout, &before, sizeof layout) == 0);
    main_work.storage.capacity = CAP;
    main_work.storage.glyph_capacity = 0;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == -1);
    assert(memcmp(&layout, &before, sizeof layout) == 0);
    main_work.storage.glyph_capacity = CAP;
    main_work.storage.line_capacity = 1;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == -1);
    assert(memcmp(&layout, &before, sizeof layout) == 0);
    main_work.storage.line_capacity = CAP;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);

    init("ab \xd7\x90\xd7\x91 cd", 180, LINE);
    field.anchor = 0; field.caret = 5;
    field.selection_rect_capacity = 1;
    rmgui_rect_t sentinel = {91, 92, 93, 94};
    selected[0] = sentinel;
    before = layout;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == -1);
    assert(memcmp(&layout, &before, sizeof layout) == 0);
    assert(memcmp(&selected[0], &sentinel, sizeof sentinel) == 0);
    field.selection_rect_capacity = CAP;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    assert(layout.selection_rect_count == 2);
    field.selection_rects = NULL;
    before = layout;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == -1);
    assert(memcmp(&layout, &before, sizeof layout) == 0);
    field.selection_rects = selected;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);

    init("fi", 180, LINE);
    assert(rmgui_field_bind(&field, bytes, 2) == 0);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_TEXT};
    in.u.text.utf8 = "X"; in.u.text.length = 1;
    assert(send(in).kind == RMGUI_INPUT_RESULT_NONE && strcmp(bytes, "fi") == 0);
    assert(field.capacity == 2 && layout.valid);
    hash_number((unsigned)field.capacity);
}

static void composition(void)
{
    init("fiX", 180, LINE);
    key(RMGUI_INPUT_KEY_HOME, 0);
    key(RMGUI_INPUT_KEY_RIGHT, 0);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_COMPOSITION};
    in.u.composition.utf8 = "fi";
    in.u.composition.length = in.u.composition.cursor = 2;
    in.u.composition.selection_end = 2;
    assert(send(in).consumed && layout.valid && field.preedit_length == 2);
    assert(strcmp(bytes, "fiX") == 0 && layout.shaped_aux.width == 13);
    assert(candidate.x == box.x + 26 && layout.selection_rect_count == 1);
    in.u.composition.utf8 = "XX"; /* Same length, different shape: refresh it. */
    assert(send(in).consumed && layout.shaped_aux.width == 20);
    assert(candidate.x == box.x + 33);
    key(RMGUI_INPUT_KEY_ESCAPE, 0);
    assert(field.preedit_length == 0 && layout.valid && layout.selection_rect_count == 0);
    assert(layout.shaped_aux.length == 0);
    field.auxiliary_text_options = NULL;
    assert(!send(in).consumed && field.preedit_length == 0);
    field.auxiliary_text_options = &auxiliary_work.options;
    assert(send(in).consumed);
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = "XX"; in.u.text.length = 2;
    assert(send(in).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(strcmp(bytes, "fiXXX") == 0 && field.preedit_length == 0 && layout.valid);
    hash_number((unsigned)layout.shaped.width);
}

static void fallback_font(void)
{
    const rmgui_font_t *ordered[] = {&alternate};
    rmgui_fallback_request_t fallback = {.fonts = ordered, .font_count = 1};
    init("fiX", 180, LINE);
    main_work.options.fallback = &fallback;
    rmgui_field_layout_invalidate(&layout);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    assert(layout.shaped.glyph_count == 2 && layout.shaped.width == 23);
    for (size_t i = 0; i < layout.shaped.glyph_count; ++i)
        assert(layout.shaped.glyphs[i].font == &alternate);
    key(RMGUI_INPUT_KEY_HOME, 0);
    key(RMGUI_INPUT_KEY_RIGHT, 0);
    assert(field.caret == 2 && layout.caret_x == 13);
}

static void painting(void)
{
    static unsigned char a[W * H * 4], b[W * H * 4], c[W * H * 4];
    static unsigned char payload[65536];
    static rmgui_draw_command_t commands[256];
    static rmgui_draw_resource_t resources[128];
    rmgui_fb_t fa = {W, H, a}, fb = {W, H, b}, fc = {W, H, c};
    rmgui_style_resolved_t style;
    rmgui_rect_t clip = {0, 0, W, H};
    assert(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_STYLE_STATE_NORMAL, PX, 100, &style) == 0);
    init("ab \xd7\x90\xd7\x91 cd", 180, 2 * LINE);
    field.anchor = 0; field.caret = 5;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    memset(a, 29, sizeof a); memcpy(b, a, sizeof a); memcpy(c, a, sizeof a);
    rmgui_target_t cpu = rmgui_target_cpu(&fa);
    assert(rmgui_text_shape_prepare_to(&layout.shaped, &cpu) == 0);
    unsigned calls = host_calls;
    rmgui_field_paint_to(&cpu, &font, &style, box, clip, &field, &layout, RMGUI_FIELD_CARET_SHOWN);
    rmgui_field_glyphs_t motion = {0};
    motion.text = field.text; motion.length = field.length; motion.revision = field.revision;
    motion.count = 1; motion.glyph[0].at = 0; motion.glyph[0].length = 2;
    rmgui_field_glyphs_paint(&fc, &font, &style, box, clip, &field, &layout,
        RMGUI_FIELD_CARET_SHOWN, &motion, RMGUI_FIELD_GLYPHS_LAND);
    assert(memcmp(a, c, sizeof a) == 0 && host_calls == calls);
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 256,
        .resources = resources, .resource_capacity = 128,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t record = rmgui_target_record(&stream, W, H);
    assert(rmgui_text_shape_prepare_to(&layout.shaped, &record) == 0);
    rmgui_field_paint_to(&record, &font, &style, box, clip, &field, &layout,
        RMGUI_FIELD_CARET_SHOWN);
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &fb, NULL, 0) == RMGUI_TARGET_OK);
    assert(memcmp(a, b, sizeof a) == 0 && host_calls == calls);
    for (size_t i = 0; i < sizeof a; ++i)
        digest = (digest ^ a[i]) * UINT32_C(16777619);

    init("", 180, LINE);
    field.hint = "fi";
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    assert(layout.shaped_aux.length == 2 && layout.shaped_aux.width == 13);
    assert(rmgui_text_shape_prepare_to(&layout.shaped, &cpu) == 0);
    assert(rmgui_text_shape_prepare_to(&layout.shaped_aux, &cpu) == 0);
    calls = host_calls;
    rmgui_field_paint_to(&cpu, &font, &style, box, clip, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    assert(host_calls == calls);

    init("fiX", 180, LINE);
    rmgui_input_t composition = {.kind = RMGUI_INPUT_KIND_COMPOSITION};
    composition.u.composition.utf8 = "fi";
    composition.u.composition.length = composition.u.composition.cursor = 2;
    composition.u.composition.selection_end = 2;
    assert(send(composition).consumed && layout.valid);
    assert(rmgui_text_shape_prepare_to(&layout.shaped, &cpu) == 0);
    assert(rmgui_text_shape_prepare_to(&layout.shaped_aux, &cpu) == 0);
    calls = host_calls;
    rmgui_field_paint_to(&cpu, &font, &style, box, clip, &field, &layout, RMGUI_FIELD_CARET_SHOWN);
    assert(host_calls == calls);

    /* NULL opt-in ignores all appended workspace/selection state. */
    init("fi X", 180, LINE);
    field.text_options = NULL;
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    rmgui_field_t clean = field;
    rmgui_field_layout_t clean_layout = {0};
    clean.auxiliary_text_options = NULL;
    clean.selection_rects = NULL;
    clean.selection_rect_capacity = 0;
    clean.affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    assert(rmgui_field_layout(&clean, &metrics, box, &clean_layout) == 0);
    memset(a, 29, sizeof a); memcpy(b, a, sizeof a);
    calls = host_calls;
    rmgui_field_paint(&fa, &font, &style, box, clip, &field, &layout, RMGUI_FIELD_CARET_SHOWN);
    rmgui_field_paint(&fb, &font, &style, box, clip, &clean, &clean_layout, RMGUI_FIELD_CARET_SHOWN);
    assert(memcmp(a, b, sizeof a) == 0 && host_calls == calls);
}

int main(int argc, char **argv)
{
    int digest_mode = argc > 1 && strcmp(argv[1], "--digest") == 0;
    const char *path = argc > 1 + digest_mode ? argv[1 + digest_mode] : NULL;
    FILE *file;
    long length;
    unsigned char *font_bytes;
    if (path == NULL || (file = fopen(path, "rb")) == NULL) return 1;
    assert(fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) > 0);
    assert(fseek(file, 0, SEEK_SET) == 0);
    font_bytes = malloc((size_t)length);
    assert(font_bytes && fread(font_bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0 && rmgui_font_init(&font, font_bytes, (size_t)length) == 0);
    assert(rmgui_font_init(&alternate, font_bytes, (size_t)length) == 0);
    caret_and_input(); selection_and_click(); wrapping_and_scroll(); capacities();
    retained_window(); composition(); fallback_font(); painting();
    if (digest_mode) printf("digest=%08x\n", (unsigned)digest);
    else puts("field shaping: caret, clicks, bidi selection, wrap, capacities, IME and paint PASS");
    rmgui_font_fini(&font);
    rmgui_font_fini(&alternate);
    free(font_bytes);
    return 0;
}
