/*
 * Decode core: applies declared values to a candidate snapshot through the
 * schema rows, so an unknown key is an error and a known one has exactly one
 * destination. Frontend-independent; the KDL frontend drives it.
 *
 * Values are stored unclamped: rmgui_style_validate, run when the decode
 * finishes, is what rejects an out-of-range declaration.
 */
#include "style_schema.h"

#include "style_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void rmgui__style_decode_begin(style_decode_t *decode, rmgui_style_scheme_t base,
                               char *error, size_t error_cap)
{
    memset(decode, 0, sizeof *decode);
    decode->candidate = *rmgui_style_builtin();
    (void)rmgui_style_scheme_apply(&decode->candidate, base);
    decode->error = error;
    decode->error_cap = error_cap;
    rmgui__style_copy_error(error, error_cap, "");
}

int rmgui__style_fail(style_decode_t *decode, const char *format, ...)
{
    va_list args;
    if (decode->failed)
        return -1;
    decode->failed = 1;
    if (decode->error != NULL && decode->error_cap != 0) {
        va_start(args, format);
        (void)vsnprintf(decode->error, decode->error_cap, format, args);
        va_end(args);
    }
    return -1;
}

int rmgui__style_normalized_name(const char *data, size_t length,
                                 char out[STYLE_NAME_CAP])
{
    size_t i;
    if (data == NULL || length == 0 || length >= STYLE_NAME_CAP)
        return -1;
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)data[i];
        if (c == '-')
            c = '_';
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            return -1;
        out[i] = (char)c;
    }
    out[length] = '\0';
    return 0;
}

rmgui_style_section_t rmgui__style_template_section(const char *name)
{
    int section;
    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section) {
        const char *spelled = rmgui_style_schema_section_name(
            (rmgui_style_section_t)section);
        size_t i = 0;
        while (spelled[i] != '\0' &&
               (spelled[i] == name[i] ||
                (spelled[i] == '-' && name[i] == '_')))
            ++i;
        if (spelled[i] == '\0' && name[i] == '\0')
            return (rmgui_style_section_t)section;
    }
    return RMGUI_STYLE_SECTION_COUNT;
}

style_field_shape_t rmgui__style_field_shape(rmgui_style_section_t section,
                                             const char *field)
{
    const rmgui_style_field_t *row = rmgui__style_schema_find(section, field);
    if (row != NULL) {
        switch ((rmgui_style_field_kind_t)row->kind) {
        case RMGUI_STYLE_FIELD_KIND_INT:
            return STYLE_FIELD_INT;
        case RMGUI_STYLE_FIELD_KIND_COLOR:
            return STYLE_FIELD_COLOR;
        case RMGUI_STYLE_FIELD_KIND_TEXT_STYLE:
            return STYLE_FIELD_TEXT_STYLE;
        case RMGUI_STYLE_FIELD_KIND_SPRING:
            return STYLE_FIELD_SPRING;
        }
    }
    if (strcmp(field, "padding") == 0 &&
        rmgui__style_schema_find(section, "padding_x") != NULL &&
        rmgui__style_schema_find(section, "padding_y") != NULL)
        return STYLE_FIELD_PAD_SHORTHAND;
    return STYLE_FIELD_UNKNOWN;
}

static size_t row_index(const rmgui_style_field_t *row)
{
    return (size_t)(row - rmgui_style_schema_field(0));
}

static int named_value(const char *name, const char *names, size_t stride,
                       size_t count, int *out)
{
    size_t i;
    for (i = 0; i < count; ++i)
        if (strcmp(names + i * stride, name) == 0) {
            *out = (int)i;
            return 0;
        }
    return -1;
}

/* Token colours copy by value; template references remain live in snapshot. */
static int apply_token(style_decode_t *decode, const rmgui_style_field_t *row,
                       const rmgui_style_field_t *token)
{
    if (row->section >= (uint8_t)RMGUI_STYLE_SECTION_BUTTON) {
        decode->token_ref[row_index(row)] = (uint8_t)(row_index(token) + 1u);
        return 0;
    }
    (void)rmgui_style_field_set_color(
        &decode->candidate, row,
        rmgui_style_field_color(&decode->candidate, token));
    return 0;
}

/* Stores one value into one row. Returns -1 when the value does not fit the
 * row's kind. */
