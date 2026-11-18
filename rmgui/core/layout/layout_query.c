/* layout_query.c — grid, scroll and overlay declarations, and hit testing
 * over the published snapshot. */
#include "layout_internal.h"

#include <string.h>

int rmgui_layout_grid_declare(rmgui_layout_t *k, const rmgui_layout_grid_t *grid, uint32_t *handle)
{
    size_t i;
    if (!k || !grid || k->grid_count == k->grid_capacity || !grid->columns ||
        grid->column_count == 0 || grid->column_count > INT32_MAX ||
        grid->column_gap < 0 || grid->row_gap < 0)
        return -1;
    for (i = 0; i < grid->column_count; ++i)
        if ((unsigned)grid->columns[i].kind > RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE ||
            grid->columns[i].value < 0)
            return -1;
    k->grids[k->grid_count++] = *grid;
    if (handle)
        *handle = (uint32_t)k->grid_count;
    return 0;
}

/* The slot for `key`: its existing slot, a fresh one, or the first slot not
 * declared since the last reset. -1 when every slot is in use. */
static int scroll_slot(rmgui_layout_t *k, uint64_t key)
{
    size_t i;
    for (i = 0; i < k->scroll_count; ++i)
        if (k->scrolls[i].key == key)
            return (int)i;
    if (k->scroll_count < k->scroll_capacity)
        i = k->scroll_count++;
    else {
        for (i = 0; i < k->scroll_count && k->scroll_binds[i].live; ++i)
            ;
        if (i == k->scroll_count)
            return -1;
    }
    memset(&k->scrolls[i], 0, sizeof k->scrolls[i]);
    memset(&k->scroll_binds[i], 0, sizeof k->scroll_binds[i]);
    k->scrolls[i].key = key;
    k->scroll_binds[i].node = -1;
    return (int)i;
}

int rmgui_layout_scroll_declare(rmgui_layout_t *k, uint64_t state_key,
                                const rmgui_scroll_t *declaration, uint32_t *handle)
{
    int slot;
    if (!k || !declaration || state_key == 0 ||
        (unsigned)declaration->axes > RMGUI_SCROLL_AXES_BOTH ||
        (unsigned)declaration->scrollbar > RMGUI_SCROLL_VISIBILITY_HIDDEN ||
        (declaration->states & ~(unsigned)RMGUI_STYLE_STATE_DISABLED) != 0u ||
        (declaration->style &&
         rmgui_style_validate(declaration->style, NULL, 0) != 0) ||
        (slot = scroll_slot(k, state_key)) < 0)
        return -1;
    k->scrolls[slot].axes = declaration->axes;
    k->scrolls[slot].scrollbar = declaration->scrollbar;
    k->scrolls[slot].scale_percent = k->scale_percent;
    if ((declaration->style || k->scrolls[slot].style) &&
        k->scroll_binds[slot].node >= 0)
        rmgui__layout_mark(k, (size_t)k->scroll_binds[slot].node, 0);
    k->scrolls[slot].style = declaration->style;
    k->scrolls[slot].states = declaration->states;
    k->scroll_binds[slot].live = 1;
    if (handle)
        *handle = (uint32_t)(slot + 1);
    return 0;
}

rmgui_scroll_t *rmgui_layout_scroll_state(rmgui_layout_t *k, uint32_t handle)
{
    if (!k || handle == 0 || handle > k->scroll_count || !k->scroll_binds[handle - 1u].live)
        return NULL;
    return &k->scrolls[handle - 1u];
}

int rmgui_layout_overlay_declare(rmgui_layout_t *k, const rmgui_layout_overlay_t *overlay,
                                 uint32_t *handle)
{
    if (!k || !overlay || k->overlay_count == k->overlay_capacity ||
        (unsigned)overlay->mode > RMGUI_LAYOUT_OVERLAY_MODE_MODELESS ||
        (unsigned)overlay->placement > RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER)
        return -1;
    k->overlays[k->overlay_count] = *overlay;
    k->overlay_binds[k->overlay_count].node = -1;
    k->overlay_binds[k->overlay_count].anchor = -1;
    k->overlay_count++;
    if (handle)
        *handle = (uint32_t)k->overlay_count;
    return 0;
}

