/* Editing contract tests: history is not one record per keystroke, word
 * boundaries are UTF-8 boundaries, and preedit never changes committed bytes. */
#include "rmgui/field.h"
#include "rmgui/host.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static rmgui_font_t font;
static unsigned char *font_bytes;
static char clipboard[256];
static size_t clipboard_length;
static rmgui_rect_t candidate;
static rmgui_cursor_t cursor;
static int refuse_clipboard;
static uint32_t digest = 2166136261u;

static void hash(const char *s)
{
    while (*s) digest = (digest ^ (unsigned char)*s++) * 16777619u;
}

static int get_clipboard(void *context, char *out, size_t capacity, size_t *length)
{
    (void)context;
    if (refuse_clipboard || clipboard_length > capacity) return -1;
    memcpy(out, clipboard, clipboard_length);
    *length = clipboard_length;
    return 0;
}

static int set_clipboard(void *context, const char *bytes, size_t length)
{
    (void)context;
    if (refuse_clipboard || length > sizeof clipboard) return -1;
    memcpy(clipboard, bytes, length);
    clipboard_length = length;
    return 0;
}

static void set_rect(void *context, rmgui_rect_t rect)
{
    (void)context;
    candidate = rect;
}

static void set_cursor(void *context, rmgui_cursor_t shape)
{
    (void)context;
    cursor = shape;
}

static const rmgui_host_t host = {
    NULL, get_clipboard, set_clipboard, set_rect, set_cursor
};

typedef struct {
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    rmgui_field_glyphs_t glyphs;
    rmgui_field_history_t history;
    rmgui_field_edit_t records[3];
    char text[256], preedit[64], paste[256], history_bytes[3 * 128];
} rig_t;

static rig_t rig;
static const rmgui_rect_t rect = {10, 10, 500, 80};

static void init(const char *text)
{
    rmgui_field_metrics_t metrics = {&font, 14, 18, 3, 100, 0, NULL};
    memset(&rig, 0, sizeof rig);
    strcpy(rig.text, text);
    rig.field.multiline = 1;
    rig.field.host = &host;
    rig.field.history = &rig.history;
    rig.field.preedit = rig.preedit;
    rig.field.preedit_capacity = sizeof rig.preedit;
    rig.field.clipboard = rig.paste;
    rig.field.clipboard_capacity = sizeof rig.paste;
    rig.history.records = rig.records;
    rig.history.bytes = rig.history_bytes;
    rig.history.capacity = 3;
    rig.history.stride = 128;
    assert(rmgui_field_bind(&rig.field, rig.text, sizeof rig.text - 1) == 0);
    assert(rmgui_field_layout(&rig.field, &metrics, rect, &rig.layout) == 0);
}

static rmgui_input_result_t send(rmgui_input_t in)
{
    return rmgui_field_glyphs_input(&rig.glyphs, &rig.field, &rig.layout, rect, &in);
}

static void key(rmgui_input_key_t key_value, unsigned mods)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = key_value;
    in.u.key.mods = mods;
    (void)send(in);
}

static void shortcut(unsigned char letter, unsigned mods)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = RMGUI_INPUT_KEY_CHAR;
    in.u.key.mods = mods;
    in.u.key.codepoint = letter;
    (void)send(in);
}

static void type(const char *text)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = text;
    in.u.text.length = strlen(text);
    (void)send(in);
}

