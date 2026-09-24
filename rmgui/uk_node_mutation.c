/* uk_node_mutation.c — structural mutation of the retained tree (#876).
 *
 * Responsibility: uk_node_children_splice and uk_node_remove — staged
 * graph surgery that validates the complete proposed graph before the live
 * arena changes, detaches inserted nodes atomically, compacts and remaps
 * after removal, and remembers the pre-mutation footprint.
 *
 * State/authority owner: THE single BSS owner of the mutation scratch —
 * g_mutation_nodes, g_mutation_dependencies, g_mutation_map,
 * g_mutation_mark, g_mutation_snapshot are defined here and nowhere else;
 * no other unit reads them (uk_kernel_internal.h deliberately does not
 * declare them).
 *
 * Dependencies: libc only, uk_node.c's primitives and dirty helpers
 * through the family seam.
 *
 * Boundary: library-side (rmgui); mutation is serialized against
 * arrangement through the kernel's revision stamps, not locks.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876), BSS group included.
 */

#include "uk_kernel_internal.h"

#include <limits.h>
#include <string.h>

static uk_node_t g_mutation_nodes[UK_MAX_NODES];
static uk_node_dependency_t g_mutation_dependencies[UK_MAX_NODES];
static int g_mutation_map[UK_MAX_NODES];
static unsigned char g_mutation_mark[UK_MAX_NODES];
static uk_layout_snapshot_t g_mutation_snapshot;

static int mutation_checkpoint(uk_kernel_t *k)
{
    return k->work_check ? k->work_check(k->work_userdata) : 0;
}

static int graph_valid(uk_kernel_t *k, const uk_node_t *nodes, size_t count)
{
    unsigned char seen[UK_MAX_NODES];
    size_t i, j;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < count; ++i) {
        const uk_node_t *node = &nodes[i];
        if (mutation_checkpoint(k) || !node->id ||
            node->kind >= UK_NODE_KIND_COUNT || !node->owner ||
            (node->parent < -1 || (node->parent >= 0 &&
                                  (size_t)node->parent >= count)) ||
            (node->first_child < -1 || (node->first_child >= 0 &&
                                       (size_t)node->first_child >= count)) ||
            (node->next_sibling < -1 || (node->next_sibling >= 0 &&
                                        (size_t)node->next_sibling >= count)))
            return 0;
        for (j = 0; j < i; ++j)
            if (nodes[j].id == node->id)
                return 0;
    }
    for (i = 0; i < count; ++i) {
        int child = nodes[i].first_child;
        unsigned fanout = 0;
        while (child >= 0) {
            if ((size_t)child >= count || ++fanout > UK_MAX_BOX_CHILDREN ||
                nodes[child].parent != (int)i || seen[child])
                return 0;
            seen[child] = 1;
            child = nodes[child].next_sibling;
        }
    }
    for (i = 0; i < count; ++i) {
        int parent = nodes[i].parent;
        unsigned depth = 0;
        if ((parent >= 0) != (seen[i] != 0))
            return 0;
        while (parent >= 0) {
            if ((size_t)parent >= count || ++depth > UK_MAX_DEPTH)
                return 0;
            parent = nodes[parent].parent;
        }
    }
    return 1;
}

