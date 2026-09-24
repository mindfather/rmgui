/* Trusted signing-modal geometry produced by the UI kernel: the generic
 * modal catalog only. Product modal trees (the bug-report pane) live in
 * their own program units and are never declared here. */
#ifndef AUTOMUGEN_UK_MODAL_H
#define AUTOMUGEN_UK_MODAL_H

#include "uk_kernel.h"

typedef struct {
    uk_rect_t view;
} uk_modal_decl_t;

typedef struct {
    uk_rect_t view;
    uk_rect_t scrim_top;
    uk_rect_t scrim_bottom;
    uk_rect_t scrim_left;
    uk_rect_t scrim_right;
    uk_rect_t box;
    int text_x;
    int title_y;
    int line_y0;
    int line_step;
    int footer_y;
} uk_modal_catalog_t;

/*
 * Produce the trusted signing-modal catalog for a half-open view rectangle.
 * The kernel owns every final rectangle and text baseline. Transactional:
 * invalid declarations return -1 without modifying `out`.
 */
int uk_modal_catalog(const uk_modal_decl_t *declaration,
                     uk_modal_catalog_t *out);

#endif /* AUTOMUGEN_UK_MODAL_H */
