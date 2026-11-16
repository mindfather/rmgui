#include <rmgui/style_ext.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "style_ext:%d: %s\n", __LINE__, #x); exit(1); } } while (0)

static uint32_t digest = 2166136261u;
static void hash_resolved(const rmgui_style_ext_resolved_t *out)
{
    size_t i;
    for (i = 0; i < out->count; ++i) {
        const rmgui_style_ext_resolved_property_t *p = &out->properties[i];
        uint32_t value = p->kind == RMGUI_STYLE_EXT_COLOR ?
            ((uint32_t)p->color.r << 24) | ((uint32_t)p->color.g << 16) |
            ((uint32_t)p->color.b << 8) | p->color.a : (uint32_t)p->integer;
        for (unsigned j = 0; j < 4; ++j) {
            digest = (digest ^ (uint8_t)value) * 16777619u;
            value >>= 8;
        }
    }
}

static const char *const modes[] = {"plain", "emphasis", "quiet"};
static const rmgui_style_ext_property_t descriptors[] = {
    {"amount", RMGUI_STYLE_EXT_INT, -100, 100, NULL, 0u},
    {"gap", RMGUI_STYLE_EXT_LENGTH, INT_MIN, INT_MAX, NULL, 0u},
    {"ink", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0u},
    {"mode", RMGUI_STYLE_EXT_ENUM, 0, 0, modes, 3u},
    {"token", RMGUI_STYLE_EXT_REFERENCE, 0, 0, NULL, 0u}
};

static rmgui_style_ext_value_t integer_value(rmgui_style_ext_kind_t kind, int n)
{
    rmgui_style_ext_value_t value = {0};
    value.kind = kind;
    value.integer = n;
    return value;
}

static const rmgui_style_field_t *token(rmgui_style_section_t section, const char *name)
{
    size_t i, count;
    const rmgui_style_field_t *rows = rmgui_style_schema_section_fields(section, &count);
    for (i = 0; i < count; ++i)
        if (strcmp(rmgui_style_field_name(&rows[i]), name) == 0) return &rows[i];
    CHECK(0);
    return NULL;
}

static rmgui_style_ext_value_t reference_value(rmgui_style_section_t section, const char *name)
{
    rmgui_style_ext_value_t value = {0};
    value.kind = RMGUI_STYLE_EXT_REFERENCE;
    value.reference = token(section, name);
    return value;
}

static void defaults(rmgui_style_ext_value_t values[5])
{
    values[0] = integer_value(RMGUI_STYLE_EXT_INT, 7);
    values[1] = integer_value(RMGUI_STYLE_EXT_LENGTH, -3);
    values[2] = integer_value(RMGUI_STYLE_EXT_COLOR, 0);
    values[2].color = (rmgui_color_t){1, 2, 3, 4};
    values[3] = integer_value(RMGUI_STYLE_EXT_ENUM, 1);
    values[4] = reference_value(RMGUI_STYLE_SECTION_SPACING, "md");
}

