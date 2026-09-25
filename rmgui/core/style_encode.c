/* ui_style_encode.c — the schema-1 KDL writer, declaration equality and the
 * round-trip check (#784).
 *
 * Responsibility: write a snapshot back out as schema-1 KDL from the same
 * table the decoder accepts (dashed spellings, palettes in the flat form),
 * compare two snapshots field-by-field over the whole table, and make
 * decode(encode(s)) == s a verifiable claim rather than a hope. A truncated
 * export is a failed export: rmgui_style_encode_kdl returns the bytes the text
 * needs whether or not the caller's buffer held them.
 *
 * State/authority owner: none — the sink is caller-owned stack storage;
 * style_text_style_name is a static spelling helper with no state.
 *
 * Dependencies: the schema table through ui_style_schema.h's accessors (the
 * rows live in ui_style_schema.c — never indexed directly here),
 * rmgui__style_copy_error from the decode core through
 * ui_style_decode_internal.h, and rmgui_style_decode_kdl_text
 * (rmgui/ui_style_kdl.c) for the round trip. No ckdl include: the writer is
 * hand-rolled so the encoder can sit in the no-ckdl library link.
 *
 * Boundary: library-side (rmgui); the public surface is rmgui_style_encode_kdl,
 * rmgui_style_first_difference and rmgui_style_roundtrip_check in
 * rmgui/ui_style.h. If #939's encoder-retirement contingency lands, this is
 * the one unit that would move to the product.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style_kdl.c
 * (#784), together with style_text_style_name from the decoder-core region.
 * The only body changes are the table accesses that crossed units:
 * SECTIONS[].name goes through rmgui_style_schema_section_name() and
 * rmgui_style_first_difference walks the table through
 * rmgui_style_schema_field_count()/rmgui_style_schema_field().
 */
#include "style_schema.h"

#include "style_internal.h"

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
                             const char *name, rmgui_color_t color)
{
    char spelled[RMGUI_STYLE_MAX_STRING + 1u];
    sink_printf(sink, "%s%s %u %u %u %u\n", indent,
                dashed(name, spelled, sizeof spelled), (unsigned)color.r,
                (unsigned)color.g, (unsigned)color.b, (unsigned)color.a);
}

static void encode_section_colors(style_sink_t *sink,
                                  const rmgui_style_snapshot_t *style,
                                  const rmgui_style_field_t *rows, size_t count,
                                  const char *open_indent,
                                  const char *row_indent)
{
    size_t i;
    int opened = 0;
    for (i = 0; i < count; ++i) {
        if (rows[i].kind != RMGUI_STYLE_FIELD_KIND_COLOR ||
            (rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) != 0)
            continue;
        if (!opened) {
            sink_printf(sink, "%scolors {\n", open_indent);
            opened = 1;
        }
        encode_color_row(sink, row_indent, rows[i].field,
                         rmgui_style_field_color(style, &rows[i]));
    }
    if (opened)
        sink_printf(sink, "%s}\n", open_indent);
}

/* cursor-pal / orb-pal: one node per palette, four components per entry, in
 * the flat form the decoder accepts at the template's own depth. */
static void encode_section_palettes(style_sink_t *sink,
                                    const rmgui_style_snapshot_t *style,
                                    const rmgui_style_field_t *rows,
                                    size_t count, const char *indent)
{
    char palette[RMGUI_STYLE_MAX_STRING + 1u];
    char spelled[RMGUI_STYLE_MAX_STRING + 1u];
    size_t i;
    size_t j;
    for (i = 0; i < count; ++i) {
        const char *tail;
        if ((rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) == 0)
            continue;
        tail = strrchr(rows[i].field, '_');
        if (tail == NULL || (size_t)(tail - rows[i].field) >= sizeof palette)
            continue;
        memcpy(palette, rows[i].field, (size_t)(tail - rows[i].field));
        palette[tail - rows[i].field] = '\0';
        if (i > 0 && (rows[i - 1u].flags & RMGUI_STYLE_FIELD_PALETTE) != 0 &&
            strncmp(rows[i - 1u].field, palette, strlen(palette)) == 0)
            continue; /* already emitted with its first entry */
        sink_printf(sink, "%s%s", indent,
                    dashed(palette, spelled, sizeof spelled));
        for (j = i; j < count; ++j) {
            rmgui_color_t color;
            if ((rows[j].flags & RMGUI_STYLE_FIELD_PALETTE) == 0 ||
                strncmp(rows[j].field, palette, strlen(palette)) != 0)
                continue;
            color = rmgui_style_field_color(style, &rows[j]);
            sink_printf(sink, " %u %u %u %u", (unsigned)color.r,
                        (unsigned)color.g, (unsigned)color.b,
                        (unsigned)color.a);
        }
        sink_printf(sink, "\n");
    }
}

