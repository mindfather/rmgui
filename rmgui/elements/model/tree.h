#ifndef RMGUI_TREE_H
#define RMGUI_TREE_H
#include "list_row.h"
typedef struct { rmgui_model_view_t view; int indent; } rmgui_tree_t;
int rmgui_tree_init(rmgui_tree_t *, rmgui_model_t *, int indent,
    rmgui_model_selection_t, uint64_t *, size_t);
int rmgui_tree_expand(rmgui_tree_t *, uint64_t id, int expanded);
int rmgui_tree_expand_all(rmgui_tree_t *, int expanded, size_t budget, size_t *out);
int rmgui_tree_input(rmgui_tree_t *, rmgui_rect_t,
    const rmgui_input_t *, const rmgui_model_painter_t *, rmgui_model_result_t *);
int rmgui_tree_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_tree_t *,
    const rmgui_model_style_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_model_painter_t *);

/** Prepare visible tree labels before recording, using the same indentation
 * and clip as drawing. CPU targets do no work. Updates visible-range counters
 * on the record path. Returns 0 on success, -1 on error. */
int rmgui_tree_prepare(const rmgui_ui_t *, rmgui_tree_t *,
    const rmgui_model_appearance_t *, rmgui_rect_t viewport);

/** Draw the tree in viewport using its resolved appearance. Returns -1
 * for invalid arguments or model errors, otherwise 0; paint errors latch
 * on the target. Route input with rmgui_tree_input. */
int rmgui_tree_draw(const rmgui_ui_t *, rmgui_tree_t *,
    const rmgui_model_appearance_t *, rmgui_rect_t viewport);
#endif