static void states_and_scales(void)
{
    rmgui_style_ext_class_t classes[2];
    rmgui_style_ext_slot_t slots[10];
    rmgui_style_ext_t ext;
    rmgui_style_ext_value_t values[5], value;
    rmgui_style_ext_resolved_property_t properties[5];
    rmgui_style_ext_resolved_t out = {properties, 0u, 5u, 0u};
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    size_t id, other;
    unsigned i;
    defaults(values);
    CHECK(rmgui_style_ext_init(&ext, classes, 2u, slots, 10u) == 0);
    CHECK(rmgui_style_ext_register(&ext, "badge", descriptors, values, 5u, &id) == 0);
    CHECK(id == (size_t)RMGUI_STYLE_CLASS_COUNT);
    CHECK(rmgui_style_ext_register(&ext, "meter-label", descriptors, values, 5u, &other) == 0);
    CHECK(other == id + 1u);
    CHECK(rmgui_style_ext_class(&ext, id) == &classes[0]);
    CHECK(rmgui_style_ext_find(&ext, "badge") == &classes[0]);
    CHECK(rmgui_style_ext_property(&ext, id, 1u) == &slots[1].property);
    CHECK(rmgui_style_ext_find_property(&ext, id, "gap") == &slots[1].property);
    CHECK(rmgui_style_ext_class(&ext, 0u) == NULL);
    CHECK(rmgui_style_ext_find(&ext, "missing") == NULL);
    CHECK(rmgui_style_ext_property(&ext, id, 5u) == NULL);
    CHECK(rmgui_style_ext_find_property(&ext, id, "missing") == NULL);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 150, &out) == 0);
    CHECK(out.class_id == id && out.count == 5u);
    CHECK(rmgui_style_ext_get(&out, 0u)->integer == 7);
    CHECK(rmgui_style_ext_get_name(&out, "gap")->integer == -5);
    CHECK(rmgui_style_ext_get_name(&out, "mode")->integer == 1);
    CHECK(rmgui_style_ext_get(&out, 2u)->color.a == 4);
    CHECK(rmgui_style_ext_get(&out, 5u) == NULL);
    CHECK(rmgui_style_ext_get_name(&out, "missing") == NULL);
    hash_resolved(&out);
    for (i = 0; i < RMGUI_STYLE_STATE_FLAG_COUNT; ++i) {
        value = integer_value(RMGUI_STYLE_EXT_INT, 10 + (int)i);
        CHECK(rmgui_style_ext_set(&ext, id, 0u, 1u << i, &value) == 0);
        CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, (1u << (i + 1u)) - 1u,
                                       16, 100, &out) == 0);
        CHECK(properties[0].integer == 10 + (int)i);
        hash_resolved(&out);
    }
    CHECK(rmgui_style_ext_unset(&ext, id, 0u, RMGUI_STYLE_STATE_INACTIVE) == 0);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, RMGUI_STYLE_STATE_ALL, 16, 100, &out) == 0);
    CHECK(properties[0].integer == 15);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, other, RMGUI_STYLE_STATE_ALL, 16, 100, &out) == 0);
    CHECK(properties[0].integer == 7);
    value = integer_value(RMGUI_STYLE_EXT_LENGTH, 3);
    CHECK(rmgui_style_ext_author(&ext, "badge", "gap", 0u, &value) == 0);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 50, &out) == 0);
    CHECK(properties[1].integer == 2);
    value.integer = INT_MAX;
    CHECK(rmgui_style_ext_set(&ext, id, 1u, 0u, &value) == 0);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 400, &out) == 0);
    CHECK(properties[1].integer == INT_MAX);
    value.integer = INT_MIN;
    CHECK(rmgui_style_ext_set(&ext, id, 1u, 0u, &value) == 0);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 400, &out) == 0);
    CHECK(properties[1].integer == -INT_MAX);
    hash_resolved(&out);
}

static void references(void)
{
    rmgui_style_ext_class_t classes[1];
    rmgui_style_ext_slot_t slots[5];
    rmgui_style_ext_t ext;
    rmgui_style_ext_value_t values[5], value;
    rmgui_style_ext_resolved_property_t properties[5], before[5];
    rmgui_style_ext_resolved_t out = {properties, 0u, 5u, 0u}, old;
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    size_t id;
    defaults(values);
    CHECK(rmgui_style_ext_init(&ext, classes, 1u, slots, 5u) == 0);
    CHECK(rmgui_style_ext_register(&ext, "badge", descriptors, values, 5u, &id) == 0);
    value = reference_value(RMGUI_STYLE_SECTION_SPACING, "sm");
    CHECK(rmgui_style_ext_set(&ext, id, 1u, 0u, &value) == 0);
    value = reference_value(RMGUI_STYLE_SECTION_COLORS, "accent");
    CHECK(rmgui_style_ext_set(&ext, id, 2u, 0u, &value) == 0);
    snapshot.spacing.sm = 5;
    snapshot.spacing.md = 9;
    snapshot.colors.accent = (rmgui_color_t){21, 22, 23, 24};
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 150, &out) == 0);
    CHECK(properties[1].kind == RMGUI_STYLE_EXT_LENGTH && properties[1].integer == 8);
    CHECK(properties[2].kind == RMGUI_STYLE_EXT_COLOR && properties[2].color.a == 24);
    CHECK(properties[4].kind == RMGUI_STYLE_EXT_LENGTH && properties[4].integer == 14);
    CHECK(rmgui_style_ext_set(&ext, id, 4u, 0u, &value) == 0);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 100, &out) == 0);
    CHECK(properties[4].kind == RMGUI_STYLE_EXT_COLOR && properties[4].color.g == 22);
    memcpy(before, properties, sizeof before); old = out;
    slots[1].property.max = 4;
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 100, &out) == -1);
    CHECK(memcmp(before, properties, sizeof before) == 0 && memcmp(&out, &old, sizeof out) == 0);
    slots[1].property.max = INT_MAX;
    value = reference_value(RMGUI_STYLE_SECTION_COLORS, "text");
    CHECK(rmgui_style_ext_set(&ext, id, 1u, 0u, &value) == -1);
    value = reference_value(RMGUI_STYLE_SECTION_SPACING, "md");
    CHECK(rmgui_style_ext_set(&ext, id, 2u, 0u, &value) == -1);
    CHECK(rmgui_style_ext_set(&ext, id, 0u, 0u, &value) == -1);
    value.reference = token(RMGUI_STYLE_SECTION_BUTTON, "padding-x");
    CHECK(rmgui_style_ext_set(&ext, id, 4u, 0u, &value) == -1);
    value.reference = NULL;
    CHECK(rmgui_style_ext_set(&ext, id, 4u, 0u, &value) == -1);
}

