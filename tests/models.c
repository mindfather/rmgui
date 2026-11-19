#include <rmgui/model.h>
#include <rmgui/tree.h>
#include <rmgui/table.h>
#include <rmgui/a11y.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static uint32_t digest = 2166136261u;
static void hash(uint64_t n)
{
    for (unsigned i = 0; i < 8; ++i) { digest ^= (uint8_t)(n >> (i * 8)); digest *= 16777619u; }
}
typedef struct {
    rmgui_model_t model;
    size_t offset, calls, gets;
    int expanded, refuse, descending;
    int branches, second_expanded, refuse_second;
} data_t;
static int get(void *user, size_t row, size_t column, rmgui_model_row_t *out)
{
    data_t *d = user;
    rmgui_model_row_t item = {0};
    if (row >= d->model.count || column > 9) return -1;
    ++d->gets;
    item.id = row + d->offset;
    item.depth = row ? 1 : 0;
    item.pos_in_set = row ? row : 1;
    item.set_size = row ? d->model.count - 1 : 1;
    item.has_children = row == 0;
    item.expanded = (unsigned char)d->expanded;
    if (d->branches && row < 2) {
        item.depth = 0; item.pos_in_set = row + 1; item.set_size = 2;
        item.has_children = 1;
        item.expanded = (unsigned char)(row ? d->second_expanded : d->expanded);
    }
    item.icon = row + 1;
    *out = item;
    return 0;
}
static int find(void *user, uint64_t id, size_t *out)
{
    data_t *d = user;
    *out = id >= d->offset && id - d->offset < d->model.count ?
        (size_t)(id - d->offset) : RMGUI_MODEL_NO_ROW;
    return 0;
}
static int prefix(void *user, size_t row, int64_t *out)
{
    data_t *d = user;
    ++d->calls;
    *out = (int64_t)row * 20 + (int64_t)(row / 2) * 10;
    return 0;
}
static int match(void *user, size_t after, const char *text, size_t len, size_t *out)
{
    (void)user; (void)after;
    *out = len == 1 && text[0] == 'z' ? 97 : RMGUI_MODEL_NO_ROW;
    return 0;
}
static int expand(void *user, uint64_t id, int expanded)
{
    data_t *d = user;
    int *value, before, rc;
    if (d->refuse || (id != d->offset && !(d->branches && id == d->offset + 1))) return -1;
    if (id != d->offset && d->refuse_second) return -1;
    value = id == d->offset ? &d->expanded : &d->second_expanded;
    before = *value; *value = expanded;
    rc = rmgui_model_rows_changed(&d->model, (size_t)(id - d->offset), 1, RMGUI_MODEL_STATE);
    if (rc) *value = before;
    return rc;
}
static void setup(data_t *d, size_t count, int variable)
{
    memset(d, 0, sizeof *d);
    assert(rmgui_model_init(&d->model, d, count, 20, get, find, variable ? prefix : NULL) == 0);
    d->model.match = match; d->model.expand = expand;
}
static void virtual_rows(void)
{
    data_t d;
    rmgui_model_view_t view, before;
    uint64_t selection[8];
    size_t first, end, hit;
    rmgui_rect_t rect = {10, 20, 300, 200}, row;
    setup(&d, 1000000, 1);
    assert(rmgui_model_view_init(&view, &d.model, RMGUI_MODEL_SELECT_EXTENDED, selection, 8) == 0);
    assert(rmgui_model_scroll_into_view(&view, rect, 999999) == 0);
    d.calls = 0;
    assert(rmgui_model_visible(&view, rect, &first, &end) == 0);
    assert(first == 999992 && end == 1000000 && d.calls < 40 && d.gets == 0);
    assert(rmgui_model_hit(&view, rect, 20, 219, &hit) == 0 && hit == 999999);
    assert(rmgui_model_row_rect(&view, rect, hit, &row) == 0 && row.y + row.h == 220);
    hash(first); hash(end); hash((uint64_t)view.scroll_y); hash(hit);
    hit = 77; before = view;
    assert(rmgui_model_hit(&view, rect, 9, 20, &hit) == -1 && hit == 77);
    assert(rmgui_model_visible(&view, (rmgui_rect_t){0, 0, 0, 20}, &first, &end) == -1);
    assert(memcmp(&view, &before, sizeof view) == 0);
    setup(&d, 0, 0);
    assert(rmgui_model_view_init(&view, &d.model, RMGUI_MODEL_SELECT_NONE, NULL, 0) == 0);
    assert(rmgui_model_visible(&view, rect, &first, &end) == 0 && first == end && end == 0);
    assert(rmgui_model_hit(&view, rect, 20, 30, &hit) == -1);
    rmgui_input_t empty = {.kind = RMGUI_INPUT_KIND_KEY};
    rmgui_model_result_t result;
    empty.u.key.key = RMGUI_INPUT_KEY_DOWN;
    assert(rmgui_model_input(&view, rect, &empty, NULL, &result) == 0 && !result.input.consumed);
}
static void selections(void)
{
    data_t d;
    rmgui_model_view_t v, before;
    uint64_t selected[16], saved[16];
    setup(&d, 100, 0);
    for (int mode = RMGUI_MODEL_SELECT_NONE; mode <= RMGUI_MODEL_SELECT_EXTENDED; ++mode) {
        assert(rmgui_model_view_init(&v, &d.model, (rmgui_model_selection_t)mode, selected, 16) == 0);
        assert(rmgui_model_select(&v, 2, 0) == 0);
        assert(v.focus == 2 && v.selected_count == (mode != RMGUI_MODEL_SELECT_NONE ? 1u : 0u));
        assert(rmgui_model_select(&v, 4, RMGUI_INPUT_MOD_SHIFT) == 0);
        assert(v.selected_count == (mode == RMGUI_MODEL_SELECT_EXTENDED ? 3u :
            mode == RMGUI_MODEL_SELECT_MULTI ? 2u : mode == RMGUI_MODEL_SELECT_SINGLE ? 1u : 0u));
        assert(rmgui_model_select(&v, 4, RMGUI_INPUT_MOD_CTRL) == 0);
        hash(v.selected_count); hash(v.focus); hash(v.anchor);
    }
    for (int mode = RMGUI_MODEL_SELECT_NONE; mode <= RMGUI_MODEL_SELECT_EXTENDED; ++mode) {
        for (unsigned mods = 0; mods < 4; ++mods) {
            size_t expected = mode == RMGUI_MODEL_SELECT_NONE ? 0 :
                mode == RMGUI_MODEL_SELECT_SINGLE ? 1 :
                mode == RMGUI_MODEL_SELECT_MULTI ? 2 :
                (mods & RMGUI_INPUT_MOD_SHIFT) ? 3 : (mods & RMGUI_INPUT_MOD_CTRL) ? 2 : 1;
            assert(rmgui_model_view_init(&v, &d.model, (rmgui_model_selection_t)mode, selected, 16) == 0);
            assert(rmgui_model_select(&v, 2, 0) == 0);
            assert(rmgui_model_select(&v, 4, mods) == 0 && v.selected_count == expected);
            hash(expected);
        }
    }
    assert(rmgui_model_view_init(&v, &d.model, RMGUI_MODEL_SELECT_EXTENDED, selected, 6) == 0);
    assert(rmgui_model_select(&v, 2, 0) == 0);
    before = v; memcpy(saved, selected, sizeof saved);
    assert(rmgui_model_select(&v, 9, RMGUI_INPUT_MOD_SHIFT) == -1);
    assert(memcmp(&v, &before, sizeof v) == 0 && memcmp(saved, selected, sizeof saved) == 0);
    assert(rmgui_model_select(&v, 4, RMGUI_INPUT_MOD_CTRL) == 0 && v.selected_count == 2);
    assert(rmgui_model_select(&v, 3, RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_SHIFT) == 0);
    assert(v.selected_count == 3);
    before = v;
    assert(rmgui_model_select(&v, 90, RMGUI_INPUT_MOD_SHIFT) == -1 && memcmp(&before, &v, sizeof v) == 0);
    assert(rmgui_model_view_init(&v, &d.model, RMGUI_MODEL_SELECT_SINGLE, NULL, 0) == 0);
    assert(rmgui_model_select(&v, 1, 0) == -1);
}
static void input_and_identity(void)
{
    data_t d;
    rmgui_model_view_t v;
    uint64_t selected[100];
    rmgui_input_t in = {0};
    rmgui_model_result_t out;
    rmgui_rect_t rect = {0, 0, 100, 100};
    setup(&d, 100, 0);
    assert(rmgui_model_view_init(&v, &d.model, RMGUI_MODEL_SELECT_EXTENDED, selected, 100) == 0);
    in.kind = RMGUI_INPUT_KIND_KEY; in.u.key.key = RMGUI_INPUT_KEY_END;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 99 && v.scroll_y == 1900);
    in.u.key.key = RMGUI_INPUT_KEY_HOME;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 0 && v.scroll_y == 0);
    in.u.key.key = RMGUI_INPUT_KEY_DOWN; in.u.key.mods = RMGUI_INPUT_MOD_SHIFT;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.selected_count == 2);
    in.u.key.key = RMGUI_INPUT_KEY_PAGE_DOWN; in.u.key.mods = 0;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 6);
    in.u.key.key = RMGUI_INPUT_KEY_UP; in.u.key.mods = RMGUI_INPUT_MOD_CTRL;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 5 && rmgui_model_is_selected(&v, 6));
    in.u.key.key = RMGUI_INPUT_KEY_SPACE;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.selected_count == 2 &&
        rmgui_model_is_selected(&v, 5));
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.selected_count == 1 &&
        !rmgui_model_is_selected(&v, 5) && rmgui_model_is_selected(&v, 6));
    in.u.key.key = RMGUI_INPUT_KEY_ENTER;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && out.event == RMGUI_MODEL_EVENT_ACTIVATE && out.id == 5);
    in.kind = RMGUI_INPUT_KIND_TEXT; in.u.text.utf8 = "z"; in.u.text.length = 1;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 97);
    d.offset = 1;
    assert(rmgui_model_rows_removed(&d.model, 0, 1) == 0);
    assert(rmgui_model_sync(&v) == 0 && v.focus == 97 && rmgui_model_is_selected(&v, 97));
    d.offset = 0;
    assert(rmgui_model_rows_inserted(&d.model, 0, 1) == 0);
    assert(rmgui_model_sync(&v) == 0 && v.focus == 97 && rmgui_model_is_selected(&v, 97));
    assert(rmgui_model_rows_moved(&d.model, 2, 3, 9) == 0);
    assert(d.model.changed_fields == RMGUI_MODEL_ALL_FIELDS);
    v.scroll_y = 0;
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 10; in.u.pointer.y = 25;
    in.u.pointer.mods = 0; in.u.pointer.clicks = 1;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && v.focus == 1 && out.input.captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.y = 50;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && out.event == RMGUI_MODEL_EVENT_DRAG);
    assert(out.insertion.h == 2 && out.destination == 3);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_model_input(&v, rect, &in, NULL, &out) == 0 && !out.input.captured);
    hash(v.focus); hash(d.model.generation); hash(out.destination);
}
typedef struct {
    size_t claim_column, calls, row, column;
    int min_x, x, y;
    uint64_t id, icon;
    rmgui_rect_t cell;
} claim_probe_t;
static int claim_cell(void *user, const rmgui_model_row_t *item,
    size_t row, size_t column, rmgui_rect_t cell, int x, int y)
{
    claim_probe_t *probe = user;
    ++probe->calls;
    probe->row = row; probe->column = column;
    probe->x = x; probe->y = y; probe->cell = cell;
    probe->id = item->id; probe->icon = item->icon;
    return column == probe->claim_column && x >= probe->min_x;
}
static void assert_claim(rmgui_model_result_t out, size_t row, size_t column, uint64_t id)
{
    assert(out.event == RMGUI_MODEL_EVENT_CLAIM && out.row == row &&
        out.column == column && out.id == id);
    assert(out.input.consumed && !out.input.captured && out.input.kind == RMGUI_INPUT_RESULT_NONE);
}
static void list_claims(void)
{
    data_t d;
    rmgui_model_view_t v;
    uint64_t ids[4];
    rmgui_rect_t rect = {10, 12, 80, 40};
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_MOVE,
        .u.pointer = {.x = 29, .y = 30, .clicks = 1}};
    rmgui_model_result_t out;
    claim_probe_t probe = {.min_x = 30};
    rmgui_model_painter_t painter = {.user = &probe, .claim = claim_cell};
    setup(&d, 4, 0); d.offset = 100;
    assert(rmgui_model_view_init(&v, &d.model, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_model_select(&v, 0, 0) == 0);
    v.scroll_y = 4; v.focused = 1;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 && v.hover == 101);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 30;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0);
    assert_claim(out, 1, 0, 101);
    assert(probe.calls == 2 && probe.id == 101 && probe.row == 1 && probe.column == 0 &&
        probe.x == 30 && probe.y == 30 && probe.cell.x == 10 && probe.cell.y == 28 &&
        probe.cell.w == 80 && probe.cell.h == 20);
    assert(v.focus == 100 && v.anchor == 100 && v.focused && v.selected_count == 1 &&
        rmgui_model_is_selected(&v, 100) && v.scroll_y == 4);
    assert(v.hover == RMGUI_MODEL_NO_ID && v.pressed == RMGUI_MODEL_NO_ID &&
        !v.dragging && out.input.repaint);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 20;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && !out.input.captured && !v.dragging && v.hover == 101);
    in.u.pointer.x = 36;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && out.input.consumed && !out.input.captured &&
        !v.dragging && v.hover == RMGUI_MODEL_NO_ID && !out.insertion.h);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && out.input.consumed && !out.input.captured &&
        v.focus == 100 && v.pressed == RMGUI_MODEL_NO_ID && rmgui_model_is_selected(&v, 100));

    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 29;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_SELECT && out.input.captured && v.focus == 101 &&
        rmgui_model_is_selected(&v, 101));
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 36;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && out.input.captured && !v.dragging &&
        v.hover == RMGUI_MODEL_NO_ID && !out.insertion.h);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && !out.input.captured && v.pressed == RMGUI_MODEL_NO_ID);

    v.disabled = 1; probe.calls = 0;
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == 0 &&
        out.input.kind == RMGUI_INPUT_RESULT_REFUSED && !probe.calls);
    out.event = RMGUI_MODEL_EVENT_SORT; rect.w = 0;
    assert(rmgui_model_input(&v, rect, &in, &painter, &out) == -1 &&
        out.event == RMGUI_MODEL_EVENT_SORT && v.focus == 101 && !probe.calls);
}
static void tree_claims(void)
{
    data_t d;
    rmgui_tree_t tree;
    uint64_t ids[4];
    rmgui_rect_t rect = {10, 5, 80, 60};
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS,
        .u.pointer = {.x = 22, .y = 7, .clicks = 2}};
    rmgui_model_result_t out;
    claim_probe_t probe = {0};
    rmgui_model_painter_t painter = {.user = &probe, .claim = claim_cell};
    setup(&d, 3, 0); d.offset = 100;
    assert(rmgui_tree_init(&tree, &d.model, 12, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_model_select(&tree.view, 1, 0) == 0);
    assert(rmgui_tree_input(&tree, rect, &in, &painter, &out) == 0);
    assert_claim(out, 0, 0, 100);
    assert(probe.calls == 1 && probe.cell.x == 22 && probe.cell.y == 5 &&
        probe.cell.w == 68 && probe.cell.h == 20);
    assert(!d.expanded && d.model.generation == 1 && tree.view.focus == 101 &&
        tree.view.anchor == 101 && rmgui_model_is_selected(&tree.view, 101) &&
        tree.view.selected_count == 1 && tree.view.pressed == RMGUI_MODEL_NO_ID);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 33; in.u.pointer.y = 29;
    assert(rmgui_tree_input(&tree, rect, &in, &painter, &out) == 0 &&
        !out.input.captured && out.event == RMGUI_MODEL_EVENT_NONE &&
        tree.view.hover == 101 && probe.calls == 1);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE; ++in.u.pointer.x;
    assert(rmgui_tree_input(&tree, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && !out.input.captured && tree.view.hover == RMGUI_MODEL_NO_ID &&
        probe.calls == 2 && probe.row == 1 && probe.cell.x == 34 && probe.cell.w == 56);

    probe.min_x = 23;
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 22; in.u.pointer.y = 7;
    assert(rmgui_tree_input(&tree, rect, &in, &painter, &out) == 0 &&
        out.input.kind == RMGUI_INPUT_RESULT_CHANGE && d.expanded && probe.calls == 3);
    in.u.pointer.x = 21; in.u.pointer.clicks = 1;
    assert(rmgui_tree_input(&tree, rect, &in, &painter, &out) == 0 &&
        out.input.kind == RMGUI_INPUT_RESULT_CHANGE && !d.expanded && probe.calls == 3);
}
static int claim_table_get(void *user, size_t row, size_t column, rmgui_model_row_t *out)
{
    if (get(user, row, column, out)) return -1;
    out->icon = 10 + column;
    return 0;
}
static void table_claims(void)
{
    data_t d;
    rmgui_table_t table;
    uint64_t ids[4];
    int widths[] = {50, 100, 30}, mins[] = {20, 20, 20}, maxs[] = {100, 100, 100};
    const char *names[] = {"", "", ""};
    size_t order[] = {2, 0, 1};
    rmgui_table_columns_t cols = {widths, mins, maxs, names, order, 3};
    rmgui_rect_t rect = {10, 8, 90, 64};
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_MOVE,
        .u.pointer = {.x = 39, .y = 45, .clicks = 1}};
    rmgui_model_result_t out;
    claim_probe_t probe = {0};
    rmgui_model_painter_t painter = {.user = &probe, .claim = claim_cell};
    setup(&d, 3, 0); d.offset = 100; d.model.get = claim_table_get;
    assert(rmgui_table_init(&table, &d.model, &cols, 18, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_model_select(&table.view, 0, 0) == 0);
    table.frozen_first = 1; table.view.scroll_x = 30; table.view.scroll_y = 5;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0 &&
        table.view.hover == 101 && probe.calls == 1 && probe.column == 2 && probe.icon == 12);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 40;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0);
    assert_claim(out, 1, 0, 101);
    assert(probe.calls == 2 && probe.column == 0 && probe.icon == 10 &&
        probe.cell.x == 10 && probe.cell.y == 41 && probe.cell.w == 50 && probe.cell.h == 20);
    assert(table.view.focus == 100 && table.view.selected_count == 1 &&
        rmgui_model_is_selected(&table.view, 100) && table.view.pressed == RMGUI_MODEL_NO_ID);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 59;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && out.input.consumed && !out.input.captured &&
        !out.insertion.h && probe.calls == 3 && probe.column == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE; in.u.pointer.x = 60;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && !out.input.captured && probe.calls == 4 &&
        probe.column == 1 && probe.icon == 11 && table.view.hover == 101);

    probe.claim_column = 2;
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 39;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0);
    assert_claim(out, 1, 2, 101);
    assert(probe.calls == 5 && probe.cell.x == 10 && probe.cell.w == 30);
    in.u.pointer.x = 20; in.u.pointer.y = 10;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_NONE && out.input.captured && probe.calls == 5);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_table_input(&table, rect, &in, &painter, &out) == 0 &&
        out.event == RMGUI_MODEL_EVENT_SORT && out.column == 2 && probe.calls == 5);
}
static void absent_claims(void)
{
    data_t d;
    rmgui_model_view_t v;
    uint64_t ids[4];
    rmgui_rect_t rect = {0, 0, 100, 60};
    rmgui_model_result_t out;
    rmgui_model_painter_t no_claim = {0};
    setup(&d, 3, 0);
    for (int pass = 0; pass < 2; ++pass) {
        const rmgui_model_painter_t *painter = pass ? &no_claim : NULL;
        rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS,
            .u.pointer = {.x = 10, .y = 25, .clicks = 1}};
        assert(rmgui_model_view_init(&v, &d.model, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
        assert(rmgui_model_input(&v, rect, &in, painter, &out) == 0 &&
            out.event == RMGUI_MODEL_EVENT_SELECT && out.input.captured &&
            v.focus == 1 && v.hover == 1 && rmgui_model_is_selected(&v, 1));
        in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.y = 50;
        assert(rmgui_model_input(&v, rect, &in, painter, &out) == 0 &&
            out.event == RMGUI_MODEL_EVENT_DRAG && out.input.captured &&
            out.destination == 3 && v.hover == 2);
        in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        assert(rmgui_model_input(&v, rect, &in, painter, &out) == 0 &&
            out.event == RMGUI_MODEL_EVENT_NONE && !out.input.captured && !v.dragging);
    }
}
static void trees_and_tables(void)
{
    data_t d;
    rmgui_tree_t tree, saved;
    rmgui_table_t table;
    uint64_t ids[8];
    int widths[] = {30, 40}, mins[] = {20, 25}, maxs[] = {60, 80};
    const char *names[] = {"", ""};
    rmgui_table_columns_t cols = {widths, mins, maxs, names, NULL, 2};
    rmgui_input_t in = {0};
    rmgui_model_result_t result;
    rmgui_rect_t rect = {0, 0, 100, 100};
    size_t calls;
    rmgui_a11y_record_t record;
    rmgui_a11y_binding_t binding = {0};
    rmgui_a11y_action_t action = {0};
    rmgui_input_result_t output;
    setup(&d, 100, 0);
    assert(rmgui_tree_init(&tree, &d.model, 12, RMGUI_MODEL_SELECT_SINGLE, ids, 8) == 0);
    saved = tree; d.refuse = 1;
    assert(rmgui_tree_expand(&tree, 0, 1) == -1 && memcmp(&saved, &tree, sizeof tree) == 0);
    d.refuse = 0;
    assert(rmgui_tree_expand_all(&tree, 1, 200, &calls) == 0 && calls == 1 && d.expanded);
    assert(rmgui_tree_expand_all(&tree, 0, 200, &calls) == 0 && calls == 1 && !d.expanded);
    assert(rmgui_model_select(&tree.view, 0, 0) == 0);
    in.kind = RMGUI_INPUT_KIND_KEY; in.u.key.key = RMGUI_INPUT_KEY_RIGHT;
    assert(rmgui_tree_input(&tree, rect, &in, NULL, &result) == 0 && d.expanded);
    assert(rmgui_a11y_from_tree(&tree, 0, "root", &record) == 0 && record.level == 1 &&
        (record.states & RMGUI_A11Y_STATE_EXPANDED));
    binding.id = 1; binding.kind = RMGUI_A11Y_ELEMENT_TREE; binding.element = &tree;
    binding.item = 0; binding.rect = rect;
    action.kind = RMGUI_A11Y_ACTION_COLLAPSE;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &output) == 0 && !d.expanded);
    action.kind = RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW; binding.item = 99;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &output) == 0 && tree.view.scroll_y == 1900);
    action.kind = RMGUI_A11Y_ACTION_SELECT;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &output) == 0 &&
        rmgui_model_is_selected(&tree.view, 99));
    action.kind = RMGUI_A11Y_ACTION_ACTIVATE;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &output) == 0 &&
        output.kind == RMGUI_INPUT_RESULT_ACTIVATE);
    assert(rmgui_a11y_from_list_view(&tree.view, 99, "last", &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_LISTITEM && record.pos_in_set == 100);
    assert(rmgui_table_init(&table, &d.model, &cols, 20, RMGUI_MODEL_SELECT_SINGLE, ids, 8) == 0);
    assert(rmgui_table_resize(&table, 0, INT64_MAX) == 0 && widths[0] == 60);
    assert(rmgui_table_resize(&table, 0, INT64_MIN) == 0 && widths[0] == 20);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 19; in.u.pointer.y = 5;
    assert(rmgui_table_input(&table, rect, &in, NULL, &result) == 0 && result.input.captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 200;
    assert(rmgui_table_input(&table, rect, &in, NULL, &result) == 0 && widths[0] == 60);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_table_input(&table, rect, &in, NULL, &result) == 0 && !result.input.captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x = 5;
    assert(rmgui_table_input(&table, rect, &in, NULL, &result) == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_table_input(&table, rect, &in, NULL, &result) == 0 && result.event == RMGUI_MODEL_EVENT_SORT);
    assert(rmgui_a11y_from_table(&table, RMGUI_MODEL_NO_ROW, 0, "column", &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_COLUMNHEADER && record.set_size == 2);
    hash((uint64_t)widths[0]); hash(result.event); hash(record.role);
    setup(&d, 2, 0); d.branches = 1; d.refuse_second = 1;
    assert(rmgui_tree_init(&tree, &d.model, 12, RMGUI_MODEL_SELECT_SINGLE, ids, 8) == 0);
    calls = 73;
    assert(rmgui_tree_expand_all(&tree, 1, 10, &calls) == 1 && calls == 1 &&
        d.expanded && !d.second_expanded);
    d.refuse_second = 0;
    assert(rmgui_tree_expand_all(&tree, 0, 10, &calls) == 0 && calls == 1);
    d.refuse = 1; calls = 73; saved = tree;
    assert(rmgui_tree_expand_all(&tree, 1, 10, &calls) == -1 && calls == 73 &&
        !d.expanded && !d.second_expanded && memcmp(&tree, &saved, sizeof tree) == 0);
}
static unsigned char cpu_pixels[128 * 96 * 4], record_pixels[128 * 96 * 4];
static rmgui_draw_command_t commands[2048];
static void painters(void)
{
    data_t d;
    rmgui_model_view_t view;
    rmgui_tree_t tree;
    rmgui_table_t table;
    uint64_t ids[4];
    int widths[] = {45, 60}, minimum[] = {20, 20}, maximum[] = {100, 100};
    const char *names[] = {"", ""};
    rmgui_table_columns_t cols = {widths, minimum, maximum, names, NULL, 2};
    rmgui_model_style_t style = {{10, 20, 30, 255}, {230, 240, 250, 255},
        {60, 70, 80, 255}, {50, 90, 130, 255}, {20, 30, 40, 255}, {180, 190, 200, 255}, 2, 12};
    rmgui_fb_t cpu = {128, 96, cpu_pixels}, replay = {128, 96, record_pixels};
    rmgui_rect_t rect = {2, 3, 120, 90}, clip = {5, 7, 110, 80};
    setup(&d, 1000000, 1);
    assert(rmgui_model_view_init(&view, &d.model, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_tree_init(&tree, &d.model, 10, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_table_init(&table, &d.model, &cols, 16, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    assert(rmgui_a11y_from_table(&table, 0, 0, "cell", &(rmgui_a11y_record_t){0}) == 0);
    for (int kind = 0; kind < 3; ++kind) {
        rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 2048};
        rmgui_target_t a = rmgui_target_cpu(&cpu), b = rmgui_target_record(&stream, 128, 96);
        if (kind == 2) clip = (rmgui_rect_t){5, 35, 110, 45};
        memset(cpu_pixels, 0, sizeof cpu_pixels); memset(record_pixels, 0, sizeof record_pixels);
        for (int pass = 0; pass < 2; ++pass) {
            rmgui_target_t *target = pass ? &b : &a;
            if (kind == 0) assert(rmgui_list_view_paint_to(target, NULL, &view, &style, rect, clip, NULL) == 0);
            else if (kind == 1) assert(rmgui_tree_paint_to(target, NULL, &tree, &style, rect, clip, NULL) == 0);
            else assert(rmgui_table_paint_to(target, NULL, &table, &style, &style, rect, clip, NULL) == 0);
        }
        assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&stream, &replay, NULL, 0) == RMGUI_TARGET_OK);
        assert(memcmp(cpu_pixels, record_pixels, sizeof cpu_pixels) == 0);
        if (kind == 2) assert(cpu_pixels[(40 * 128 + 10) * 4 + 3] == 255);
        for (size_t i = 0; i < sizeof cpu_pixels; ++i) { digest ^= cpu_pixels[i]; digest *= 16777619u; }
    }
    rmgui_draw_stream_t small = {.commands = commands, .command_capacity = 1};
    rmgui_target_t bounded = rmgui_target_record(&small, 128, 96);
    assert(rmgui_list_view_paint_to(&bounded, NULL, &view, &style, rect, clip, NULL) == -1);
    assert(rmgui_target_finish(&small) == RMGUI_TARGET_CAPACITY);
    memset(record_pixels, 0x77, sizeof record_pixels);
    assert(rmgui_target_submit(&small, &replay, NULL, 0) != RMGUI_TARGET_OK);
    for (size_t i = 0; i < sizeof record_pixels; ++i) assert(record_pixels[i] == 0x77);
}

typedef struct { size_t calls; int bad; } gutter_probe_t;
static void gutter_row(void *user, rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_model_row_t *item, size_t row, size_t column,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_model_style_t *style)
{
    gutter_probe_t *p = user;
    (void)target; (void)font; (void)item; (void)row; (void)rect; (void)style;
    ++p->calls;
    if (column != 0 && clip.x < 60) p->bad = 1;
    if (column == 0 && (clip.x != 4 || clip.w != 56)) p->bad = 1;
}
static void frozen_gutter_clip(void)
{
    data_t d;
    rmgui_table_t table;
    uint64_t ids[4];
    int widths[] = {56, 112, 112}, minimum[] = {20, 20, 20}, maximum[] = {200, 200, 200};
    const char *names[] = {"", "", ""};
    rmgui_table_columns_t cols = {widths, minimum, maximum, names, NULL, 3};
    rmgui_model_style_t style = {{10, 20, 30, 255}, {230, 240, 250, 255},
        {60, 70, 80, 255}, {50, 90, 130, 255}, {20, 30, 40, 255}, {180, 190, 200, 255}, 2, 12};
    rmgui_fb_t cpu = {128, 96, cpu_pixels};
    rmgui_target_t target = rmgui_target_cpu(&cpu);
    rmgui_rect_t rect = {4, 5, 168, 74};
    gutter_probe_t probe = {0};
    rmgui_model_painter_t painter = {.user = &probe, .row = gutter_row};
    setup(&d, 3, 0);
    assert(rmgui_table_init(&table, &d.model, &cols, 18, RMGUI_MODEL_SELECT_SINGLE, ids, 4) == 0);
    table.frozen_first = 1; table.view.scroll_x = 112;
    memset(cpu_pixels, 0, sizeof cpu_pixels);
    assert(rmgui_table_paint_to(&target, NULL, &table, &style, &style, rect, rect, &painter) == 0);
    assert(probe.calls > 0 && !probe.bad);
}
static void refusals_and_hash_identity(void)
{
    data_t d;
    rmgui_model_t before;
    rmgui_model_view_t view;
    uint64_t ids[128];
    setup(&d, 100, 0);
    before = d.model;
    assert(rmgui_model_rows_inserted(&d.model, 101, 1) == -1);
    assert(rmgui_model_rows_removed(&d.model, 99, 2) == -1);
    assert(rmgui_model_rows_changed(&d.model, 0, 1, 32) == -1);
    assert(rmgui_model_rows_moved(&d.model, 0, 0, 1) == -1);
    assert(rmgui_model_rows_moved(&d.model, 0, 100, 1) == -1);
    assert(memcmp(&before, &d.model, sizeof before) == 0);
    d.model.generation = UINT64_MAX; before = d.model;
    assert(rmgui_model_rows_changed(&d.model, 0, 1, RMGUI_MODEL_TEXT) == -1);
    assert(memcmp(&before, &d.model, sizeof before) == 0);
    d.model.generation = 1;
    assert(rmgui_model_view_init(&view, &d.model, RMGUI_MODEL_SELECT_EXTENDED, ids, 128) == 0);
    assert(rmgui_model_select(&view, 0, 0) == 0);
    assert(rmgui_model_select(&view, 63, RMGUI_INPUT_MOD_SHIFT) == 0 && view.selected_count == 64);
    d.offset = 32;
    assert(rmgui_model_rows_removed(&d.model, 0, 32) == 0);
    assert(rmgui_model_sync(&view) == 0 && view.selected_count == 32 && view.focus == 63);
    for (uint64_t i = 0; i < 100; ++i)
        assert(rmgui_model_is_selected(&view, i) == (i >= 32 && i <= 63));
    assert(rmgui_model_select(&view, 31, RMGUI_INPUT_MOD_CTRL) == 0 && view.selected_count == 31);
    for (uint64_t i = 32; i < 63; ++i) assert(rmgui_model_is_selected(&view, i));
    d.offset = 0;
    assert(rmgui_model_rows_inserted(&d.model, 0, 32) == 0);
    assert(rmgui_model_sync(&view) == 0 && view.selected_count == 31 && view.focus == 63);
    hash(view.selected_count);
}
int main(int argc, char **argv)
{
    virtual_rows(); selections(); input_and_identity(); trees_and_tables(); painters();
    list_claims(); tree_claims(); table_claims(); absent_claims();
    frozen_gutter_clip();
    refusals_and_hash_identity();
    if (argc == 2 && !strcmp(argv[1], "--digest")) printf("digest=%08x\n", digest);
    else puts("models: virtual ranges, identity, selection, tree, table and record parity pass");
    return 0;
}