static int apply_row(style_decode_t *decode, const rmgui_style_field_t *row,
                     const style_value_t *value)
{
    const rmgui_style_field_t *token;
    int named;
    decode->token_ref[row_index(row)] = 0u;
    switch ((rmgui_style_field_kind_t)row->kind) {
    case RMGUI_STYLE_FIELD_KIND_INT:
        if (value->kind == STYLE_VALUE_INTEGER) {
            rmgui__style_field_store(&decode->candidate, row, value->integer);
            decode->candidate.token_ref[row_index(row)] = 0u;
            return 0;
        }
        if (value->kind != STYLE_VALUE_NAME ||
            (row->flags & RMGUI_STYLE_FIELD_LITERAL) != 0u)
            return -1;
        token = rmgui__style_schema_find(RMGUI_STYLE_SECTION_SPACING,
                                         value->name);
        return token != NULL ? apply_token(decode, row, token) : -1;
    case RMGUI_STYLE_FIELD_KIND_COLOR:
        if (value->kind == STYLE_VALUE_COLOR) {
            (void)rmgui_style_field_set_color(&decode->candidate, row, value->color);
            return 0;
        }
        if (value->kind != STYLE_VALUE_NAME)
            return -1;
        token = rmgui__style_schema_find(RMGUI_STYLE_SECTION_COLORS, value->name);
        return token != NULL ? apply_token(decode, row, token) : -1;
    case RMGUI_STYLE_FIELD_KIND_TEXT_STYLE:
        if (value->kind != STYLE_VALUE_NAME ||
            named_value(value->name, &rmgui__style_text_names[0][0],
                        sizeof rmgui__style_text_names[0], RMGUI_STYLE_TEXT_COUNT,
                        &named) != 0)
            return -1;
        rmgui__style_field_store(&decode->candidate, row, named);
        return 0;
    case RMGUI_STYLE_FIELD_KIND_SPRING:
        if (value->kind != STYLE_VALUE_NAME ||
            named_value(value->name, &rmgui__style_spring_names[0][0],
                        sizeof rmgui__style_spring_names[0], RMGUI_STYLE_SPRING_COUNT,
                        &named) != 0)
            return -1;
        rmgui__style_field_store(&decode->candidate, row, named);
        return 0;
    }
    return -1;
}

static int fail_value(style_decode_t *decode, rmgui_style_section_t section,
                      const char *field)
{
    char dashed[STYLE_NAME_CAP];
    size_t i;
    for (i = 0; field[i] != '\0' && i + 1u < sizeof dashed; ++i)
        dashed[i] = field[i] == '_' ? '-' : field[i];
    dashed[i] = '\0';
    return rmgui__style_fail(decode, "unknown or invalid style key %s.%s",
                             rmgui_style_schema_section_name(section), dashed);
}

int rmgui__style_decode_set(style_decode_t *decode, rmgui_style_section_t section,
                            const char *field, const style_value_t *value)
{
    const rmgui_style_field_t *row;
    switch (rmgui__style_field_shape(section, field)) {
    case STYLE_FIELD_INT:
    case STYLE_FIELD_COLOR:
    case STYLE_FIELD_TEXT_STYLE:
    case STYLE_FIELD_SPRING:
        row = rmgui__style_schema_find(section, field);
        return apply_row(decode, row, value) == 0
                   ? 0 : fail_value(decode, section, field);
    case STYLE_FIELD_PAD_SHORTHAND:
        if (apply_row(decode, rmgui__style_schema_find(section, "padding_x"), value) != 0 ||
            apply_row(decode, rmgui__style_schema_find(section, "padding_y"), value) != 0)
            return fail_value(decode, section, "padding");
        return 0;
    case STYLE_FIELD_UNKNOWN:
        break;
    }
    return fail_value(decode, section, field);
}

int rmgui__style_decode_finish(style_decode_t *decode)
{
    size_t i;
    if (decode->failed)
        return -1;
    if (!decode->schema_seen)
        return rmgui__style_fail(decode, "mandatory top-level schema 2 is missing");
    for (i = 0; i < (size_t)STYLE_ROW_COUNT; ++i) {
        const rmgui_style_field_t *row, *token;
        if (decode->token_ref[i] == 0u)
            continue;
        row = rmgui_style_schema_field(i);
        token = rmgui_style_schema_field(decode->token_ref[i] - 1u);
        if (rmgui_style_field_set_reference(&decode->candidate, row, token) != 0)
            return fail_value(decode, (rmgui_style_section_t)row->section,
                              rmgui_style_field_name(row));
    }
    if (rmgui_style_validate(&decode->candidate, decode->error,
                             decode->error_cap) != 0) {
        decode->failed = 1;
        return -1;
    }
    return 0;
}