static void transactional_failures(void)
{
    rmgui_style_ext_class_t classes[2], class_before[2], copy_classes[2];
    rmgui_style_ext_slot_t slots[10], slot_before[10], copy_slots[10];
    rmgui_style_ext_t ext, before, copy;
    rmgui_style_ext_property_t invalid[5];
    rmgui_style_ext_value_t values[5], value;
    rmgui_style_ext_resolved_property_t properties[5], property_before[5];
    rmgui_style_ext_resolved_t out = {properties, 4u, 5u, 999u}, out_before;
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    size_t id = 999u;
    memset(classes, 0xa5, sizeof classes); memset(slots, 0xa5, sizeof slots);
    defaults(values);
    CHECK(rmgui_style_ext_init(&ext, classes, 2u, slots, 10u) == 0);
    CHECK(rmgui_style_ext_register(&ext, "badge", descriptors, values, 5u, &id) == 0);
    before = ext; memcpy(class_before, classes, sizeof classes); memcpy(slot_before, slots, sizeof slots);
    CHECK(rmgui_style_ext_register(&ext, "badge", descriptors, values, 5u, NULL) == -1);
    CHECK(rmgui_style_ext_register(&ext, "button", descriptors, values, 5u, NULL) == -1);
    CHECK(rmgui_style_ext_register(&ext, "bad name", descriptors, values, 5u, NULL) == -1);
    CHECK(rmgui_style_ext_register(&ext, "other", descriptors, values, 11u, NULL) == -1);
    CHECK(rmgui_style_ext_register(&ext, "other", NULL, NULL, 0u, NULL) == -1);
    memcpy(invalid, descriptors, sizeof invalid); invalid[4].name = "amount";
    CHECK(rmgui_style_ext_register(&ext, "other", invalid, values, 5u, NULL) == -1);
    value = integer_value(RMGUI_STYLE_EXT_INT, 101);
    CHECK(rmgui_style_ext_set(&ext, id, 0u, 0u, &value) == -1);
    value = integer_value(RMGUI_STYLE_EXT_ENUM, 3);
    CHECK(rmgui_style_ext_set(&ext, id, 3u, 0u, &value) == -1);
    value.integer = -1;
    CHECK(rmgui_style_ext_set(&ext, id, 3u, 0u, &value) == -1);
    value = integer_value(RMGUI_STYLE_EXT_INT, 1);
    CHECK(rmgui_style_ext_set(&ext, id, 0u, 3u, &value) == -1);
    CHECK(rmgui_style_ext_set(&ext, id, 0u, 128u, &value) == -1);
    CHECK(rmgui_style_ext_set(&ext, 0u, 0u, 0u, &value) == -1);
    CHECK(rmgui_style_ext_set(&ext, id, 5u, 0u, &value) == -1);
    CHECK(rmgui_style_ext_unset(&ext, id, 0u, 0u) == -1);
    CHECK(rmgui_style_ext_author(&ext, "absent", "amount", 0u, &value) == -1);
    CHECK(rmgui_style_ext_author(&ext, "badge", "absent", 0u, &value) == -1);
    CHECK(rmgui_style_ext_check_author(&ext, "badge", "amount", 0u, &value) == 0);
    CHECK(memcmp(&ext, &before, sizeof ext) == 0);
    CHECK(memcmp(classes, class_before, sizeof classes) == 0);
    CHECK(memcmp(slots, slot_before, sizeof slots) == 0);
    memset(properties, 0xa5, sizeof properties); memcpy(property_before, properties, sizeof properties);
    out.capacity = 4u; out_before = out;
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 100, &out) == -1);
    CHECK(memcmp(&out, &out_before, sizeof out) == 0);
    CHECK(memcmp(properties, property_before, sizeof properties) == 0);
    out.capacity = 5u; out_before = out;
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 128u, 16, 100, &out) == -1);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 0, 100, &out) == -1);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 0, &out) == -1);
    CHECK(rmgui_style_resolve_class(&snapshot, &ext, id, 0u, 16, 401, &out) == -1);
    CHECK(memcmp(&out, &out_before, sizeof out) == 0);
    CHECK(memcmp(properties, property_before, sizeof properties) == 0);
    CHECK(rmgui_style_ext_init(&copy, copy_classes, 2u, copy_slots, 4u) == 0);
    CHECK(rmgui_style_ext_copy(&copy, &ext) == -1 && copy.class_count == 0u);
    CHECK(rmgui_style_ext_init(&copy, copy_classes, 2u, copy_slots, 10u) == 0);
    CHECK(rmgui_style_ext_copy(&copy, &ext) == 0);
    CHECK(rmgui_style_ext_author(&copy, "badge", "amount", 0u, &value) == 0);
    CHECK(slots[0].values[0].integer == 7);
    CHECK(rmgui_style_ext_copy(&ext, &copy) == 0);
    CHECK(slots[0].values[0].integer == 1);
}

