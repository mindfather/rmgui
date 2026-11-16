/* Neutral access is strict; walk order covers every row without a codec. */
#include <rmgui/style_schema.h>
#include <rmgui/style_kdl.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t digest = 2166136261u;
static void hash_text(const char *text)
{
    while (*text) { digest ^= (unsigned char)*text++; digest *= 16777619u; }
}
static int visit(void *user, const char *section, const char *name,
                  const rmgui_style_field_t *row, const rmgui_style_value_t *value)
{
    size_t *count = user;
    if (!*count) {
        assert(!row && !*section && strcmp(name, "scheme") == 0);
        assert(value->kind == RMGUI_STYLE_VALUE_SCHEME);
    } else {
        assert(row == rmgui_style_schema_field(*count - 1));
        assert(strcmp(section, rmgui_style_schema_section_name((rmgui_style_section_t)row->section)) == 0);
        assert(strcmp(name, rmgui_style_field_name(row)) == 0);
    }
    hash_text(section); hash_text(name); ++*count;
    return 0;
}
static int refuse(void *user, const char *section, const char *name,
                   const rmgui_style_field_t *row, const rmgui_style_value_t *value)
{
    (void)user; (void)section; (void)name; (void)row; (void)value;
    return -1;
}
static void accessors(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin(), before;
    rmgui_style_value_t value, readback, sentinel;
    const rmgui_style_field_t *row;
    char path[128], error[160];
    size_t i, count = 0;
    assert(!rmgui_style_schema_path(NULL));
    assert(!rmgui_style_schema_path("button.padding-x.extra"));
    assert(!rmgui_style_schema_path("button"));
    assert(!rmgui_style_schema_find("missing", "x"));
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        row = rmgui_style_schema_field(i);
        (void)snprintf(path, sizeof path, "%s.%s",
            rmgui_style_schema_section_name((rmgui_style_section_t)row->section),
            rmgui_style_field_name(row));
        assert(rmgui_style_schema_path(path) == row);
        assert(rmgui_style_schema_find(rmgui_style_schema_section_name((rmgui_style_section_t)row->section),
                                      rmgui_style_field_name(row)) == row);
        assert(rmgui_style_value_get(&style, row, &value, error, sizeof error) == 0);
        assert(!error[0]);
        assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == 0);
        assert(rmgui_style_value_get(&style, row, &readback, error, sizeof error) == 0);
        assert(value.kind == readback.kind);
        if (value.kind == RMGUI_STYLE_VALUE_INT) assert(value.integer == readback.integer);
        if (value.kind == RMGUI_STYLE_VALUE_COLOR) assert(memcmp(&value.color, &readback.color, sizeof value.color) == 0);
        if (value.kind == RMGUI_STYLE_VALUE_REFERENCE) assert(value.reference == readback.reference);
    }
    row = rmgui_style_schema_path("button.padding_x");
    assert(row == rmgui_style_schema_path("button.padding-x"));
    value = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_INT, .integer = row->max + 1};
    before = style;
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == -1);
    assert(strstr(error, "clamping refused") && memcmp(&style, &before, sizeof style) == 0);
    value.integer = row->min - 1;
    assert(rmgui_style_value_set(&style, row, &value, error, 2) == -1 && error[1] == 0);
    value = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_REFERENCE,
        .reference = rmgui_style_schema_path("spacing.md")};
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == 0);
    assert(rmgui_style_value_get(&style, row, &readback, error, sizeof error) == 0);
    assert(readback.kind == RMGUI_STYLE_VALUE_REFERENCE && readback.reference == value.reference);
    before = style;
    value.reference = rmgui_style_schema_path("colors.accent");
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == -1);
    assert(memcmp(&style, &before, sizeof style) == 0);
    value = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_SCHEME, .name = "gruvbox-dark"};
    assert(rmgui_style_value_set(&style, NULL, &value, error, sizeof error) == 0);
    assert(style.scheme == RMGUI_STYLE_SCHEME_GRUVBOX_DARK);
    value.name = "not-a-scheme"; before = style;
    assert(rmgui_style_value_set(&style, NULL, &value, error, sizeof error) == -1);
    assert(memcmp(&style, &before, sizeof style) == 0);
    value = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_TEXT_STYLE, .name = "heading"};
    row = rmgui_style_schema_path("button.text-style");
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == 0);
    value.name = "unknown";
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == -1);
    value = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_SPRING, .name = "soft"};
    row = rmgui_style_schema_path("button.spring-preset");
    assert(rmgui_style_value_set(&style, row, &value, error, sizeof error) == 0);
    sentinel = (rmgui_style_value_t){.kind = RMGUI_STYLE_VALUE_INT, .integer = 123};
    readback = sentinel;
    assert(rmgui_style_value_get(NULL, row, &readback, error, sizeof error) == -1);
    assert(memcmp(&readback, &sentinel, sizeof sentinel) == 0);
    assert(rmgui_style_walk(&style, visit, &count, error, sizeof error) == 0);
    assert(count == rmgui_style_schema_field_count() + 1);
    assert(rmgui_style_walk(&style, refuse, NULL, error, sizeof error) == -1);
    assert(rmgui_style_walk(NULL, visit, &count, error, sizeof error) == -1);
}
static void caller_limits(void)
{
    static char large[RMGUI_STYLE_DEFAULT_MAX_BYTES + 2];
    static const char small[] = "schema 3\n";
    rmgui_style_snapshot_t style = *rmgui_style_builtin(), before = style;
    char error[160];
    assert(rmgui_style_decode_kdl(small, sizeof small - 1, sizeof small - 2,
                                  &style, error, sizeof error) == -1);
    assert(memcmp(&style, &before, sizeof style) == 0);
    memset(large, ' ', sizeof large);
    memcpy(large, small, sizeof small - 1);
    assert(rmgui_style_decode_kdl(large, sizeof large, 0, &style, error, sizeof error) == -1);
    assert(rmgui_style_decode_kdl(large, sizeof large, sizeof large, &style, error, sizeof error) == 0);
    assert(rmgui_style_validate(&style, error, sizeof error) == 0);
    hash_text("caller byte budgets");
}
int main(int argc, char **argv)
{
    accessors(); caller_limits();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) printf("%08x\n", digest);
    else puts("style_neutral: PASS");
    return 0;
}
