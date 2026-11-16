/* Declarative schema-3 fields: read-only row metadata and typed accessors. */
#ifndef RMGUI_STYLE_SCHEMA_H
#define RMGUI_STYLE_SCHEMA_H
#include <stddef.h>
#include <stdint.h>
#include "style.h"
/* Three top-level token groups, twelve class templates, one shell section. */
typedef enum {
    RMGUI_STYLE_SECTION_SPACING, RMGUI_STYLE_SECTION_FONT_SIZE_DELTA,
    RMGUI_STYLE_SECTION_COLORS, RMGUI_STYLE_SECTION_BUTTON,
    RMGUI_STYLE_SECTION_DROPDOWN, RMGUI_STYLE_SECTION_SLIDER,
    RMGUI_STYLE_SECTION_CHOICE, RMGUI_STYLE_SECTION_LIST_ROW,
    RMGUI_STYLE_SECTION_TEXT_FIELD, RMGUI_STYLE_SECTION_TAB,
    RMGUI_STYLE_SECTION_WINDOW, RMGUI_STYLE_SECTION_CONTEXT_MENU,
    RMGUI_STYLE_SECTION_CHART, RMGUI_STYLE_SECTION_PROGRESS,
    RMGUI_STYLE_SECTION_SCROLLBAR, RMGUI_STYLE_SECTION_DESKTOP,
    RMGUI_STYLE_SECTION_COUNT
} rmgui_style_section_t;
/* Storage kind; text and spring are named int16 enum values. */
typedef enum {
    RMGUI_STYLE_FIELD_KIND_INT, RMGUI_STYLE_FIELD_KIND_COLOR,
    RMGUI_STYLE_FIELD_KIND_TEXT_STYLE, RMGUI_STYLE_FIELD_KIND_SPRING
} rmgui_style_field_kind_t;
/* Only literal integer accepted, not a spacing reference. */
#define RMGUI_STYLE_FIELD_LITERAL 0x01u
/* Colour belongs to a desktop indexed sprite palette. */
#define RMGUI_STYLE_FIELD_PALETTE 0x02u
/* Read-only row; offset addresses a declared snapshot member. */
typedef struct {
    uint16_t name_offset, offset;
    int16_t min, max;
    uint8_t section, kind, flags;
} rmgui_style_field_t;
/* Number of schema rows (379), including eleven motion rows per class. */
size_t rmgui_style_schema_field_count(void);
/* Row at index, NULL if out of range. */
const rmgui_style_field_t *rmgui_style_schema_field(size_t index);
/* Contiguous rows in a section, NULL with zero count if invalid. */
const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t section,
                                                             size_t *count);
/* Dashed KDL section spelling, or empty string if invalid. */
const char *rmgui_style_schema_section_name(rmgui_style_section_t section);
/* Template section for class, COUNT if invalid; desktop is not a class. */
rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id);
/* Dashed KDL leaf name. field must be a row of this schema. */
const char *rmgui_style_field_name(const rmgui_style_field_t *field);
/* Referenced token row, NULL when literal/invalid. row must belong to schema. */
const rmgui_style_field_t *rmgui_style_field_reference(const rmgui_style_snapshot_t *style,
                                                       const rmgui_style_field_t *field);
/* Link a template metric/colour to matching token, or unlink with token=NULL;
 * 0 on success; -1 and no mutation if incompatible/invalid. */
int rmgui_style_field_set_reference(rmgui_style_snapshot_t *style,
                                    const rmgui_style_field_t *field,
                                    const rmgui_style_field_t *token);
/* Effective integer of an INT/TEXT_STYLE/SPRING row; zero if invalid kind or
 * NULL argument; references read current spacing tokens. */
int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *field);
/* Clamp/store literal integer; unlink even when equal to linked value;
 * returns 1 on semantic change, 0 for unchanged/invalid arguments. */
int rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value);
/* Effective colour of a COLOR row; transparent black for invalid arguments;
 * references read current colour tokens. */
rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field);
/* Store literal colour, unlink even when equal to linked value; return 1 on
 * semantic change, 0 for unchanged/invalid arguments. */
int rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                                const rmgui_style_field_t *field,
                                rmgui_color_t color);

/* Front-end-neutral tagged value. Names are borrowed NUL-terminated strings;
 * REFERENCE stores a schema token row, not its effective literal value. */
typedef enum {
    RMGUI_STYLE_VALUE_INT, RMGUI_STYLE_VALUE_COLOR, RMGUI_STYLE_VALUE_REFERENCE,
    RMGUI_STYLE_VALUE_TEXT_STYLE, RMGUI_STYLE_VALUE_SPRING, RMGUI_STYLE_VALUE_SCHEME
} rmgui_style_value_kind_t;
typedef struct {
    rmgui_style_value_kind_t kind;
    int integer;
    rmgui_color_t color;
    const char *name;
    const rmgui_style_field_t *reference;
} rmgui_style_value_t;
/* Find a row by section/leaf or exactly one dotted separator. Dashed names
 * and underscore aliases are accepted; NULL/unknown names return NULL. */
const rmgui_style_field_t *rmgui_style_schema_find(const char *section,
                                                  const char *name);
const rmgui_style_field_t *rmgui_style_schema_path(const char *path);
/* Read an authored value (preserving references), or scheme when row=NULL.
 * Invalid arguments return -1 with bounded optional error and out unchanged.
 * Returned names and references have static lifetime. Success clears error. */
int rmgui_style_value_get(const rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          rmgui_style_value_t *out, char *error, size_t error_cap);
/* Store a typed value, or apply a named scheme when row=NULL. Wrong kinds,
 * unknown names, incompatible references and out-of-range integers refuse
 * with -1, bounded optional diagnostic and snapshot unchanged; never clamps.
 * Success returns 0 and clears error. Cross-field validation is separate. */
int rmgui_style_value_set(rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          const rmgui_style_value_t *value,
                          char *error, size_t error_cap);
/* A visitor receives scheme first ("", "scheme", NULL), then every schema
 * row once in schema order. Values are borrowed during the callback; returning
 * nonzero stops the walk. The snapshot must not be mutated during a walk. */
typedef int (*rmgui_style_visit_fn)(void *user, const char *section,
                                   const char *name,
                                   const rmgui_style_field_t *row,
                                   const rmgui_style_value_t *value);
/* Validated snapshot/visitor required; 0 succeeds, -1 reports invalid input or
 * visitor refusal. The library allocates no memory and never mutates input. */
int rmgui_style_walk(const rmgui_style_snapshot_t *snapshot,
                     rmgui_style_visit_fn visitor, void *user,
                     char *error, size_t error_cap);
#endif
