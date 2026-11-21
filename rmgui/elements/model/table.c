#include "table.h"
#include "model_internal.h"
#include <limits.h>
#include <string.h>

static size_t column_at(const rmgui_table_t *t, size_t slot)
{
    return t->columns.order ? t->columns.order[slot] : slot;
}
int rmgui_table_init(rmgui_table_t *out, rmgui_model_t *model,
    const rmgui_table_columns_t *columns, int header_height,
    rmgui_model_selection_t mode, uint64_t *ids, size_t capacity)
{
    rmgui_table_t t = {0};
    int64_t total = 0;
    if (!out || !columns || !columns->count || !columns->widths || !columns->minimum ||
        !columns->maximum || !columns->names || header_height <= 0 ||
        rmgui_model_view_init(&t.view, model, mode, ids, capacity)) return -1;
    t.columns = *columns;
    for (size_t i = 0; i < columns->count; ++i) {
        int w = columns->widths[i];
        if (columns->minimum[i] < 1 || w < columns->minimum[i] || w > columns->maximum[i] ||
            total > INT64_MAX - w) return -1;
        total += w;
        if (columns->order) {
            if (columns->order[i] >= columns->count) return -1;
            for (size_t j = 0; j < i; ++j)
                if (columns->order[i] == columns->order[j]) return -1;
        }
    }
    t.header_height = header_height;
    t.resizing = t.pressed_column = t.sort_column = RMGUI_MODEL_NO_ROW;
    *out = t;
    return 0;
}
int rmgui_table_resize(rmgui_table_t *t, size_t column, int64_t width)
{
    if (!t || column >= t->columns.count || !t->columns.widths ||
        !t->columns.minimum || !t->columns.maximum) return -1;
    if (width < t->columns.minimum[column]) width = t->columns.minimum[column];
    if (width > t->columns.maximum[column]) width = t->columns.maximum[column];
    t->columns.widths[column] = (int)width;
    return 0;
}
static int body_rect(const rmgui_table_t *t, rmgui_rect_t rect, rmgui_rect_t *out)
{
    if (!t || rect.w <= 0 || rect.h <= t->header_height ||
        (int64_t)rect.y + t->header_height > INT_MAX) return -1;
    *out = (rmgui_rect_t){rect.x, rect.y + t->header_height, rect.w, rect.h - t->header_height};
    return 0;
}
static int column_rect(const rmgui_table_t *t, rmgui_rect_t rect, size_t slot,
    int64_t start, rmgui_rect_t *out)
{
    int64_t x = (int64_t)rect.x + start;
    size_t c = column_at(t, slot);
    if (!(t->frozen_first && slot == 0)) x -= t->view.scroll_x;
    if (x < INT_MIN || x > INT_MAX) return -1;
    *out = (rmgui_rect_t){(int)x, rect.y, t->columns.widths[c], rect.h};
    return 0;
}
static int column_hit(const rmgui_table_t *t, rmgui_rect_t rect, int x,
    size_t *slot, rmgui_rect_t *out)
{
    int64_t start = 0;
    if (x < rect.x || (int64_t)x >= (int64_t)rect.x + rect.w) return -1;
    /* The frozen first slot takes precedence over every scrolling slot in its gutter. */
    for (size_t s = 0; s < t->columns.count; ++s) {
        rmgui_rect_t c;
        if (column_rect(t, rect, s, start, &c)) return -1;
        if (x >= c.x && (int64_t)x < (int64_t)c.x + c.w) {
            *slot = s; *out = c; return 0;
        }
        start += c.w;
    }
    return -1;
}
static int header_hit(const rmgui_table_t *t, rmgui_rect_t rect, int x, int y,
    size_t *slot, int *edge)
{
    rmgui_rect_t cell;
    if (y < rect.y || (int64_t)y >= (int64_t)rect.y + t->header_height ||
        column_hit(t, rect, x, slot, &cell)) return -1;
    *edge = (int64_t)cell.x + cell.w - x <= 4;
    return 0;
}
int rmgui_table_input(rmgui_table_t *t, rmgui_rect_t rect,
    const rmgui_input_t *in, const rmgui_model_painter_t *painter, rmgui_model_result_t *out)
{
    rmgui_model_result_t res = {0};
    rmgui_rect_t body;
    size_t slot = 0;
    int edge = 0;
    if (!t || !in || !out || body_rect(t, rect, &body)) return -1;
    if (!t->view.disabled && in->kind == RMGUI_INPUT_KIND_WHEEL && in->u.wheel.notches_x) {
        int64_t total = 0, delta = (int64_t)in->u.wheel.notches_x * 48;
        for (size_t i = 0; i < t->columns.count; ++i) total += t->columns.widths[i];
        total = total > rect.w ? total - rect.w : 0;
        if (delta < 0) t->view.scroll_x = t->view.scroll_x < -delta ? 0 : t->view.scroll_x + delta;
        else t->view.scroll_x = total - t->view.scroll_x < delta ? total : t->view.scroll_x + delta;
        if (t->view.scroll_x > total) t->view.scroll_x = total;
        res.input.consumed = res.input.repaint = 1; *out = res; return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        t->resizing = t->pressed_column = RMGUI_MODEL_NO_ROW;
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS || in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int hit = header_hit(t, rect, in->u.pointer.x, in->u.pointer.y, &slot, &edge) == 0;
        if (t->view.disabled && hit && in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            res.input.kind = RMGUI_INPUT_RESULT_REFUSED; res.input.consumed = 1;
            *out = res; return 0;
        }
        if (t->resizing != RMGUI_MODEL_NO_ROW && !t->view.disabled) {
            if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE &&
                rmgui_table_resize(t, t->resizing,
                    (int64_t)t->drag_width + in->u.pointer.x - t->drag_x)) return -1;
            if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) t->resizing = RMGUI_MODEL_NO_ROW;
            res.input.cursor = RMGUI_CURSOR_RESIZE_EW;
            res.input.consumed = res.input.repaint = 1;
            res.input.captured = t->resizing != RMGUI_MODEL_NO_ROW;
            *out = res; return 0;
        }
        if (!t->view.disabled && hit && in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            t->pressed_column = slot; t->drag_x = in->u.pointer.x;
            if (edge) {
                t->resizing = column_at(t, slot); t->drag_width = t->columns.widths[t->resizing];
                t->pressed_column = RMGUI_MODEL_NO_ROW;
            }
            res.input.captured = res.input.consumed = 1;
            res.input.cursor = edge ? RMGUI_CURSOR_RESIZE_EW : RMGUI_CURSOR_POINTER;
            *out = res; return 0;
        }
        if (t->pressed_column != RMGUI_MODEL_NO_ROW && in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            if (hit) {
                res.column = column_at(t, t->pressed_column); res.destination = slot;
                if (slot != t->pressed_column && t->allow_reorder) res.event = RMGUI_MODEL_EVENT_REORDER;
                else if (slot == t->pressed_column) {
                    res.event = RMGUI_MODEL_EVENT_SORT;
                    t->sort_descending = (unsigned char)(t->sort_column == res.column && !t->sort_descending);
                    t->sort_column = res.column;
                }
            }
            t->pressed_column = RMGUI_MODEL_NO_ROW;
            res.input.consumed = res.input.repaint = 1; *out = res; return 0;
        }
        if (hit) {
            res.input.cursor = edge ? RMGUI_CURSOR_RESIZE_EW : RMGUI_CURSOR_POINTER;
            res.input.consumed = 1; *out = res; return 0;
        }
        if (t->pressed_column == RMGUI_MODEL_NO_ROW && rmgui__model_claim_active(&t->view, painter, in)) {
            rmgui_rect_t cell;
            size_t row;
            if (!rmgui_model_hit(&t->view, body, in->u.pointer.x, in->u.pointer.y, &row) &&
                !column_hit(t, body, in->u.pointer.x, &slot, &cell)) {
                rmgui_model_t *m = t->view.model;
                size_t column = column_at(t, slot);
                rmgui_model_row_t item;
                if (m->get(m->user, row, column, &item) || item.id == RMGUI_MODEL_NO_ID ||
                    (!item.text && item.length)) return -1;
                if (!(item.states & RMGUI_STYLE_STATE_DISABLED)) {
                    if (rmgui_model_row_rect(&t->view, cell, row, &cell)) return -1;
                    if (rmgui__model_claim(&t->view, painter, in, &item, row, column, cell, out))
                        return 0;
                }
            }
        }
    }
    return rmgui_model_input(&t->view, body, in, NULL, out);
}
static int table_render(const rmgui__model_paint_t *pass, rmgui_table_t *t,
    const rmgui_model_style_t *style, const rmgui_model_style_t *header,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_rect_t body;
    size_t first, end;
    int64_t start = 0;
    const rmgui__model_paint_t headings = {
        .target = pass->target, .font = pass->font, .prepare = pass->prepare
    };
    if (!pass->target || !t || !style || !header || body_rect(t, rect, &body) ||
        rmgui__model_paint_visible(pass, &t->view, body, clip, &first, &end)) return -1;
    clip = rmgui_rect_intersect(rect, clip);
    /* Frozen column is painted last; scrolling columns are clipped to the
     * area right of it so nothing paints beneath a transparent gutter. */
    for (size_t i = 0; i < t->columns.count; ++i) {
        size_t s = t->frozen_first ? (i + 1) % t->columns.count : i;
        size_t c = column_at(t, s);
        rmgui_rect_t cell, cell_clip, lane = clip;
        rmgui_model_row_t label = {0};
        if (t->frozen_first && i + 1 == t->columns.count) start = 0;
        else if (t->frozen_first && i == 0) start = t->columns.widths[column_at(t, 0)];
        if (column_rect(t, rect, s, start, &cell)) return -1;
        start += cell.w;
        cell.h = t->header_height;
        if (t->frozen_first && s != 0 && t->columns.count > 1) {
            int64_t edge = (int64_t)rect.x + t->columns.widths[column_at(t, 0)];
            int64_t right = (int64_t)lane.x + lane.w;
            if (edge > lane.x) {
                lane.x = edge > right ? (int)right : (int)edge;
                lane.w = (int)(right - lane.x);
            }
        }
        cell_clip = rmgui_rect_intersect(cell, lane);
        if ((int64_t)cell.x + cell.w <= lane.x ||
            (int64_t)cell.x >= (int64_t)lane.x + lane.w) continue;
        label.id = RMGUI_MODEL_NO_ID; label.text = t->columns.names[c];
        label.length = label.text ? strlen(label.text) : 0;
        if (rmgui__model_cell(&headings, NULL, header, &label, 0, c, cell,
            cell_clip, RMGUI__MODEL_CONTENT)) return -1;
        if (!pass->prepare && t->sort_column == c) {
            rmgui_rect_t mark = {cell.x + cell.w - 10, cell.y + cell.h / 2, 6, 2};
            rmgui_draw_fill_rect_to(pass->target, rmgui_rect_intersect(mark, cell_clip), header->text);
            mark.x += 2; mark.w = 2;
            mark.y += t->sort_descending ? 2 : -2;
            rmgui_draw_fill_rect_to(pass->target, rmgui_rect_intersect(mark, cell_clip), header->text);
        }
        rmgui_rect_t body_clip = rmgui_rect_intersect(body, lane);
        for (size_t i = first; i < end; ++i) {
            rmgui_model_row_t item;
            rmgui_rect_t row;
            if (t->view.model->get(t->view.model->user, i, c, &item) ||
                rmgui_model_row_rect(&t->view, body, i, &row)) return -1;
            row.x = cell.x; row.w = cell.w;
            if (rmgui__model_cell(pass, &t->view, style, &item, i, c, row,
                body_clip, RMGUI__MODEL_CONTENT | RMGUI__MODEL_FOCUS)) return -1;
        }
    }
    return 0;
}

