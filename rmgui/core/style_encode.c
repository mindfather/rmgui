/*
 * The schema-1 KDL writer and the round-trip check, both walking the schema
 * rows the decoder accepts, so what is written cannot drift from what is
 * read.
 */
#include "style_schema.h"

#include "style_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* snprintf-shaped sink: `length` counts the bytes the text needs whether or
 * not `out` held them; what fits is written and terminated. */
typedef struct {
    char *out;
    size_t cap;
    size_t length;
} sink_t;

static void sink_printf(sink_t *sink, const char *format, ...)
{
    va_list args;
    int written;
    int fits = sink->out != NULL && sink->length < sink->cap;
    va_start(args, format);
    written = vsnprintf(fits ? sink->out + sink->length : NULL,
                        fits ? sink->cap - sink->length : 0u, format, args);
    va_end(args);
    if (written > 0)
        sink->length += (size_t)written;
}

/* KDL spells the schema's names with dashes. */
static const char *dashed(const char *normalized, char out[STYLE_NAME_CAP])
{
    size_t i;
    for (i = 0; i + 1u < STYLE_NAME_CAP && normalized[i] != '\0'; ++i)
        out[i] = normalized[i] == '_' ? '-' : normalized[i];
    out[i] = '\0';
    return out;
}

static void encode_colors(sink_t *sink, const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *rows, size_t count)
{
    char spelled[STYLE_NAME_CAP];
    size_t i;
    int opened = 0;
    for (i = 0; i < count; ++i) {
        rmgui_color_t color;
        if (rows[i].kind != RMGUI_STYLE_FIELD_KIND_COLOR ||
            (rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) != 0u)
            continue;
        if (!opened) {
            sink_printf(sink, "    colors {\n");
            opened = 1;
        }
        color = rmgui_style_field_color(style, &rows[i]);
        sink_printf(sink, "        %s %u %u %u %u\n",
                    dashed(rmgui_style_field_name(&rows[i]), spelled),
                    (unsigned)color.r, (unsigned)color.g, (unsigned)color.b,
                    (unsigned)color.a);
    }
    if (opened)
        sink_printf(sink, "    }\n");
}

/* A palette is a run of PALETTE rows named <palette>_<index>; each run is
 * written as one flat node of RGBA quadruples. */
static void encode_palettes(sink_t *sink, const rmgui_style_snapshot_t *style,
                            const rmgui_style_field_t *rows, size_t count)
{
    char spelled[STYLE_NAME_CAP];
    size_t i = 0;
    while (i < count) {
        const char *name = rmgui_style_field_name(&rows[i]);
        const char *tail = strrchr(name, '_');
        size_t stem;
        if ((rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) == 0u || tail == NULL) {
            ++i;
            continue;
        }
        stem = (size_t)(tail - name);
        memcpy(spelled, name, stem);
        spelled[stem] = '\0';
        sink_printf(sink, "    %s", dashed(spelled, spelled));
        for (; i < count && (rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) != 0u &&
               strncmp(rmgui_style_field_name(&rows[i]), name, stem + 1u) == 0;
             ++i) {
            rmgui_color_t color = rmgui_style_field_color(style, &rows[i]);
            sink_printf(sink, " %u %u %u %u", (unsigned)color.r,
                        (unsigned)color.g, (unsigned)color.b, (unsigned)color.a);
        }
        sink_printf(sink, "\n");
    }
}

/* `spacing xs=2 sm=4 ...`: a token group as properties of one node. */
static void encode_token_ints(sink_t *sink, const rmgui_style_snapshot_t *style,
                              rmgui_style_section_t section, const char *node)
{
    char spelled[STYLE_NAME_CAP];
    size_t count;
    size_t i;
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(section, &count);
    sink_printf(sink, "    %s", node);
    for (i = 0; i < count; ++i)
        sink_printf(sink, " %s=%d",
                    dashed(rmgui_style_field_name(&rows[i]), spelled),
                    rmgui_style_field_int(style, &rows[i]));
    sink_printf(sink, "\n");
}

