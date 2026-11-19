#ifndef RMGUI_LIST_ROW_H
#define RMGUI_LIST_ROW_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

#define RMGUI_LIST_ROW_NONE UINT32_MAX

typedef struct {
    size_t count, selected, hover, pressed, focus;
    uint8_t states;
} rmgui_list_row_t;

int rmgui_list_row_init(rmgui_list_row_t *self, size_t count, size_t selected);

rmgui_size_t rmgui_list_row_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *label);

void rmgui_list_row_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label);

void rmgui_list_row_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

rmgui_style_states_t rmgui_list_row_states(const rmgui_list_row_t *self,
                                           size_t row);

rmgui_input_result_t rmgui_list_row_input(rmgui_list_row_t *self,
                                          const rmgui_rect_t *rows,
                                          const rmgui_input_t *in);

#include "model.h"
#include "style_ext.h"
typedef struct {
    rmgui_color_t background, text, border, selected, alternate, focus;
    int padding, font_px;
} rmgui_model_style_t;
int rmgui_model_style(const rmgui_style_ext_resolved_t *, rmgui_model_style_t *);
typedef void (*rmgui_model_icon_paint_fn)(void *, rmgui_target_t *,
    uint64_t icon, rmgui_rect_t, rmgui_rect_t);
typedef void (*rmgui_model_row_paint_fn)(void *, rmgui_target_t *, rmgui_font_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_style_t *);
typedef int (*rmgui_model_claim_fn)(void *, const rmgui_model_row_t *,
    size_t row, size_t column, rmgui_rect_t cell, int x, int y);
struct rmgui_model_painter {
    void *user;
    rmgui_model_icon_paint_fn icon;
    rmgui_model_row_paint_fn row;
    rmgui_model_claim_fn claim;
};
int rmgui_list_view_paint_to(rmgui_target_t *, rmgui_font_t *,
    rmgui_model_view_t *, const rmgui_model_style_t *,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);
void rmgui_list_view_cell_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_model_view_t *, const rmgui_model_style_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);

#endif /* RMGUI_LIST_ROW_H */
