#include <rmgui/a11y.h>
#include <rmgui/focus.h>
#include <rmgui/rmgui.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static RMGUI_LAYOUT_STORAGE(arena, 8, 0, 0, 0, 256, 32, 16);
static rmgui_a11y_record_t banks[2][8], records[8];
static rmgui_layout_t kernel;
static uint32_t hash = UINT32_C(2166136261);

typedef struct { uint64_t ids[8], parents[8]; size_t depths[8], count; int stop; } visits_t;

static void hash_word(uint64_t value)
{
    for (unsigned i = 0; i < 8; ++i) {
        hash ^= (uint8_t)value;
        hash *= UINT32_C(16777619);
        value >>= 8;
    }
}

static int collect(const rmgui_a11y_node_t *node, void *user)
{
    visits_t *visits = user;
    assert(visits->count < 8);
    visits->ids[visits->count] = node->id;
    visits->parents[visits->count] = node->parent_id;
    visits->depths[visits->count++] = node->depth;
    hash_word(node->id); hash_word(node->parent_id); hash_word(node->depth);
    hash_word(node->record->role); hash_word(node->record->states);
    return visits->stop;
}

static size_t add(uint64_t id, rmgui_layout_node_kind_t kind, int parent, int w, int h)
{
    rmgui_layout_node_t node = {0};
    size_t index;
    node.id = id; node.kind = kind; node.preferred_w = w; node.preferred_h = h;
    node.focusable = kind == RMGUI_LAYOUT_NODE_KIND_BUTTON;
    node.hidden = id == 4;
    if (id == 5) node.align_h = RMGUI_LAYOUT_ALIGN_END;
    if (id == 7) {
        node.align_h = node.align_v = RMGUI_LAYOUT_ALIGN_END;
        node.visual.raise = 1;
    }
    assert((parent < 0 ? rmgui_layout_add_root(&kernel, &node, &index) :
        rmgui_layout_add_child(&kernel, (size_t)parent, &node, &index)) == 0);
    return index;
}

static void arrange(void)
{
    assert(rmgui_layout_arrange(&kernel, 0, (rmgui_rect_t){0, 0, 100, 100}) == 0);
}

