/* focus.c — focus traversal and focus setting over the published tree. */
#include "focus.h"

#include "layout_internal.h"

typedef struct {
    uint64_t current;
    int first, last, previous, before, after, found;
} focus_walk_t;

/* Published, id-matched, shown and visible: its subtree may hold focus. */
static int shown(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, size_t idx)
{
    return idx < s->node_count && s->nodes[idx].id == k->nodes[idx].id &&
           s->nodes[idx].visible && !rmgui__layout_is_hidden(&k->nodes[idx]);
}

static int focusable(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, size_t idx)
{
    return shown(k, s, idx) && !s->nodes[idx].clipped &&
           (k->nodes[idx].flags & RMGUI__LAYOUT_FLAG_FOCUSABLE);
}

static void walk(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, int root,
                 focus_walk_t *w)
{
    int node = root;
    while (node >= 0) {
        int child = -1;
        if (shown(k, s, (size_t)node)) {
            if (focusable(k, s, (size_t)node)) {
                if (w->first < 0)
                    w->first = node;
                w->last = node;
                if (w->found && w->after < 0)
                    w->after = node;
                if (!w->found && w->current && k->nodes[node].id == w->current) {
                    w->found = 1;
                    w->before = w->previous;
                }
                w->previous = node;
            }
            child = k->nodes[node].first_child;
            while (child >= 0 && k->nodes[child].overlay)
                child = k->nodes[child].next_sibling;
        }
        if (child >= 0) {
            node = child;
            continue;
        }
        for (;;) {
            int next;
            if (node == root)
                return;
            next = k->nodes[node].next_sibling;
            while (next >= 0 && k->nodes[next].overlay)
                next = k->nodes[next].next_sibling;
            if (next >= 0) {
                node = next;
                break;
            }
            node = k->nodes[node].parent;
        }
    }
}

/* The scope under `root`: the frontmost POPUP or MODAL layer when one is
 * published, else `root`. *with_modeless is 1 when the scope is the
 * published root, which MODELESS layers join. */
static int scope_of(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, size_t root,
                    size_t *scope, int *with_modeless)
{
    const rmgui_layout_overlay_layer_t *front = rmgui__layout_overlay_front(s);
    *scope = front ? front->node : root;
    *with_modeless = !front && root == s->root;
    return *scope < k->node_count ? 0 : -1;
}

/* 1 when every node from `index` up to (not including) `scope` is shown and
 * is no overlay, or, with `with_modeless`, a MODELESS overlay. */
static int in_scope(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, size_t index,
                    size_t scope, int with_modeless)
{
    int node;
    for (node = (int)index; node != (int)scope; node = k->nodes[node].parent) {
        if (node < 0 || !shown(k, s, (size_t)node))
            return 0;
        if (k->nodes[node].overlay &&
            (!with_modeless || k->overlays[k->nodes[node].overlay - 1u].mode !=
                                   RMGUI_LAYOUT_OVERLAY_MODE_MODELESS))
            return 0;
    }
    return 1;
}

int rmgui_focus_traverse(rmgui_layout_t *k, size_t root, rmgui_focus_direction_t direction,
                         size_t *out_index)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(k);
    focus_walk_t w = {0, -1, -1, -1, -1, -1, 0};
    size_t scope, i;
    size_t previous = k ? k->focus_node : 0;
    int with_modeless, target;
    if (!s || root >= k->node_count ||
        (direction != RMGUI_FOCUS_DIRECTION_NEXT && direction != RMGUI_FOCUS_DIRECTION_PREVIOUS) ||
        scope_of(k, s, root, &scope, &with_modeless) != 0)
        return -1;
    if (k->focus_node)
        w.current = k->nodes[k->focus_node - 1u].id;
    walk(k, s, (int)scope, &w);
    for (i = 0; with_modeless && i < s->overlay_count; ++i) {
        size_t layer = s->overlay_layers[i].node;
        if (s->overlay_layers[i].mode == RMGUI_LAYOUT_OVERLAY_MODE_MODELESS &&
            layer < k->node_count && in_scope(k, s, layer, scope, 1))
            walk(k, s, (int)layer, &w);
    }
    if (direction == RMGUI_FOCUS_DIRECTION_NEXT)
        target = w.found && w.after >= 0 ? w.after : w.first;
    else
        target = w.found && w.before >= 0 ? w.before : w.last;
    if (target < 0)
        return -1;
    k->focus_node = (size_t)target + 1u;
    if (previous != k->focus_node) {
        if (previous)
            rmgui__layout_a11y_focus(k, previous - 1u);
        rmgui__layout_a11y_focus(k, (size_t)target);
    }
    if (out_index)
        *out_index = (size_t)target;
    return 0;
}

int rmgui_focus_node(const rmgui_layout_t *k, size_t *index)
{
    if (!k || !index || !k->focus_node)
        return -1;
    *index = k->focus_node - 1u;
    return 0;
}

int rmgui_focus_set(rmgui_layout_t *k, size_t index)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(k);
    size_t scope;
    size_t previous = k ? k->focus_node : 0;
    int with_modeless;
    if (!s || index >= k->node_count || scope_of(k, s, s->root, &scope, &with_modeless) != 0 ||
        !focusable(k, s, index) || !in_scope(k, s, index, scope, with_modeless))
        return -1;
    k->focus_node = index + 1u;
    if (previous != k->focus_node) {
        if (previous)
            rmgui__layout_a11y_focus(k, previous - 1u);
        rmgui__layout_a11y_focus(k, index);
    }
    return 0;
}

int rmgui_focus_clear(rmgui_layout_t *k)
{
    if (!k)
        return -1;
    if (k->focus_node)
        rmgui__layout_a11y_focus(k, k->focus_node - 1u);
    k->focus_node = 0;
    return 0;
}
