/* uk_focus.c — the shared focus router, retained traversal and keyboard
 * activation (#876).
 *
 * Responsibility: eligibility, overlay scope and declaration order for
 * focus motion over EITHER a trusted retained tree or an authored
 * presented tree (rmgui_focus_router_t adapters only describe links and
 * widget state), retained-tree traversal (rmgui_focus_traverse /
 * rmgui_focus_node / rmgui_focus_set), dependency-aware invalidation, and the
 * one keyboard-activation policy (rmgui_focus_key_activates — text inputs
 * deliberately never activate here).
 *
 * State/authority owner: none at file scope. The focused node is uk_kernel
 * state (focus_node, 1-based; 0 means nothing).
 *
 * Dependencies: libc only, the snapshot hierarchy and node bookkeeping
 * through the family seam.
 *
 * Boundary: library-side (rmgui); the router owns policy, adapters own
 * description — no widget code links here.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "focus.h"

#include "layout_internal.h"

static int focus_router_node(const rmgui_focus_router_t *router, size_t index,
                             rmgui_focus_router_node_t *node) {
    if (!router || !node || !router->snapshot || !router->describe ||
        index >= router->node_count ||
        index >= router->snapshot->node_count)
        return -1;
    return router->describe(router->tree, index, node);
}

static int focus_router_scope(const rmgui_focus_router_t *router,
                              size_t *scope) {
    const rmgui_layout_overlay_layer_t *front;
    if (!router || !scope || !router->snapshot ||
        !router->snapshot->generation || !router->node_count ||
        router->node_count>RMGUI_LAYOUT_MAX_NODES ||
        router->snapshot->node_count>RMGUI_LAYOUT_MAX_NODES ||
        router->root >= router->node_count ||
        router->snapshot->node_count < router->node_count)
        return -1;
    front = rmgui_layout_overlay_front(router->snapshot);
    *scope = front ? front->node : router->root;
    return *scope < router->node_count ? 0 : -1;
}

static int focus_router_in_scope(const rmgui_focus_router_t *router,
                                 size_t index, size_t scope) {
    unsigned guard = 0;
    for (;;) {
        rmgui_focus_router_node_t node;
        if (focus_router_node(router, index, &node) != 0)
            return -1;
        const rmgui_layout_snapshot_node_t *layout=&router->snapshot->nodes[index];
        if ((node.id && node.id!=layout->id) || !layout->visible)
            return 0;
        if (node.hidden)
            return 0;
        if (index == scope)
            return 1;
        if (node.scope_boundary || node.parent < 0)
            return 0;
        if ((size_t)node.parent >= router->node_count ||
            ++guard > RMGUI_LAYOUT_MAX_NODES)
            return -1;
        index = (size_t)node.parent;
    }
}

static int focus_router_eligible_in_scope(const rmgui_focus_router_t *router,
                                          size_t index, size_t scope) {
    rmgui_focus_router_node_t node;
    const rmgui_layout_snapshot_node_t *layout;
    int contained;
    if (focus_router_node(router, index, &node) != 0)
        return -1;
    layout = &router->snapshot->nodes[index];
    if ((node.id && node.id != layout->id) || !node.focusable ||
        node.hidden || !layout->visible || layout->clipped)
        return 0;
    contained = focus_router_in_scope(router, index, scope);
    return contained;
}

int rmgui_focus_router_eligible(const rmgui_focus_router_t *router, size_t index) {
    size_t scope;
    if (focus_router_scope(router, &scope) != 0)
        return -1;
    return focus_router_eligible_in_scope(router, index, scope);
}

static int focus_router_collect(const rmgui_focus_router_t *router, size_t index,
                                size_t scope, int depth, size_t *out,
                                size_t capacity, size_t *count) {
    rmgui_focus_router_node_t node;
    const rmgui_layout_snapshot_node_t *layout;
    int child, guard = 0;
    if (depth > RMGUI_LAYOUT_MAX_DEPTH ||
        focus_router_node(router, index, &node) != 0)
        return -1;
    layout = &router->snapshot->nodes[index];
    if ((node.id && node.id != layout->id) || node.hidden || !layout->visible)
        return 0;
    {
        int eligible = focus_router_eligible_in_scope(router, index, scope);
        if (eligible < 0)
            return -1;
        if (eligible) {
            if (*count == capacity)
                return -1;
            out[(*count)++] = index;
        }
    }
    for (child = node.first_child; child >= 0;) {
        rmgui_focus_router_node_t child_node;
        if ((size_t)child >= router->node_count ||
            ++guard > RMGUI_LAYOUT_MAX_NODES ||
            focus_router_node(router, (size_t)child, &child_node) != 0)
            return -1;
        if (!child_node.scope_boundary &&
            focus_router_collect(router, (size_t)child, scope, depth + 1,
                                 out, capacity, count) != 0)
            return -1;
        child = child_node.next_sibling;
    }
    return 0;
}

int rmgui_focus_router_move(const rmgui_focus_router_t *router, uint64_t current,
                         int direction, size_t *out_index) {
    size_t order[RMGUI_LAYOUT_MAX_NODES];
    size_t scope, count = 0, i;
    int start, next;
    if ((direction != 1 && direction != -1) ||
        focus_router_scope(router, &scope) != 0)
        return -1;
    if (focus_router_collect(router, scope, scope, 0, order,
                             RMGUI_LAYOUT_MAX_NODES, &count) != 0)
        return -1;
    if (!count)
        return 0;
    start = direction > 0 ? -1 : 0;
    for (i = 0; i < count; ++i)
        if (current && router->snapshot->nodes[order[i]].id == current)
            start = (int)i;
    next = start + direction;
    if (next < 0)
        next = (int)count - 1;
    if (next >= (int)count)
        next = 0;
    if (out_index)
        *out_index = order[next];
    return 1;
}

int rmgui_focus_key_activates(rmgui_focus_activation_kind_t kind,
                           int enter, int space) {
    return (enter || space) &&
           kind >= RMGUI_FOCUS_ACTIVATION_KIND_BUTTON &&
           kind <= RMGUI_FOCUS_ACTIVATION_KIND_LIST;
}

static int kernel_focus_describe(const void *tree, size_t index,
                                 rmgui_focus_router_node_t *out) {
    const rmgui_layout_t *k = tree;
    const rmgui_layout_node_t *node;
    if (!k || !out || index >= k->node_count)
        return -1;
    node = &k->nodes[index];
    *out = (rmgui_focus_router_node_t){
        node->id, node->parent, node->first_child, node->next_sibling,
        node->focusable, node->hidden, node->overlay != 0
    };
    return 0;
}

static rmgui_focus_router_t kernel_focus_router(const rmgui_layout_t *k,
                                             size_t root) {
    return (rmgui_focus_router_t){
        &k->layout_snapshot, k, root, k->node_count, kernel_focus_describe
    };
}

static void focus_dependency_dirty(rmgui_layout_t *k, size_t old_focus,
                                   size_t new_index)
{
    uint64_t revision;
    if (old_focus == new_index + 1)
        return;
    revision = rmgui__layout_revision_next(k);
    if (old_focus && old_focus <= k->node_count)
        rmgui__layout_mark(k, old_focus - 1, RMGUI_LAYOUT_DIRTY_PAINT, revision);
    rmgui__layout_mark(k, new_index, RMGUI_LAYOUT_DIRTY_PAINT, revision);
}

int rmgui_focus_traverse(rmgui_layout_t *k, size_t root, int direction,
                      size_t *out_index) {
    size_t next;
    uint64_t current = 0;
    int moved;
    rmgui_focus_router_t router;
    if (!k || root >= k->node_count)
        return -1;
    router = kernel_focus_router(k, root);
    if (k->focus_node && k->focus_node <= k->node_count)
        current = k->nodes[k->focus_node - 1].id;
    moved = rmgui_focus_router_move(&router, current, direction, &next);
    if (moved <= 0)
        return moved;
    focus_dependency_dirty(k, k->focus_node, next);
    k->focus_node = next + 1;
    if (out_index)
        *out_index = next;
    return 1;
}

size_t rmgui_focus_node(const rmgui_layout_t *k) {
    return k == NULL ? 0 : k->focus_node;
}

int rmgui_focus_set(rmgui_layout_t *k, size_t index) {
    rmgui_focus_router_t router;
    int eligible;
    if (!k || index >= k->node_count ||
        k->layout_snapshot.root >= k->node_count)
        return -1;
    router = kernel_focus_router(k, k->layout_snapshot.root);
    eligible = rmgui_focus_router_eligible(&router, index);
    if (eligible != 1)
        return -1;
    focus_dependency_dirty(k, k->focus_node, index);
    k->focus_node = index + 1;
    return 0;
}