static void remember_old_footprint(uk_kernel_t *k, size_t index)
{
    const uk_layout_node_t *layout;
    uk_rect_t affected;
    long long right, bottom, old_right, old_bottom;
    if (k->old_footprint_full)
        return;
    if (index >= k->layout_snapshot.node_count)
        return;
    layout = &k->layout_snapshot.nodes[index];
    if (!layout->visible)
        return;
    /* Paint overhang is not kernel-owned, so the inherited clip is the safe
     * affected-surface footprint for structural mutation. */
    affected = layout->clip.w > 0 && layout->clip.h > 0
        ? layout->clip : layout->rect;
    if (!k->old_footprint_valid) {
        k->old_footprint = affected;
        k->old_footprint_valid = 1;
        return;
    }
    right = (long long)affected.x + affected.w;
    bottom = (long long)affected.y + affected.h;
    old_right = (long long)k->old_footprint.x + k->old_footprint.w;
    old_bottom = (long long)k->old_footprint.y + k->old_footprint.h;
    if (affected.x < k->old_footprint.x)
        k->old_footprint.x = affected.x;
    if (affected.y < k->old_footprint.y)
        k->old_footprint.y = affected.y;
    if (right < old_right) right = old_right;
    if (bottom < old_bottom) bottom = old_bottom;
    if (right - k->old_footprint.x > INT_MAX ||
        bottom - k->old_footprint.y > INT_MAX) {
        k->old_footprint_full = 1;
        return;
    }
    k->old_footprint.w = right > k->old_footprint.x
        ? (int)(right - k->old_footprint.x) : 0;
    k->old_footprint.h = bottom > k->old_footprint.y
        ? (int)(bottom - k->old_footprint.y) : 0;
}

static int staged_detach(uk_node_t *nodes, size_t count, size_t child)
{
    int parent = nodes[child].parent;
    int current, previous = -1;
    unsigned guard = 0;
    if (parent < 0) {
        nodes[child].next_sibling = -1;
        return 0;
    }
    if ((size_t)parent >= count)
        return -1;
    current = nodes[parent].first_child;
    while (current >= 0 && (size_t)current < count &&
           guard++ < UK_MAX_NODES) {
        if ((size_t)current == child) {
            if (previous < 0)
                nodes[parent].first_child = nodes[current].next_sibling;
            else
                nodes[previous].next_sibling = nodes[current].next_sibling;
            nodes[child].parent = -1;
            nodes[child].next_sibling = -1;
            return 0;
        }
        previous = current;
        current = nodes[current].next_sibling;
    }
    return -1;
}

