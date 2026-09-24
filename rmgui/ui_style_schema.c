/* ui_style_schema.c — storage for the schema-v1 style table (#784).
 *
 * Responsibility: the one expansion of UI_STYLE_SCHEMA (ui_style_schema.h)
 * into rows, the completeness assertions that keep those rows equal to every
 * byte of ui_style_snapshot_t's declaration region, the section name/path
 * table behind the section accessors, and the typed field readers/writers
 * over caller-owned snapshots. Row order is the schema: the static
 * assertions here fail the build when a row and the declaration region
 * disagree, so dropping an encoder row cannot quietly round-trip to the
 * builtin default.
 *
 * State/authority owner: the const SCHEMA and SECTIONS tables below — the
 * only copies in the program. Every consumer reads them through this unit's
 * accessors (ui_style_schema.h) and never keeps a second list. The mutable
 * field view (ui_style_field_write) is the decode core's; the readers here cast
 * nothing away from const.
 *
 * Dependencies: ui_style_schema.h and libc only — no ckdl, no Luau, no I/O.
 *
 * Boundary: reached through ui_style_schema.h (readers, the product-facing
 * schema surface) and through ui_style_decode_internal.h's ui_style_field_write
 * (the family-private mutable view used by the setters below and by the
 * decode core's operation applier).
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style_kdl.c
 * (#784). The only body change is field_write leaving for
 * rmgui/ui_style_decode_core.c as the family-private ui_style_field_write; its
 * two call sites here name the promoted seam.
 */
#include "ui_style_schema.h"

#include "ui_style_decode_internal.h"

#include <string.h>

/* ------------------------------------------------------------ the table */

#define SCHEMA_ROW_INT(section, name, member, lo, hi, row_flags)              \
    {(uint8_t)UI_STYLE_SECTION_##section, (uint8_t)UI_STYLE_FIELD_INT,        \
     (uint8_t)(row_flags), name,                                             \
     (uint16_t)offsetof(ui_style_snapshot_t, member), (int16_t)(lo),          \
     (int16_t)(hi)},
#define SCHEMA_ROW_COLOR(section, name, member, row_flags)                    \
    {(uint8_t)UI_STYLE_SECTION_##section, (uint8_t)UI_STYLE_FIELD_COLOR,      \
     (uint8_t)(row_flags), name,                                             \
     (uint16_t)offsetof(ui_style_snapshot_t, member), 0, 255},
#define SCHEMA_ROW_TEXT_STYLE(section, member)                                \
    {(uint8_t)UI_STYLE_SECTION_##section, (uint8_t)UI_STYLE_FIELD_TEXT_STYLE, \
     0u, "text_style", (uint16_t)offsetof(ui_style_snapshot_t, member), 0,    \
     (int16_t)((int)UI_STYLE_TEXT_COUNT - 1)},

static const ui_style_field_t SCHEMA[] = {
    UI_STYLE_SCHEMA(SCHEMA_ROW_INT, SCHEMA_ROW_COLOR, SCHEMA_ROW_TEXT_STYLE)
};

#define SCHEMA_BYTES_INT(section, name, member, lo, hi, row_flags) \
    +sizeof(int)
#define SCHEMA_BYTES_COLOR(section, name, member, row_flags) \
    +sizeof(ui_style_color_t)
#define SCHEMA_BYTES_TEXT_STYLE(section, member) \
    +sizeof(ui_style_text_style_t)

enum {
    SCHEMA_FIELD_COUNT = (int)(sizeof SCHEMA / sizeof SCHEMA[0]),
    SCHEMA_FIELD_BYTES = 0 UI_STYLE_SCHEMA(SCHEMA_BYTES_INT,
                                           SCHEMA_BYTES_COLOR,
                                           SCHEMA_BYTES_TEXT_STYLE)
};

/*
 * The completeness gate. The snapshot is a header (schema version and
 * generation, which are not declared fields) followed by the declaration
 * region, which runs from `spacing` to the end of the last template; every
 * byte of it must belong to exactly one row. Dropping a row, or adding a
 * struct member without its row, fails here. The second assertion is what
 * keeps the first one's end bound honest: nothing but the snapshot's own
 * alignment padding may follow the last template.
 */
_Static_assert((size_t)SCHEMA_FIELD_BYTES ==
                   offsetof(ui_style_snapshot_t, context_menu) +
                       sizeof(ui_style_context_menu_template_t) -
                       offsetof(ui_style_snapshot_t, spacing),
               "ui_style_schema.h must declare every byte of "
               "ui_style_snapshot_t's declaration region");
_Static_assert(sizeof(ui_style_snapshot_t) -
                       (offsetof(ui_style_snapshot_t, context_menu) +
                        sizeof(ui_style_context_menu_template_t)) <
                   _Alignof(ui_style_snapshot_t),
               "only alignment padding may follow the last template");
_Static_assert(sizeof(ui_style_color_t) == 4u,
               "palette rows alias uint8_t[4] with ui_style_color_t");

