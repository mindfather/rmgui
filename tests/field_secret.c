#include <rmgui/a11y.h>
#include <rmgui/field.h>
#include <rmgui/target_font.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP 32u
#define PX 16
#define LINE 21
#define W 160
#define H 96
#define BULLET "\xe2\x80\xa2"
#define MASK BULLET BULLET BULLET BULLET BULLET
#define SECRET "W\xc3\xa9\n\xf0\x9f\x99\x82i"
#define MASK_BYTES (sizeof BULLET - 1u)

static const rmgui_rect_t box = {7, 6, 135, 3 * LINE};
static const rmgui_rect_t clip = {0, 0, W, H};
static rmgui_font_t font;
static const rmgui_field_metrics_t metrics = {&font, PX, LINE, 1, 100, 5, NULL};
static rmgui_style_resolved_t style;

static unsigned shape_calls;

static int shape(void *user, const rmgui_shaper_run_t *run,
                 rmgui_shaped_glyph_t *output, size_t capacity, size_t *count)
{
    (void)user;
    assert(run->length % MASK_BYTES == 0);
    for (size_t i = 0; i < run->length; i += MASK_BYTES)
        assert(memcmp(run->text + i, BULLET, MASK_BYTES) == 0);
    ++shape_calls;
    if (rmgui_shaper_simple(NULL, run, output, capacity, count) != 0) return -1;
    if (output != NULL)
        for (size_t i = 0; i < *count; ++i) output[i].advance_x = 13;
    return 0;
}

static const rmgui_shaper_t shaper = {shape, NULL};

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

static void setup_workspace(workspace_t *w)
{
    w->storage = (rmgui_text_shape_storage_t){
        .codepoints = w->codepoints, .offsets = w->offsets, .clusters = w->clusters,
        .visual = w->visual, .levels = w->levels, .bidi = w->bidi, .fonts = w->fonts,
        .runs = w->runs, .capacity = CAP, .shaped = w->shaped, .scratch = w->scratch,
        .glyphs = w->glyphs, .glyph_capacity = CAP, .lines = w->lines, .line_capacity = CAP
    };
    w->options = (rmgui_text_options_t){.shaper = &shaper, .storage = &w->storage};
}

typedef struct {
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    workspace_t main, aux;
    rmgui_rect_t selected[CAP], candidate;
    uint16_t offsets[CAP + 1];
    char bytes[CAP + 1], masked[4 * CAP], preedit[CAP], clipboard[CAP];
    rmgui_field_edit_t history_edits[4];
    char history_bytes[4 * CAP];
    rmgui_field_history_t history;
    rmgui_host_t host;
    unsigned pushes, pulls;
} fixture_t;

static int clipboard_set(void *context, const char *text, size_t length)
{
    fixture_t *f = context;
    assert(text && length > 0);
    ++f->pushes;
    return 0;
}

static int clipboard_get(void *context, char *text, size_t capacity, size_t *length)
{
    fixture_t *f = context;
    if (capacity < 2) return -1;
    memcpy(text, "\xc3\xa9", 2);
    *length = 2;
    ++f->pulls;
    return 0;
}

static void candidate_rect(void *context, rmgui_rect_t rect)
{
    fixture_t *f = context;
    f->candidate = rect;
}

