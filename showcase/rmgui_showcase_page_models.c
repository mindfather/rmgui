/* Virtual caller-owned lists, lazy trees and resizable indexed tables. */
#include "rmgui_showcase_internal.h"
#include <rmgui/model.h>
#include <rmgui/tree.h>
#include <rmgui/table.h>
#include <rmgui/a11y.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

enum { TREE_MODE, LIST_MODE, TABLE_MODE, SELECTION, END, INSERT, REMOVE,
    LAZY, EXPAND, COLLAPSE, FROZEN, ACTION, PERFORM, MARK, CONTROL_COUNT,
    CANVAS = 40, STATUS };
static const char *const labels[] = {"Tree", "List", "Table", "Selection mode", "Last row",
    "Insert first", "Remove first", "Lazy refusal", "Expand all", "Collapse all",
    "Frozen column", "Next a11y action", "Perform a11y", "Mark field"};
static const char *const hotspots[] = {"models-tree", "models-list", "models-table", "models-selection",
    "models-end", "models-insert", "models-remove", "models-lazy", "models-expand", "models-collapse",
    "models-frozen", "models-action", "models-perform", "models-mark"};
static const named_t selection_names[] = {NAMED(RMGUI_MODEL_SELECT_NONE), NAMED(RMGUI_MODEL_SELECT_SINGLE),
    NAMED(RMGUI_MODEL_SELECT_MULTI), NAMED(RMGUI_MODEL_SELECT_EXTENDED)};
static const named_t event_names[] = {NAMED(RMGUI_MODEL_EVENT_NONE), NAMED(RMGUI_MODEL_EVENT_SELECT),
    NAMED(RMGUI_MODEL_EVENT_ACTIVATE), NAMED(RMGUI_MODEL_EVENT_DRAG), NAMED(RMGUI_MODEL_EVENT_SORT),
    NAMED(RMGUI_MODEL_EVENT_REORDER), NAMED(RMGUI_MODEL_EVENT_CLAIM)};
static const named_t field_names[] = {NAMED(RMGUI_MODEL_TEXT), NAMED(RMGUI_MODEL_ICON),
    NAMED(RMGUI_MODEL_STATE), NAMED(RMGUI_MODEL_DEPTH), NAMED(RMGUI_MODEL_HEIGHT), NAMED(RMGUI_MODEL_ALL_FIELDS)};
static const named_t action_names[] = {NAMED(RMGUI_A11Y_ACTION_SELECT), NAMED(RMGUI_A11Y_ACTION_ACTIVATE),
    NAMED(RMGUI_A11Y_ACTION_EXPAND), NAMED(RMGUI_A11Y_ACTION_COLLAPSE), NAMED(RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW)};
static const char *const column_names[] = {"Name", "Size", "Score", "Level", "Rank", "Health", "Mana", "Speed", "Value", "Age"};
static struct {
    int entered, mode, refuse, rc, scale;
    unsigned action, field, mutations, announcements;
    size_t controls[CONTROL_COUNT], canvas, status;
    rmgui_button_t buttons[CONTROL_COUNT];
    rmgui_model_t models[3];
    rmgui_model_view_t list;
    rmgui_tree_t tree;
    rmgui_table_t table;
    uint64_t ids[3][512];
    unsigned char expanded[200];
    uint64_t base;
    int descending, widths[10], minimum[10], maximum[10];
    size_t order[10], gets;
    rmgui_style_ext_t ext;
    rmgui_style_ext_class_t classes[3];
    rmgui_rect_t hit_rect;
    rmgui_style_ext_slot_t properties[24];
    rmgui_model_style_t styles[3];
    rmgui_a11y_record_t records[3];
    rmgui_model_result_t result;
    char log[160], state[512];
} mp;