typedef struct {
    const char *name;        /* diagnostic spelling: "tokens.spacing", "tab" */
    const char *path_prefix; /* operation-path prefix */
} section_row_t;

static const section_row_t SECTIONS[UI_STYLE_SECTION_COUNT] = {
    {"tokens.spacing", "tokens.spacing"},
    {"tokens", "tokens"},
    {"tokens.colors", "tokens.colors"},
    {"tokens.typography", "tokens.typography"},
    {"button", "templates.button"},
    {"dropdown", "templates.dropdown"},
    {"slider", "templates.slider"},
    {"radio", "templates.radio"},
    {"list_row", "templates.list_row"},
    {"field", "templates.field"},
    {"tab", "templates.tab"},
    {"window_frame", "templates.window_frame"},
    {"context_menu", "templates.context_menu"}
};

size_t ui_style_schema_field_count(void)
{
    return (size_t)SCHEMA_FIELD_COUNT;
}

const ui_style_field_t *ui_style_schema_field(size_t index)
{
    return index < (size_t)SCHEMA_FIELD_COUNT ? &SCHEMA[index] : NULL;
}

const ui_style_field_t *ui_style_schema_section_fields(ui_style_section_t s,
                                                       size_t *count)
{
    size_t i;
    size_t first = 0;
    size_t found = 0;
    for (i = 0; i < (size_t)SCHEMA_FIELD_COUNT; ++i) {
        if (SCHEMA[i].section != (uint8_t)s)
            continue;
        if (found == 0)
            first = i;
        ++found;
    }
    if (count != NULL)
        *count = found;
    return found != 0 ? &SCHEMA[first] : NULL;
}

const ui_style_field_t *ui_style_schema_find(ui_style_section_t section,
                                             const char *field)
{
    size_t i;
    if (field == NULL)
        return NULL;
    for (i = 0; i < (size_t)SCHEMA_FIELD_COUNT; ++i)
        if (SCHEMA[i].section == (uint8_t)section &&
            strcmp(SCHEMA[i].field, field) == 0)
            return &SCHEMA[i];
    return NULL;
}

const char *ui_style_schema_section_name(ui_style_section_t section)
{
    return section < UI_STYLE_SECTION_COUNT ? SECTIONS[section].name : "";
}

const char *ui_style_schema_section_path_prefix(ui_style_section_t section)
{
    return section < UI_STYLE_SECTION_COUNT ? SECTIONS[section].path_prefix
                                            : "";
}

ui_style_section_t ui_style_schema_class_section(ui_style_class_t class_id)
{
    /* The template sections follow the class enum's order, which the
     * assertion below keeps true. */
    _Static_assert((int)UI_STYLE_SECTION_CONTEXT_MENU -
                           (int)UI_STYLE_SECTION_BUTTON ==
                       (int)UI_STYLE_CLASS_CONTEXT_MENU -
                           (int)UI_STYLE_CLASS_BUTTON,
                   "one template section per style class, in class order");
    if (class_id >= UI_STYLE_CLASS_COUNT)
        return UI_STYLE_SECTION_COUNT;
    return (ui_style_section_t)((int)UI_STYLE_SECTION_BUTTON + (int)class_id);
}

/* The table stores byte offsets, so read and write are one memcpy each. The
 * const and mutable views are separate so nothing casts away const. */
static const void *field_read(const ui_style_snapshot_t *style,
                              const ui_style_field_t *field)
{
    return (const unsigned char *)(const void *)style + field->offset;
}

int ui_style_field_int(const ui_style_snapshot_t *style,
                       const ui_style_field_t *field)
{
    int value = 0;
    if (style == NULL || field == NULL)
        return 0;
    if (field->kind == UI_STYLE_FIELD_COLOR)
        return 0;
    memcpy(&value, field_read(style, field), sizeof value);
    return value;
}

void ui_style_field_set_int(ui_style_snapshot_t *style,
                            const ui_style_field_t *field, int value)
{
    if (style == NULL || field == NULL ||
        field->kind == UI_STYLE_FIELD_COLOR)
        return;
    if (value < field->min)
        value = field->min;
    if (value > field->max)
        value = field->max;
    memcpy(ui_style_field_write(style, field), &value, sizeof value);
}

ui_style_color_t ui_style_field_color(const ui_style_snapshot_t *style,
                                      const ui_style_field_t *field)
{
    ui_style_color_t color;
    memset(&color, 0, sizeof color);
    if (style == NULL || field == NULL ||
        field->kind != UI_STYLE_FIELD_COLOR)
        return color;
    memcpy(&color, field_read(style, field), sizeof color);
    return color;
}

void ui_style_field_set_color(ui_style_snapshot_t *style,
                              const ui_style_field_t *field,
                              ui_style_color_t color)
{
    if (style == NULL || field == NULL ||
        field->kind != UI_STYLE_FIELD_COLOR)
        return;
    memcpy(ui_style_field_write(style, field), &color, sizeof color);
}
