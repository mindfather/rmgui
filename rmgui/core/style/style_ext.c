#include "style_ext.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

static int identifier(const char *name)
{
    const unsigned char *p = (const unsigned char *)name;
    if (p == NULL || *p == 0u) return 0;
    for (; *p != 0u; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) return 0;
    return 1;
}

static int shape(const rmgui_style_ext_t *ext)
{
    return ext != NULL && ext->class_count <= ext->class_capacity &&
        ext->property_count <= ext->property_capacity &&
        ext->class_capacity <= SIZE_MAX / sizeof *ext->classes &&
        ext->property_capacity <= SIZE_MAX / sizeof *ext->properties &&
        ext->class_capacity <= SIZE_MAX - (size_t)RMGUI_STYLE_CLASS_COUNT &&
        (ext->class_capacity == 0u || ext->classes != NULL) &&
        (ext->property_capacity == 0u || ext->properties != NULL);
}

static int state_index(rmgui_style_states_t state)
{
    unsigned i;
    if (state == 0u) return 0;
    for (i = 0; i < RMGUI_STYLE_STATE_FLAG_COUNT; ++i)
        if (state == (1u << i)) return (int)i + 1;
    return -1;
}

static int token_kind(const rmgui_style_field_t *token)
{
    size_t i, count = rmgui_style_schema_field_count();
    if (token == NULL) return -1;
    for (i = 0; i < count; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row != token) continue;
        if (row->section == RMGUI_STYLE_SECTION_SPACING &&
            row->kind == RMGUI_STYLE_FIELD_KIND_INT) return RMGUI_STYLE_EXT_LENGTH;
        if (row->section == RMGUI_STYLE_SECTION_COLORS &&
            row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) return RMGUI_STYLE_EXT_COLOR;
        return -1;
    }
    return -1;
}

static int descriptor_valid(const rmgui_style_ext_property_t *property)
{
    size_t i, j;
    if (property == NULL || !identifier(property->name) ||
        (unsigned)property->kind > (unsigned)RMGUI_STYLE_EXT_REFERENCE) return 0;
    if ((property->kind == RMGUI_STYLE_EXT_INT ||
         property->kind == RMGUI_STYLE_EXT_LENGTH) && property->min > property->max) return 0;
    if (property->kind != RMGUI_STYLE_EXT_ENUM) return 1;
    if (property->enum_names == NULL || property->enum_count == 0u ||
        property->enum_count > (size_t)INT_MAX) return 0;
    for (i = 0; i < property->enum_count; ++i) {
        if (!identifier(property->enum_names[i])) return 0;
        for (j = 0; j < i; ++j)
            if (strcmp(property->enum_names[j], property->enum_names[i]) == 0) return 0;
    }
    return 1;
}

static int value_valid(const rmgui_style_ext_property_t *property,
                        const rmgui_style_ext_value_t *value)
{
    if (value == NULL) return 0;
    if (value->kind == RMGUI_STYLE_EXT_REFERENCE) {
        int kind = token_kind(value->reference);
        return kind >= 0 && (property->kind == RMGUI_STYLE_EXT_REFERENCE ||
                             (int)property->kind == kind);
    }
    if (value->kind != property->kind) return 0;
    switch (value->kind) {
    case RMGUI_STYLE_EXT_INT:
    case RMGUI_STYLE_EXT_LENGTH:
        return value->integer >= property->min && value->integer <= property->max;
    case RMGUI_STYLE_EXT_COLOR: return 1;
    case RMGUI_STYLE_EXT_ENUM:
        return value->integer >= 0 && (size_t)value->integer < property->enum_count;
    case RMGUI_STYLE_EXT_REFERENCE: return 0;
    }
    return 0;
}

static const rmgui_style_ext_class_t *class_at(const rmgui_style_ext_t *ext,
                                              size_t class_id)
{
    const rmgui_style_ext_class_t *class_record;
    size_t index;
    if (!shape(ext) || class_id < (size_t)RMGUI_STYLE_CLASS_COUNT) return NULL;
    index = class_id - (size_t)RMGUI_STYLE_CLASS_COUNT;
    if (index >= ext->class_count) return NULL;
    class_record = &ext->classes[index];
    if (class_record->property_offset > ext->property_count ||
        class_record->property_count > ext->property_count - class_record->property_offset)
        return NULL;
    return class_record;
}

