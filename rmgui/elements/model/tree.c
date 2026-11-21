#include "tree.h"
#include "model_internal.h"
#include <limits.h>

int rmgui_tree_init(rmgui_tree_t *out, rmgui_model_t *model, int indent,
    rmgui_model_selection_t mode, uint64_t *ids, size_t capacity)
{
    rmgui_tree_t tree;
    if (!out || !model || !model->expand || indent <= 0 ||
        rmgui_model_view_init(&tree.view, model, mode, ids, capacity)) return -1;
    tree.indent = indent; *out = tree;
    return 0;
}
int rmgui_tree_expand(rmgui_tree_t *tree, uint64_t id, int expanded)
{
    size_t row;
    rmgui_model_row_t item;
    rmgui_model_t *m;
    if (!tree || !(m = tree->view.model) || !m->find || !m->get || !m->expand ||
        id == RMGUI_MODEL_NO_ID || (expanded != 0 && expanded != 1) ||
        m->find(m->user, id, &row) || row >= m->count ||
        m->get(m->user, row, 0, &item) || !item.has_children ||
        (item.states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    if (item.expanded == expanded) return 0;
    return m->expand(m->user, id, expanded) == 0 ? 0 : -1;
}
static int tree_stopped(size_t committed, size_t *out)
{
    if (!committed) return -1;
    *out = committed;
    return 1;
}
int rmgui_tree_expand_all(rmgui_tree_t *tree, int expanded, size_t budget, size_t *out)
{
    size_t calls = 0, visited = 0, i;
    rmgui_model_t *m;
    if (!tree || !(m = tree->view.model) || !m->get || !m->expand || !out ||
        !budget || (expanded != 0 && expanded != 1)) return -1;
    i = expanded ? 0 : m->count;
    while ((expanded ? i < m->count : i > 0) && visited < budget) {
        rmgui_model_row_t item;
        size_t row = expanded ? i++ : --i;
        ++visited;
        if (m->get(m->user, row, 0, &item)) return tree_stopped(calls, out);
        if (item.has_children && item.expanded != expanded) {
            if (rmgui_tree_expand(tree, item.id, expanded)) return tree_stopped(calls, out);
            ++calls;
            if (!expanded && i > m->count) i = m->count;
        }
    }
    *out = calls;
    return (expanded ? i < m->count : i > 0) ? 1 : 0;
}
static int tree_offset(const rmgui_tree_t *tree, size_t depth, int *out)
{
    if (tree->indent <= 0 || depth >= (unsigned)INT_MAX / (unsigned)tree->indent) return -1;
    *out = (int)(depth + 1) * tree->indent;
    return 0;
}
int rmgui_tree_input(rmgui_tree_t *tree, rmgui_rect_t rect,
    const rmgui_input_t *in, const rmgui_model_painter_t *painter, rmgui_model_result_t *out)
{
    rmgui_model_t *m;
    rmgui_model_row_t item;
    size_t row = RMGUI_MODEL_NO_ROW;
    int toggle = 0, expanded = 0, offset;
    int claim;
    rmgui_model_result_t result = {0};
    if (!tree || !in || !out || !(m = tree->view.model) || !m->get || !m->find) return -1;
    claim = rmgui__model_claim_active(&tree->view, painter, in);
    if (!tree->view.disabled && in->kind == RMGUI_INPUT_KIND_KEY &&
        (in->u.key.key == RMGUI_INPUT_KEY_LEFT || in->u.key.key == RMGUI_INPUT_KEY_RIGHT)) {
        if (tree->view.focus == RMGUI_MODEL_NO_ID ||
            m->find(m->user, tree->view.focus, &row) || row >= m->count ||
            m->get(m->user, row, 0, &item)) return -1;
        expanded = in->u.key.key == RMGUI_INPUT_KEY_RIGHT;
        if (item.has_children && item.expanded != expanded) toggle = 1;
        else if (!expanded && item.depth) {
            while (row) {
                rmgui_model_row_t parent;
                if (m->get(m->user, --row, 0, &parent)) return -1;
                if (parent.depth < item.depth) {
                    if (rmgui_model_scroll_into_view(&tree->view, rect, row) ||
                        rmgui_model_select(&tree->view, row, 0)) return -1;
                    result.id = parent.id; result.row = row;
                    result.event = RMGUI_MODEL_EVENT_SELECT; break;
                }
            }
        }
        result.input.consumed = result.input.repaint = 1;
    } else if (!tree->view.disabled && (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS || claim) &&
        rmgui_model_hit(&tree->view, rect, in->u.pointer.x, in->u.pointer.y, &row) == 0) {
        if (m->get(m->user, row, 0, &item) || tree_offset(tree, item.depth, &offset)) return -1;
        if (claim && !(item.states & RMGUI_STYLE_STATE_DISABLED) &&
            (int64_t)in->u.pointer.x - rect.x >= offset) {
            rmgui_rect_t cell;
            if (rmgui_model_row_rect(&tree->view, rect, row, &cell)) return -1;
            cell.x += offset; cell.w -= offset;
            if (rmgui__model_claim(&tree->view, painter, in, &item, row, 0, cell, out)) return 0;
        }
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            toggle = item.has_children && (in->u.pointer.clicks >= 2 ||
                (int64_t)in->u.pointer.x - rect.x < offset);
            expanded = !item.expanded;
        }
    }
    if (toggle) {
        if (rmgui_tree_expand(tree, item.id, expanded)) return -1;
        result.id = item.id; result.row = row;
        result.input.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.input.consumed = result.input.repaint = 1;
        *out = result;
        return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY &&
        (in->u.key.key == RMGUI_INPUT_KEY_LEFT || in->u.key.key == RMGUI_INPUT_KEY_RIGHT)) {
        *out = result; return 0;
    }
    return rmgui_model_input(&tree->view, rect, in, NULL, out);
}
static int tree_render(const rmgui__model_paint_t *pass, rmgui_tree_t *tree,
    const rmgui_model_style_t *style, rmgui_rect_t rect, rmgui_rect_t clip)
{
    size_t first, end;
    if (!pass->target || !tree || !style ||
        rmgui__model_paint_visible(pass, &tree->view, rect, clip, &first, &end)) return -1;
    clip = rmgui_rect_intersect(rect, clip);
    for (size_t i = first; i < end; ++i) {
        rmgui_model_row_t item;
        rmgui_rect_t row, content, mark;
        int offset;
        if (tree->view.model->get(tree->view.model->user, i, 0, &item) ||
            rmgui_model_row_rect(&tree->view, rect, i, &row) ||
            tree_offset(tree, item.depth, &offset)) return -1;
        if (!pass->prepare && rmgui__model_cell(pass, &tree->view, style,
            &item, i, 0, row, clip, RMGUI__MODEL_FOCUS)) return -1;
        if (offset >= row.w) continue;
        content = row; content.x += offset; content.w -= offset;
        if (rmgui__model_cell(pass, &tree->view, style, &item, i, 0, content,
            clip, RMGUI__MODEL_CONTENT)) return -1;
        if (pass->prepare || !item.has_children) continue;
        mark = (rmgui_rect_t){content.x - tree->indent + tree->indent / 4,
            row.y + row.h / 2, tree->indent / 2, 1};
        rmgui_draw_fill_rect_to(pass->target, rmgui_rect_intersect(mark, clip), style->text);
        if (!item.expanded) {
            mark = (rmgui_rect_t){content.x - tree->indent / 2,
                row.y + row.h / 2 - tree->indent / 4, 1, tree->indent / 2};
            rmgui_draw_fill_rect_to(pass->target, rmgui_rect_intersect(mark, clip), style->text);
        }
    }
    return 0;
}

int rmgui_tree_paint_to(rmgui_target_t *target, rmgui_font_t *font, rmgui_tree_t *tree,
    const rmgui_model_style_t *style, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_model_painter_t *painter)
{
    const rmgui__model_paint_t pass = {.target = target, .font = font, .painter = painter};
    return tree_render(&pass, tree, style, rect, clip) || rmgui__model_paint_status(target) ? -1 : 0;
}

int rmgui_tree_prepare(const rmgui_ui_t *ui, rmgui_tree_t *tree,
    const rmgui_model_appearance_t *appearance, rmgui_rect_t rect)
{
    if (!tree || !rmgui__model_appearance_valid(ui, appearance)) return -1;
    if (!rmgui__model_has_preparation(ui, appearance)) return 0;
    const rmgui__model_paint_t pass = {.target = ui->target, .painter = appearance->painter,
        .prepare = ui, .prepare_content = appearance->prepare};
    return tree_render(&pass, tree, appearance->style, rect, ui->clip);
}

int rmgui_tree_draw(const rmgui_ui_t *ui, rmgui_tree_t *tree,
    const rmgui_model_appearance_t *appearance, rmgui_rect_t rect)
{
    if (!tree || !rmgui__model_appearance_valid(ui, appearance)) return -1;
    const rmgui__model_paint_t pass = {.target = ui->target, .font = ui->font,
        .painter = appearance->painter};
    return tree_render(&pass, tree, appearance->style, rect, ui->clip);
}
