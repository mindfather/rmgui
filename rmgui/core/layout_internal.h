/* uk_kernel_internal.h — private cross-unit seam of the trusted-kernel
 * family (#876): the thirteen implementation units under src/rmgui/
 * (uk_kernel.c, uk_chrome.c, uk_package.c, uk_node.c, uk_node_mutation.c,
 * uk_controls.c, uk_textflow.c, uk_textentry.c, uk_measure.c, uk_arrange.c,
 * uk_snapshot.c, uk_query.c, uk_focus.c) meet here, and nowhere else.
 *
 * Everything declared below was file-static in the single-file kernel and
 * became cross-unit when the split separated a helper's callers from its
 * definition; dropping `static` is the one visibility change this split
 * makes. Single owners stay single: uk_node_mutation.c owns the
 * g_mutation_* scratch, uk_arrange.c owns the g_arrange_saved_* rollback
 * buffers and uk_measure.c owns the #763 stack-sample hook, and none of
 * them appears here because no other unit may touch them. RMGUI_LAYOUT_MAX_DEPTH and
 * RMGUI_LAYOUT_MAX_BOX_CHILDREN bound recursion and fan-out for every walker
 * (measure, arrange, mutation validation, snapshot publication, focus).
 *
 * Boundary: family-private. Nothing outside the kernel family includes
 * this header; the public surface is uk_kernel.h plus its passenger
 * headers alone, and the rmgui boundary gate treats it as tier-1.
 *
 * Provenance: extracted from client/src/uk_kernel.c (#876); every
 * declaration is a moved body's signature with `static` dropped, nothing
 * rewritten.
 */
#ifndef RMGUI_LAYOUT_INTERNAL_H
#define RMGUI_LAYOUT_INTERNAL_H

#include "layout.h"

/* Bounded recursion and fan-out: a malformed or hostile tree cannot walk
 * deeper or wider than this regardless of the node budget. */
#define RMGUI_LAYOUT_MAX_DEPTH 32
#define RMGUI_LAYOUT_MAX_BOX_CHILDREN 64

/* Cross-unit helpers (was file-static; #876 promotion). */
uint64_t rmgui__layout_revision_next(rmgui_layout_t *k);

void rmgui__layout_dirty_compact(rmgui_layout_t *k);

void rmgui__layout_mark(rmgui_layout_t *k, size_t index, unsigned dirty,
                      uint64_t revision);

int rmgui__layout_fixed_island(const rmgui_layout_t *k, size_t index);

void rmgui__layout_mark_descendants(rmgui_layout_t *k, size_t index,
                                  unsigned dirty, uint64_t revision);

int rmgui__layout_clamp(int v, int lo, int hi);

int rmgui__layout_nonneg(int v);

int rmgui__layout_scrolls_x(rmgui_layout_overflow_t overflow);

int rmgui__layout_scrolls_y(rmgui_layout_overflow_t overflow);

int rmgui__layout_is_text_leaf(rmgui_layout_node_kind_t kind);

int rmgui__layout_work_check(rmgui_layout_t *k);

int rmgui__layout_measure_text(rmgui_layout_t *k, const rmgui_layout_node_t *n,
                             const char *text, int max_w,
                             int *out_w, int *out_h);

int rmgui__layout_measure_ellipsis(rmgui_layout_t *k, const rmgui_layout_node_t *n,
                            int max_w, int natural_h,
                            int *out_w, int *out_h,
                            unsigned *out_bytes, unsigned *out_ellipsis);

int rmgui__layout_measure_text_leaf(rmgui_layout_t *k, const rmgui_layout_node_t *n, int max_w,
                             int *out_w, int *out_h);

int rmgui__layout_image_scale(const rmgui_layout_node_t *n, int box_w, int box_h);

int rmgui__layout_children(const rmgui_layout_t *k, const rmgui_layout_node_t *n, int *out,
                      int *count);

int rmgui__layout_max_outer_w(const rmgui_layout_node_t *n);

int rmgui__layout_max_outer_h(const rmgui_layout_node_t *n);

int rmgui__layout_grid_columns(rmgui_layout_t *k, const rmgui_layout_node_t *n, int inner_w,
                        int depth, int *widths, size_t *out_count);

int rmgui__layout_grid_rows(rmgui_layout_t *k, const int *widths,
                     size_t columns, int inner_h, int depth,
                     const int *children, int child_count, int *heights,
                     int *out_rows);

int rmgui__layout_measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h);

rmgui_rect_t rmgui__layout_rect(int x, int y, int w, int h);

rmgui_rect_t rmgui__layout_rect_intersect(rmgui_rect_t a, rmgui_rect_t b);

int rmgui__layout_align_offset(rmgui_layout_align_t align, int extent, int size);

rmgui_rect_t rmgui__layout_artwork_rect(const rmgui_layout_node_t *n);

int rmgui__layout_publish_snapshot(rmgui_layout_t *k, size_t root,
                                    rmgui_rect_t bounds);

#endif /* RMGUI_LAYOUT_INTERNAL_H */
