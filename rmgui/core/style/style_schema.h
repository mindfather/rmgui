#ifndef RMGUI_STYLE_SCHEMA_H
#define RMGUI_STYLE_SCHEMA_H
#include <stddef.h>
#include <stdint.h>
#include "style.h"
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
typedef enum {
    RMGUI_STYLE_FIELD_KIND_INT, RMGUI_STYLE_FIELD_KIND_COLOR,
    RMGUI_STYLE_FIELD_KIND_TEXT_STYLE, RMGUI_STYLE_FIELD_KIND_SPRING
} rmgui_style_field_kind_t;
#define RMGUI_STYLE_FIELD_LITERAL 0x01u
#define RMGUI_STYLE_FIELD_PALETTE 0x02u
typedef struct {
    uint16_t name_offset, offset;
    int16_t min, max;
    uint8_t section, kind, flags;
} rmgui_style_field_t;
size_t rmgui_style_schema_field_count(void);
const rmgui_style_field_t *rmgui_style_schema_field(size_t index);
const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t section,
                                                             size_t *count);
const char *rmgui_style_schema_section_name(rmgui_style_section_t section);
rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id);
const char *rmgui_style_field_name(const rmgui_style_field_t *field);
const rmgui_style_field_t *rmgui_style_field_reference(const rmgui_style_snapshot_t *style,
                                                       const rmgui_style_field_t *field);
int rmgui_style_field_set_reference(rmgui_style_snapshot_t *style,
                                    const rmgui_style_field_t *field,
                                    const rmgui_style_field_t *token);
int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *field);
int rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value);
rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field);
int rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                                const rmgui_style_field_t *field,
                                rmgui_color_t color);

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
const rmgui_style_field_t *rmgui_style_schema_find(const char *section,
                                                  const char *name);
const rmgui_style_field_t *rmgui_style_schema_path(const char *path);
int rmgui_style_value_get(const rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          rmgui_style_value_t *out, char *error, size_t error_cap);
int rmgui_style_value_set(rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          const rmgui_style_value_t *value,
                          char *error, size_t error_cap);
typedef int (*rmgui_style_visit_fn)(void *user, const char *section,
                                   const char *name,
                                   const rmgui_style_field_t *row,
                                   const rmgui_style_value_t *value);
int rmgui_style_walk(const rmgui_style_snapshot_t *snapshot,
                     rmgui_style_visit_fn visitor, void *user,
                     char *error, size_t error_cap);
#endif