static void history_tests(void)
{
    init("");
    type("a"); type("b"); type("\xc3\xa9");
    assert(rig.history.count == 1);
    shortcut('z', RMGUI_INPUT_MOD_CTRL);
    assert(strcmp(rig.text, "") == 0 && rig.glyphs.count != 0);
    shortcut('Z', RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_SHIFT);
    assert(strcmp(rig.text, "ab\xc3\xa9") == 0);
    key(RMGUI_INPUT_KEY_BACKSPACE, 0); key(RMGUI_INPUT_KEY_BACKSPACE, 0);
    assert(strcmp(rig.text, "a") == 0 && rig.history.count == 2);
    shortcut('z', RMGUI_INPUT_MOD_META);
    assert(strcmp(rig.text, "ab\xc3\xa9") == 0);
    key(RMGUI_INPUT_KEY_LEFT, 0);
    type("x");
    assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_REDO) == -1);
    hash(rig.text);

    init("");
    for (int i = 0; i < 5; ++i) {
        type("x");
        key(RMGUI_INPUT_KEY_END, 0);
    }
    assert(rig.history.count == 3);
    for (int i = 0; i < 3; ++i)
        assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_UNDO) == 0);
    assert(strcmp(rig.text, "xx") == 0);
    assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_UNDO) == -1);
    hash(rig.text);

    init("");
    rig.history.stride = 2;
    type("abc");
    assert(strcmp(rig.text, "abc") == 0 && rig.history.count == 0);
    assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_UNDO) == -1);
    type("d");
    assert(rmgui_field_adopt(&rig.field, "new", 3) == 0 && rig.history.count == 0);
}

static void word_tests(void)
{
    init("caf\xc3\xa9 \xc4\x80" "bc, \xe4\xb8\xad\xe6\x96\x87");
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.caret == rig.field.length - 3);
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_SHIFT);
    assert(rig.field.anchor == rig.field.length - 3 && rig.field.caret == rig.field.length - 6);
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL);
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.caret == 10);
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.caret == 6);
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_ALT);
    assert(rig.field.caret == 0);
    key(RMGUI_INPUT_KEY_DELETE, RMGUI_INPUT_MOD_CTRL);
    assert(strncmp(rig.text, "\xc4\x80" "bc", 4) == 0);
    key(RMGUI_INPUT_KEY_END, 0);
    key(RMGUI_INPUT_KEY_BACKSPACE, RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.length == strlen("\xc4\x80" "bc, \xe4\xb8\xad"));
    hash(rig.text);

    init("a\xe1\xb8\x81" "b"); /* Latin Extended Additional is one word run. */
    key(RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.caret == 0);
    init("first\nsecond");
    key(RMGUI_INPUT_KEY_HOME, RMGUI_INPUT_MOD_ALT);
    assert(rig.field.caret == 6);
    key(RMGUI_INPUT_KEY_END, RMGUI_INPUT_MOD_ALT | RMGUI_INPUT_MOD_SHIFT);
    assert(rig.field.anchor == 6 && rig.field.caret == rig.field.length);
}

static void composition_paint(void)
{
    rmgui_fb_t fb = {0};
    rmgui_style_resolved_t style;
    rmgui_input_t in = {0};
    int x, y, width;
    unsigned char *pixel;
    assert(rmgui_fb_alloc(&fb, 520, 100) == 0);
    assert(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_STYLE_STATE_NORMAL, 14, 100, &style) == 0);
    init("word");
    in.kind = RMGUI_INPUT_KIND_COMPOSITION;
    in.u.composition.utf8 = "pre";
    in.u.composition.length = in.u.composition.cursor = 3;
    assert(send(in).consumed);
    x = rig.layout.content.x + rig.layout.caret_x;
    y = rig.layout.content.y + rig.layout.caret_y + 17;
    width = rmgui_font_measure(&font, "pre", 3, 14);
    assert(width > 0);
    rmgui_field_glyphs_paint(&fb, &font, &style, rect, rect, &rig.field,
        &rig.layout, RMGUI_FIELD_CARET_HIDDEN, &rig.glyphs, RMGUI_FIELD_GLYPHS_LAND);
    /* The wrong overlay-only preview has no continuous underline here. */
    for (int i = 0; i < width; ++i) {
        pixel = fb.pixels + ((size_t)y * (size_t)fb.width + (size_t)(x + i)) * 4;
        assert(pixel[0] == style.text.r && pixel[1] == style.text.g &&
            pixel[2] == style.text.b);
        for (int c = 0; c < 4; ++c) digest = (digest ^ pixel[c]) * 16777619u;
    }
    assert(strcmp(rig.text, "word") == 0);
    rmgui_fb_free(&fb);
}

