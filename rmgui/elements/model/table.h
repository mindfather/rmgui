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

/** Borrowed, resolved body and header appearance. The body painter is not
 * used for header labels; header must point to a device-pixel style. */
typedef struct {
    rmgui_model_appearance_t body;
    const rmgui_model_style_t *header;
} rmgui_table_appearance_t;

/** Prepare visible cells and headers before recording, with the same
 * column order, scroll and frozen column as drawing. CPU targets do no
 * work. Updates visible-range counters on the record path. Returns 0 on
 * success, -1 on error. */
int rmgui_table_prepare(const rmgui_ui_t *, rmgui_table_t *,
    const rmgui_table_appearance_t *, rmgui_rect_t viewport);

/** Draw the table in viewport using its resolved appearance. Returns -1
 * for invalid arguments or model errors, otherwise 0; paint errors latch
 * on the target. Route input with rmgui_table_input. */
int rmgui_table_draw(const rmgui_ui_t *, rmgui_table_t *,
    const rmgui_table_appearance_t *, rmgui_rect_t viewport);
#endif
