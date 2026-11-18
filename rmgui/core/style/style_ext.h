#ifndef RMGUI_STYLE_EXT_H
#define RMGUI_STYLE_EXT_H
#include "style_schema.h"

typedef enum {
    RMGUI_STYLE_EXT_INT, RMGUI_STYLE_EXT_COLOR, RMGUI_STYLE_EXT_LENGTH,
    RMGUI_STYLE_EXT_ENUM, RMGUI_STYLE_EXT_REFERENCE
} rmgui_style_ext_kind_t;
typedef struct {
    rmgui_style_ext_kind_t kind;
    int integer;
    rmgui_color_t color;
    const rmgui_style_field_t *reference;
} rmgui_style_ext_value_t;
typedef struct {
    const char *name;
    rmgui_style_ext_kind_t kind;
    int min, max;
    const char *const *enum_names;
    size_t enum_count;
} rmgui_style_ext_property_t;
typedef struct {
    rmgui_style_ext_property_t property;
    rmgui_style_ext_value_t values[RMGUI_STYLE_STATE_FLAG_COUNT + 1u];
    rmgui_style_states_t states;
} rmgui_style_ext_slot_t;
struct rmgui_recipe_set;
typedef struct {
    const char *name;
    size_t property_offset, property_count;
    const struct rmgui_recipe_set *recipes;
} rmgui_style_ext_class_t;
typedef struct {
    rmgui_style_ext_class_t *classes;
    size_t class_count, class_capacity;
    rmgui_style_ext_slot_t *properties;
    size_t property_count, property_capacity;
} rmgui_style_ext_t;
int rmgui_style_ext_init(rmgui_style_ext_t *ext,
    rmgui_style_ext_class_t *classes, size_t class_capacity,
    rmgui_style_ext_slot_t *properties, size_t property_capacity);
int rmgui_style_ext_register(rmgui_style_ext_t *ext, const char *name,
    const rmgui_style_ext_property_t *properties,
    const rmgui_style_ext_value_t *defaults, size_t count, size_t *class_id);
int rmgui_style_ext_copy(rmgui_style_ext_t *destination,
    const rmgui_style_ext_t *source);
const rmgui_style_ext_class_t *rmgui_style_ext_class(
    const rmgui_style_ext_t *ext, size_t class_id);
const rmgui_style_ext_class_t *rmgui_style_ext_find(
    const rmgui_style_ext_t *ext, const char *name);
const rmgui_style_ext_property_t *rmgui_style_ext_property(
    const rmgui_style_ext_t *ext, size_t class_id, size_t property_id);
const rmgui_style_ext_property_t *rmgui_style_ext_find_property(
    const rmgui_style_ext_t *ext, size_t class_id, const char *name);
int rmgui_style_ext_set(rmgui_style_ext_t *ext, size_t class_id,
    size_t property_id, rmgui_style_states_t state,
    const rmgui_style_ext_value_t *value);
int rmgui_style_ext_unset(rmgui_style_ext_t *ext, size_t class_id,
    size_t property_id, rmgui_style_states_t state);
int rmgui_style_ext_check_author(const rmgui_style_ext_t *ext,
    const char *class_name, const char *property_name,
    rmgui_style_states_t state, const rmgui_style_ext_value_t *value);
int rmgui_style_ext_author(rmgui_style_ext_t *ext,
    const char *class_name, const char *property_name,
    rmgui_style_states_t state, const rmgui_style_ext_value_t *value);
typedef int (*rmgui_style_ext_visit_fn)(void *user, size_t class_id,
    const char *class_name, const rmgui_style_ext_property_t *property,
    rmgui_style_states_t state, const rmgui_style_ext_value_t *value);
int rmgui_style_ext_walk(const rmgui_style_ext_t *ext,
    rmgui_style_ext_visit_fn visitor, void *user);
typedef struct {
    size_t id;
    const char *name;
    rmgui_style_ext_kind_t kind;
    int integer;
    rmgui_color_t color;
} rmgui_style_ext_resolved_property_t;
typedef struct rmgui_style_ext_resolved {
    rmgui_style_ext_resolved_property_t *properties;
    size_t count, capacity;
    size_t class_id;
} rmgui_style_ext_resolved_t;
int rmgui_style_resolve_class(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_ext_t *ext, size_t class_id, rmgui_style_states_t states,
    int font_px, int scale_percent, rmgui_style_ext_resolved_t *out);
const rmgui_style_ext_resolved_property_t *rmgui_style_ext_get(
    const rmgui_style_ext_resolved_t *resolved, size_t property_id);
const rmgui_style_ext_resolved_property_t *rmgui_style_ext_get_name(
    const rmgui_style_ext_resolved_t *resolved, const char *name);
#endif