static void composition_tests(void)
{
    rmgui_input_t in = {0};
    init("word");
    in.kind = RMGUI_INPUT_KIND_COMPOSITION;
    in.u.composition.utf8 = "\xe6\x97\xa5";
    in.u.composition.length = in.u.composition.cursor = 3;
    in.u.composition.selection_end = 3;
    assert(send(in).repaint && rig.field.preedit_length == 3);
    assert(strcmp(rig.text, "word") == 0 && rig.history.count == 0);
    assert(candidate.w == 1 && candidate.h == 18);
    in.u.composition.cursor = 1;
    assert(!send(in).consumed && rig.field.preedit_cursor == 3);
    key(RMGUI_INPUT_KEY_ESCAPE, 0);
    assert(rig.field.preedit_length == 0 && strcmp(rig.text, "word") == 0);
    in.u.composition.cursor = 3;
    (void)send(in);
    type("\xe6\x97\xa5");
    assert(rig.field.preedit_length == 0 && strcmp(rig.text, "word\xe6\x97\xa5") == 0);
    shortcut('z', RMGUI_INPUT_MOD_CTRL);
    assert(strcmp(rig.text, "word") == 0);
    (void)send(in);
    in.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
    (void)send(in);
    assert(rig.field.preedit_length == 0);
    hash(rig.text);
}

static void clipboard_tests(void)
{
    init("copy me");
    shortcut('a', RMGUI_INPUT_MOD_CTRL);
    shortcut('c', RMGUI_INPUT_MOD_CTRL);
    assert(clipboard_length == 7 && memcmp(clipboard, "copy me", 7) == 0);
    refuse_clipboard = 1;
    assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_CUT) == -1);
    assert(strcmp(rig.text, "copy me") == 0);
    refuse_clipboard = 0;
    shortcut('x', RMGUI_INPUT_MOD_CTRL);
    assert(rig.field.length == 0);
    shortcut('v', RMGUI_INPUT_MOD_CTRL);
    assert(strcmp(rig.text, "copy me") == 0);
    shortcut('a', RMGUI_INPUT_MOD_CTRL);
    clipboard[0] = (char)0xFF; clipboard_length = 1;
    assert(rmgui_field_command(&rig.field, RMGUI_FIELD_COMMAND_PASTE) == -1);
    assert(strcmp(rig.text, "copy me") == 0);
    hash(rig.text);
}

static void click_tests(void)
{
    rmgui_input_t in = {0};
    init("one two\nthree");
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    in.u.pointer.x = 11; in.u.pointer.y = 11;
    in.u.pointer.clicks = 2;
    assert(send(in).cursor == RMGUI_CURSOR_TEXT && cursor == RMGUI_CURSOR_TEXT);
    assert(rig.field.anchor == 0 && rig.field.caret == 3);
    in.u.pointer.clicks = 3;
    (void)send(in);
    assert(rig.field.anchor == 0 && rig.field.caret == 7);
    in.u.pointer.clicks = 1; in.u.pointer.mods = RMGUI_INPUT_MOD_SHIFT;
    in.u.pointer.x = 30;
    (void)send(in);
    assert(rig.field.anchor == 0 && rig.field.caret > 0 && rig.field.caret < 7);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    in.u.pointer.x = 90;
    (void)send(in);
    assert(rig.field.anchor == 0 && rig.field.caret >= 3);
    hash(rig.text);
}

int main(int argc, char **argv)
{
    int digest_mode = argc > 1 && strcmp(argv[1], "--digest") == 0;
    const char *path = argc > 1 + digest_mode ? argv[1 + digest_mode] : NULL;
    FILE *file;
    long length;
    if (path == NULL || (file = fopen(path, "rb")) == NULL) return 1;
    assert(fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    font_bytes = malloc((size_t)length);
    assert(font_bytes != NULL && fread(font_bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0);
    assert(rmgui_font_init(&font, font_bytes, (size_t)length) == 0);
    history_tests(); word_tests(); composition_tests(); composition_paint();
    clipboard_tests(); click_tests();
    if (digest_mode) printf("digest=%08x\n", digest);
    else puts("field editing: ok");
    rmgui_font_fini(&font);
    free(font_bytes);
    return 0;
}
