/* Tree projection over a caller-owned indexed model. */
#ifndef RMGUI_TREE_H
#define RMGUI_TREE_H
#include "list_row.h"
/* The model contains the currently visible preorder projection. Expansion
 * callbacks own child loading and projection updates; collapsed descendants
 * are not in the projection. Each row's depth is its ancestor count. */
typedef struct { rmgui_model_view_t view; int indent; } rmgui_tree_t;
/* Initializes caller state; indent > 0; model.expand is required.
 * Initialization returns 0 or -1, leaving out/storage unchanged on refusal. */
int rmgui_tree_init(rmgui_tree_t *, rmgui_model_t *, int indent,
    rmgui_model_selection_t, uint64_t *, size_t);
/* Expand/collapse a current row by stable ID. Leaves selection/focus IDs
 * untouched, including IDs temporarily hidden under a collapsed parent. */
int rmgui_tree_expand(rmgui_tree_t *, uint64_t id, int expanded);
/* Visit at most budget rows; budget > 0. Returns 0 when complete, +1 for
 * partial progress (budget exhausted, or a later accessor/expansion refused).
 * out receives the successful callback count for 0/+1; earlier callbacks
 * remain committed. Returns -1 only before mutation, leaving out unchanged,
 * for invalid arguments or an initial refusal. Collapse walks backwards. */
int rmgui_tree_expand_all(rmgui_tree_t *, int expanded, size_t budget, size_t *out);
/* Right expands, Left collapses or focuses the nearest visible parent;
 * disclosure clicks and double clicks toggle expansion. Other events use
 * model selection, navigation, type-ahead and host drag semantics. */
int rmgui_tree_input(rmgui_tree_t *, rmgui_rect_t,
    const rmgui_input_t *, rmgui_model_result_t *);
/* Pure visible-row painter. Style is resolved by caller extension classes;
 * disclosure marks use clipped rect primitives, with CPU/RECORD parity. */
int rmgui_tree_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_tree_t *,
    const rmgui_model_style_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_model_painter_t *);
#endif
