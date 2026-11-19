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

#endif