static void tree_contract(void)
{
    rmgui_layout_storage_t storage = arena.storage;
    rmgui_a11y_node_t node, sentinel;
    rmgui_layout_node_t declaration;
    visits_t visits = {0};
    storage.a11y_records[0] = banks[0]; storage.a11y_records[1] = banks[1];
    assert(rmgui_layout_init(&kernel, &storage) == 0);
    assert(add(1, RMGUI_LAYOUT_NODE_KIND_LAYER, -1, 0, 0) == 0);
    assert(add(2, RMGUI_LAYOUT_NODE_KIND_VBOX, 0, 40, 80) == 1);
    assert(add(3, RMGUI_LAYOUT_NODE_KIND_BUTTON, 1, 20, 20) == 2);
    assert(add(4, RMGUI_LAYOUT_NODE_KIND_BUTTON, 1, 20, 20) == 3);
    assert(add(5, RMGUI_LAYOUT_NODE_KIND_LAYER, 0, 40, 80) == 4);
    assert(add(6, RMGUI_LAYOUT_NODE_KIND_BUTTON, 4, 30, 30) == 5);
    assert(add(7, RMGUI_LAYOUT_NODE_KIND_FIXED, 0, 20, 20) == 6);
    assert(add(8, RMGUI_LAYOUT_NODE_KIND_FIXED, -1, 10, 10) == 7);
    for (size_t i = 0; i < 8; ++i) {
        records[i] = (rmgui_a11y_record_t){.role = RMGUI_A11Y_ROLE_GROUP, .name = "group"};
        if (i != 4) assert(rmgui_layout_set_a11y(&kernel, i, &records[i]) == 0);
    }
    records[2].role = records[5].role = RMGUI_A11Y_ROLE_BUTTON;
    records[2].name = "first"; records[5].name = "second";
    records[6].role = RMGUI_A11Y_ROLE_STATUS;
    records[6].live = RMGUI_A11Y_LIVE_POLITE;
    records[6].states = RMGUI_A11Y_STATE_FOCUSED;
    arrange();
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&kernel);
    assert(snapshot->nodes[3].a11y == NULL && snapshot->nodes[7].a11y == NULL);
    assert(rmgui_a11y_walk(snapshot, collect, &visits) == 0 && visits.count == 5);
    const uint64_t ids[] = {1, 2, 3, 6, 7}, parents[] = {0, 1, 2, 1, 1};
    assert(memcmp(visits.ids, ids, sizeof ids) == 0);
    assert(memcmp(visits.parents, parents, sizeof parents) == 0);
    assert(visits.depths[2] == 2 && visits.depths[3] == 1);
    memset(&sentinel, 0x5a, sizeof sentinel); node = sentinel;
    assert(rmgui_a11y_focus(snapshot, &node) == -1 && memcmp(&node, &sentinel, sizeof node) == 0);
    assert(rmgui_a11y_hit_test(snapshot, 5, 5, &node) == 0 && node.id == 3);
    assert(rmgui_a11y_hit_test(snapshot, 65, 5, &node) == 0 && node.id == 6);
    node = sentinel;
    assert(rmgui_a11y_hit_test(snapshot, -1, -1, &node) == -1 && memcmp(&node, &sentinel, sizeof node) == 0);
    assert(rmgui_focus_set(&kernel, 2) == 0);
    arrange(); snapshot = rmgui_layout_snapshot(&kernel);
    assert(rmgui_a11y_focus(snapshot, &node) == 0 && node.id == 3);
    assert((node.record->states & (RMGUI_A11Y_STATE_FOCUSED | RMGUI_A11Y_STATE_FOCUSABLE)) ==
        (RMGUI_A11Y_STATE_FOCUSED | RMGUI_A11Y_STATE_FOCUSABLE));
    assert(kernel.damage_count == 0);
    assert(rmgui_focus_traverse(&kernel, 0, RMGUI_FOCUS_DIRECTION_NEXT, NULL) == 0);
    arrange();
    assert(rmgui_a11y_focus(rmgui_layout_snapshot(&kernel), &node) == 0 && node.id == 6);
    assert(rmgui_focus_clear(&kernel) == 0);
    arrange();
    assert(rmgui_a11y_focus(rmgui_layout_snapshot(&kernel), &node) == -1);
    records[1].states = RMGUI_A11Y_STATE_HIDDEN;
    assert(rmgui_layout_set_a11y(&kernel, 1, &records[1]) == 0);
    arrange(); visits = (visits_t){0};
    assert(rmgui_a11y_walk(rmgui_layout_snapshot(&kernel), collect, &visits) == 0);
    assert(visits.count == 3 && visits.ids[0] == 1 && visits.ids[1] == 6 && visits.ids[2] == 7);
    assert(kernel.damage_count == 0);
    records[1].states = 0;
    assert(rmgui_layout_set_a11y(&kernel, 1, &records[1]) == 0);
    assert(rmgui_layout_node_get(&kernel, 1, &declaration) == 0);
    declaration.visual.raise = 1;
    assert(rmgui_layout_set_visual(&kernel, 1, &declaration.visual) == 0);
    arrange(); visits = (visits_t){0};
    assert(rmgui_a11y_walk(rmgui_layout_snapshot(&kernel), collect, &visits) == 0);
    assert(visits.count == 5 && visits.ids[1] == 6 && visits.ids[2] == 2 && visits.ids[3] == 3);
    visits = (visits_t){.stop = 7};
    assert(rmgui_a11y_walk(rmgui_layout_snapshot(&kernel), collect, &visits) == 7 && visits.count == 1);
    visits = (visits_t){0};
    rmgui_layout_snapshot_t malformed = *rmgui_layout_snapshot(&kernel);
    uint32_t invalid = 8;
    malformed.paint_count = 1; malformed.paint_order = &invalid;
    assert(rmgui_a11y_walk(&malformed, collect, &visits) == -1 && visits.count == 0);
    assert(rmgui_a11y_walk(NULL, collect, &visits) == -1);
    assert(rmgui_a11y_walk(rmgui_layout_snapshot(&kernel), NULL, &visits) == -1);
}