int rmgui_table_paint_to(rmgui_target_t *target, rmgui_font_t *font, rmgui_table_t *t,
    const rmgui_model_style_t *style, const rmgui_model_style_t *header,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_model_painter_t *painter)
{
    const rmgui__model_paint_t pass = {.target = target, .font = font, .painter = painter};
    return table_render(&pass, t, style, header, rect, clip) ||
        rmgui__model_paint_status(target) ? -1 : 0;
}

int rmgui_table_prepare(const rmgui_ui_t *ui, rmgui_table_t *t,
    const rmgui_table_appearance_t *appearance, rmgui_rect_t rect)
{
    if (!t || !appearance || !appearance->header ||
        !rmgui__model_appearance_valid(ui, &appearance->body)) return -1;
    if (!rmgui__model_has_preparation(ui, &appearance->body)) return 0;
    const rmgui__model_paint_t pass = {.target = ui->target, .painter = appearance->body.painter,
        .prepare = ui, .prepare_content = appearance->body.prepare};
    return table_render(&pass, t, appearance->body.style, appearance->header, rect, ui->clip);
}

int rmgui_table_draw(const rmgui_ui_t *ui, rmgui_table_t *t,
    const rmgui_table_appearance_t *appearance, rmgui_rect_t rect)
{
    if (!t || !appearance || !appearance->header ||
        !rmgui__model_appearance_valid(ui, &appearance->body)) return -1;
    const rmgui__model_paint_t pass = {.target = ui->target, .font = ui->font,
        .painter = appearance->body.painter};
    return table_render(&pass, t, appearance->body.style, appearance->header, rect, ui->clip);
}