int uk_node_children_splice(uk_kernel_t *k, size_t slot, size_t parent,
                            size_t offset, size_t remove_count,
                            const size_t *insert, size_t insert_count)
{
    int original[UK_MAX_BOX_CHILDREN];
    int result[UK_MAX_BOX_CHILDREN];
    size_t original_count = 0, result_count = 0, i, j;
    int changed = 0;
    uint64_t revision;
    if (!k || slot >= UK_MAX_PACKAGES || !uk_package_is_enabled(k, slot) ||
        parent >= k->node_count ||
        k->nodes[parent].owner != (uint16_t)(slot + 1) ||
        insert_count > UK_MAX_BOX_CHILDREN ||
        (insert_count && !insert) ||
        !graph_valid(k, k->nodes, k->node_count))
        return -1;
    for (int child = k->nodes[parent].first_child; child >= 0;
         child = k->nodes[child].next_sibling) {
        if (original_count == UK_MAX_BOX_CHILDREN)
            return -1;
        original[original_count++] = child;
    }
    if (offset > original_count || remove_count > original_count - offset)
        return -1;
    for (i = offset; i < offset + remove_count; ++i)
        if (k->nodes[original[i]].owner != (uint16_t)(slot + 1))
            return -1;
    for (i = 0; i < insert_count; ++i) {
        if (insert[i] >= k->node_count || insert[i] == parent ||
            k->nodes[insert[i]].owner != (uint16_t)(slot + 1) ||
            (k->nodes[insert[i]].parent >= 0 &&
             k->nodes[k->nodes[insert[i]].parent].owner !=
                 (uint16_t)(slot + 1)))
            return -1;
        for (j = 0; j < i; ++j)
            if (insert[j] == insert[i])
                return -1;
    }
    memcpy(g_mutation_nodes, k->nodes,
           k->node_count * sizeof g_mutation_nodes[0]);
    for (i = offset; i < offset + remove_count; ++i)
        if (staged_detach(g_mutation_nodes, k->node_count,
                          (size_t)original[i]) != 0)
            return -1;
    for (i = 0; i < insert_count; ++i)
        if (staged_detach(g_mutation_nodes, k->node_count, insert[i]) != 0)
            return -1;
    for (i = 0; i < offset; ++i) {
        for (j = 0; j < insert_count && insert[j] != (size_t)original[i]; ++j)
            ;
        if (j == insert_count)
            result[result_count++] = original[i];
    }
    for (i = 0; i < insert_count; ++i)
        result[result_count++] = (int)insert[i];
    for (i = offset + remove_count; i < original_count; ++i) {
        for (j = 0; j < insert_count && insert[j] != (size_t)original[i]; ++j)
            ;
        if (j == insert_count)
            result[result_count++] = original[i];
    }
    if (result_count > UK_MAX_BOX_CHILDREN)
        return -1;
    g_mutation_nodes[parent].first_child =
        result_count ? result[0] : -1;
    for (i = 0; i < result_count; ++i) {
        g_mutation_nodes[result[i]].parent = (int)parent;
        g_mutation_nodes[result[i]].next_sibling =
            i + 1 < result_count ? result[i + 1] : -1;
    }
    for (i = 0; i < k->node_count; ++i)
        if (k->nodes[i].parent != g_mutation_nodes[i].parent ||
            k->nodes[i].first_child != g_mutation_nodes[i].first_child ||
            k->nodes[i].next_sibling != g_mutation_nodes[i].next_sibling) {
            changed = 1;
            break;
        }
    if (!graph_valid(k, g_mutation_nodes, k->node_count) ||
        mutation_checkpoint(k))
        return -1;
    if (!changed) {
        k->tracked_mutations = 1;
        return 0;
    }
    for (i = offset; i < offset + remove_count; ++i)
        remember_old_footprint(k, (size_t)original[i]);
    for (i = 0; i < insert_count; ++i)
        remember_old_footprint(k, insert[i]);
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].parent = g_mutation_nodes[i].parent;
        k->nodes[i].first_child = g_mutation_nodes[i].first_child;
        k->nodes[i].next_sibling = g_mutation_nodes[i].next_sibling;
    }
    revision = uk_node_revision_next(k);
    for (i = 0; i < k->node_count; ++i)
        uk_node_mark(k, i, UK_NODE_DIRTY_ALL, revision);
    k->tracked_mutations = 1;
    k->node_work.changed_nodes++;
    k->node_work.metadata_copies += k->node_count;
    k->node_work.structural_remaps += k->node_count;
    return 0;
}

static int remap_sibling(const uk_node_t *nodes, size_t count,
                         const int *map, int old)
{
    unsigned guard = 0;
    while (old >= 0 && (size_t)old < count && map[old] < 0 &&
           guard++ < UK_MAX_NODES)
        old = nodes[old].next_sibling;
    return old >= 0 && (size_t)old < count ? map[old] : -1;
}

static void snapshot_remap_after_remove(uk_kernel_t *k, size_t old_count)
{
    size_t i;
    if (!k->layout_snapshot.generation)
        return;
    if (k->layout_snapshot.root >= old_count ||
        g_mutation_map[k->layout_snapshot.root] < 0) {
        memset(&k->layout_snapshot, 0, sizeof k->layout_snapshot);
        return;
    }
    g_mutation_snapshot = k->layout_snapshot;
    g_mutation_snapshot.generation++;
    if (!g_mutation_snapshot.generation)
        g_mutation_snapshot.generation = 1;
    g_mutation_snapshot.root =
        (size_t)g_mutation_map[k->layout_snapshot.root];
    g_mutation_snapshot.node_count = k->node_count;
    for (i = 0; i < old_count; ++i)
        if (g_mutation_map[i] >= 0)
            g_mutation_snapshot.nodes[g_mutation_map[i]] =
                k->layout_snapshot.nodes[i];
    g_mutation_snapshot.paint_count = 0;
    for (i = 0; i < k->layout_snapshot.paint_count; ++i) {
        size_t old = k->layout_snapshot.paint_order[i];
        if (old < old_count && g_mutation_map[old] >= 0)
            g_mutation_snapshot.paint_order[g_mutation_snapshot.paint_count++] =
                (size_t)g_mutation_map[old];
    }
    g_mutation_snapshot.overlay_count = 0;
    for (i = 0; i < k->layout_snapshot.overlay_count; ++i) {
        uk_overlay_layer_t layer = k->layout_snapshot.overlay_layers[i];
        if (layer.node >= old_count || g_mutation_map[layer.node] < 0)
            continue;
        layer.node = (size_t)g_mutation_map[layer.node];
        g_mutation_snapshot.overlay_layers[
            g_mutation_snapshot.overlay_count++] = layer;
    }
    k->layout_snapshot = g_mutation_snapshot;
}