static void records_contract(void)
{
    static const uint64_t labels[] = {1, 7}, controls[] = {6}, invalid_id[] = {0};
    rmgui_a11y_record_t record = {.role = RMGUI_A11Y_ROLE_SLIDER, .name = "volume",
        .value_text = "four", .value = 4, .minimum = 0, .maximum = 10, .step = 2,
        .states = RMGUI_A11Y_STATE_REQUIRED, .has_numeric = 1,
        .orientation = RMGUI_A11Y_ORIENTATION_VERTICAL, .live = RMGUI_A11Y_LIVE_ASSERTIVE,
        .level = 2, .pos_in_set = 1, .set_size = 2,
        .labelled_by = {labels, 2}, .controls = {controls, 1},
        .owns = {controls, 1}, .flows_to = {controls, 1}, .active_descendant = 6};
    assert(rmgui_layout_set_a11y(&kernel, 2, &record) == 0);
    arrange();
    const rmgui_layout_snapshot_t *published = rmgui_layout_snapshot(&kernel);
    const rmgui_a11y_record_t *old = published->nodes[2].a11y;
    assert(old != &record && old->value == 4 && old->labelled_by.ids == labels);
    assert(old->active_descendant == 6 && old->orientation == RMGUI_A11Y_ORIENTATION_VERTICAL);
    int32_t key = kernel.nodes[2].measure_avail_w;
    record.value = 9;
    assert(rmgui_layout_set_a11y(&kernel, 2, &record) == 0);
    assert(old->value == 4 && kernel.nodes[2].measure_avail_w == key);
    rmgui_layout_node_t root;
    assert(rmgui_layout_node_get(&kernel, 0, &root) == 0);
    root.overflow = RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS;
    assert(rmgui_layout_update(&kernel, 0, &root) == 0);
    assert(rmgui_layout_arrange(&kernel, 0, (rmgui_rect_t){0, 0, 1, 1}) == -1);
    assert(rmgui_layout_snapshot(&kernel) == published && old->value == 4);
    arrange();
    assert(rmgui_layout_snapshot(&kernel)->nodes[2].a11y->value == 9);
    hash_word((uint64_t)rmgui_layout_snapshot(&kernel)->nodes[2].a11y->value);
    rmgui_a11y_record_t bad = record;
    bad.role = RMGUI_A11Y_ROLE_COUNT;
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    bad = record; bad.states = RMGUI_A11Y_STATE_EXPANDED | RMGUI_A11Y_STATE_COLLAPSED;
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    bad = record; bad.states = RMGUI_A11Y_STATE_CHECKED | RMGUI_A11Y_STATE_MIXED;
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    bad = record; bad.value = 11;
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    bad = record; bad.controls = (rmgui_a11y_ids_t){NULL, 1};
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    bad = record; bad.controls = (rmgui_a11y_ids_t){invalid_id, 1};
    assert(rmgui_layout_set_a11y(&kernel, 2, &bad) == -1);
    assert(rmgui_layout_set_a11y(&kernel, 8, &record) == -1);
    assert(rmgui_layout_set_a11y(&kernel, 2, NULL) == 0);
    arrange();
    assert(rmgui_layout_snapshot(&kernel)->nodes[2].a11y == NULL);
    RMGUI_LAYOUT_STORAGE(small, 1, 0, 0, 0, 8, 0, 1);
    rmgui_layout_t plain, saved;
    rmgui_layout_node_t node = {.id = 1};
    assert(rmgui_layout_init(&plain, &small.storage) == 0);
    assert(rmgui_layout_add_root(&plain, &node, NULL) == 0);
    saved = plain;
    assert(rmgui_layout_set_a11y(&plain, 0, &record) == -1 && memcmp(&plain, &saved, sizeof plain) == 0);
    rmgui_layout_storage_t partial = small.storage;
    partial.a11y_records[0] = banks[0];
    assert(rmgui_layout_init(&plain, &partial) == -1 && memcmp(&plain, &saved, sizeof plain) == 0);
    hash_word(sizeof(rmgui_a11y_record_t) > 0);
}

