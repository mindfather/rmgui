/* ui_style_decode_core.c — the schema-driven operations core shared by every
 * style frontend (#784).
 *
 * Responsibility: turn a bounded list of (key path, value) operations into a
 * candidate rmgui_style_snapshot_t through the schema table, so an unknown key
 * is an error and a known one has exactly one destination. Tokens are
 * applied before templates so a template value may name a token; values are
 * stored unclamped on purpose (rmgui_style_validate rejects and keeps the
 * previous generation installed). The unit also owns the shared error
 * plumbing (rmgui__style_fail, rmgui__style_copy_error) and the field-shape grammar the
 * frontends consult.
 *
 * State/authority owner: none — every function works on caller-owned
 * style_decode_t/snapshot storage; the only failure state is the decode
 * context the caller owns. rmgui__style_field_write below is the family's one
 * mutable view into a snapshot's declared fields.
 *
 * Dependencies: the schema table through ui_style_schema.h's accessors (the
 * rows live in ui_style_schema.c — this unit never indexes them directly),
 * ui_style.h for the builtin snapshot it perturbs, and libc. No ckdl, no
 * Luau, no I/O.
 *
 * Boundary: family-private, reached through ui_style_decode_internal.h. Not
 * linked into product code: after #939 retires the Luau path the product
 * keeps only the public bytes-decode/install sequence.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style_kdl.c
 * (#784); style_text_style_name moved to rmgui/ui_style_encode.c with the
 * encoder. The only body changes are the table accesses that crossed units:
 * SECTIONS[].name and .path_prefix now go through
 * rmgui_style_schema_section_name()/rmgui_style_schema_section_path_prefix(), and
 * field_write is the promoted rmgui__style_field_write.
 */
#include "style_schema.h"

#include "style_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The mutable view of a declared field: one memcpy's distance into the
 * snapshot, shared by this unit's operation applier and by ui_style_schema.c's
 * typed setters — the family's only two writers. The const view stays
 * ui_style_schema.c's field_read. */
void *rmgui__style_field_write(rmgui_style_snapshot_t *style,
                        const rmgui_style_field_t *field)
{
    return (unsigned char *)(void *)style + field->offset;
}

/* ------------------------------------------------------- decoder core */

int rmgui__style_fail(style_decode_t *decode, const char *format, ...)
{
    va_list args;
    if (decode->error[0] == '\0') {
        va_start(args, format);
        (void)vsnprintf(decode->error, sizeof decode->error, format, args);
        va_end(args);
    }
    return -1;
}

void rmgui__style_copy_error(char *error, size_t cap, const char *message)
{
    if (error != NULL && cap != 0)
        (void)snprintf(error, cap, "%s", message != NULL ? message : "");
}

int rmgui__style_normalized_name(const char *data, size_t length,
                          char out[RMGUI_STYLE_MAX_STRING + 1u])
{
    size_t i;
    if (data == NULL || length == 0 || length > RMGUI_STYLE_MAX_STRING)
        return -1;
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)data[i];
        if (c == '-')
            c = '_';
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_'))
            return -1;
        out[i] = (char)c;
    }
    out[length] = '\0';
    return 0;
}

int rmgui__style_add(style_decode_t *decode, const char *path,
              const style_value_t *value)
{
    size_t length = strlen(path);
    style_operation_t *operation;
    if (decode->count >= RMGUI_STYLE_MAX_VALUES)
        return rmgui__style_fail(decode, "style value limit exceeded");
    if (length >= sizeof decode->operations[0].path)
        return rmgui__style_fail(decode, "style key path is too long");
    operation = &decode->operations[decode->count++];
    memcpy(operation->path, path, length + 1u);
    operation->value = *value;
    return 0;
}

