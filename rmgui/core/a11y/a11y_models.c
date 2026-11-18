#include "a11y.h"
#include "a11y_models_internal.h"

static int model_record(const rmgui_model_view_t *view, size_t row,
    rmgui_a11y_role_t container, rmgui_a11y_role_t child,
    const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t record = {0};
    rmgui_model_row_t item;
    if (!view || !view->model || !view->model->get || !out ||
        view->model->count > UINT32_MAX) return -1;
    record.name = name;
    record.role = row == RMGUI_MODEL_NO_ROW ? container : child;
    if (view->disabled) record.states |= RMGUI_A11Y_STATE_DISABLED;
    if (row != RMGUI_MODEL_NO_ROW) {
        if (row >= view->model->count || view->model->get(view->model->user, row, 0, &item) ||
            item.depth >= UINT32_MAX) return -1;
        record.states |= RMGUI_A11Y_STATE_FOCUSABLE;
        if (item.states & RMGUI_STYLE_STATE_DISABLED) record.states |= RMGUI_A11Y_STATE_DISABLED;
        if (view->focused && view->focus == item.id) record.states |= RMGUI_A11Y_STATE_FOCUSED;
        if (rmgui_model_is_selected(view, item.id)) record.states |= RMGUI_A11Y_STATE_SELECTED;
        record.pos_in_set = (uint32_t)row + 1;
        record.set_size = (uint32_t)view->model->count;
        if (child == RMGUI_A11Y_ROLE_TREEITEM) {
            if (!item.pos_in_set || item.pos_in_set > item.set_size ||
                item.set_size > UINT32_MAX) return -1;
            record.pos_in_set = (uint32_t)item.pos_in_set;
            record.set_size = (uint32_t)item.set_size;
            record.level = (uint32_t)item.depth + 1;
            if (item.has_children) record.states |= item.expanded ?
                RMGUI_A11Y_STATE_EXPANDED : RMGUI_A11Y_STATE_COLLAPSED;
        }
    }
    *out = record;
    return 0;
}
int rmgui_a11y_from_list_view(const rmgui_model_view_t *view, size_t item,
    const char *name, rmgui_a11y_record_t *out)
{
    return model_record(view, item, RMGUI_A11Y_ROLE_LIST, RMGUI_A11Y_ROLE_LISTITEM, name, out);
}
int rmgui_a11y_from_tree(const rmgui_tree_t *tree, size_t item,
    const char *name, rmgui_a11y_record_t *out)
{
    return tree ? model_record(&tree->view, item, RMGUI_A11Y_ROLE_TREE,
        RMGUI_A11Y_ROLE_TREEITEM, name, out) : -1;
}
int rmgui_a11y_from_table(const rmgui_table_t *table, size_t item, size_t column,
    const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t record;
    if (!table || !out || (column != RMGUI_MODEL_NO_ROW && column >= table->columns.count) ||
        model_record(&table->view, item, RMGUI_A11Y_ROLE_TABLE, RMGUI_A11Y_ROLE_ROW, name, &record)) return -1;
    if (column != RMGUI_MODEL_NO_ROW) {
        record.role = item == RMGUI_MODEL_NO_ROW ? RMGUI_A11Y_ROLE_COLUMNHEADER : RMGUI_A11Y_ROLE_CELL;
        if (table->columns.count > UINT32_MAX) return -1;
        record.pos_in_set = (uint32_t)column + 1;
        record.set_size = (uint32_t)table->columns.count;
    }
    *out = record;
    return 0;
}
int rmgui__a11y_model_action(const rmgui_a11y_binding_t *b,
    const rmgui_a11y_action_t *action, rmgui_input_result_t *out)
{
    rmgui_model_view_t *view;
    rmgui_model_row_t item;
    rmgui_input_result_t result = {0};
    if (!b || !action || !out || !b->element) return -1;
    if (b->kind == RMGUI_A11Y_ELEMENT_TREE) view = &((rmgui_tree_t *)b->element)->view;
    else if (b->kind == RMGUI_A11Y_ELEMENT_TABLE) view = &((rmgui_table_t *)b->element)->view;
    else view = b->element;
    if (!view->model || !view->model->get || b->item >= view->model->count ||
        view->model->get(view->model->user, b->item, 0, &item)) return -1;
    switch (action->kind) {
    case RMGUI_A11Y_ACTION_PRESS:
    case RMGUI_A11Y_ACTION_SELECT:
        if (rmgui_model_select(view, b->item, 0)) return -1;
        result.kind = RMGUI_INPUT_RESULT_CHANGE; break;
    case RMGUI_A11Y_ACTION_ACTIVATE:
        result.kind = RMGUI_INPUT_RESULT_ACTIVATE; break;
    case RMGUI_A11Y_ACTION_FOCUS:
        view->focus = item.id; view->focused = 1; break;
    case RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW:
        if (rmgui_model_scroll_into_view(view, b->rect, b->item)) return -1;
        break;
    case RMGUI_A11Y_ACTION_EXPAND:
    case RMGUI_A11Y_ACTION_COLLAPSE:
        if (b->kind != RMGUI_A11Y_ELEMENT_TREE) return 1;
        if (rmgui_tree_expand(b->element, item.id, action->kind == RMGUI_A11Y_ACTION_EXPAND)) return -1;
        result.kind = RMGUI_INPUT_RESULT_CHANGE; break;
    default: return 1;
    }
    result.consumed = result.repaint = 1;
    *out = result;
    return 0;
}
