/* layout_snapshot.c — the double-buffered published snapshot: back-buffer
 * preparation, hidden subtrees, paint order and overlay layers, the flip,
 * and the snapshot accessors. */
#include "layout_internal.h"

#include <string.h>

static void reset_entry(rmgui_layout_snapshot_node_t *out, uint64_t id)
{
    memset(out, 0, sizeof *out);
    out->id = id;
}

void rmgui__layout_touch(rmgui_layout_t *k, size_t index)
{
    if (!(k->nodes[index].flags & RMGUI__LAYOUT_FLAG_QUEUED)) {
        k->nodes[index].flags |= RMGUI__LAYOUT_FLAG_QUEUED;
        k->changed[k->changed_count++] = (uint32_t)index;
    }
}

void rmgui__layout_snapshot_sync(rmgui_layout_t *k)
{
    const rmgui_layout_snapshot_t *front = &k->snapshots[k->front];
    rmgui_layout_snapshot_t *back = rmgui__layout_back(k);
    size_t i;
    for (i = 0; i < k->changed_count; ++i) {
        size_t index = k->changed[i];
        if (index < front->node_count)
            back->nodes[index] = front->nodes[index];
        else
            reset_entry(&back->nodes[index], index < k->node_count ? k->nodes[index].id : 0);
        if (index < k->node_count)
            k->nodes[index].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_QUEUED;
    }
    k->changed_count = 0;
    if (k->full_sync)
        for (i = 0; i < k->node_count; ++i) {
            reset_entry(&back->nodes[i], k->nodes[i].id);
            k->nodes[i].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_QUEUED;
            rmgui__layout_touch(k, i);
        }
}

/* Preorder walk over links, never ascending above `idx`. */
void rmgui__layout_hide_subtree(rmgui_layout_t *k, size_t idx)
{
    rmgui_layout_snapshot_t *back = rmgui__layout_back(k);
    int node = (int)idx;
    while (node >= 0) {
        rmgui_layout_entry_t *e = &k->nodes[node];
        if (back->nodes[node].visible)
            k->order_dirty = 1;
        rmgui__layout_touch(k, (size_t)node);
        reset_entry(&back->nodes[node], e->id);
        e->dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE;
        if (e->first_child >= 0) {
            node = e->first_child;
            continue;
        }
        while (node >= 0 && node != (int)idx && k->nodes[node].next_sibling < 0)
            node = k->nodes[node].parent;
        node = node < 0 || node == (int)idx ? -1 : k->nodes[node].next_sibling;
    }
}

static int overlay_ancestor(const rmgui_layout_t *k, int node)
{
    while (node >= 0 && !k->nodes[node].overlay)
        node = k->nodes[node].parent;
    return node;
}

static int paint_order_collect(rmgui_layout_t *k, rmgui_layout_snapshot_t *s,
                               int node, int admit_overlay)
{
    size_t base = k->work_used;
    int *frame;
    if (!s->nodes[node].visible || (!admit_overlay && k->nodes[node].overlay))
        return 0;
    if (s->paint_count == k->node_capacity)
        return -1;
    frame = rmgui__layout_work(k, 3);
    if (!frame)
        return -1;
    frame[0] = node; frame[1] = k->nodes[node].first_child; frame[2] = 0;
    s->paint_order[s->paint_count++] = (uint32_t)node;
    while (k->work_used > base) {
        int child;
        frame = k->work + k->work_used - 3;
        child = frame[1];
        if (child < 0) {
            if (!frame[2]) {
                frame[2] = 1;
                frame[1] = k->nodes[frame[0]].first_child;
            } else {
                k->work_used -= 3;
            }
            continue;
        }
        frame[1] = k->nodes[child].next_sibling;
        if (k->nodes[child].visual.raise != (unsigned)frame[2] ||
            k->nodes[child].overlay || !s->nodes[child].visible)
            continue;
        frame = rmgui__layout_work(k, 3);
        if (!frame || s->paint_count == k->node_capacity) {
            k->work_used = base;
            return -1;
        }
        frame[0] = child; frame[1] = k->nodes[child].first_child; frame[2] = 0;
        s->paint_order[s->paint_count++] = (uint32_t)child;
    }
    return 0;
}

/* Overlay layers in index order; a layer anchored inside another overlay
 * nests one deeper than that overlay's layer. */
