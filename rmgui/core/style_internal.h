/*
 * ui_style_decode_internal.h — the family-private seam of the rmgui style
 * codec (#784): the schema-driven operations core
 * (rmgui/ui_style_decode_core.c), the KDL frontend (rmgui/ui_style_kdl.c),
 * the encoder (rmgui/ui_style_encode.c) and the table storage
 * (rmgui/ui_style_schema.c) meet here.
 *
 * A frontend produces a bounded list of (key path, value) operations that
 * the schema table turns into a snapshot. Naming that form here is what
 * keeps the table the single authority for both directions of the codec.
 *
 * Nothing outside src/rmgui/ includes this header (#939): hosts decode
 * through rmgui_style_decode_kdl_file/rmgui_style_decode_kdl_text and install
 * through rmgui_style_install, all in rmgui/ui_style.h.
 *
 * Provenance: moved from client/src/ui_style_decode_internal.h (#784); the
 * one addition is the promoted rmgui__style_field_write, the mutable field view
 * the split put on the decode core.
 */
#ifndef RMGUI_STYLE_INTERNAL_H
#define RMGUI_STYLE_INTERNAL_H

#include <stddef.h>

#include "style.h"
#include "style_schema.h"

typedef enum {
    STYLE_VALUE_INTEGER,
    STYLE_VALUE_STRING,
    STYLE_VALUE_COLOR
} style_value_kind_t;

typedef struct {
    style_value_kind_t kind;
    int integer;
    char string[RMGUI_STYLE_MAX_STRING + 1u];
    rmgui_color_t color;
} style_value_t;

typedef struct {
    char path[3u * (RMGUI_STYLE_MAX_STRING + 1u)];
    style_value_t value;
} style_operation_t;

typedef struct {
    style_operation_t operations[RMGUI_STYLE_MAX_VALUES];
    size_t count;
    size_t nodes;
    size_t values;
    int schema_seen;
    char error[RMGUI_STYLE_ERROR_CAP];
} style_decode_t;

/* First failure wins: the message names the token that failed, not the last
 * unwind step. Always returns -1 so callers can `return rmgui__style_fail(...)`. */
int rmgui__style_fail(style_decode_t *decode, const char *format, ...);
void rmgui__style_copy_error(char *error, size_t cap, const char *message);

/*
 * What a template field looks like in a declaration. The frontends need this
 * much of the schema and nothing more: the destination is the table's job.
 */
typedef enum {
    STYLE_FIELD_UNKNOWN = -1,
    STYLE_FIELD_INT = 0,          /* == RMGUI_STYLE_FIELD_KIND_INT */
    STYLE_FIELD_COLOR = 1,        /* == RMGUI_STYLE_FIELD_KIND_COLOR */
    STYLE_FIELD_TEXT_STYLE = 2,   /* == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE */
    STYLE_FIELD_PAD_SHORTHAND,    /* `pad N` sets both pad-x and pad-y */
    STYLE_FIELD_IGNORED           /* declared, stores nothing: overflow */
} style_field_shape_t;

int rmgui__style_template_valid(const char *name);
style_field_shape_t rmgui__style_template_field_shape(const char *template_name,
                                               const char *field);
/* KDL/Luau identifier -> the normalized (lowercase, underscored) name the
 * schema table spells. Returns -1 for an invalid or over-long name. */
int rmgui__style_normalized_name(const char *data, size_t length,
                          char out[RMGUI_STYLE_MAX_STRING + 1u]);
int rmgui__style_add(style_decode_t *decode, const char *path,
              const style_value_t *value);
int rmgui__style_add_path(style_decode_t *decode, const char *prefix,
                   const char *field, const style_value_t *value);
/* The family's one mutable view into a snapshot's declared fields: the
 * address a row's value lives at, shared by the decode core's operation
 * applier and ui_style_schema.c's typed setters. */
void *rmgui__style_field_write(rmgui_style_snapshot_t *style,
                        const rmgui_style_field_t *field);
/* Operations -> a heap snapshot: tokens first, so a template value may name a
 * token, then templates. The caller validates and installs. */
int rmgui__style_build_snapshot(style_decode_t *decode, rmgui_style_snapshot_t **out);

#endif /* RMGUI_STYLE_INTERNAL_H */
