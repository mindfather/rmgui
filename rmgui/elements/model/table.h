/* Caller-owned, virtual indexed table. */
#ifndef RMGUI_TABLE_H
#define RMGUI_TABLE_H
#include "list_row.h"
/* Widths, constraints, names and optional order are borrowed arrays of count
 * entries. Widths are mutable; 1 <= minimum <= width <= maximum. order, when
 * supplied, is a permutation mapping visual slots to model columns. */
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
/* Checks all column constraints/permutation once. No fixed column/row bound;
 * total widths must fit INT64_MAX. Returns -1 unchanged on invalid storage. */
int rmgui_table_init(rmgui_table_t *, rmgui_model_t *,
    const rmgui_table_columns_t *, int header_height,
    rmgui_model_selection_t, uint64_t *, size_t);
/* Clamp a width to its column min/max. Invalid column refuses unchanged. */
int rmgui_table_resize(rmgui_table_t *, size_t column, int64_t width);
/* Header clicks emit SORT (caller sorts data and marks moved/changed rows).
 * Header edge drags resize in place. When allow_reorder is set, release over
 * another header emits REORDER with source column and destination visual slot;
 * caller updates order. Wheel x scrolls horizontally; frozen_first pins visual
 * slot zero. Body delegates selection/navigation to the shared model view. */
int rmgui_table_input(rmgui_table_t *, rmgui_rect_t,
    const rmgui_input_t *, rmgui_model_result_t *);
/* Visible-row/cell painter; model get column is the logical column index.
 * Header style and body style come from independently resolved extension
 * classes. Cell hook replaces default text/icon content. No allocation. */
int rmgui_table_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_table_t *,
    const rmgui_model_style_t *body, const rmgui_model_style_t *header,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);
#endif