int rmgui__style_add_path(style_decode_t *decode, const char *prefix,
                   const char *field, const style_value_t *value)
{
    char path[3u * (RMGUI_STYLE_MAX_STRING + 1u)];
    int written = snprintf(path, sizeof path, "%s.%s", prefix, field);
    if (written < 0 || (size_t)written >= sizeof path)
        return rmgui__style_fail(decode, "style key path is too long");
    return rmgui__style_add(decode, path, value);
}

/* A metric may be spelled as a spacing token everywhere except inside the
 * spacing and typography tokens themselves (RMGUI_STYLE_FIELD_LITERAL). */
static int style_token_metric(const rmgui_style_snapshot_t *style,
                              const style_value_t *value, int *out)
{
    if (value->kind == STYLE_VALUE_INTEGER) {
        *out = value->integer;
        return 0;
    }
    if (value->kind != STYLE_VALUE_STRING)
        return -1;
    if (strcmp(value->string, "xs") == 0)
        *out = style->spacing.xs;
    else if (strcmp(value->string, "sm") == 0)
        *out = style->spacing.sm;
    else if (strcmp(value->string, "md") == 0)
        *out = style->spacing.md;
    else if (strcmp(value->string, "lg") == 0)
        *out = style->spacing.lg;
    else if (strcmp(value->string, "xl") == 0)
        *out = style->spacing.xl;
    else
        return -1;
    return 0;
}

static int style_resolve_color(const rmgui_style_snapshot_t *style,
                               const style_value_t *value,
                               rmgui_color_t *out)
{
    const rmgui_style_field_t *token;
    if (value->kind == STYLE_VALUE_COLOR) {
        *out = value->color;
        return 0;
    }
    if (value->kind != STYLE_VALUE_STRING)
        return -1;
    token = rmgui_style_schema_find(RMGUI_STYLE_SECTION_TOKENS_COLORS,
                                 value->string);
    if (token == NULL)
        return -1;
    *out = rmgui_style_field_color(style, token);
    return 0;
}

static int style_text_style(const style_value_t *value,
                            rmgui_style_text_t *out)
{
    if (value->kind != STYLE_VALUE_STRING)
        return -1;
    if (strcmp(value->string, "body") == 0)
        *out = RMGUI_STYLE_TEXT_BODY;
    else if (strcmp(value->string, "heading") == 0)
        *out = RMGUI_STYLE_TEXT_HEADING;
    else if (strcmp(value->string, "button") == 0)
        *out = RMGUI_STYLE_TEXT_BUTTON;
    else
        return -1;
    return 0;
}

/* The template section a declaration's template name selects. */
static rmgui_style_section_t style_template_section(const char *name)
{
    int section;
    if (name == NULL)
        return RMGUI_STYLE_SECTION_COUNT;
    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section)
        if (strcmp(rmgui_style_schema_section_name(
                       (rmgui_style_section_t)section), name) == 0)
            return (rmgui_style_section_t)section;
    return RMGUI_STYLE_SECTION_COUNT;
}

int rmgui__style_template_valid(const char *name)
{
    return style_template_section(name) != RMGUI_STYLE_SECTION_COUNT;
}

style_field_shape_t rmgui__style_template_field_shape(const char *template_name,
                                               const char *field)
{
    rmgui_style_section_t section = style_template_section(template_name);
    const rmgui_style_field_t *row;
    if (section == RMGUI_STYLE_SECTION_COUNT || field == NULL)
        return STYLE_FIELD_UNKNOWN;
    /* Declared once in the grammar, stores nothing: every template's text
     * overflow behaviour is ellipsis, and the key exists so a declaration can
     * say so out loud. */
    if (strcmp(field, "overflow") == 0)
        return STYLE_FIELD_IGNORED;
    row = rmgui_style_schema_find(section, field);
    if (row != NULL)
        return (style_field_shape_t)row->kind;
    /* `pad N` is the shorthand for pad-x and pad-y, and only where both
     * exist: field declares its own single `pad`, which the lookup above
     * already answered. */
    if (strcmp(field, "pad") == 0 &&
        rmgui_style_schema_find(section, "pad_x") != NULL &&
        rmgui_style_schema_find(section, "pad_y") != NULL)
        return STYLE_FIELD_PAD_SHORTHAND;
    return STYLE_FIELD_UNKNOWN;
}