static int registry_valid(const rmgui_style_ext_t *ext)
{
    size_t i, j, k, next = 0u;
    if (!shape(ext)) return 0;
    for (i = 0; i < ext->class_count; ++i) {
        const rmgui_style_ext_class_t *c = &ext->classes[i];
        if (!identifier(c->name) || c->property_offset != next ||
            c->property_count > ext->property_count - next) return 0;
        for (j = 0; j < i; ++j)
            if (strcmp(c->name, ext->classes[j].name) == 0) return 0;
        for (j = 0; j < c->property_count; ++j) {
            const rmgui_style_ext_slot_t *slot = &ext->properties[next + j];
            if (!descriptor_valid(&slot->property) ||
                (slot->states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u ||
                !value_valid(&slot->property, &slot->values[0])) return 0;
            for (k = 0; k < j; ++k)
                if (strcmp(slot->property.name, ext->properties[next + k].property.name) == 0)
                    return 0;
            for (k = 0; k < RMGUI_STYLE_STATE_FLAG_COUNT; ++k)
                if ((slot->states & (1u << k)) != 0u &&
                    !value_valid(&slot->property, &slot->values[k + 1u])) return 0;
        }
        next += c->property_count;
    }
    return next == ext->property_count;
}

int rmgui_style_ext_init(rmgui_style_ext_t *ext,
    rmgui_style_ext_class_t *classes, size_t class_capacity,
    rmgui_style_ext_slot_t *properties, size_t property_capacity)
{
    rmgui_style_ext_t result;
    if (ext == NULL) return -1;
    result.classes = classes;
    result.class_count = 0u;
    result.class_capacity = class_capacity;
    result.properties = properties;
    result.property_count = 0u;
    result.property_capacity = property_capacity;
    if (!shape(&result)) return -1;
    *ext = result;
    return 0;
}

int rmgui_style_ext_register(rmgui_style_ext_t *ext, const char *name,
    const rmgui_style_ext_property_t *properties,
    const rmgui_style_ext_value_t *defaults, size_t count, size_t *class_id)
{
    size_t i, j, id;
    if (!registry_valid(ext) || !identifier(name) || count == 0u ||
        ext->class_count == ext->class_capacity ||
        count > ext->property_capacity - ext->property_count ||
        (count != 0u && (properties == NULL || defaults == NULL))) return -1;
    for (i = 0; i < (size_t)RMGUI_STYLE_CLASS_COUNT; ++i) {
        rmgui_style_section_t section = rmgui_style_schema_class_section((rmgui_style_class_t)i);
        if (strcmp(name, rmgui_style_schema_section_name(section)) == 0) return -1;
    }
    for (i = 0; i < ext->class_count; ++i)
        if (strcmp(name, ext->classes[i].name) == 0) return -1;
    for (i = 0; i < count; ++i) {
        if (!descriptor_valid(&properties[i]) || !value_valid(&properties[i], &defaults[i]))
            return -1;
        for (j = 0; j < i; ++j)
            if (strcmp(properties[i].name, properties[j].name) == 0) return -1;
    }
    id = (size_t)RMGUI_STYLE_CLASS_COUNT + ext->class_count;
    for (i = 0; i < count; ++i) {
        rmgui_style_ext_slot_t slot = {0};
        slot.property = properties[i];
        slot.values[0] = defaults[i];
        ext->properties[ext->property_count + i] = slot;
    }
    ext->classes[ext->class_count].name = name;
    ext->classes[ext->class_count].property_offset = ext->property_count;
    ext->classes[ext->class_count].property_count = count;
    ext->classes[ext->class_count].recipes = NULL;
    ext->property_count += count;
    ++ext->class_count;
    if (class_id != NULL) *class_id = id;
    return 0;
}

static int overlaps(const void *a, size_t a_bytes, const void *b, size_t b_bytes)
{
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    if (a_bytes == 0u || b_bytes == 0u) return 0;
    return x <= y ? y - x < a_bytes : x - y < b_bytes;
}

int rmgui_style_ext_copy(rmgui_style_ext_t *destination,
                         const rmgui_style_ext_t *source)
{
    size_t class_bytes, property_bytes;
    if (!registry_valid(source) || !shape(destination) ||
        destination->class_capacity < source->class_count ||
        destination->property_capacity < source->property_count) return -1;
    if (destination == source) return 0;
    class_bytes = source->class_count * sizeof *source->classes;
    property_bytes = source->property_count * sizeof *source->properties;
    if (overlaps(destination->classes, class_bytes, source->classes, class_bytes) ||
        overlaps(destination->classes, class_bytes, source->properties, property_bytes) ||
        overlaps(destination->properties, property_bytes, source->classes, class_bytes) ||
        overlaps(destination->properties, property_bytes, source->properties, property_bytes))
        return -1;
    if (class_bytes != 0u) memcpy(destination->classes, source->classes, class_bytes);
    if (property_bytes != 0u) memcpy(destination->properties, source->properties, property_bytes);
    destination->class_count = source->class_count;
    destination->property_count = source->property_count;
    return 0;
}

const rmgui_style_ext_class_t *rmgui_style_ext_class(
    const rmgui_style_ext_t *ext, size_t class_id)
{
    return class_at(ext, class_id);
}

const rmgui_style_ext_class_t *rmgui_style_ext_find(
    const rmgui_style_ext_t *ext, const char *name)
{
    size_t i;
    if (!shape(ext) || name == NULL) return NULL;
    for (i = 0; i < ext->class_count; ++i)
        if (ext->classes[i].name != NULL && strcmp(name, ext->classes[i].name) == 0)
            return class_at(ext, (size_t)RMGUI_STYLE_CLASS_COUNT + i);
    return NULL;
}

const rmgui_style_ext_property_t *rmgui_style_ext_property(
    const rmgui_style_ext_t *ext, size_t class_id, size_t property_id)
{
    const rmgui_style_ext_class_t *c = class_at(ext, class_id);
    if (c == NULL || property_id >= c->property_count) return NULL;
    return &ext->properties[c->property_offset + property_id].property;
}

const rmgui_style_ext_property_t *rmgui_style_ext_find_property(
    const rmgui_style_ext_t *ext, size_t class_id, const char *name)
{
    const rmgui_style_ext_class_t *c = class_at(ext, class_id);
    size_t i;
    if (c == NULL || name == NULL) return NULL;
    for (i = 0; i < c->property_count; ++i) {
        const rmgui_style_ext_property_t *p = &ext->properties[c->property_offset + i].property;
        if (p->name != NULL && strcmp(name, p->name) == 0) return p;
    }
    return NULL;
}

int rmgui_style_ext_set(rmgui_style_ext_t *ext, size_t class_id,
    size_t property_id, rmgui_style_states_t state,
    const rmgui_style_ext_value_t *value)
{
    const rmgui_style_ext_class_t *c = class_at(ext, class_id);
    rmgui_style_ext_slot_t *slot;
    int index = state_index(state);
    if (c == NULL || property_id >= c->property_count || index < 0) return -1;
    slot = &ext->properties[c->property_offset + property_id];
    if (!descriptor_valid(&slot->property) || !value_valid(&slot->property, value)) return -1;
    slot->values[index] = *value;
    slot->states |= state;
    return 0;
}

int rmgui_style_ext_unset(rmgui_style_ext_t *ext, size_t class_id,
    size_t property_id, rmgui_style_states_t state)
{
    const rmgui_style_ext_class_t *c = class_at(ext, class_id);
    rmgui_style_ext_slot_t *slot;
    int index = state_index(state);
    if (c == NULL || property_id >= c->property_count || index <= 0) return -1;
    slot = &ext->properties[c->property_offset + property_id];
    memset(&slot->values[index], 0, sizeof slot->values[index]);
    slot->states &= ~state;
    return 0;
}

static const rmgui_style_ext_slot_t *author_slot(const rmgui_style_ext_t *ext,
    const char *class_name, const char *property_name)
{
    const rmgui_style_ext_class_t *c = rmgui_style_ext_find(ext, class_name);
    size_t i;
    if (c == NULL || property_name == NULL) return NULL;
    for (i = 0; i < c->property_count; ++i) {
        const rmgui_style_ext_slot_t *slot = &ext->properties[c->property_offset + i];
        if (slot->property.name != NULL && strcmp(slot->property.name, property_name) == 0)
            return slot;
    }
    return NULL;
}

int rmgui_style_ext_check_author(const rmgui_style_ext_t *ext,
    const char *class_name, const char *property_name,
    rmgui_style_states_t state, const rmgui_style_ext_value_t *value)
{
    const rmgui_style_ext_slot_t *slot = author_slot(ext, class_name, property_name);
    return slot != NULL && state_index(state) >= 0 && descriptor_valid(&slot->property) &&
        value_valid(&slot->property, value) ? 0 : -1;
}

int rmgui_style_ext_author(rmgui_style_ext_t *ext,
    const char *class_name, const char *property_name,
    rmgui_style_states_t state, const rmgui_style_ext_value_t *value)
{
    const rmgui_style_ext_slot_t *slot = author_slot(ext, class_name, property_name);
    rmgui_style_ext_slot_t *target;
    int index = state_index(state);
    if (slot == NULL || index < 0 || !descriptor_valid(&slot->property) ||
        !value_valid(&slot->property, value)) return -1;
    target = &ext->properties[(size_t)(slot - ext->properties)];
    target->values[index] = *value;
    target->states |= state;
    return 0;
}

int rmgui_style_ext_walk(const rmgui_style_ext_t *ext,
    rmgui_style_ext_visit_fn visitor, void *user)
{
    size_t i, j;
    unsigned k;
    if (visitor == NULL || !registry_valid(ext)) return -1;
    for (i = 0; i < ext->class_count; ++i) {
        const rmgui_style_ext_class_t *c = &ext->classes[i];
        for (j = 0; j < c->property_count; ++j) {
            const rmgui_style_ext_slot_t *slot = &ext->properties[c->property_offset + j];
            if (visitor(user, (size_t)RMGUI_STYLE_CLASS_COUNT + i, c->name,
                        &slot->property, 0u, &slot->values[0]) != 0) return -1;
            for (k = 0; k < RMGUI_STYLE_STATE_FLAG_COUNT; ++k)
                if ((slot->states & (1u << k)) != 0u &&
                    visitor(user, (size_t)RMGUI_STYLE_CLASS_COUNT + i, c->name,
                        &slot->property, 1u << k, &slot->values[k + 1u]) != 0) return -1;
        }
    }
    return 0;
}

static const rmgui_style_ext_value_t *effective(const rmgui_style_ext_slot_t *slot,
                                               rmgui_style_states_t states)
{
    unsigned i;
    const rmgui_style_ext_value_t *value = &slot->values[0];
    for (i = 0; i < RMGUI_STYLE_STATE_FLAG_COUNT; ++i)
        if ((slot->states & states & (1u << i)) != 0u) value = &slot->values[i + 1u];
    return value;
}

static int scaled(int value, int percent)
{
    int64_t wide = value;
    int64_t magnitude = wide < 0 ? -wide : wide;
    magnitude = (magnitude * percent + 50) / 100;
    if (magnitude > INT_MAX) magnitude = INT_MAX;
    return wide < 0 ? -(int)magnitude : (int)magnitude;
}

int rmgui_style_resolve_class(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_ext_t *ext, size_t class_id, rmgui_style_states_t states,
    int font_px, int scale_percent, rmgui_style_ext_resolved_t *out)
{
    const rmgui_style_ext_class_t *c = class_at(ext, class_id);
    size_t i;
    if (c == NULL || !registry_valid(ext) || snapshot == NULL || out == NULL ||
        (states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u ||
        font_px <= 0 || scale_percent < 1 || scale_percent > 400 ||
        out->capacity < c->property_count ||
        out->capacity > SIZE_MAX / sizeof *out->properties ||
        (out->capacity != 0u && out->properties == NULL) ||
        rmgui_style_validate(snapshot, NULL, 0u) != 0) return -1;
    /* First pass has no writes: a bad late property cannot partially resolve. */
    for (i = 0; i < c->property_count; ++i) {
        const rmgui_style_ext_slot_t *slot = &ext->properties[c->property_offset + i];
        const rmgui_style_ext_value_t *v = effective(slot, states);
        if (v->kind == RMGUI_STYLE_EXT_REFERENCE && slot->property.kind == RMGUI_STYLE_EXT_LENGTH) {
            int integer = rmgui_style_field_int(snapshot, v->reference);
            if (integer < slot->property.min || integer > slot->property.max) return -1;
        }
    }
    for (i = 0; i < c->property_count; ++i) {
        const rmgui_style_ext_slot_t *slot = &ext->properties[c->property_offset + i];
        const rmgui_style_ext_value_t *v = effective(slot, states);
        rmgui_style_ext_resolved_property_t result = {0};
        result.id = i;
        result.name = slot->property.name;
        result.kind = v->kind;
        if (v->kind == RMGUI_STYLE_EXT_REFERENCE) {
            /* Validated schema token identity above, so metadata is safe. */
            result.kind = v->reference->section == RMGUI_STYLE_SECTION_SPACING ?
                RMGUI_STYLE_EXT_LENGTH : RMGUI_STYLE_EXT_COLOR;
            if (result.kind == RMGUI_STYLE_EXT_LENGTH)
                result.integer = rmgui_style_field_int(snapshot, v->reference);
            else result.color = rmgui_style_field_color(snapshot, v->reference);
        } else if (v->kind == RMGUI_STYLE_EXT_COLOR) result.color = v->color;
        else result.integer = v->integer;
        if (result.kind == RMGUI_STYLE_EXT_LENGTH)
            result.integer = scaled(result.integer, scale_percent);
        out->properties[i] = result;
    }
    out->count = c->property_count;
    out->class_id = class_id;
    return 0;
}

const rmgui_style_ext_resolved_property_t *rmgui_style_ext_get(
    const rmgui_style_ext_resolved_t *resolved, size_t property_id)
{
    if (resolved == NULL || resolved->count > resolved->capacity ||
        resolved->properties == NULL || property_id >= resolved->count) return NULL;
    return &resolved->properties[property_id];
}

const rmgui_style_ext_resolved_property_t *rmgui_style_ext_get_name(
    const rmgui_style_ext_resolved_t *resolved, const char *name)
{
    size_t i;
    if (resolved == NULL || name == NULL || resolved->count > resolved->capacity ||
        (resolved->count != 0u && resolved->properties == NULL)) return NULL;
    for (i = 0; i < resolved->count; ++i)
        if (resolved->properties[i].name != NULL &&
            strcmp(name, resolved->properties[i].name) == 0) return &resolved->properties[i];
    return NULL;
}