static void init(fixture_t *f, const char *text, int masked, int shaped)
{
    memset(f, 0, sizeof *f);
    assert(strlen(text) < sizeof f->bytes);
    strcpy(f->bytes, text);
    f->host = (rmgui_host_t){.context = f, .clipboard_set = clipboard_set,
        .clipboard_get = clipboard_get, .text_input_rect = candidate_rect};
    f->history = (rmgui_field_history_t){.records = f->history_edits, .bytes = f->history_bytes,
        .capacity = 4, .stride = CAP};
    f->field = (rmgui_field_t){.host = &f->host, .history = &f->history, .multiline = 1,
        .preedit = f->preedit, .preedit_capacity = sizeof f->preedit,
        .clipboard = f->clipboard, .clipboard_capacity = sizeof f->clipboard};
    if (masked) f->field.mask = (rmgui_field_mask_t){.codepoint = 0x2022,
        .utf8 = f->masked, .utf8_capacity = sizeof f->masked,
        .offsets = f->offsets, .offset_capacity = CAP + 1u};
    if (shaped) {
        setup_workspace(&f->main);
        setup_workspace(&f->aux);
        f->field.text_options = &f->main.options;
        f->field.auxiliary_text_options = &f->aux.options;
        f->field.selection_rects = f->selected;
        f->field.selection_rect_capacity = CAP;
    }
    assert(rmgui_field_bind(&f->field, f->bytes, CAP) == 0);
    assert(rmgui_field_layout(&f->field, &metrics, box, &f->layout) == 0);
}

static rmgui_input_result_t send(fixture_t *f, rmgui_input_t in)
{
    return rmgui_field_input(&f->field, &f->layout, f->layout.box, &in);
}

static rmgui_input_result_t key(fixture_t *f, rmgui_input_key_t value, unsigned mods, uint32_t cp)
{
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_KEY};
    in.u.key.key = value;
    in.u.key.mods = mods;
    in.u.key.codepoint = cp;
    return send(f, in);
}

static void click(fixture_t *f, int x, unsigned clicks)
{
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS};
    in.u.pointer.x = f->layout.content.x + x;
    in.u.pointer.y = f->layout.content.y + 1;
    in.u.pointer.clicks = clicks;
    assert(send(f, in).consumed);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(send(f, in).consumed);
}

static rmgui_input_t composition(const char *text, size_t cursor, size_t start)
{
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_COMPOSITION};
    in.u.composition.utf8 = text;
    in.u.composition.length = strlen(text);
    in.u.composition.cursor = cursor;
    in.u.composition.selection_start = start;
    in.u.composition.selection_end = in.u.composition.length;
    return in;
}

static void paint(fixture_t *f, rmgui_target_t *target)
{
    if (f->field.text_options != NULL) {
        assert(rmgui_text_shape_prepare_to(&f->layout.shaped, target) == 0);
        if (f->layout.shaped_aux.length)
            assert(rmgui_text_shape_prepare_to(&f->layout.shaped_aux, target) == 0);
    } else if (f->field.mask.codepoint != 0) {
        assert(rmgui_font_prepare_to(&font, target, BULLET, MASK_BYTES, PX) == 0);
    } else {
        assert(rmgui_font_prepare_to(&font, target, f->field.text, f->field.length, PX) == 0);
        if (f->field.preedit_length != 0)
            assert(rmgui_font_prepare_to(&font, target, f->preedit, f->field.preedit_length, PX) == 0);
    }
    rmgui_field_paint_to(target, &font, &style, f->layout.box, clip,
        &f->field, &f->layout, RMGUI_FIELD_CARET_SHOWN);
}

static void paint_parity(fixture_t *secret, fixture_t *reference)
{
    static unsigned char a[W * H * 4], b[W * H * 4], c[W * H * 4], payload[65536];
    static rmgui_draw_command_t commands[256];
    static rmgui_draw_resource_t resources[128];
    rmgui_fb_t fa = {W, H, a}, fb = {W, H, b}, fc = {W, H, c};
    rmgui_target_t cpu = rmgui_target_cpu(&fa), plain = rmgui_target_cpu(&fb);
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 256,
        .resources = resources, .resource_capacity = 128,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t record = rmgui_target_record(&stream, W, H);
    unsigned calls = shape_calls;
    memset(a, 29, sizeof a); memset(b, 29, sizeof b); memset(c, 29, sizeof c);
    paint(secret, &cpu);
    paint(reference, &plain);
    paint(secret, &record);
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &fc, NULL, 0) == RMGUI_TARGET_OK);
    assert(memcmp(a, b, sizeof a) == 0 && memcmp(a, c, sizeof a) == 0);
    assert(shape_calls == calls);
}