typedef struct { size_t calls, bases; unsigned states; int refuse; } census_t;
static int visit(void *user, size_t class_id, const char *class_name,
    const rmgui_style_ext_property_t *property, unsigned state,
    const rmgui_style_ext_value_t *value)
{
    census_t *c = user;
    CHECK(class_id >= (size_t)RMGUI_STYLE_CLASS_COUNT && class_name != NULL);
    CHECK(property != NULL && value != NULL);
    ++c->calls;
    if (state == 0u) ++c->bases;
    c->states |= state;
    return c->refuse;
}

static void capacities_and_walk(void)
{
    rmgui_style_ext_class_t classes[73];
    rmgui_style_ext_slot_t slots[73];
    rmgui_style_ext_property_t descriptor = {"value", RMGUI_STYLE_EXT_INT, 0, 100, NULL, 0u};
    rmgui_style_ext_value_t value = integer_value(RMGUI_STYLE_EXT_INT, 3);
    rmgui_style_ext_t ext;
    char names[73][24];
    size_t i, id, refused = 999u;
    census_t c = {0u, 0u, 0u, 0};
    CHECK(rmgui_style_ext_init(&ext, classes, 73u, slots, 73u) == 0);
    for (i = 0; i < 73u; ++i) {
        (void)snprintf(names[i], sizeof names[i], "class-%zu", i);
        CHECK(rmgui_style_ext_register(&ext, names[i], &descriptor, &value, 1u, &id) == 0);
        CHECK(id == (size_t)RMGUI_STYLE_CLASS_COUNT + i);
    }
    CHECK(rmgui_style_ext_register(&ext, "overflow", &descriptor, &value, 1u, &refused) == -1);
    CHECK(refused == 999u && ext.class_count == 73u && ext.property_count == 73u);
    for (i = 0; i < RMGUI_STYLE_STATE_FLAG_COUNT; ++i)
        CHECK(rmgui_style_ext_set(&ext, id, 0u, 1u << i, &value) == 0);
    CHECK(rmgui_style_ext_walk(&ext, visit, &c) == 0);
    CHECK(c.bases == 73u && c.calls == 80u && c.states == RMGUI_STYLE_STATE_ALL);
    c.refuse = 1;
    CHECK(rmgui_style_ext_walk(&ext, visit, &c) == -1 && c.calls == 81u);
    CHECK(rmgui_style_ext_init(&ext, NULL, 0u, NULL, 0u) == 0);
    CHECK(rmgui_style_ext_walk(&ext, visit, &c) == 0);
    CHECK(rmgui_style_ext_register(&ext, "full", &descriptor, &value, 1u, NULL) == -1);
}

static void many_properties(void)
{
    rmgui_style_ext_class_t classes[1];
    rmgui_style_ext_slot_t slots[91];
    rmgui_style_ext_property_t properties[91];
    rmgui_style_ext_value_t values[91];
    rmgui_style_ext_resolved_property_t resolved[91];
    rmgui_style_ext_resolved_t out = {resolved, 0u, 91u, 0u};
    rmgui_style_ext_t ext;
    char names[91][24];
    size_t i, id;
    for (i = 0; i < 91u; ++i) {
        (void)snprintf(names[i], sizeof names[i], "property-%zu", i);
        properties[i] = (rmgui_style_ext_property_t){
            names[i], RMGUI_STYLE_EXT_INT, 0, 100, NULL, 0u
        };
        values[i] = integer_value(RMGUI_STYLE_EXT_INT, (int)i);
    }
    CHECK(rmgui_style_ext_init(&ext, classes, 1u, slots, 91u) == 0);
    CHECK(rmgui_style_ext_register(&ext, "many-properties", properties, values, 91u, &id) == 0);
    CHECK(rmgui_style_resolve_class(rmgui_style_builtin(), &ext, id, 0u, 16, 100, &out) == 0);
    CHECK(out.count == 91u && rmgui_style_ext_get_name(&out, "property-90")->integer == 90);
    hash_resolved(&out);
}

int main(int argc, char **argv)
{
    states_and_scales(); references(); transactional_failures(); capacities_and_walk();
    many_properties();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) printf("digest=%08x\n", digest);
    else puts("style extensions: ok");
    return 0;
}
