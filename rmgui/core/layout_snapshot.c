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

void rmgui__layout_snapshot_sync(rmgui_layout_t *k)
{
    const rmgui_layout_snapshot_t *front = &k->snapshots[k->front];
    rmgui_layout_snapshot_t *back = rmgui__layout_back(k);
    size_t i, kept = front->node_count < k->node_count ? front->node_count : k->node_count;
    memcpy(back->nodes, front->nodes, kept * sizeof back->nodes[0]);
    for (i = 0; i < k->node_count; ++i)
        if (i >= kept || (k->nodes[i].dirty & RMGUI__LAYOUT_DIRTY_ARRANGE))
            reset_entry(&back->nodes[i], k->nodes[i].id);
    for (i = 0; i < k->node_count; ++i) {
        rmgui_layout_entry_t *entry = &k->nodes[i];
        unsigned bank = 1u - k->front;
        if (entry->text_flow_valid && entry->text_flow_bank != bank) {
            memcpy(entry->text_lines[bank],
                   entry->text_lines[entry->text_flow_bank],
                   entry->text_line_count * sizeof(rmgui_text_line_t));
            entry->text_flow_bank = (uint8_t)bank;
        }
        if (back->nodes[i].text_lines)
            back->nodes[i].text_lines = entry->text_lines[bank];
    }
}

/* Preorder walk over links, never ascending above `idx`. */
void rmgui__layout_hide_subtree(rmgui_layout_t *k, size_t idx)
{
    rmgui_layout_snapshot_t *back = rmgui__layout_back(k);
    int node = (int)idx;
    while (node >= 0) {
        rmgui_layout_entry_t *e = &k->nodes[node];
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

static int paint_order_collect(const rmgui_layout_t *k, rmgui_layout_snapshot_t *s,
                               int node, int admit_overlay)
{
    int child;
    if (!s->nodes[node].visible || (!admit_overlay && k->nodes[node].overlay))
        return 0;
    if (s->paint_count == RMGUI_LAYOUT_MAX_NODES)
        return -1;
    s->paint_order[s->paint_count++] = (uint16_t)node;
    for (int raised = 0; raised != 2; ++raised)
        for (child = k->nodes[node].first_child; child >= 0;
             child = k->nodes[child].next_sibling)
            if (k->nodes[child].visual.raise == (unsigned)raised &&
                paint_order_collect(k, s, child, 0) != 0)
                return -1;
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
        if (s->overlay_count == RMGUI_LAYOUT_MAX_OVERLAYS)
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
        layer->node = (uint16_t)i;
        layer->mode = decl->mode;
        layer->depth = 0;
        if (parent >= 0) {
            size_t p;
            for (p = 0; p + 1u < s->overlay_count; ++p)
                if (s->overlay_layers[p].node == (uint16_t)parent)
                    break;
            if (p + 1u == s->overlay_count)
                return -1;
            layer->depth = (uint16_t)(s->overlay_layers[p].depth + 1u);
        }
    }
    return 0;
}

int rmgui__layout_publish(rmgui_layout_t *k, size_t root, rmgui_rect_t bounds)
{
    rmgui_layout_snapshot_t *s = rmgui__layout_back(k);
    const rmgui_layout_snapshot_t *front = &k->snapshots[k->front];
    size_t i;
    s->generation = front->generation + 1u;
    if (s->generation == 0)
        s->generation = 1;
    s->root = root;
    s->node_count = k->node_count;
    s->bounds = bounds;
    s->paint_count = 0;
    s->overlay_count = 0;
    if (publish_overlays(k, s) != 0 || paint_order_collect(k, s, (int)root, 1) != 0)
        return -1;
    for (i = 0; i < s->overlay_count; ++i)
        if (paint_order_collect(k, s, s->overlay_layers[i].node, 1) != 0)
            return -1;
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