static rmgui_model_view_t *active_view(void)
{
    return mp.mode == TREE_MODE ? &mp.tree.view : mp.mode == LIST_MODE ? &mp.list : &mp.table.view;
}
static int model_get(void *user, size_t row, size_t column, rmgui_model_row_t *out)
{
    static char text[96];
    rmgui_model_t *model = user;
    rmgui_model_row_t item = {0};
    if (row >= model->count || column >= 10) return -1;
    ++mp.gets;
    if (model == &mp.models[TREE_MODE]) {
        size_t start = 0, root;
        for (root = 0; root < 200; ++root) {
            size_t n = mp.expanded[root] ? 1000 : 1;
            if (row - start < n) break;
            start += n;
        }
        if (root == 200) return -1;
        item.id = root * 1000 + row - start;
        item.depth = row != start;
        item.has_children = row == start;
        item.expanded = mp.expanded[root];
        item.icon = item.has_children ? 1 : 2;
        item.pos_in_set = row == start ? root + 1 : row - start;
        item.set_size = row == start ? 200 : 999;
        if (item.has_children) (void)snprintf(text, sizeof text, "Folder %03zu / 999 lazy files", root);
        else (void)snprintf(text, sizeof text, "asset-%06" PRIu64 ".dat", item.id);
    } else if (model == &mp.models[LIST_MODE]) {
        item.id = mp.base + row;
        item.icon = 2 + (item.id % 3);
        (void)snprintf(text, sizeof text, "Row %07" PRIu64 " / height %d", item.id,
            dpx(22) + (row & 1 ? dpx(8) : 0));
    } else {
        size_t index = mp.descending ? model->count - row - 1 : row;
        item.id = index + 1;
        if (column == 0) (void)snprintf(text, sizeof text, "Item %06zu", index);
        else (void)snprintf(text, sizeof text, "%zu", (index + 1) * (column + 1));
    }
    item.text = text; item.length = strlen(text);
    *out = item;
    return 0;
}
static int model_find(void *user, uint64_t id, size_t *out)
{
    rmgui_model_t *model = user;
    size_t row = RMGUI_MODEL_NO_ROW;
    if (model == &mp.models[TREE_MODE]) {
        size_t root = (size_t)(id / 1000), child = (size_t)(id % 1000), start = 0;
        if (root < 200 && (!child || mp.expanded[root])) {
            for (size_t i = 0; i < root; ++i) start += mp.expanded[i] ? 1000 : 1;
            row = start + child;
        }
    } else if (model == &mp.models[LIST_MODE]) {
        if (id >= mp.base && id - mp.base < model->count) row = (size_t)(id - mp.base);
    } else if (id > 0 && id <= model->count) row = mp.descending ? model->count - (size_t)id : (size_t)id - 1;
    *out = row;
    return 0;
}
static int model_prefix(void *user, size_t row, int64_t *out)
{
    (void)user;
    *out = (int64_t)row * dpx(22) + (int64_t)(row / 2) * dpx(8);
    return 0;
}
static int model_match(void *user, size_t after, const char *text, size_t length, size_t *out)
{
    rmgui_model_t *model = user;
    size_t row = 0;
    (void)after;
    if (!text || !length) return -1;
    for (size_t i = 0; i < length; ++i) {
        if (text[i] < '0' || text[i] > '9' || row > (SIZE_MAX - 9) / 10) {
            *out = RMGUI_MODEL_NO_ROW; return 0;
        }
        row = row * 10 + (unsigned)(text[i] - '0');
    }
    *out = row < model->count ? row : RMGUI_MODEL_NO_ROW;
    return 0;
}
static int model_expand(void *user, uint64_t id, int expanded)
{
    rmgui_model_t *model = user;
    size_t root = (size_t)(id / 1000), row;
    if (mp.refuse || id % 1000 || root >= 200 || model_find(model, id, &row)) return -1;
    if (mp.expanded[root] == expanded) return 0;
    mp.expanded[root] = (unsigned char)expanded;
    int rc = expanded ? SHOW(rmgui_model_rows_inserted)(model, row + 1, 999) :
        SHOW(rmgui_model_rows_removed)(model, row + 1, 999);
    if (rc) mp.expanded[root] = (unsigned char)!expanded;
    return rc;
}
static int init_models(void)
{
    if (!mp.entered) {
        mp.base = 1000000;
        for (int i = 0; i < 10; ++i) {
            mp.widths[i] = dpx(i ? 110 : 220); mp.minimum[i] = dpx(64);
            mp.maximum[i] = dpx(360); mp.order[i] = (size_t)i;
        }
        for (int i = 0; i < 3; ++i) {
            size_t count = i == TREE_MODE ? 200 : i == LIST_MODE ? 1000000 : 100000;
            if (SHOW(rmgui_model_init)(&mp.models[i], &mp.models[i], count,
                dpx(26), model_get, model_find, i == LIST_MODE ? model_prefix : NULL)) return -1;
            mp.models[i].match = model_match;
        }
        mp.models[TREE_MODE].expand = model_expand;
        rmgui_table_columns_t columns = {mp.widths, mp.minimum, mp.maximum, column_names, mp.order, 10};
        if (SHOW(rmgui_model_view_init)(&mp.list, &mp.models[LIST_MODE], RMGUI_MODEL_SELECT_EXTENDED, mp.ids[1], 512) ||
            SHOW(rmgui_tree_init)(&mp.tree, &mp.models[TREE_MODE], dpx(18), RMGUI_MODEL_SELECT_SINGLE, mp.ids[0], 512) ||
            SHOW(rmgui_table_init)(&mp.table, &mp.models[TABLE_MODE], &columns, dpx(30),
                RMGUI_MODEL_SELECT_EXTENDED, mp.ids[2], 512)) return -1;
        mp.table.allow_reorder = mp.table.frozen_first = 1;
        mp.scale = g.scale_percent;
        mp.result.row = RMGUI_MODEL_NO_ROW; mp.result.id = RMGUI_MODEL_NO_ID;
        (void)snprintf(mp.log, sizeof mp.log, "Select a row; arrows / page / home / end, Ctrl / Shift, digits for type-ahead.");
        mp.entered = 1;
    }
    if (mp.scale != g.scale_percent) {
        for (int i = 0; i < 3; ++i) mp.models[i].fixed_height = dpx(26);
        for (int i = 0; i < 10; ++i) {
            mp.widths[i] = (int)((int64_t)mp.widths[i] * g.scale_percent / mp.scale);
            mp.minimum[i] = dpx(64); mp.maximum[i] = dpx(360);
        }
        mp.list.scroll_y = mp.list.scroll_y * g.scale_percent / mp.scale;
        mp.tree.view.scroll_y = mp.tree.view.scroll_y * g.scale_percent / mp.scale;
        mp.table.view.scroll_y = mp.table.view.scroll_y * g.scale_percent / mp.scale;
        mp.tree.indent = dpx(18); mp.table.header_height = dpx(30);
        mp.scale = g.scale_percent;
    }
    return 0;
}
static int init_styles(void)
{
    static const rmgui_style_ext_property_t props[] = {
        {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}, {"text", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}, {"selected", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"alternate", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}, {"focus", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"padding", RMGUI_STYLE_EXT_LENGTH, 0, 40, NULL, 0}, {"font-size", RMGUI_STYLE_EXT_LENGTH, 1, 96, NULL, 0}
    };
    static const char *const names[] = {"model-tree", "model-table", "model-header"};
    rmgui_style_ext_value_t values[8] = {{0}};
    static rmgui_style_ext_resolved_property_t resolved_props[8];
    rmgui_style_ext_resolved_t resolved = {.properties = resolved_props, .capacity = 8};
    if (rmgui_style_ext_init(&mp.ext, mp.classes, 3, mp.properties, 24)) return -1;
    for (size_t i = 0; i < 6; ++i) values[i].kind = RMGUI_STYLE_EXT_COLOR;
    values[0].color = (rmgui_color_t){28, 35, 45, 255};
    values[1].color = (rmgui_color_t){235, 241, 250, 255};
    values[2].color = (rmgui_color_t){80, 100, 125, 255};
    values[3].color = (rmgui_color_t){35, 85, 145, 255};
    values[4].color = (rmgui_color_t){35, 43, 55, 255};
    values[5].color = (rmgui_color_t){240, 185, 65, 255};
    values[6].kind = values[7].kind = RMGUI_STYLE_EXT_LENGTH;
    values[6].integer = 4; values[7].integer = 14;
    for (int i = 0; i < 3; ++i) {
        size_t id;
        if (i == 2) values[0].color = values[4].color = (rmgui_color_t){50, 65, 85, 255};
        if (rmgui_style_ext_register(&mp.ext, names[i], props, values, 8, &id) ||
            rmgui_style_resolve_class(&g.style, &mp.ext, id, 0, body_px(), g.scale_percent, &resolved) ||
            SHOW(rmgui_model_style)(&resolved, &mp.styles[i])) return -1;
    }
    return 0;
}
static int refresh_semantics(void)
{
    if (SHOW(rmgui_a11y_from_tree)(&mp.tree, RMGUI_MODEL_NO_ROW, "200,000 lazy files", &mp.records[0]) ||
        SHOW(rmgui_a11y_from_list_view)(&mp.list, RMGUI_MODEL_NO_ROW, "Million-row list", &mp.records[1]) ||
        SHOW(rmgui_a11y_from_table)(&mp.table, RMGUI_MODEL_NO_ROW, RMGUI_MODEL_NO_ROW, "Sortable table", &mp.records[2])) return -1;
    return rmgui_layout_set_a11y(&g.kernel, mp.canvas, &mp.records[mp.mode]);
}
static int build_models(int parent)
{
    size_t toolbar;
    rmgui_layout_node_t node;
    if (init_models() || init_styles() || add_paragraph(parent,
        "Virtual data: 200,000 lazy tree nodes, 1,000,000 variable-height rows, 100,000 table rows; no per-row allocation.",
        -1, 1, 0, 0)) return -1;
    node_init(&node, node_id(TAG_EXHIBIT, 100), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; node.gap = dpx(5);
    if (node_append(&node, parent, &toolbar)) return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &style)) return -1;
        rmgui_size_t size = rmgui_button_measure(&g.font, &style, labels[i], 0);
        node_init(&node, node_id(TAG_EXHIBIT, (unsigned)i), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        node.text = labels[i]; node.preferred_w = size.w; node.preferred_h = size.h;
        node.font_px = body_px(); node.focusable = 1;
        if (exhibit_node(&node, (int)toolbar, i, &mp.controls[i])) return -1;
    }
    node_init(&node, node_id(TAG_EXHIBIT, STATUS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(106);
    if (exhibit_node(&node, parent, STATUS, &mp.status)) return -1;
    node_init(&node, node_id(TAG_EXHIBIT, CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(280); node.flex = 1; node.min_h = dpx(100); node.focusable = 1;
    if (exhibit_node(&node, parent, CANVAS, &mp.canvas)) return -1;
    /* CLAIM is a host-routing event this page never produces (it passes no claim hook). */
    (void)named(event_names, NAMES_COUNT(event_names), RMGUI_MODEL_EVENT_CLAIM);
    return refresh_semantics();
}
static rmgui_rect_t viewport(void)
{
    rmgui_rect_t rect = node_rect(mp.canvas);
    if (mp.mode == TABLE_MODE) { rect.y += mp.table.header_height; rect.h -= mp.table.header_height; }
    return rect;
}
static int perform_model_action(void)
{
    rmgui_a11y_binding_t binding = {0};
    rmgui_a11y_action_t action = {0};
    rmgui_input_result_t result;
    rmgui_model_view_t *view = active_view();
    size_t row = view->first;
    if (view->focus != RMGUI_MODEL_NO_ID && model_find(view->model, view->focus, &row)) return -1;
    if (row >= view->model->count) row = 0;
    binding.id = 1; binding.item = row; binding.rect = viewport();
    binding.kind = mp.mode == TREE_MODE ? SHOW(RMGUI_A11Y_ELEMENT_TREE) :
        mp.mode == LIST_MODE ? SHOW(RMGUI_A11Y_ELEMENT_MODEL_LIST) : SHOW(RMGUI_A11Y_ELEMENT_TABLE);
    binding.element = mp.mode == TREE_MODE ? (void *)&mp.tree :
        mp.mode == LIST_MODE ? (void *)&mp.list : (void *)&mp.table;
    action.kind = (rmgui_a11y_action_kind_t)action_names[mp.action].value;
    int rc = SHOW(rmgui_a11y_perform)(NULL, &binding, 1, 1, &action, &result);
    ++mp.announcements;
    (void)snprintf(mp.log, sizeof mp.log, "A11y #%u %s row=%zu rc=%d result=%d",
        mp.announcements, named(action_names, NAMES_COUNT(action_names), action.kind), row, rc,
        rc == 0 ? (int)result.kind : -1);
    return rc;
}
static int sync_list(void)
{
    size_t row;
    if (SHOW(rmgui_model_sync)(&mp.list)) return -1;
    if (mp.list.focus == RMGUI_MODEL_NO_ID) return 0;
    if (model_find(&mp.models[LIST_MODE], mp.list.focus, &row) || row == RMGUI_MODEL_NO_ROW) return -1;
    return rmgui_model_scroll_into_view(&mp.list, node_rect(mp.canvas), row);
}

static int control_action(int cell)
{
    rmgui_model_view_t *view = active_view();
    size_t count;
    if (cell <= TABLE_MODE) { mp.mode = cell; mp.hit_rect.h = 0; return 0; }
    switch (cell) {
    case SELECTION:
        return rmgui_model_view_init(view, view->model,
            (rmgui_model_selection_t)((view->selection + 1) % 4), view->selected, view->selected_capacity);
    case END:
        if (!view->model->count) return 0;
        if (SHOW(rmgui_model_scroll_into_view)(view, viewport(), view->model->count - 1)) return -1;
        return SHOW(rmgui_model_select)(view, view->model->count - 1, 0);
    case INSERT:
        --mp.base;
        if (SHOW(rmgui_model_rows_inserted)(&mp.models[LIST_MODE], 0, 1)) { ++mp.base; return -1; }
        ++mp.mutations; return sync_list();
    case REMOVE:
        if (!mp.models[LIST_MODE].count) return -1;
        ++mp.base;
        if (SHOW(rmgui_model_rows_removed)(&mp.models[LIST_MODE], 0, 1)) { --mp.base; return -1; }
        ++mp.mutations; return sync_list();
    case LAZY: mp.refuse = !mp.refuse; return 0;
    case EXPAND:
        if (SHOW(rmgui_tree_expand)(&mp.tree, 0, 1)) return -1;
        return SHOW(rmgui_tree_expand_all)(&mp.tree, 1, 200000, &count);
    case COLLAPSE: return SHOW(rmgui_tree_expand_all)(&mp.tree, 0, 200000, &count);
    case FROZEN: mp.table.frozen_first = !mp.table.frozen_first; return 0;
    case ACTION: mp.action = (mp.action + 1) % NAMES_COUNT(action_names); return 0;
    case PERFORM: return perform_model_action();
    case MARK:
        mp.field = (mp.field + 1) % NAMES_COUNT(field_names);
        return SHOW(rmgui_model_rows_changed)(view->model, view->first, 1, (unsigned)field_names[mp.field].value);
    default: return -1;
    }
}
static int models_event(size_t index, int cell, const rmgui_input_t *input)
{
    if (cell >= 0 && cell < CONTROL_COUNT) {
        rmgui_input_result_t result = rmgui_button_input(&mp.buttons[cell], node_rect(index), input);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            mp.rc = control_action(cell);
            if (cell != PERFORM) (void)snprintf(mp.log, sizeof mp.log, "%s: rc=%d%s", labels[cell], mp.rc,
                mp.rc < 0 ? " (caller storage or lazy callback refused)" : "");
            if (refresh_semantics()) return 0;
            damage_full();
        }
        note_result(hotspots[cell], result); return result.consumed;
    }
    if (cell != CANVAS) return 0;
    int rc = mp.mode == TREE_MODE ? SHOW(rmgui_tree_input)(&mp.tree, node_rect(index), input, NULL, &mp.result) :
        mp.mode == LIST_MODE ? SHOW(rmgui_model_input)(&mp.list, node_rect(index), input, NULL, &mp.result) :
        SHOW(rmgui_table_input)(&mp.table, node_rect(index), input, NULL, &mp.result);
    mp.rc = rc;
    if (rc == 0 && (input->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        input->kind == RMGUI_INPUT_KIND_POINTER_PRESS)) {
        size_t hit;
        rmgui_rect_t row_rect;
        if (SHOW(rmgui_model_hit)(active_view(), viewport(), input->u.pointer.x, input->u.pointer.y, &hit) == 0 &&
            SHOW(rmgui_model_row_rect)(active_view(), viewport(), hit, &row_rect) == 0)
            mp.hit_rect = row_rect;
        if (mp.mode == TABLE_MODE && mp.result.input.cursor == RMGUI_CURSOR_RESIZE_EW &&
            input->kind == RMGUI_INPUT_KIND_POINTER_MOVE) exhibit("rmgui_table_resize");
    }
    if (rc == 0) {
        if (mp.result.event == RMGUI_MODEL_EVENT_SORT) {
            mp.descending = mp.table.sort_descending;
            if (SHOW(rmgui_model_rows_moved)(&mp.models[TABLE_MODE], 0, 100000, 0) ||
                rmgui_model_sync(&mp.table.view)) return 0;
        } else if (mp.result.event == RMGUI_MODEL_EVENT_REORDER) {
            size_t source = 0;
            while (source < 10 && mp.order[source] != mp.result.column) ++source;
            if (source < 10 && mp.result.destination < 10) {
                size_t swap = mp.order[mp.result.destination];
                mp.order[mp.result.destination] = mp.order[source]; mp.order[source] = swap;
            }
        }
        if (mp.result.event != RMGUI_MODEL_EVENT_NONE ||
            mp.result.input.kind != RMGUI_INPUT_RESULT_NONE)
            (void)snprintf(mp.log, sizeof mp.log, "%s: id=%" PRIu64 " row=%zu column=%zu insertion=%zu",
                named(event_names, NAMES_COUNT(event_names), mp.result.event), mp.result.id,
                mp.result.row, mp.result.column, mp.result.destination);
        note_result("models-view", mp.result.input);
        if (mp.result.input.repaint) damage_full();
        return mp.result.input.consumed;
    }
    (void)snprintf(mp.log, sizeof mp.log, "Refused: lazy loader or caller selection capacity (256 IDs).");
    damage_full();
    return 1;
}
static void icon_paint(void *user, rmgui_target_t *target, uint64_t icon,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    (void)user;
    rect.w = rect.w > dpx(12) ? dpx(12) : rect.w;
    rect.h = rect.h > dpx(12) ? dpx(12) : rect.h;
    rmgui_draw_fill_rect_to(target, rmgui_rect_intersect(rect, clip),
        icon == 1 ? (rmgui_color_t){240, 185, 65, 255} : (rmgui_color_t){90, 170, 230, 255});
}

static rmgui_rect_t model_text_box(const rmgui_model_row_t *item, rmgui_rect_t rect)
{
    if (item->icon) {
        int width = dpx(18);
        rect.x += width;
        rect.w -= width;
    }
    return rect;
}

static void row_paint(void *user, rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_model_row_t *item, size_t row, size_t column, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_model_style_t *style)
{
    exhibit("rmgui_list_view_cell_to");
    (void)user; (void)row; (void)column;
    if (item->icon) icon_paint(NULL, target, item->icon, rect, clip);
    rect = model_text_box(item, rect);
    rmgui_paint_text_to(target, font, rect, clip, rect.x, rect.y,
        item->text, item->length, style->font_px, style->text);
}
static int row_prepare(void *user, const rmgui_ui_t *ui,
    const rmgui_model_row_t *item, size_t row, size_t column, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_model_style_t *style)
{
    (void)user; (void)row; (void)column;
    rmgui_rect_t visible = rmgui_rect_intersect(model_text_box(item, rect), clip);
    if (!ui->font || !item->text || !item->length || visible.w <= 0 || visible.h <= 0)
        return 0;
    return rmgui_font_prepare_to(ui->font, ui->target, item->text, item->length, style->font_px);
}

static const rmgui_model_painter_t model_painter = {.row = row_paint};
static const rmgui_model_appearance_t tree_appearance = {
    .style = &mp.styles[0], .painter = &model_painter, .prepare = row_prepare
};
static const rmgui_model_appearance_t list_appearance = {
    .style = &mp.styles[1], .painter = &model_painter, .prepare = row_prepare
};
static const rmgui_table_appearance_t table_appearance = {
    .body = {.style = &mp.styles[1], .painter = &model_painter, .prepare = row_prepare},
    .header = &mp.styles[2]
};

static void status_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
    int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        node->rect.x, node->rect.y + dpx(23 * row), text, strlen(text), body_px(), g.style.colors.text);
}
static void models_paint(rmgui_target_t *target, int prepare, size_t index,
    const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (cell >= 0 && cell < CONTROL_COUNT) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, mp.buttons[cell].states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, labels[cell]);
    } else if (cell == STATUS) {
        char text[200];
        rmgui_model_view_t *view = active_view();
        size_t first, end;
        if (SHOW(rmgui_model_visible)(view, viewport(), &first, &end)) return;
        (void)snprintf(text, sizeof text, "%s: %zu rows; visible [%zu, %zu); frame visits %zu rows / %zu prefix queries",
            labels[mp.mode], view->model->count, first, end, view->rows_visited, view->prefix_queries);
        status_line(target, prepare, node, 0, text);
        shown_line_t line = {0};
        shown_line_name(&line, selection_names, NAMES_COUNT(selection_names), view->selection, sizeof "RMGUI_MODEL_SELECT_" - 1);
        shown_line_printf(&line, " | selected %zu (focus %s) | lazy %s | frozen %s | field ", view->selected_count,
            SHOW(rmgui_model_is_selected)(view, view->focus) ? "selected" : "unselected",
            mp.refuse ? "on" : "off", mp.table.frozen_first ? "on" : "off");
        shown_line_name(&line, field_names, NAMES_COUNT(field_names), field_names[mp.field].value, sizeof "RMGUI_MODEL_" - 1);
        shown_line_paint(target, prepare, &line, node->rect, node->clip,
            node->rect.x, node->rect.y + dpx(23), g.style.colors.text);
        (void)snprintf(text, sizeof text, "Next accessibility intent: %s; selection capacity 256; drag rows for host DnD; wheel x scrolls table.",
            named(action_names, NAMES_COUNT(action_names), action_names[mp.action].value) + sizeof "RMGUI_A11Y_ACTION_" - 1);
        status_line(target, prepare, node, 2, text);
        status_line(target, prepare, node, 3, mp.log);
        if (view->focus == RMGUI_MODEL_NO_ID) exhibit("RMGUI_MODEL_NO_ID");
        if (mp.result.row == RMGUI_MODEL_NO_ROW) exhibit("RMGUI_MODEL_NO_ROW");
    } else if (cell == CANVAS) {
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip)
        };
        rmgui_rect_t rect = show_local_rect(target, node->rect);
        if (prepare || target->kind == RMGUI_TARGET_CPU) {
            int rc = mp.mode == TREE_MODE ? SHOW(rmgui_tree_prepare)(&ui, &mp.tree, &tree_appearance, rect) :
                mp.mode == LIST_MODE ? SHOW(rmgui_list_view_prepare)(&ui, &mp.list, &list_appearance, rect) :
                SHOW(rmgui_table_prepare)(&ui, &mp.table, &table_appearance, rect);
            if (rc) { note_diagnostic("Models glyph preparation refused"); return; }
        }
        if (prepare) return;
        int rc;
        if (mp.mode == TREE_MODE) {
            exhibit("rmgui_tree_paint_to");
            rc = SHOW(rmgui_tree_draw)(&ui, &mp.tree, &tree_appearance, rect);
        } else if (mp.mode == LIST_MODE) {
            exhibit("rmgui_list_view_paint_to");
            rc = SHOW(rmgui_list_view_draw)(&ui, &mp.list, &list_appearance, rect);
        } else {
            exhibit("rmgui_table_paint_to");
            rc = SHOW(rmgui_table_draw)(&ui, &mp.table, &table_appearance, rect);
        }
        if (rc) note_diagnostic("Models painter refused");
        if (mp.result.insertion.h > 0) showcase_rmgui_draw_fill_rect(target, prepare, mp.result.insertion, mp.styles[0].focus);
        if (mp.hit_rect.h > 0 && mp.result.input.captured)
            showcase_rmgui_draw_rect(target, prepare,
                rmgui_rect_intersect(mp.hit_rect, node->clip), mp.styles[0].focus);
    }
}
static int models_hotspots(void)
{
    rmgui_model_view_t *view = active_view();
    size_t first, end;
    if (rmgui_model_visible(view, viewport(), &first, &end)) return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i)
        if (push_hotspot(hotspots[i], labels[i], g.page, node_rect(mp.controls[i]))) return -1;
    (void)snprintf(mp.state, sizeof mp.state,
        "mode=%d rows=%zu first=%zu end=%zu selected=%zu focus=%" PRIu64 " mutations=%u lazy=%d frozen=%u rc=%d a11y=%u width=%d order=%zu,%zu log=%s",
        mp.mode, view->model->count, view->first, view->end, view->selected_count,
        view->focus, mp.mutations, mp.refuse, mp.table.frozen_first, mp.rc, mp.announcements,
        mp.widths[0], mp.order[0], mp.order[1], mp.log);
    if (push_hotspot("models-state", mp.state, g.page, node_rect(mp.status)) ||
        push_hotspot("models-view", "Virtual model viewport", g.page, node_rect(mp.canvas))) return -1;
    if (mp.mode == TABLE_MODE) {
        rmgui_rect_t header = node_rect(mp.canvas); header.h = mp.table.header_height;
        if (push_hotspot("models-header", "Sort, resize edges, drag to reorder", g.page, header)) return -1;
        header.w = mp.widths[mp.order[0]];
        if (push_hotspot("models-header0", "First column header", g.page, header)) return -1;
        rmgui_rect_t edge = {header.x + header.w - dpx(3), header.y, dpx(3), header.h};
        if (push_hotspot("models-resize", "First column resize edge", g.page, edge)) return -1;
        header.x += header.w; header.w = mp.widths[mp.order[1]];
        if (push_hotspot("models-header1", "Second column header", g.page, header)) return -1;
    }
    return 0;
}
static void models_leave(void)
{
    memset(mp.buttons, 0, sizeof mp.buttons);
}
const page_hooks_t MODELS_PAGE = {
    build_models, models_paint, models_event, models_hotspots, models_leave, NULL, NULL, NULL
};
