#ifndef RMGUI_MODEL_INTERNAL_H
#define RMGUI_MODEL_INTERNAL_H

#include "list_row.h"

static inline int rmgui__model_claim_active(const rmgui_model_view_t *v,
    const rmgui_model_painter_t *painter, const rmgui_input_t *in)
{
    return !v->disabled && painter && painter->claim &&
        (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
         in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
         in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE);
}

static inline int rmgui__model_claim(rmgui_model_view_t *v,
    const rmgui_model_painter_t *painter, const rmgui_input_t *in,
    const rmgui_model_row_t *item, size_t row, size_t column, rmgui_rect_t cell,
    rmgui_model_result_t *out)
{
    rmgui_model_result_t res = {0};
    if ((item->states & RMGUI_STYLE_STATE_DISABLED) ||
        !painter->claim(painter->user, item, row, column, cell,
            in->u.pointer.x, in->u.pointer.y)) return 0;
    res.id = RMGUI_MODEL_NO_ID; res.row = RMGUI_MODEL_NO_ROW;
    res.input.consumed = 1;
    res.input.repaint = v->hover != RMGUI_MODEL_NO_ID || v->dragging;
    v->hover = RMGUI_MODEL_NO_ID;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        res.event = RMGUI_MODEL_EVENT_CLAIM;
        res.id = item->id; res.row = row; res.column = column;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_MOVE) {
        if (v->pressed != RMGUI_MODEL_NO_ID) res.input.repaint = 1;
        v->pressed = RMGUI_MODEL_NO_ID; v->dragging = 0;
    }
    res.input.captured = v->pressed != RMGUI_MODEL_NO_ID;
    *out = res;
    return 1;
}

typedef struct {
    rmgui_target_t *target;
    rmgui_font_t *font;
    const rmgui_model_painter_t *painter;
    const rmgui_ui_t *prepare;
    rmgui_model_prepare_fn prepare_content;
} rmgui__model_paint_t;

enum { RMGUI__MODEL_CONTENT = 1, RMGUI__MODEL_FOCUS = 2 };

int rmgui__model_cell(const rmgui__model_paint_t *,
    const rmgui_model_view_t *, const rmgui_model_style_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t, rmgui_rect_t, unsigned parts);

int rmgui__model_visible_span(rmgui_model_view_t *, rmgui_rect_t viewport,
    int offset, int height, size_t *first, size_t *end);

static inline int rmgui__model_paint_visible(const rmgui__model_paint_t *pass,
    rmgui_model_view_t *view, rmgui_rect_t rect, rmgui_rect_t clip,
    size_t *first, size_t *end)
{
    if (!pass->prepare) return rmgui_model_visible(view, rect, first, end);
    rmgui_rect_t visible = rmgui_rect_intersect(rect, clip);
    if (visible.w <= 0 || visible.h <= 0)
        return rmgui__model_visible_span(view, rect, 0, 0, first, end);
    return rmgui__model_visible_span(view, rect, visible.y - rect.y, visible.h, first, end);
}

static inline int rmgui__model_paint_status(const rmgui_target_t *target)
{
    return target->kind == RMGUI_TARGET_RECORD &&
        target->destination.record->status != RMGUI_TARGET_OK ? -1 : 0;
}

static inline int rmgui__model_appearance_valid(const rmgui_ui_t *ui,
    const rmgui_model_appearance_t *appearance)
{
    return ui && ui->target && appearance && appearance->style;
}

static inline int rmgui__model_has_preparation(const rmgui_ui_t *ui,
    const rmgui_model_appearance_t *appearance)
{
    const rmgui_model_painter_t *painter = appearance->painter;
    return ui->target->kind == RMGUI_TARGET_RECORD &&
        (ui->font || (appearance->prepare && painter && (painter->row || painter->icon)));
}

static inline int rmgui__model_overlaps(rmgui_rect_t box, rmgui_rect_t clip)
{
    rmgui_rect_t visible = rmgui_rect_intersect(box, clip);
    return visible.w > 0 && visible.h > 0;
}

#endif