static int publish_overlays(const rmgui_layout_t *k, rmgui_layout_snapshot_t *s)
{
    size_t i;
    for (i = 0; i < k->node_count; ++i) {
        const rmgui_layout_entry_t *n = &k->nodes[i];
        const rmgui_layout_overlay_t *decl;
        rmgui_layout_overlay_layer_t *layer;
        int invoker, parent = -1;
        if (!n->overlay || !s->nodes[i].visible)
            continue;
        if (s->overlay_count == k->overlay_capacity)
            return -1;
        decl = &k->overlays[n->overlay - 1u];
        invoker = k->overlay_binds[n->overlay - 1u].anchor;
        if (invoker >= 0) {
            if (!s->nodes[invoker].visible)
                return -1;
            parent = overlay_ancestor(k, invoker);
        }
        layer = &s->overlay_layers[s->overlay_count++];
        layer->id = decl->id ? decl->id : n->id;
        layer->parent_id = parent >= 0 ? k->nodes[parent].id : 0;
        layer->invoker_id = decl->anchor_id;
        layer->node = (uint32_t)i;
        layer->mode = decl->mode;
        layer->depth = 0;
        if (parent >= 0) {
            size_t p;
            for (p = 0; p + 1u < s->overlay_count; ++p)
                if (s->overlay_layers[p].node == (uint32_t)parent)
                    break;
            if (p + 1u == s->overlay_count)
                return -1;
            layer->depth = s->overlay_layers[p].depth + 1u;
        }
    }
    return 0;
}

static rmgui_rect_t damage_union(rmgui_rect_t a, rmgui_rect_t b)
{
    int64_t x0, y0, x1, y1;
    if (a.w <= 0 || a.h <= 0)
        return b;
    if (b.w <= 0 || b.h <= 0)
        return a;
    x0 = a.x < b.x ? a.x : b.x;
    y0 = a.y < b.y ? a.y : b.y;
    x1 = (int64_t)a.x + a.w > (int64_t)b.x + b.w ?
         (int64_t)a.x + a.w : (int64_t)b.x + b.w;
    y1 = (int64_t)a.y + a.h > (int64_t)b.y + b.h ?
         (int64_t)a.y + a.h : (int64_t)b.y + b.h;
    return rmgui__layout_rect((int)x0, (int)y0, rmgui__layout_int(x1 - x0),
                              rmgui__layout_int(y1 - y0));
}

static void damage_add(rmgui_layout_t *k, rmgui_rect_t rect)
{
    size_t i;
    if (rect.w <= 0 || rect.h <= 0)
        return;
    if (k->damage_collapsed) {
        k->damage[0] = damage_union(k->damage[0], rect);
        return;
    }
    if (k->damage_count < k->damage_capacity) {
        k->damage[k->damage_count++] = rect;
        return;
    }
    for (i = 0; i < k->damage_count; ++i)
        rect = damage_union(rect, k->damage[i]);
    k->damage[0] = rect;
    k->damage_count = 1;
    k->damage_collapsed = 1;
}

/* Compare relative order only for nodes that appear in both paint lists.
 * A node may still have a visible snapshot entry when a clipped ancestor
 * keeps its entire branch out of the paint list. */
static int same_survivor_order(const rmgui_layout_t *k,
                               const rmgui_layout_snapshot_t *next,
                               const rmgui_layout_snapshot_t *previous)
{
    size_t a = 0, b = 0;
    for (;;) {
        while (a < previous->paint_count &&
               !(k->nodes[previous->paint_order[a]].flags & RMGUI__LAYOUT_FLAG_PAINT_NEXT))
            ++a;
        while (b < next->paint_count &&
               !(k->nodes[next->paint_order[b]].flags & RMGUI__LAYOUT_FLAG_PAINT_PREVIOUS))
            ++b;
        if (a == previous->paint_count || b == next->paint_count)
            return a == previous->paint_count && b == next->paint_count;
        if (previous->paint_order[a++] != next->paint_order[b++])
            return 0;
    }
}