static void geometry(int shaped)
{
    fixture_t secret, reference;
    unsigned before = shape_calls;
    int step = shaped ? 13 : rmgui_font_measure(&font, BULLET, MASK_BYTES, PX);
    assert(step > 0);
    init(&secret, SECRET, 1, shaped);
    init(&reference, MASK, 0, shaped);
    assert(!shaped || shape_calls > before);
    assert(secret.layout.rows == 1 && secret.layout.row[0].width == 5 * step);
    assert(secret.layout.row[0].end == sizeof SECRET - 1u);
    assert(secret.layout.caret_x == reference.layout.caret_x);
    assert(secret.layout.text == secret.masked);
    if (shaped) {
        assert(secret.layout.shaped.length == sizeof MASK - 1u);
        assert(memcmp(secret.layout.shaped.text, MASK, sizeof MASK - 1u) == 0);
    }

    click(&secret, 2 * step, 1);
    click(&reference, 2 * step, 1);
    assert(secret.field.caret == 3 && reference.field.caret == 2 * MASK_BYTES);
    assert(secret.layout.caret_x == 2 * step && secret.candidate.x == box.x + 2 * step);
    assert(key(&secret, RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_SHIFT, 0).consumed);
    assert(key(&reference, RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_SHIFT, 0).consumed);
    assert(secret.field.caret == 1 && secret.field.anchor == 3);
    paint_parity(&secret, &reference);

    click(&secret, 3 * step, 2);
    assert(secret.field.anchor == 4 && secret.field.caret == 8);
    click(&secret, 3 * step, 3);
    assert(secret.field.anchor == 0 && secret.field.caret == sizeof SECRET - 1u);
    assert(key(&secret, RMGUI_INPUT_KEY_HOME, RMGUI_INPUT_MOD_ALT, 0).consumed);
    assert(secret.field.caret == 0 && secret.field.anchor == 0);
    assert(key(&secret, RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_CTRL, 0).consumed);
    assert(secret.field.caret == 1);
    assert(key(&secret, RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_CTRL, 0).consumed);
    assert(secret.field.caret == 3);
    assert(key(&secret, RMGUI_INPUT_KEY_END, RMGUI_INPUT_MOD_ALT, 0).consumed);
    assert(secret.field.caret == sizeof SECRET - 1u);

    rmgui_rect_t narrow = {box.x, box.y, 2 * step + 1, box.h};
    assert(rmgui_field_layout(&secret.field, &metrics, narrow, &secret.layout) == 0);
    assert(rmgui_field_layout(&reference.field, &metrics, narrow, &reference.layout) == 0);
    assert(secret.layout.rows == 3 && reference.layout.rows == 3);
    assert(secret.layout.row[1].start == 3 && secret.layout.row[1].end == 8);
    assert(secret.layout.row[1].width == reference.layout.row[1].width);
    assert(key(&secret, RMGUI_INPUT_KEY_HOME, 0, 0).consumed);
    assert(key(&secret, RMGUI_INPUT_KEY_DOWN, 0, 0).consumed && secret.field.caret == 3);
    assert(key(&secret, RMGUI_INPUT_KEY_DOWN, 0, 0).consumed && secret.field.caret == 8);
}