int uk_node_remove(uk_kernel_t *k, size_t slot, size_t index)
{
    size_t old_count, removed = 0, i, out = 0;
    uint64_t revision;
    if (!k || slot >= UK_MAX_PACKAGES || !uk_package_is_enabled(k, slot) ||
        index >= k->node_count ||
        k->nodes[index].owner != (uint16_t)(slot + 1) ||
        !graph_valid(k, k->nodes, k->node_count))
        return -1;
    old_count = k->node_count;
    memset(g_mutation_mark, 0, old_count);
    g_mutation_mark[index] = 1;
    for (i = 0; i < old_count; ++i) {
        size_t j;
        for (j = 0; j < old_count; ++j)
            if (!g_mutation_mark[j] && k->nodes[j].parent >= 0 &&
                g_mutation_mark[k->nodes[j].parent])
                g_mutation_mark[j] = 1;
    }
    for (i = 0; i < old_count; ++i) {
        if (mutation_checkpoint(k))
            return -1;
        if (g_mutation_mark[i]) {
            if (k->nodes[i].owner != (uint16_t)(slot + 1))
                return -1;
            g_mutation_map[i] = -1;
            removed++;
        } else {
            g_mutation_map[i] = (int)out++;
        }
    }
    if (!removed || k->packages[slot].used.nodes < removed ||
        mutation_checkpoint(k))
        return -1;
    for (i = 0; i < old_count; ++i) {
        int mapped;
        if (g_mutation_map[i] < 0)
            continue;
        mapped = g_mutation_map[i];
        g_mutation_nodes[mapped] = k->nodes[i];
        g_mutation_dependencies[mapped] = k->node_dependencies[i];
        g_mutation_nodes[mapped].parent = k->nodes[i].parent >= 0
            ? g_mutation_map[k->nodes[i].parent] : -1;
        g_mutation_nodes[mapped].first_child =
            remap_sibling(k->nodes, old_count, g_mutation_map,
                          k->nodes[i].first_child);
        g_mutation_nodes[mapped].next_sibling =
            remap_sibling(k->nodes, old_count, g_mutation_map,
                          k->nodes[i].next_sibling);
    }
    if (!graph_valid(k, g_mutation_nodes, out) || mutation_checkpoint(k))
        return -1;
    for (i = 0; i < old_count; ++i)
        if (g_mutation_mark[i])
            remember_old_footprint(k, i);
    memcpy(k->nodes, g_mutation_nodes, out * sizeof k->nodes[0]);
    memcpy(k->node_dependencies, g_mutation_dependencies,
           out * sizeof k->node_dependencies[0]);
    k->node_count = out;
    if (k->focus_node) {
        size_t old_focus = k->focus_node - 1;
        k->focus_node = old_focus < old_count &&
                        g_mutation_map[old_focus] >= 0
            ? (size_t)g_mutation_map[old_focus] + 1 : 0;
    }
    snapshot_remap_after_remove(k, old_count);
    k->packages[slot].used.nodes -= removed;
    memset(&k->node_dirty, 0, sizeof k->node_dirty);
    revision = uk_node_revision_next(k);
    for (i = 0; i < k->node_count; ++i)
        uk_node_mark(k, i, UK_NODE_DIRTY_ALL, revision);
    k->tracked_mutations = 1;
    k->node_work.changed_nodes++;
    k->node_work.metadata_copies += out;
    k->node_work.structural_remaps += old_count;
    return 0;
}