static void encode_template(sink_t *sink, const rmgui_style_snapshot_t *style,
                            rmgui_style_section_t section)
{
    char spelled[STYLE_NAME_CAP];
    size_t count;
    size_t i;
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(section, &count);
    sink_printf(sink, "\ntemplate %s {\n",
                dashed(rmgui_style_schema_section_name(section), spelled));
    for (i = 0; i < count; ++i) {
        int value = rmgui_style_field_int(style, &rows[i]);
        if (rows[i].kind == RMGUI_STYLE_FIELD_KIND_INT)
            sink_printf(sink, "    %s %d\n",
                        dashed(rmgui_style_field_name(&rows[i]), spelled), value);
        else if (rows[i].kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE)
            sink_printf(sink, "    text-style %s\n",
                        value >= 0 && value < (int)RMGUI_STYLE_TEXT_COUNT
                            ? rmgui__style_text_names[value]
                            : rmgui__style_text_names[RMGUI_STYLE_TEXT_BODY]);
    }
    encode_colors(sink, style, rows, count);
    encode_palettes(sink, style, rows, count);
    sink_printf(sink, "}\n");
}

size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *style, char *out,
                              size_t cap)
{
    sink_t sink;
    size_t count;
    const rmgui_style_field_t *colors =
        rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_TOKENS_COLORS, &count);
    int section;
    if (out != NULL && cap != 0)
        out[0] = '\0';
    if (style == NULL)
        return 0;
    sink.out = out;
    sink.cap = cap;
    sink.length = 0;
    sink_printf(&sink,
                "// rmgui style, written by rmgui_style_encode_kdl from the\n"
                "// rmgui style schema. Every value below is literal:\n"
                "// decode(encode(s)) == s.\n\n");
    sink_printf(&sink, "schema %u\n\ntokens {\n", RMGUI_STYLE_SCHEMA_VERSION);
    encode_token_ints(&sink, style, RMGUI_STYLE_SECTION_TOKENS_SPACING, "spacing");
    encode_colors(&sink, style, colors, count);
    encode_token_ints(&sink, style, RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY,
                      "typography");
    sink_printf(&sink, "}\n");
    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section)
        encode_template(&sink, style, (rmgui_style_section_t)section);
    return sink.length;
}

/* -1 when every schema field of `a` and `b` agrees, otherwise the index of
 * the first differing row, described in `out`. */
static long first_difference(const rmgui_style_snapshot_t *a,
                             const rmgui_style_snapshot_t *b,
                             char *out, size_t out_cap)
{
    size_t i;
    for (i = 0; i < (size_t)STYLE_ROW_COUNT; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        const char *section = rmgui_style_schema_section_name(
            (rmgui_style_section_t)row->section);
        const char *name = rmgui_style_field_name(row);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t left = rmgui_style_field_color(a, row);
            rmgui_color_t right = rmgui_style_field_color(b, row);
            if (memcmp(&left, &right, sizeof left) == 0)
                continue;
            if (out != NULL && out_cap != 0)
                (void)snprintf(out, out_cap, "%s.%s %u,%u,%u,%u != %u,%u,%u,%u",
                               section, name, (unsigned)left.r, (unsigned)left.g,
                               (unsigned)left.b, (unsigned)left.a,
                               (unsigned)right.r, (unsigned)right.g,
                               (unsigned)right.b, (unsigned)right.a);
            return (long)i;
        }
        if (rmgui_style_field_int(a, row) == rmgui_style_field_int(b, row))
            continue;
        if (out != NULL && out_cap != 0)
            (void)snprintf(out, out_cap, "%s.%s %d != %d", section, name,
                           rmgui_style_field_int(a, row),
                           rmgui_style_field_int(b, row));
        return (long)i;
    }
    return -1;
}

int rmgui_style_roundtrip_check(const char *text, size_t length,
                                const rmgui_style_snapshot_t *expected,
                                char *error, size_t error_cap)
{
    rmgui_style_snapshot_t decoded;
    char detail[RMGUI_STYLE_ERROR_CAP];
    if (expected == NULL) {
        rmgui__style_copy_error(error, error_cap, "no expected declaration");
        return -1;
    }
    if (rmgui_style_decode_kdl(text, length, &decoded, error, error_cap) != 0)
        return -1;
    if (first_difference(expected, &decoded, detail, sizeof detail) >= 0) {
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "round trip changed %s", detail);
        return -1;
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