static void ime(int shaped)
{
    fixture_t secret, reference;
    init(&secret, SECRET, 1, shaped);
    init(&reference, MASK, 0, shaped);
    int step = shaped ? 13 : rmgui_font_measure(&font, BULLET, MASK_BYTES, PX);
    click(&secret, 2 * step, 1);
    click(&reference, 2 * step, 1);
    const char *preedit = "\xc3\xb6\xf0\x9f\x99\x82";
    assert(send(&secret, composition(preedit, 2, 2)).consumed);
    assert(send(&reference, composition(BULLET BULLET, MASK_BYTES, MASK_BYTES)).consumed);
    assert(secret.candidate.x == reference.candidate.x && secret.candidate.x == box.x + 3 * step);
    assert(secret.layout.rows == 1 && strcmp(secret.bytes, SECRET) == 0);
    if (shaped) {
        assert(secret.layout.shaped_aux.length == 2 * MASK_BYTES);
        assert(memcmp(secret.layout.shaped_aux.text, BULLET BULLET, 2 * MASK_BYTES) == 0);
    }
    paint_parity(&secret, &reference);
    rmgui_input_t input = {.kind = RMGUI_INPUT_KIND_TEXT};
    input.u.text.utf8 = preedit;
    input.u.text.length = strlen(preedit);
    assert(send(&secret, input).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(secret.field.preedit_length == 0 && secret.layout.valid);
    assert(memcmp(secret.bytes + 3, preedit, strlen(preedit)) == 0);
    assert(secret.layout.row[0].width == 7 * step);
}

static void edit_and_redact(void)
{
    fixture_t f;
    rmgui_a11y_record_t accessible;
    const rmgui_a11y_text_range_t range_sentinel = {.text = "untouched", .length = 71};
    const rmgui_a11y_text_line_t line_sentinel = {.start = 81};
    rmgui_a11y_text_range_t range = range_sentinel;
    rmgui_a11y_text_line_t line = line_sentinel;
    init(&f, SECRET, 1, 0);
    assert(rmgui_a11y_from_field(&f.field, "Password", &accessible) == 0);
    assert(accessible.role == RMGUI_A11Y_ROLE_TEXTBOX && accessible.value_text == NULL);
    assert(strcmp(accessible.name, "Password") == 0);
    assert(rmgui_a11y_text_range(&f.field, &f.layout, &range) == -1);
    assert(range.text == range_sentinel.text && range.length == range_sentinel.length);
    assert(rmgui_a11y_text_line(&f.field, &f.layout, 0, &line) == -1 && line.start == line_sentinel.start);

    rmgui_field_select_all(&f.field);
    size_t history_count = f.history.count;
    assert(rmgui_field_command(&f.field, RMGUI_FIELD_COMMAND_COPY) == -1);
    assert(rmgui_field_command(&f.field, RMGUI_FIELD_COMMAND_CUT) == -1);
    rmgui_input_result_t copy = key(&f, RMGUI_INPUT_KEY_CHAR, RMGUI_INPUT_MOD_CTRL, 'c');
    rmgui_input_result_t cut = key(&f, RMGUI_INPUT_KEY_CHAR, RMGUI_INPUT_MOD_META, 'x');
    assert(copy.consumed && copy.kind == RMGUI_INPUT_RESULT_REFUSED);
    assert(cut.consumed && cut.kind == RMGUI_INPUT_RESULT_REFUSED);
    assert(f.pushes == 0 && f.field.anchor == 0 && f.field.caret == sizeof SECRET - 1u);
    assert(strcmp(f.bytes, SECRET) == 0 && f.history.count == history_count);
    assert(key(&f, RMGUI_INPUT_KEY_CHAR, RMGUI_INPUT_MOD_CTRL, 'v').kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(f.pulls == 1 && strcmp(f.bytes, "\xc3\xa9") == 0);
    assert(key(&f, RMGUI_INPUT_KEY_BACKSPACE, RMGUI_INPUT_MOD_CTRL, 0).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(f.bytes[0] == '\0');
    assert(rmgui_field_command(&f.field, RMGUI_FIELD_COMMAND_UNDO) == 0);
    assert(strcmp(f.bytes, "\xc3\xa9") == 0);
    assert(rmgui_field_command(&f.field, RMGUI_FIELD_COMMAND_UNDO) == 0);
    assert(strcmp(f.bytes, SECRET) == 0);

    assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == 0);
    rmgui_field_glyphs_t motion = {0};
    rmgui_input_t erase = {.kind = RMGUI_INPUT_KIND_KEY};
    erase.u.key.key = RMGUI_INPUT_KEY_BACKSPACE;
    assert(rmgui_field_glyphs_input(&motion, &f.field, &f.layout, box, &erase).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(motion.count == 0 && motion.text == NULL && f.bytes[0] == '\0');
}

static void limits(void)
{
    fixture_t f;
    init(&f, SECRET, 1, 0);
    rmgui_field_layout_t before = f.layout;
    f.field.mask.utf8_capacity = sizeof MASK - 2u;
    assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == -1);
    assert(memcmp(&f.layout, &before, sizeof before) == 0);
    f.field.mask.utf8_capacity = sizeof MASK - 1u;
    f.field.mask.offset_capacity = 5;
    assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == -1);
    f.field.mask.offset_capacity = 6;
    f.field.mask.codepoint = 0xd800;
    assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == -1);
    f.field.mask.codepoint = 0x2022;
    assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == 0);
    assert(!send(&f, composition("x", 1, 0)).consumed && f.field.preedit_length == 0);
    assert(!send(&f, composition("\xc3\xa9", 1, 0)).consumed && f.field.preedit_length == 0);

    enum { COUNT = 22000 };
    static char source[COUNT + 1], display[COUNT * MASK_BYTES];
    static uint16_t offsets[COUNT + 1];
    rmgui_field_t field = {.mask = {0x2022, display, sizeof display, offsets, COUNT + 1}};
    rmgui_field_layout_t layout = {0};
    memset(source, 'a', COUNT);
    assert(rmgui_field_bind(&field, source, COUNT) == 0);
    assert(rmgui_field_layout(&field, &metrics, (rmgui_rect_t){0, 0, 0, LINE}, &layout) == 0);
    assert(layout.rows == 1 && layout.row[0].end == COUNT);
    assert(layout.row[0].width == rmgui_font_measure(&font, display, sizeof display, PX));
    assert(memcmp(display + sizeof display - MASK_BYTES, BULLET, MASK_BYTES) == 0);
}

