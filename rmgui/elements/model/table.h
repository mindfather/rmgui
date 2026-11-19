#ifndef RMGUI_TABLE_H
#define RMGUI_TABLE_H
#include "list_row.h"
typedef struct {
    int *widths;
    const int *minimum, *maximum;
    const char *const *names;
    const size_t *order;
    size_t count;
} rmgui_table_columns_t;
typedef struct {
    rmgui_model_view_t view;
    rmgui_table_columns_t columns;
    int header_height, drag_x, drag_width;
    size_t resizing, pressed_column, sort_column;
    unsigned char sort_descending, frozen_first, allow_reorder;
} rmgui_table_t;
int rmgui_table_init(rmgui_table_t *, rmgui_model_t *,
    const rmgui_table_columns_t *, int header_height,
    rmgui_model_selection_t, uint64_t *, size_t);
int rmgui_table_resize(rmgui_table_t *, size_t column, int64_t width);
int rmgui_table_input(rmgui_table_t *, rmgui_rect_t,
    const rmgui_input_t *, const rmgui_model_painter_t *, rmgui_model_result_t *);
int rmgui_table_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_table_t *,
    const rmgui_model_style_t *body, const rmgui_model_style_t *header,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);
#endif