static unsigned char *load(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    assert(size > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *bytes = malloc((size_t)size);
    assert(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    assert(fclose(file) == 0);
    *length = (size_t)size;
    return bytes;
}

static void text_contract(const char *path)
{
    size_t length;
    unsigned char *bytes = load(path, &length);
    rmgui_font_t font;
    rmgui_field_t field = {0};
    rmgui_field_layout_t layout = {0};
    rmgui_field_metrics_t metrics = {0};
    rmgui_a11y_text_range_t range, sentinel;
    rmgui_a11y_text_line_t line, saved_line;
    char text[1024] = "A\xc3\xa9\n\xe4\xb8\xadZ\n";
    assert(rmgui_font_init(&font, bytes, length) == 0);
    metrics.font = &font; metrics.font_px = 16; metrics.line_height = 20;
    metrics.min_rows = 1; metrics.scale_percent = 100;
    field.multiline = 1;
    assert(rmgui_field_bind(&field, text, sizeof text - 1) == 0);
    rmgui_field_select_all(&field);
    assert(rmgui_field_layout(&field, &metrics, (rmgui_rect_t){10, 20, 100, 80}, &layout) == 0);
    assert(rmgui_a11y_text_range(&field, &layout, &range) == 0);
    assert(range.length == 9 && range.caret == 9 && range.selection_start == 0 && range.selection_end == 9);
    assert(range.line_count == 3);
    const size_t starts[] = {0, 4, 9}, ends[] = {3, 8, 9}, nexts[] = {4, 9, 9};
    for (size_t i = 0; i < 3; ++i) {
        assert(rmgui_a11y_text_line(&field, &layout, i, &line) == 0);
        assert(line.start == starts[i] && line.end == ends[i] && line.next == nexts[i] && line.visible);
        hash_word(line.start); hash_word(line.end); hash_word(line.next);
    }
    rmgui_input_t key = {.kind = RMGUI_INPUT_KIND_KEY, .u.key = {RMGUI_INPUT_KEY_HOME, 0, 0}};
    (void)rmgui_field_input(&field, &layout, layout.box, &key);
    key.u.key.key = RMGUI_INPUT_KEY_RIGHT;
    (void)rmgui_field_input(&field, &layout, layout.box, &key);
    key.u.key.mods = RMGUI_INPUT_MOD_SHIFT;
    (void)rmgui_field_input(&field, &layout, layout.box, &key);
    assert(rmgui_a11y_text_range(&field, &layout, &range) == 0);
    assert(range.selection_start == 1 && range.selection_end == 3 && range.caret == 3);
    hash_word(range.caret); hash_word(range.selection_start); hash_word(range.selection_end);
    memset(&sentinel, 0x5a, sizeof sentinel); range = sentinel;
    assert(rmgui_field_adopt(&field, "changed", 7) == 0);
    assert(rmgui_a11y_text_range(&field, &layout, &range) == -1 && memcmp(&range, &sentinel, sizeof range) == 0);
    char many[401];
    for (size_t i = 0; i < 200; ++i) { many[2 * i] = 'x'; many[2 * i + 1] = '\n'; }
    many[400] = '\0';
    assert(rmgui_field_adopt(&field, many, 400) == 0);
    assert(rmgui_field_layout(&field, &metrics, (rmgui_rect_t){10, 20, 100, 40}, &layout) == 0);
    assert(rmgui_a11y_text_line(&field, &layout, 199, &line) == 0);
    assert(line.start == 398 && line.end == 399 && line.next == 400);
    assert(rmgui_a11y_text_line(&field, &layout, 200, &line) == 0 && line.start == 400 && line.end == 400);
    memset(&saved_line, 0x5a, sizeof saved_line); line = saved_line;
    assert(rmgui_a11y_text_line(&field, &layout, 201, &line) == -1 && memcmp(&line, &saved_line, sizeof line) == 0);
    rmgui_font_fini(&font);
    free(bytes);
}

int main(int argc, char **argv)
{
    static RMGUI_LAYOUT_STORAGE(compact, 3, 0, 0, 0, 128, 128, 1);
    assert(rmgui_abi_version() == RMGUI_ABI_VERSION && RMGUI_ABI_VERSION == 11);
    assert(argc == 2 || (argc == 3 && strcmp(argv[1], "--digest") == 0));
    tree_contract(); records_contract(); text_contract(argv[argc - 1]);
    if (argc == 3) printf("digest=%08x\n", hash);
    else printf("a11y: tree, snapshot banks, focus, metadata and UTF-8 ranges passed; "
        "ABI=%d layout=%zu compact=%zu record=%zu bytes\n", rmgui_abi_version(),
        sizeof(rmgui_layout_t), sizeof compact, sizeof(rmgui_a11y_record_t));
    return 0;
}
