/* uk_query.c — read-only queries, hit testing and the standalone scroll
 * model (#876).
 *
 * Responsibility: pixel-center rounded contour and layout containment,
 * frontmost overlay resolution, retained-tree hit testing, grid/scroll
 * side-table declaration and state access, wheel/keyboard scrolling
 * clamped against the last arrangement, scrollbar hit-testing through the
 * kernel, and the standalone uk_scroll_model_* operations shared by
 * kernel-backed and host-painted panes (their declarations live in
 * uk_scroll.h; there is no uk_scroll.c unit — ratified in #876).
 *
 * State/authority owner: none at file scope. Scroll offsets and viewports
 * live in rmgui_layout_t's side tables or the caller's rmgui_scroll_t.
 *
 * Dependencies: libc only, the node bookkeeping through the family seam.
 *
 * Boundary: library-side (rmgui), query-only — nothing here mutates
 * declarations; offset moves report whether the offset actually moved so
 * a caller can gate repaint on real movement (#386).
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "layout_internal.h"

#include <string.h>

int rmgui_layout_grid_declare(rmgui_layout_t *k, const rmgui_layout_grid_t *grid, uint16_t *handle) {
    size_t i;
    if (!k || !grid || k->grid_count == RMGUI_LAYOUT_MAX_GRIDS ||
        grid->column_count == 0 || grid->column_count > RMGUI_LAYOUT_GRID_MAX_COLUMNS ||
        grid->column_gap < 0 || grid->row_gap < 0) return -1;
    for (i = 0; i < grid->column_count; ++i)
        if (grid->columns[i].kind > RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE || grid->columns[i].value < 0)
            return -1;
    k->grids[k->grid_count] = *grid;
    k->grid_count++;
    if (handle) *handle = (uint16_t)k->grid_count;
    return 0;
}

int rmgui_layout_scroll_declare(rmgui_layout_t *k, uint64_t state_key,
                      const rmgui_scroll_t *declaration, uint16_t *handle) {
    size_t i;
    rmgui_scroll_t *slot;
    if (!k || !declaration || state_key == 0 ||
        declaration->axes > RMGUI_SCROLL_AXES_BOTH ||
        declaration->scrollbar > RMGUI_SCROLL_VISIBILITY_HIDDEN ||
        declaration->thickness < 0) return -1;
    for (i = 0; i < k->scroll_count; ++i)
        if (k->scrolls[i].key == state_key) break;
    if (i == k->scroll_count) {
        if (k->scroll_count == RMGUI_LAYOUT_MAX_SCROLLS) return -1;
        memset(&k->scrolls[i], 0, sizeof(k->scrolls[i]));
        k->scrolls[i].key = state_key;
        k->scroll_count++;
    }
    /* Declaration fields are replaced on every rebuild; the retained offsets
     * keyed by `state_key` are deliberately not. */
    slot = &k->scrolls[i];
    slot->axes = declaration->axes;
    slot->scrollbar = declaration->scrollbar;
    slot->thickness = declaration->thickness;
    if (handle) *handle = (uint16_t)(i + 1);
    return 0;
}

rmgui_scroll_t *rmgui_layout_scroll_state(rmgui_layout_t *k, uint16_t handle) {
    if (!k || handle == 0 || handle > k->scroll_count) return NULL;
    return &k->scrolls[handle - 1];
}

int rmgui_layout_contains(const rmgui_layout_snapshot_node_t *n, int x, int y) {
    return n && n->visible && rmgui_rect_contains_rounded(n->rect, n->corner_radius, x, y) &&
        x >= n->clip.x && y >= n->clip.y &&
        x < n->clip.x + n->clip.w && y < n->clip.y + n->clip.h;
}

/* Later siblings paint over earlier ones, so the last matching subtree wins. */
static const rmgui_layout_node_t *hit(const rmgui_layout_t *k, int idx, int x, int y,
                            int depth) {
    const rmgui_layout_node_t *n, *result = NULL;
    const rmgui_layout_snapshot_node_t *layout;
    int child, guard = 0;
    if (idx < 0 || (size_t)idx >= k->node_count ||
        (size_t)idx >= k->layout_snapshot.node_count ||
        depth > RMGUI_LAYOUT_MAX_DEPTH)
        return NULL;
    n = &k->nodes[idx];
    layout = &k->layout_snapshot.nodes[idx];
    if (layout->id != n->id || !layout->visible ||
        !rmgui_rect_contains_rounded(layout->rect,0,x,y) ||
        !rmgui_rect_contains_rounded(layout->clip,0,x,y)) return NULL;
    for (child = n->first_child; child >= 0;
         child = k->nodes[child].next_sibling) {
        const rmgui_layout_node_t *found;
        if ((size_t)child >= k->node_count || ++guard > RMGUI_LAYOUT_MAX_NODES) break;
        if (k->nodes[child].overlay) continue;
        found = hit(k, child, x, y, depth + 1);
        if (found != NULL) result = found;
    }
    return result != NULL ? result : rmgui_layout_contains(layout,x,y) ? n : NULL;
}

