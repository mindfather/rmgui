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
 * them appears here because no other unit may touch them. UK_MAX_DEPTH and
 * UK_MAX_BOX_CHILDREN bound recursion and fan-out for every walker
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
#ifndef AUTOMUGEN_UK_KERNEL_INTERNAL_H
#define AUTOMUGEN_UK_KERNEL_INTERNAL_H

#include "uk_kernel.h"

/* Bounded recursion and fan-out: a malformed or hostile tree cannot walk
 * deeper or wider than this regardless of the node budget. */
#define UK_MAX_DEPTH 32
#define UK_MAX_BOX_CHILDREN 64

/* Cross-unit helpers (was file-static; #876 promotion). */
uint64_t uk_node_revision_next(uk_kernel_t *k);

void uk_node_dirty_compact(uk_kernel_t *k);

void uk_node_mark(uk_kernel_t *k, size_t index, unsigned dirty,
                      uint64_t revision);

int uk_node_fixed_island(const uk_kernel_t *k, size_t index);

void uk_node_mark_descendants(uk_kernel_t *k, size_t index,
                                  unsigned dirty, uint64_t revision);

int uk_clamp_int(int v, int lo, int hi);

int uk_nonneg(int v);

int uk_overflow_scroll_x(uk_overflow_t overflow);

int uk_overflow_scroll_y(uk_overflow_t overflow);

int uk_text_leaf(uk_node_kind_t kind);

int uk_work_check(uk_kernel_t *k);

int uk_call_text_measure(uk_kernel_t *k, const uk_node_t *n,
                             const char *text, int max_w,
                             int *out_w, int *out_h);

int uk_measure_ellipsis(uk_kernel_t *k, const uk_node_t *n,
                            int max_w, int natural_h,
                            int *out_w, int *out_h,
                            unsigned *out_bytes, unsigned *out_ellipsis);

int uk_measure_text_leaf(uk_kernel_t *k, const uk_node_t *n, int max_w,
                             int *out_w, int *out_h);

int uk_image_scale_for(const uk_node_t *n, int box_w, int box_h);

int uk_child_list(const uk_kernel_t *k, const uk_node_t *n, int *out,
                      int *count);

int uk_max_outer_w(const uk_node_t *n);

int uk_max_outer_h(const uk_node_t *n);

int uk_grid_columns(uk_kernel_t *k, const uk_node_t *n, int inner_w,
                        int depth, int *widths, size_t *out_count);

int uk_grid_rows(uk_kernel_t *k, const int *widths,
                     size_t columns, int inner_h, int depth,
                     const int *children, int child_count, int *heights,
                     int *out_rows);

int uk_measure_node(uk_kernel_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h);

uk_rect_t uk_rect_make(int x, int y, int w, int h);

uk_rect_t uk_rect_intersect(uk_rect_t a, uk_rect_t b);

int uk_align_offset(uk_alignment_t align, int extent, int size);

uk_rect_t uk_artwork_rect(const uk_node_t *n);

int uk_publish_layout_snapshot(uk_kernel_t *k, size_t root,
                                    uk_rect_t bounds);

#endif /* AUTOMUGEN_UK_KERNEL_INTERNAL_H */
