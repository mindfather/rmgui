/* ui_style_encode.c — the schema-1 KDL writer, declaration equality and the
 * round-trip check (#784).
 *
 * Responsibility: write a snapshot back out as schema-1 KDL from the same
 * table the decoder accepts (dashed spellings, palettes in the flat form),
 * compare two snapshots field-by-field over the whole table, and make
 * decode(encode(s)) == s a verifiable claim rather than a hope. A truncated
 * export is a failed export: ui_style_encode_kdl returns the bytes the text
 * needs whether or not the caller's buffer held them.
 *
 * State/authority owner: none — the sink is caller-owned stack storage;
 * style_text_style_name is a static spelling helper with no state.
 *
 * Dependencies: the schema table through ui_style_schema.h's accessors (the
 * rows live in ui_style_schema.c — never indexed directly here),
 * ui_style_copy_error from the decode core through
 * ui_style_decode_internal.h, and ui_style_decode_kdl_text
 * (rmgui/ui_style_kdl.c) for the round trip. No ckdl include: the writer is
 * hand-rolled so the encoder can sit in the no-ckdl library link.
 *
 * Boundary: library-side (rmgui); the public surface is ui_style_encode_kdl,
 * ui_style_snapshot_first_difference and ui_style_roundtrip_check in
 * rmgui/ui_style.h. If #939's encoder-retirement contingency lands, this is
 * the one unit that would move to the product.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style_kdl.c
 * (#784), together with style_text_style_name from the decoder-core region.
 * The only body changes are the table accesses that crossed units:
 * SECTIONS[].name goes through ui_style_schema_section_name() and
 * ui_style_snapshot_first_difference walks the table through
 * ui_style_schema_field_count()/ui_style_schema_field().
 */
#include "ui_style_schema.h"

#include "ui_style_decode_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- encoder */

typedef struct {
    char *out;
    size_t cap;
    size_t length; /* bytes the text needs, whether or not they were written */
} style_sink_t;

static void sink_printf(style_sink_t *sink, const char *format, ...)
{
    va_list args;
    char scratch[512];
    int written;
    size_t room;
    va_start(args, format);
    written = vsnprintf(scratch, sizeof scratch, format, args);
    va_end(args);
    if (written <= 0)
        return;
    if ((size_t)written >= sizeof scratch)
        written = (int)sizeof scratch - 1;
    if (sink->out != NULL && sink->cap != 0 && sink->length < sink->cap - 1u) {
        room = sink->cap - 1u - sink->length;
        if (room > (size_t)written)
            room = (size_t)written;
        memcpy(sink->out + sink->length, scratch, room);
    }
    sink->length += (size_t)written;
}

/* KDL spells the schema's names with dashes; the table stores them
 * normalized, which is the form the decoder compares. */
static const char *dashed(const char *normalized, char *out, size_t cap)
{
    size_t i;
    for (i = 0; i + 1u < cap && normalized[i] != '\0'; ++i)
        out[i] = normalized[i] == '_' ? '-' : normalized[i];
    out[i] = '\0';
    return out;
}

static void encode_color_row(style_sink_t *sink, const char *indent,
                             const char *name, ui_style_color_t color)
{
    char spelled[UI_STYLE_MAX_STRING + 1u];
    sink_printf(sink, "%s%s %u %u %u %u\n", indent,
                dashed(name, spelled, sizeof spelled), (unsigned)color.r,
                (unsigned)color.g, (unsigned)color.b, (unsigned)color.a);
}

static void encode_section_colors(style_sink_t *sink,
                                  const ui_style_snapshot_t *style,
                                  const ui_style_field_t *rows, size_t count,
                                  const char *open_indent,
                                  const char *row_indent)
{
    size_t i;
    int opened = 0;
    for (i = 0; i < count; ++i) {
        if (rows[i].kind != UI_STYLE_FIELD_COLOR ||
            (rows[i].flags & UI_STYLE_FIELD_PALETTE) != 0)
            continue;
        if (!opened) {
            sink_printf(sink, "%scolors {\n", open_indent);
            opened = 1;
        }
        encode_color_row(sink, row_indent, rows[i].field,
                         ui_style_field_color(style, &rows[i]));
    }
    if (opened)
        sink_printf(sink, "%s}\n", open_indent);
}