static const char *style_text_style_name(rmgui_style_text_t style)
{
    switch (style) {
    case RMGUI_STYLE_TEXT_HEADING:
        return "heading";
    case RMGUI_STYLE_TEXT_BUTTON:
        return "button";
    case RMGUI_STYLE_TEXT_BODY:
    case RMGUI_STYLE_TEXT_COUNT:
    default:
        return "body";
    }
}

size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *style, char *out,
                           size_t cap)
{
    style_sink_t sink;
    char spelled[RMGUI_STYLE_MAX_STRING + 1u];
    const rmgui_style_field_t *rows;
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
                "// automugen ui style, written by rmgui_style_encode_kdl from\n"
                "// the schema table in rmgui/ui_style_schema.h.\n"
                "// Every value below is literal: decode(encode(s)) == s.\n\n");
    sink_printf(&sink, "schema %u\n\n", RMGUI_STYLE_SCHEMA_VERSION);

    sink_printf(&sink, "tokens {\n    spacing");
    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_TOKENS_SPACING,
                                          &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, " %s=%d",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    rmgui_style_field_int(style, &rows[i]));
    sink_printf(&sink, "\n");
    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_TOKENS, &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, "    %s %d\n",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    rmgui_style_field_int(style, &rows[i]));
    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_TOKENS_COLORS,
                                          &count);
    encode_section_colors(&sink, style, rows, count, "    ", "        ");
    sink_printf(&sink, "    typography");
    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY,
                                          &count);
    for (i = 0; i < count; ++i)
        sink_printf(&sink, " %s=%d",
                    dashed(rows[i].field, spelled, sizeof spelled),
                    rmgui_style_field_int(style, &rows[i]));
    sink_printf(&sink, "\n}\n");

    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section) {
        rows = rmgui_style_schema_section_fields((rmgui_style_section_t)section,
                                              &count);
        if (rows == NULL)
            continue;
        sink_printf(&sink, "\ntemplate %s {\n",
                    dashed(rmgui_style_schema_section_name(
                               (rmgui_style_section_t)section),
                           spelled, sizeof spelled));
        for (i = 0; i < count; ++i) {
            if (rows[i].kind == RMGUI_STYLE_FIELD_KIND_INT)
                sink_printf(&sink, "    %s %d\n",
                            dashed(rows[i].field, spelled, sizeof spelled),
                            rmgui_style_field_int(style, &rows[i]));
            else if (rows[i].kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE)
                sink_printf(&sink, "    text-style %s\n",
                            style_text_style_name(
                                (rmgui_style_text_t)rmgui_style_field_int(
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

long rmgui_style_first_difference(const rmgui_style_snapshot_t *a,
                                        const rmgui_style_snapshot_t *b,
                                        char *out, size_t out_cap)
{
    size_t i;
    if (out != NULL && out_cap != 0)
        out[0] = '\0';
    if (a == NULL || b == NULL) {
        rmgui__style_copy_error(out, out_cap, "a snapshot is missing");
        return 0;
    }
    if (a->schema_version != b->schema_version) {
        if (out != NULL)
            (void)snprintf(out, out_cap, "schema version %u != %u",
                           a->schema_version, b->schema_version);
        return 0;
    }
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        const char *section = rmgui_style_schema_section_name(
            (rmgui_style_section_t)row->section);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t left = rmgui_style_field_color(a, row);
            rmgui_color_t right = rmgui_style_field_color(b, row);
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
        if (rmgui_style_field_int(a, row) == rmgui_style_field_int(b, row))
            continue;
        if (out != NULL)
            (void)snprintf(out, out_cap, "%s.%s %d != %d", section,
                           row->field, rmgui_style_field_int(a, row),
                           rmgui_style_field_int(b, row));
        return (long)i;
    }
    return -1;
}

int rmgui_style_roundtrip_check(const char *text, size_t length,
                             const rmgui_style_snapshot_t *expected,
                             char *error, size_t error_cap)
{
    rmgui_style_snapshot_t *decoded = NULL;
    char detail[RMGUI_STYLE_ERROR_CAP];
    if (rmgui_style_decode_kdl_text(text, length, &decoded, error,
                                 error_cap) != 0)
        return -1;
    if (rmgui_style_first_difference(expected, decoded, detail,
                                           sizeof detail) >= 0) {
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "round trip changed %s", detail);
        free(decoded);
        return -1;
    }
    free(decoded);
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
