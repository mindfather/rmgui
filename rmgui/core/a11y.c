#include "a11y.h"

static int snapshot_valid(const rmgui_layout_snapshot_t *s)
{
    if (!s || !s->generation || !s->nodes || s->root >= s->node_count ||
        s->paint_count > s->node_count || (s->paint_count && !s->paint_order))
        return 0;
    for (size_t i = 0; i < s->node_count; ++i)
        if (s->nodes[i].visible &&
            (s->nodes[i].parent < -1 ||
             (s->nodes[i].parent >= 0 && (size_t)s->nodes[i].parent >= i)))
            return 0;
    for (size_t i = 0; i < s->paint_count; ++i)
        if (s->paint_order[i] >= s->node_count)
            return 0;
    return 1;
}

static int node_info(const rmgui_layout_snapshot_t *s, size_t order,
                       rmgui_a11y_node_t *out)
{
    size_t index = s->paint_order[order], depth = 0;
    const rmgui_layout_snapshot_node_t *n = &s->nodes[index];
    uint64_t parent = 0;
    int32_t ancestor;
    if (!n->visible || !n->a11y || (n->a11y->states & RMGUI_A11Y_STATE_HIDDEN))
        return 0;
    for (ancestor = n->parent; ancestor >= 0; ancestor = s->nodes[ancestor].parent) {
        const rmgui_layout_snapshot_node_t *p = &s->nodes[ancestor];
        if (!p->visible || (p->a11y && (p->a11y->states & RMGUI_A11Y_STATE_HIDDEN)))
            return 0;
        if (p->a11y) {
            if (!parent)
                parent = p->id;
            ++depth;
        }
    }
    *out = (rmgui_a11y_node_t){n->id, parent, index, order, depth,
        rmgui_rect_intersect(n->rect, n->clip), n->a11y};
    return 1;
}

int rmgui_a11y_walk(const rmgui_layout_snapshot_t *s,
                     rmgui_a11y_visit_fn visit, void *user)
{
    if (!visit || !snapshot_valid(s))
        return -1;
    for (size_t i = 0; i < s->paint_count; ++i) {
        rmgui_a11y_node_t node;
        int result;
        if (!node_info(s, i, &node))
            continue;
        result = visit(&node, user);
        if (result)
            return result;
    }
    return 0;
}

int rmgui_a11y_focus(const rmgui_layout_snapshot_t *s, rmgui_a11y_node_t *out)
{
    if (!out || !snapshot_valid(s))
        return -1;
    for (size_t i = 0; i < s->paint_count; ++i) {
        rmgui_a11y_node_t node;
        if (node_info(s, i, &node) && (node.record->states & RMGUI_A11Y_STATE_FOCUSED)) {
            *out = node;
            return 0;
        }
    }
    return -1;
}

int rmgui_a11y_hit_test(const rmgui_layout_snapshot_t *s, int x, int y,
                         rmgui_a11y_node_t *out)
{
    if (!out || !snapshot_valid(s))
        return -1;
    for (size_t i = s->paint_count; i > 0; --i) {
        rmgui_a11y_node_t node;
        if (node_info(s, i - 1, &node) && rmgui_layout_contains(&s->nodes[node.index], x, y)) {
            *out = node;
            return 0;
        }
    }
    return -1;
}