/* cursor-pal / orb-pal: one node per palette, four components per entry, in
 * the flat form the decoder accepts at the template's own depth. */
static void encode_section_palettes(style_sink_t *sink,
                                    const ui_style_snapshot_t *style,
                                    const ui_style_field_t *rows,
                                    size_t count, const char *indent)
{
    char palette[UI_STYLE_MAX_STRING + 1u];
    char spelled[UI_STYLE_MAX_STRING + 1u];
    size_t i;
    size_t j;
    for (i = 0; i < count; ++i) {
        const char *tail;
        if ((rows[i].flags & UI_STYLE_FIELD_PALETTE) == 0)
            continue;
        tail = strrchr(rows[i].field, '_');
        if (tail == NULL || (size_t)(tail - rows[i].field) >= sizeof palette)
            continue;
        memcpy(palette, rows[i].field, (size_t)(tail - rows[i].field));
        palette[tail - rows[i].field] = '\0';
        if (i > 0 && (rows[i - 1u].flags & UI_STYLE_FIELD_PALETTE) != 0 &&
            strncmp(rows[i - 1u].field, palette, strlen(palette)) == 0)
            continue; /* already emitted with its first entry */
        sink_printf(sink, "%s%s", indent,
                    dashed(palette, spelled, sizeof spelled));
        for (j = i; j < count; ++j) {
            ui_style_color_t color;
            if ((rows[j].flags & UI_STYLE_FIELD_PALETTE) == 0 ||
                strncmp(rows[j].field, palette, strlen(palette)) != 0)
                continue;
            color = ui_style_field_color(style, &rows[j]);
            sink_printf(sink, " %u %u %u %u", (unsigned)color.r,
                        (unsigned)color.g, (unsigned)color.b,
                        (unsigned)color.a);
        }
        sink_printf(sink, "\n");
    }
}

static const char *style_text_style_name(ui_style_text_style_t style)
{
    switch (style) {
    case UI_STYLE_TEXT_HEADING:
        return "heading";
    case UI_STYLE_TEXT_BUTTON:
        return "button";
    case UI_STYLE_TEXT_BODY:
    case UI_STYLE_TEXT_COUNT:
    default:
        return "body";
    }
}

size_t ui_style_encode_kdl(const ui_style_snapshot_t *style, char *out,
                           size_t cap)
{
    style_sink_t sink;
    char spelled[UI_STYLE_MAX_STRING + 1u];
    const ui_style_field_t *rows;
    size_t count = 0;
    size_t i;
    int section;

    if (out != NULL && cap != 0)
        out[0] = '\0';
    if (style == NULL)
        return 0;
    sink.out = out;
    sink.cap = cap;
    sink.length = 0;

    sink_printf(&sink,
                "// automugen ui style, written by ui_style_encode_kdl from\n"
                "// the schema table in rmgui/ui_style_schema.h.\n"
                "// Every value below is literal: decode(encode(s)) == s.\n\n");
    sink_printf(&sink, "schema %u\n\n", UI_STYLE_SCHEMA_VERSION);

    sink_printf(&sink, "tokens {\n    spacing");
    rows = ui_style_schema_section_fields(UI_STYLE_SECTION_TOKENS_SPACING,
                                          &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, " %s=%d",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    ui_style_field_int(style, &rows[i]));
    sink_printf(&sink, "\n");
    rows = ui_style_schema_section_fields(UI_STYLE_SECTION_TOKENS, &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, "    %s %d\n",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    ui_style_field_int(style, &rows[i]));
    rows = ui_style_schema_section_fields(UI_STYLE_SECTION_TOKENS_COLORS,
                                          &count);
    encode_section_colors(&sink, style, rows, count, "    ", "        ");
    sink_printf(&sink, "    typography");
    rows = ui_style_schema_section_fields(UI_STYLE_SECTION_TOKENS_TYPOGRAPHY,
                                          &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, " %s=%d",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    ui_style_field_int(style, &rows[i]));
    sink_printf(&sink, "\n}\n");

    for (section = (int)UI_STYLE_SECTION_BUTTON;
         section < (int)UI_STYLE_SECTION_COUNT; ++section) {
        rows = ui_style_schema_section_fields((ui_style_section_t)section,
                                              &count);
        if (rows == NULL)
            continue;
        sink_printf(&sink, "\ntemplate %s {\n",
                    dashed(ui_style_schema_section_name(
                               (ui_style_section_t)section),
                           spelled, sizeof spelled));
        for (i = 0; i < count; ++i) {
            if (rows[i].kind == UI_STYLE_FIELD_INT)
                sink_printf(&sink, "    %s %d\n",
                            dashed(rows[i].field, spelled, sizeof spelled),
                            ui_style_field_int(style, &rows[i]));
            else if (rows[i].kind == UI_STYLE_FIELD_TEXT_STYLE)
                sink_printf(&sink, "    text-style %s\n",
                            style_text_style_name(
                                (ui_style_text_style_t)ui_style_field_int(
                                    style, &rows[i])));
        }
        encode_section_colors(&sink, style, rows, count, "    ", "        ");
        encode_section_palettes(&sink, style, rows, count, "    ");
        sink_printf(&sink, "}\n");
    }
    if (out != NULL && cap != 0)
        out[sink.length < cap ? sink.length : cap - 1u] = '\0';
    /* Bytes the text needs, whether or not the caller's buffer held them:
     * a truncated export is a failed export, not a shorter declaration. */
    return sink.length;
}