/*
 * One operation -> one field. Returns 1 when applied, 0 when the operation
 * belongs to the other pass (tokens are applied before templates so a
 * template value may name a token), -1 when the key or the value is invalid.
 */
static int style_apply_operation(rmgui_style_snapshot_t *style,
                                 const style_operation_t *operation,
                                 int tokens_pass)
{
    const char *path = operation->path;
    const style_value_t *value = &operation->value;
    const rmgui_style_field_t *row;
    int section;
    for (section = 0; section < (int)RMGUI_STYLE_SECTION_COUNT; ++section) {
        const char *prefix = rmgui_style_schema_section_path_prefix(
            (rmgui_style_section_t)section);
        size_t length = strlen(prefix);
        const char *field;
        int is_token = section < (int)RMGUI_STYLE_SECTION_BUTTON;
        if (strncmp(path, prefix, length) != 0 || path[length] != '.')
            continue;
        field = path + length + 1u;
        if (strchr(field, '.') != NULL)
            continue; /* a longer section owns this path */
        if (is_token != (tokens_pass != 0))
            return 0;
        row = rmgui_style_schema_find((rmgui_style_section_t)section, field);
        if (row == NULL) {
            if (!is_token && strcmp(field, "overflow") == 0)
                return value->kind == STYLE_VALUE_STRING &&
                               strcmp(value->string, "ellipsis") == 0
                           ? 1 : -1;
            return -1;
        }
        switch ((rmgui_style_field_kind_t)row->kind) {
        case RMGUI_STYLE_FIELD_KIND_INT: {
            int metric;
            if ((row->flags & RMGUI_STYLE_FIELD_LITERAL) != 0) {
                if (value->kind != STYLE_VALUE_INTEGER)
                    return -1;
                metric = value->integer;
            } else if (style_token_metric(style, value, &metric) != 0) {
                return -1;
            }
            /* Stored unclamped on purpose: rmgui_style_validate is what
             * rejects an out-of-range declaration, and rejecting it keeps
             * the previous generation installed. */
            memcpy(rmgui__style_field_write(style, row), &metric, sizeof metric);
            return 1;
        }
        case RMGUI_STYLE_FIELD_KIND_COLOR: {
            rmgui_color_t color;
            if (style_resolve_color(style, value, &color) != 0)
                return -1;
            rmgui_style_field_set_color(style, row, color);
            return 1;
        }
        case RMGUI_STYLE_FIELD_KIND_TEXT_STYLE: {
            rmgui_style_text_t text_style;
            if (style_text_style(value, &text_style) != 0)
                return -1;
            memcpy(rmgui__style_field_write(style, row), &text_style,
                   sizeof text_style);
            return 1;
        }
        default:
            return -1;
        }
    }
    return tokens_pass ? 0 : -1;
}

int rmgui__style_build_snapshot(style_decode_t *decode, rmgui_style_snapshot_t **out)
{
    rmgui_style_snapshot_t *style;
    size_t i;
    if (!decode->schema_seen)
        return rmgui__style_fail(decode, "mandatory top-level schema 1 is missing");
    style = rmgui_style_load_builtin();
    if (style == NULL)
        return rmgui__style_fail(decode, "style snapshot allocation failed");
    for (i = 0; i < decode->count; ++i) {
        if (style_apply_operation(style, &decode->operations[i], 1) < 0) {
            free(style);
            return rmgui__style_fail(decode, "invalid value for %s",
                              decode->operations[i].path);
        }
    }
    for (i = 0; i < decode->count; ++i) {
        if (style_apply_operation(style, &decode->operations[i], 0) < 0) {
            free(style);
            return rmgui__style_fail(decode, "unknown or invalid style key %s",
                              decode->operations[i].path);
        }
    }
    *out = style;
    return 0;
}