static uint32_t paint_digest(fixture_t *f)
{
    unsigned char pixels[W * H * 4];
    rmgui_fb_t fb = {W, H, pixels};
    rmgui_target_t cpu = rmgui_target_cpu(&fb);
    uint32_t digest = UINT32_C(2166136261);
    memset(pixels, 29, sizeof pixels);
    paint(f, &cpu);
    for (size_t i = 0; i < sizeof pixels; ++i)
        digest = (digest ^ pixels[i]) * UINT32_C(16777619);
    return digest;
}

static uint32_t unmasked_digest(int toggle)
{
    fixture_t f;
    init(&f, SECRET, toggle, 0);
    if (toggle) {
        f.field.mask.codepoint = 0;
        assert(rmgui_field_layout(&f.field, &metrics, box, &f.layout) == 0);
    }
    assert(f.layout.rows == 2);
    assert(key(&f, RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_SHIFT, 0).consumed);
    assert(rmgui_field_command(&f.field, RMGUI_FIELD_COMMAND_COPY) == 0 && f.pushes == 1);
    return paint_digest(&f);
}

int main(int argc, char **argv)
{
    int digest_mode = argc == 3 && strcmp(argv[1], "--digest") == 0;
    FILE *file = argc == 2 + digest_mode ? fopen(argv[1 + digest_mode], "rb") : NULL;
    if (file == NULL) return 1;
    assert(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *bytes = malloc((size_t)length);
    assert(bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0 && rmgui_font_init(&font, bytes, (size_t)length) == 0);
    assert(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_STYLE_STATE_NORMAL, PX, 100, &style) == 0);
    uint32_t digest = unmasked_digest(0);
    if (digest_mode) printf("digest=%08x\n", (unsigned)digest);
    else {
        geometry(0); geometry(1);
        ime(0); ime(1);
        edit_and_redact(); limits();
        assert(unmasked_digest(1) == digest);
        puts("field secret: masked geometry, input, accessibility and CPU/RECORD parity PASS");
    }
    rmgui_font_fini(&font);
    free(bytes);
    return 0;
}