/* ------------------------------------------- equality and the round trip */

long ui_style_snapshot_first_difference(const ui_style_snapshot_t *a,
                                        const ui_style_snapshot_t *b,
                                        char *out, size_t out_cap)
{
    size_t i;
    if (out != NULL && out_cap != 0)
        out[0] = '\0';
    if (a == NULL || b == NULL) {
        ui_style_copy_error(out, out_cap, "a snapshot is missing");
        return 0;
    }
    if (a->schema_version != b->schema_version) {
        if (out != NULL)
            (void)snprintf(out, out_cap, "schema version %u != %u",
                           a->schema_version, b->schema_version);
        return 0;
    }
    for (i = 0; i < ui_style_schema_field_count(); ++i) {
        const ui_style_field_t *row = ui_style_schema_field(i);
        const char *section = ui_style_schema_section_name(
            (ui_style_section_t)row->section);
        if (row->kind == UI_STYLE_FIELD_COLOR) {
            ui_style_color_t left = ui_style_field_color(a, row);
            ui_style_color_t right = ui_style_field_color(b, row);
            if (left.r == right.r && left.g == right.g &&
                left.b == right.b && left.a == right.a)
                continue;
            if (out != NULL)
                (void)snprintf(out, out_cap,
                               "%s.%s %u,%u,%u,%u != %u,%u,%u,%u", section,
                               row->field, (unsigned)left.r, (unsigned)left.g,
                               (unsigned)left.b, (unsigned)left.a,
                               (unsigned)right.r, (unsigned)right.g,
                               (unsigned)right.b, (unsigned)right.a);
            return (long)i;
        }
        if (ui_style_field_int(a, row) == ui_style_field_int(b, row))
            continue;
        if (out != NULL)
            (void)snprintf(out, out_cap, "%s.%s %d != %d", section,
                           row->field, ui_style_field_int(a, row),
                           ui_style_field_int(b, row));
        return (long)i;
    }
    return -1;
}

int ui_style_roundtrip_check(const char *text, size_t length,
                             const ui_style_snapshot_t *expected,
                             char *error, size_t error_cap)
{
    ui_style_snapshot_t *decoded = NULL;
    char detail[UI_STYLE_ERROR_CAP];
    if (ui_style_decode_kdl_text(text, length, &decoded, error,
                                 error_cap) != 0)
        return -1;
    if (ui_style_snapshot_first_difference(expected, decoded, detail,
                                           sizeof detail) >= 0) {
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "round trip changed %s", detail);
        free(decoded);
        return -1;
    }
    free(decoded);
    ui_style_copy_error(error, error_cap, "");
    return 0;
}