int rmgui_layout_contains(const rmgui_layout_snapshot_node_t *n, int x, int y)
{
    return n && n->visible && rmgui__layout_contains_rounded(n->rect, n->corner_radius, x, y) &&
           x >= n->clip.x && y >= n->clip.y &&
           (int64_t)x < (int64_t)n->clip.x + n->clip.w &&
           (int64_t)y < (int64_t)n->clip.y + n->clip.h &&
           (!n->shape || rmgui_mask_hit(n->shape, n->rect, x, y));
}

const rmgui_layout_overlay_layer_t *
rmgui__layout_overlay_front(const rmgui_layout_snapshot_t *snapshot)
{
    size_t i;
    for (i = snapshot->overlay_count; i > 0; --i)
        if (snapshot->overlay_layers[i - 1u].mode == RMGUI_LAYOUT_OVERLAY_MODE_POPUP ||
            snapshot->overlay_layers[i - 1u].mode == RMGUI_LAYOUT_OVERLAY_MODE_MODAL)
            return &snapshot->overlay_layers[i - 1u];
    return NULL;
}

static int in_rect(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

/* Deepest hit under `idx`; later siblings paint over earlier ones, so the
 * last matching subtree wins. Overlay children are their own scopes. */
static int hit(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s, int root, int x, int y)
{
    int node = root, found = -1;
    while (node >= 0) {
        const rmgui_layout_snapshot_node_t *n = &s->nodes[node];
        int child = -1;
        if (n->id == k->nodes[node].id && n->visible &&
            in_rect(n->rect, x, y) && in_rect(n->clip, x, y)) {
            if (rmgui_layout_contains(n, x, y))
                found = node;
            child = k->nodes[node].first_child;
            while (child >= 0 && ((size_t)child >= s->node_count || k->nodes[child].overlay))
                child = k->nodes[child].next_sibling;
        }
        if (child >= 0) {
            node = child;
            continue;
        }
        for (;;) {
            int next;
            if (node == root)
                return found;
            next = k->nodes[node].next_sibling;
            while (next >= 0 && ((size_t)next >= s->node_count || k->nodes[next].overlay))
                next = k->nodes[next].next_sibling;
            if (next >= 0) {
                node = next;
                break;
            }
            node = k->nodes[node].parent;
        }
    }
    return found;
}

/* 1 when `layer` is MODELESS and every overlay from its node up to the
 * published root is declared MODELESS, so it shares the root's input. */
static int joins_root(const rmgui_layout_t *k, const rmgui_layout_snapshot_t *s,
                      const rmgui_layout_overlay_layer_t *layer)
{
    int node;
    if (layer->mode != RMGUI_LAYOUT_OVERLAY_MODE_MODELESS || layer->node >= k->node_count ||
        layer->node >= s->node_count)
        return 0;
    for (node = layer->node; node >= 0 && (size_t)node != s->root; node = k->nodes[node].parent)
        if (k->nodes[node].overlay &&
            k->overlays[k->nodes[node].overlay - 1u].mode != RMGUI_LAYOUT_OVERLAY_MODE_MODELESS)
            return 0;
    return node >= 0;
}

int rmgui_layout_hit_test(const rmgui_layout_t *k, int x, int y, size_t *index)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(k);
    const rmgui_layout_overlay_layer_t *front;
    size_t scope, i;
    int found = -1;
    if (!s || !index)
        return -1;
    front = rmgui__layout_overlay_front(s);
    for (i = front ? 0 : s->overlay_count; i > 0 && found < 0; --i)
        if (joins_root(k, s, &s->overlay_layers[i - 1u]))
            found = hit(k, s, s->overlay_layers[i - 1u].node, x, y);
    scope = front ? front->node : s->root;
    if (found < 0 && scope < k->node_count && scope < s->node_count)
        found = hit(k, s, (int)scope, x, y);
    if (found < 0)
        return -1;
    *index = (size_t)found;
    return 0;
}