const rmgui_layout_overlay_layer_t *rmgui_layout_overlay_front(
    const rmgui_layout_snapshot_t *snapshot)
{
    if (!snapshot) return NULL;
    for (size_t i=snapshot->overlay_count;i>0;--i)
        if (snapshot->overlay_layers[i-1].mode!=RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP)
            return &snapshot->overlay_layers[i-1];
    return NULL;
}

const rmgui_layout_node_t *rmgui_layout_hit_test(const rmgui_layout_t *k, size_t root, int x, int y) {
    if (!k || k->layout_snapshot.generation == 0) return NULL;
    const rmgui_layout_overlay_layer_t *front=rmgui_layout_overlay_front(&k->layout_snapshot);
    return hit(k,front ? (int)front->node : (int)root,x,y,0);
}

static void scroll_dependency_dirty(rmgui_layout_t *k, uint16_t handle)
{
    uint64_t revision = rmgui__layout_revision_next(k);
    size_t i;
    for (i = 0; i < k->node_count; ++i) {
        if (k->nodes[i].scroll != handle)
            continue;
        rmgui__layout_mark(k, i, RMGUI_LAYOUT_DIRTY_ARRANGE | RMGUI_LAYOUT_DIRTY_PAINT,
                  revision);
        rmgui__layout_mark_descendants(k, i,
                              RMGUI_LAYOUT_DIRTY_ARRANGE | RMGUI_LAYOUT_DIRTY_PAINT,
                              revision);
    }
}

int rmgui_layout_scroll_by(rmgui_layout_t *k, uint16_t handle, int dx, int dy) {
    rmgui_scroll_t *scroll = rmgui_layout_scroll_state(k, handle);
    int old_x, old_y;
    long long requested_x, requested_y;
    int max_x, max_y;
    if (scroll == NULL)
        return -1;
    old_x = scroll->offset_x;
    old_y = scroll->offset_y;
    max_x = rmgui__layout_nonneg(scroll->content_w - scroll->viewport_w);
    max_y = rmgui_scroll_max_offset(scroll);
    requested_x = (long long)old_x + dx;
    requested_y = (long long)old_y + dy;
    scroll->offset_x = requested_x < 0 ? 0
        : requested_x > max_x ? max_x : (int)requested_x;
    scroll->offset_y = requested_y < 0 ? 0
        : requested_y > max_y ? max_y : (int)requested_y;
    if (scroll->offset_x != old_x || scroll->offset_y != old_y)
        scroll_dependency_dirty(k, handle);
    return 0;
}

int rmgui_layout_scroll_pointer(rmgui_layout_t *k, size_t node_index, int x, int y) {
    const rmgui_layout_node_t *node = rmgui_layout_node_get(k, node_index);
    rmgui_scroll_t *scroll;
    int old_x, old_y, result;
    if (node == NULL || node->kind != RMGUI_LAYOUT_NODE_KIND_SCROLL)
        return -1;
    scroll = rmgui_layout_scroll_state(k, node->scroll);
    if (scroll == NULL)
        return 0;
    old_x = scroll->offset_x;
    old_y = scroll->offset_y;
    result = rmgui_scroll_pointer(scroll, x, y, 1, 0);
    if (scroll->offset_x != old_x || scroll->offset_y != old_y)
        scroll_dependency_dirty(k, node->scroll);
    return result;
}

int rmgui_layout_overlay_declare(rmgui_layout_t *k, const rmgui_layout_overlay_t *overlay,
                       uint16_t *handle) {
    if (!k || !overlay || k->overlay_count == RMGUI_LAYOUT_MAX_OVERLAYS ||
        overlay->mode > RMGUI_LAYOUT_OVERLAY_MODE_MODAL ||
        overlay->placement > RMGUI_LAYOUT_PLACE_BEFORE ||
        overlay->desktop < 0 || overlay->desktop > 1 ||
        (overlay->desktop && !overlay->anchor_id)) return -1;
    k->overlays[k->overlay_count] = *overlay;
    k->overlay_count++;
    if (handle) *handle = (uint16_t)k->overlay_count;
    return 0;
}