static void publish_damage(rmgui_layout_t *k, const rmgui_layout_snapshot_t *next,
                            const rmgui_layout_snapshot_t *previous)
{
    const unsigned membership = RMGUI__LAYOUT_FLAG_PAINT_PREVIOUS | RMGUI__LAYOUT_FLAG_PAINT_NEXT;
    const int rebuilt = k->order_dirty && !k->full_sync;
    int full_damage = k->full_sync;
    size_t i;
    k->damage_count = 0;
    k->damage_collapsed = 0;
    if (rebuilt) {
        for (i = 0; i < previous->paint_count; ++i)
            k->nodes[previous->paint_order[i]].flags |= RMGUI__LAYOUT_FLAG_PAINT_PREVIOUS;
        for (i = 0; i < next->paint_count; ++i)
            k->nodes[next->paint_order[i]].flags |= RMGUI__LAYOUT_FLAG_PAINT_NEXT;
        full_damage = !same_survivor_order(k, next, previous);
    }
    if (full_damage) {
        for (i = 0; i < previous->node_count; ++i)
            damage_add(k, previous->nodes[i].visual_bounds);
        for (i = 0; i < next->node_count; ++i)
            damage_add(k, next->nodes[i].visual_bounds);
    } else {
        for (i = 0; i < k->changed_count; ++i) {
            size_t index = k->changed[i];
            const rmgui_layout_snapshot_node_t *old = &previous->nodes[index];
            const rmgui_layout_snapshot_node_t *node = &next->nodes[index];
            unsigned flags = k->nodes[index].flags;
            if (rebuilt && (flags & membership) != membership)
                continue; /* paint list entries and exits are handled below */
            if ((flags & RMGUI__LAYOUT_FLAG_DAMAGE) ||
                memcmp(old, node, offsetof(rmgui_layout_snapshot_node_t, parent)) != 0) {
                damage_add(k, old->visual_bounds);
                damage_add(k, node->visual_bounds);
            }
        }
    }
    if (rebuilt) {
        for (i = 0; i < next->paint_count; ++i) {
            size_t index = next->paint_order[i];
            uint8_t *flags = &k->nodes[index].flags;
            if ((*flags & membership) == RMGUI__LAYOUT_FLAG_PAINT_NEXT) {
                if (!full_damage)
                    damage_add(k, next->nodes[index].visual_bounds);
                *flags &= (uint8_t)~membership;
            }
        }
        for (i = 0; i < previous->paint_count; ++i) {
            size_t index = previous->paint_order[i];
            uint8_t *flags = &k->nodes[index].flags;
            if (!full_damage && (*flags & membership) == RMGUI__LAYOUT_FLAG_PAINT_PREVIOUS)
                damage_add(k, previous->nodes[index].visual_bounds);
            *flags &= (uint8_t)~membership;
        }
    }
    for (i = 0; i < k->changed_count; ++i)
        k->nodes[k->changed[i]].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_DAMAGE;
}

int rmgui__layout_publish(rmgui_layout_t *k, size_t root, rmgui_rect_t bounds)
{
    rmgui_layout_snapshot_t *s = rmgui__layout_back(k);
    rmgui_layout_snapshot_t *front = &k->snapshots[k->front];
    size_t i;
    s->generation = front->generation + 1u;
    if (s->generation == 0)
        s->generation = 1;
    s->root = root;
    s->node_count = k->node_count;
    s->bounds = bounds;
    if (k->order_dirty) {
        s->paint_count = 0;
        s->overlay_count = 0;
        if (publish_overlays(k, s) != 0 || paint_order_collect(k, s, (int)root, 1) != 0)
            return -1;
        for (i = 0; i < s->overlay_count; ++i)
            if (paint_order_collect(k, s, s->overlay_layers[i].node, 1) != 0)
                return -1;
    } else {
        s->paint_count = front->paint_count;
        s->overlay_count = front->overlay_count;
    }
    publish_damage(k, s, front);
    if (!k->order_dirty) {
        uint32_t *paint = s->paint_order;
        rmgui_layout_overlay_layer_t *layers = s->overlay_layers;
        s->paint_order = front->paint_order;
        s->overlay_layers = front->overlay_layers;
        front->paint_order = paint;
        front->overlay_layers = layers;
    }
    for (i = 0; i < k->changed_count; ++i) {
        size_t index = k->changed[i];
        front->nodes[index] = s->nodes[index];
        k->nodes[index].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_QUEUED;
    }
    k->changed_count = 0;
    k->full_sync = k->order_dirty = 0;
    k->front ^= 1u;
    return 0;
}

const rmgui_layout_snapshot_t *rmgui_layout_snapshot(const rmgui_layout_t *k)
{
    if (!k || k->snapshots[k->front].generation == 0)
        return NULL;
    return &k->snapshots[k->front];
}

const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_node(const rmgui_layout_t *k,
                                                               size_t index)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(k);
    if (!s || index >= s->node_count)
        return NULL;
    return &s->nodes[index];
}
