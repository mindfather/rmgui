/* focus.h — the shared focus router, the keyboard-activation policy and
 * focus traversal over a layout kernel's retained tree. */
#ifndef RMGUI_FOCUS_H
#define RMGUI_FOCUS_H

#include <stddef.h>
#include <stdint.h>

#include "layout.h"

/* Shared focus-router view over either a trusted retained tree or an authored
 * presented tree. The router owns eligibility, overlay scope and declaration
 * order; adapters only describe links and widget state. */
typedef struct {
    uint64_t id;
    int parent, first_child, next_sibling;
    unsigned focusable, hidden, scope_boundary;
} rmgui_focus_router_node_t;
typedef int (*rmgui_focus_router_describe_fn)(
    const void *tree, size_t index, rmgui_focus_router_node_t *node);
typedef struct {
    const rmgui_layout_snapshot_t *snapshot;
    const void *tree;
    size_t root, node_count;
    rmgui_focus_router_describe_fn describe;
} rmgui_focus_router_t;
int rmgui_focus_router_eligible(const rmgui_focus_router_t *router, size_t index);
int rmgui_focus_router_move(const rmgui_focus_router_t *router, uint64_t current,
                         int direction, size_t *out_index);
/* One keyboard-activation policy shared by trusted and authored widgets.
 * Text inputs deliberately never activate here: Enter submits through their
 * edit contract, while Space remains text. */
typedef enum {
    RMGUI_FOCUS_ACTIVATION_KIND_NONE,
    RMGUI_FOCUS_ACTIVATION_KIND_BUTTON,
    RMGUI_FOCUS_ACTIVATION_KIND_CHECKBOX,
    RMGUI_FOCUS_ACTIVATION_KIND_DROPDOWN,
    RMGUI_FOCUS_ACTIVATION_KIND_LIST
} rmgui_focus_activation_kind_t;
int rmgui_focus_key_activates(rmgui_focus_activation_kind_t kind,
                           int enter, int space);
/* Retained-tree adapter for the shared focus router. Traversal preserves
 * declaration order inside the hierarchy's current frontmost input scope. */
int rmgui_focus_traverse(rmgui_layout_t *k, size_t root, int direction,
                      size_t *out_index);
size_t rmgui_focus_node(const rmgui_layout_t *k);
int rmgui_focus_set(rmgui_layout_t *k, size_t index);

#endif /* RMGUI_FOCUS_H */
