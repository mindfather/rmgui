/* Text beyond 4095 bytes remains editable; row counts set the type ceiling. */
#include <rmgui/field.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char text[RMGUI_FIELD_CAPACITY_MAX + 2u];
static char initial[8193];
static rmgui_field_layout_t layout;
static void exercise(rmgui_font_t *font)
{
    rmgui_field_t field = {0}, before;
    rmgui_field_edit_t records[2];
    char history_bytes[32];
    rmgui_field_history_t history = {.records = records, .bytes = history_bytes,
        .capacity = 2, .stride = 16};
    rmgui_field_metrics_t metrics = {font, 14, 18, 3, 100, 0, NULL};
    rmgui_rect_t box = {0, 0, 400, 180};
    size_t start, end;
    memset(initial, 'x', sizeof initial - 1);
    field.multiline = 1;
    field.history = &history;
    assert(rmgui_field_bind(&field, text, RMGUI_FIELD_CAPACITY_MAX) == 0);
    assert(rmgui_field_adopt(&field, initial, sizeof initial - 1) == 0);
    field.caret = field.anchor = field.length;
    assert(rmgui_field_insert(&field, "!", 1) == 1);
    assert(field.length == 8193 && field.caret == 8193 && field.anchor == 8193);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    assert(layout.caret_in_view && layout.row[layout.count - 1].end == field.length);
    assert(rmgui_field_command(&field, RMGUI_FIELD_COMMAND_UNDO) == 0);
    assert(field.length == 8192 && field.caret == 8192 && text[8192] == 0);
    assert(rmgui_field_command(&field, RMGUI_FIELD_COMMAND_REDO) == 0);
    rmgui_field_select_all(&field);
    assert(rmgui_field_selection(&field, &start, &end) == 0 && start == 0 && end == 8193);
    memset(text, '\n', RMGUI_FIELD_CAPACITY_MAX);
    text[RMGUI_FIELD_CAPACITY_MAX] = 0;
    assert(rmgui_field_bind(&field, text, RMGUI_FIELD_CAPACITY_MAX) == 0);
    assert(field.length == RMGUI_FIELD_CAPACITY_MAX);
    assert(rmgui_field_layout(&field, &metrics, box, &layout) == 0);
    assert(layout.rows == UINT16_MAX && layout.caret_row == UINT16_MAX - 1u && layout.caret_in_view);
    before = field;
    assert(rmgui_field_insert(&field, "!", 1) == 0);
    assert(memcmp(&before, &field, sizeof field) == 0);
    assert(rmgui_field_bind(&field, text, (size_t)RMGUI_FIELD_CAPACITY_MAX + 1) == -1);
    assert(memcmp(&before, &field, sizeof field) == 0);
}
int main(int argc, char **argv)
{
    int digest_mode = argc > 1 && strcmp(argv[1], "--digest") == 0;
    const char *path = argc > 1 + digest_mode ? argv[1 + digest_mode] : NULL;
    FILE *file;
    long length;
    unsigned char *bytes;
    rmgui_font_t font;
    if (!path || !(file = fopen(path, "rb"))) return 1;
    assert(fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) > 0);
    assert(fseek(file, 0, SEEK_SET) == 0);
    bytes = malloc((size_t)length);
    assert(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0 && rmgui_font_init(&font, bytes, (size_t)length) == 0);
    exercise(&font);
    if (digest_mode) printf("digest=field-capacity-%u-%u\n", (unsigned)RMGUI_FIELD_CAPACITY_MAX, (unsigned)layout.rows);
    else puts("field capacity: PASS");
    rmgui_font_fini(&font);
    free(bytes);
    return 0;
}
