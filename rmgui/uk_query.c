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
 * live in uk_kernel_t's side tables or the caller's uk_scroll_t.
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

#include "uk_kernel_internal.h"

#include <string.h>

int uk_grid_declare(uk_kernel_t *k, const uk_grid_t *grid, uint16_t *handle) {
    size_t i;
    if (!k || !grid || k->grid_count == UK_MAX_GRIDS ||
        grid->column_count == 0 || grid->column_count > UK_GRID_MAX_COLUMNS ||
        grid->column_gap < 0 || grid->row_gap < 0) return -1;
    for (i = 0; i < grid->column_count; ++i)
        if (grid->columns[i].kind > UK_GRID_FLEXIBLE || grid->columns[i].value < 0)
            return -1;
    k->grids[k->grid_count] = *grid;
    k->grid_count++;
    if (handle) *handle = (uint16_t)k->grid_count;
    return 0;
}

int uk_scroll_declare(uk_kernel_t *k, uint64_t state_key,
                      const uk_scroll_t *declaration, uint16_t *handle) {
    size_t i;
    uk_scroll_t *slot;
    if (!k || !declaration || state_key == 0 ||
        declaration->axes > UK_SCROLL_BOTH ||
        declaration->scrollbar > UK_SCROLLBAR_HIDDEN ||
        declaration->thickness < 0) return -1;
    for (i = 0; i < k->scroll_count; ++i)
        if (k->scrolls[i].key == state_key) break;
    if (i == k->scroll_count) {
        if (k->scroll_count == UK_MAX_SCROLLS) return -1;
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

uk_scroll_t *uk_scroll_state(uk_kernel_t *k, uint16_t handle) {
    if (!k || handle == 0 || handle > k->scroll_count) return NULL;
    return &k->scrolls[handle - 1];
}

int uk_rounded_contains(uk_rect_t box, int radius, int x, int y) {
    if (x < box.x || y < box.y || x >= box.x + box.w || y >= box.y + box.h) return 0;
    radius = uk_clamp_int(radius, 0, 64);
    if (radius > box.w / 2) radius = box.w / 2;
    if (radius > box.h / 2) radius = box.h / 2;
    int dx = x - box.x, dy = y - box.y;
    if (dx >= box.w / 2) dx = box.w - 1 - dx;
    if (dy >= box.h / 2) dy = box.h - 1 - dy;
    if (dx >= radius || dy >= radius) return 1;
    dx = 2 * (radius - dx) - 1; dy = 2 * (radius - dy) - 1;
    return dx * dx + dy * dy <= 4 * radius * radius;
}
int uk_layout_contains(const uk_layout_node_t *n, int x, int y) {
    return n && n->visible && uk_rounded_contains(n->rect, n->corner_radius, x, y) &&
        x >= n->clip.x && y >= n->clip.y &&
        x < n->clip.x + n->clip.w && y < n->clip.y + n->clip.h;
}

/* Later siblings paint over earlier ones, so the last matching subtree wins. */
static const uk_node_t *hit(const uk_kernel_t *k, int idx, int x, int y,
                            int depth) {
    const uk_node_t *n, *result = NULL;
    const uk_layout_node_t *layout;
    int child, guard = 0;
    if (idx < 0 || (size_t)idx >= k->node_count ||
        (size_t)idx >= k->layout_snapshot.node_count ||
        depth > UK_MAX_DEPTH)
        return NULL;
    n = &k->nodes[idx];
    layout = &k->layout_snapshot.nodes[idx];
    if (layout->id != n->id || !layout->visible ||
        !uk_rounded_contains(layout->rect,0,x,y) ||
        !uk_rounded_contains(layout->clip,0,x,y)) return NULL;
    for (child = n->first_child; child >= 0;
         child = k->nodes[child].next_sibling) {
        const uk_node_t *found;
        if ((size_t)child >= k->node_count || ++guard > UK_MAX_NODES) break;
        if (k->nodes[child].overlay) continue;
        found = hit(k, child, x, y, depth + 1);
        if (found != NULL) result = found;
    }
    return result != NULL ? result : uk_layout_contains(layout,x,y) ? n : NULL;
}

const uk_overlay_layer_t *uk_overlay_front(
    const uk_layout_snapshot_t *snapshot)
{
    if (!snapshot) return NULL;
    for (size_t i=snapshot->overlay_count;i>0;--i)
        if (snapshot->overlay_layers[i-1].mode!=UK_OVERLAY_TOOLTIP)
            return &snapshot->overlay_layers[i-1];
    return NULL;
}

const uk_node_t *uk_hit_test(const uk_kernel_t *k, size_t root, int x, int y) {
    if (!k || k->layout_snapshot.generation == 0) return NULL;
    const uk_overlay_layer_t *front=uk_overlay_front(&k->layout_snapshot);
    return hit(k,front ? (int)front->node : (int)root,x,y,0);
}

int uk_scroll_model_max_offset(const uk_scroll_t *scroll) {
    return scroll == NULL ? 0 :
           uk_nonneg(scroll->content_h - scroll->viewport_h);
}

void uk_scroll_model_layout(uk_scroll_t *scroll, int content_height,
                            int viewport_height, int track_x, int track_y,
                            int track_height) {
    int max_offset;
    int travel;
    int thumb;
    if (scroll == NULL) return;
    scroll->content_h = uk_nonneg(content_height);
    scroll->viewport_h = uk_nonneg(viewport_height);
    scroll->bar_x = track_x;
    scroll->bar_y = track_y;
    scroll->bar_w = UK_SCROLLBAR_WIDTH;
    scroll->bar_h = uk_nonneg(track_height);
    max_offset = uk_scroll_model_max_offset(scroll);
    scroll->offset_y = uk_clamp_int(scroll->offset_y, 0, max_offset);
    if (max_offset == 0 || scroll->bar_h == 0 ||
        scroll->viewport_h == 0 || scroll->content_h == 0) {
        if (scroll->scrollbar == UK_SCROLLBAR_ALWAYS &&
            scroll->bar_h > 0 && scroll->viewport_h > 0 &&
            scroll->content_h > 0) {
            scroll->thumb_x = track_x;
            scroll->thumb_y = track_y;
            scroll->thumb_w = UK_SCROLLBAR_WIDTH;
            scroll->thumb_h = scroll->bar_h;
            scroll->drag_y = 0;
            return;
        }
        scroll->bar_w = scroll->bar_h = 0;
        scroll->thumb_x = scroll->thumb_y = 0;
        scroll->thumb_w = scroll->thumb_h = 0;
        scroll->drag_y = 0;
        return;
    }
    thumb = (int)((long long)scroll->bar_h * scroll->viewport_h /
                  scroll->content_h);
    if (thumb < UK_SCROLLBAR_MIN_THUMB) thumb = UK_SCROLLBAR_MIN_THUMB;
    if (thumb > scroll->bar_h) thumb = scroll->bar_h;
    travel = scroll->bar_h - thumb;
    scroll->thumb_x = track_x;
    scroll->thumb_y = track_y +
        (int)((long long)travel * scroll->offset_y / max_offset);
    scroll->thumb_w = UK_SCROLLBAR_WIDTH;
    scroll->thumb_h = thumb;
}

int uk_scroll_model_set_offset(uk_scroll_t *scroll, int offset) {
    int previous;
    if (scroll == NULL) return 0;
    previous = scroll->offset_y;
    scroll->offset_y =
        uk_clamp_int(offset, 0, uk_scroll_model_max_offset(scroll));
    uk_scroll_model_layout(scroll, scroll->content_h, scroll->viewport_h,
                           scroll->bar_x, scroll->bar_y, scroll->bar_h);
    return scroll->offset_y != previous;
}

int uk_scroll_model_wheel(uk_scroll_t *scroll, int wheel_y) {
    long long offset;
    if (scroll == NULL) return 0;
    offset = (long long)scroll->offset_y -
             (long long)wheel_y * UK_SCROLL_WHEEL_STEP;
    if (offset < 0) offset = 0;
    if (offset > uk_scroll_model_max_offset(scroll))
        offset = uk_scroll_model_max_offset(scroll);
    return uk_scroll_model_set_offset(scroll, (int)offset);
}

uk_scroll_hit_t uk_scroll_model_hit_test(const uk_scroll_t *scroll,
                                         int x, int y) {
    if (scroll == NULL || scroll->bar_w <= 0 || scroll->bar_h <= 0 ||
        x < scroll->bar_x || x >= scroll->bar_x + scroll->bar_w ||
        y < scroll->bar_y || y >= scroll->bar_y + scroll->bar_h)
        return UK_SCROLL_HIT_NONE;
    if (x >= scroll->thumb_x && x < scroll->thumb_x + scroll->thumb_w &&
        y >= scroll->thumb_y && y < scroll->thumb_y + scroll->thumb_h)
        return UK_SCROLL_HIT_THUMB;
    return UK_SCROLL_HIT_TRACK;
}

int uk_scroll_model_pointer(uk_scroll_t *scroll, int x, int y,
                            int pressed, int held) {
    uk_scroll_hit_t hit;
    int target;
    int travel;
    int max_offset;
    if (scroll == NULL) return 0;
    hit = uk_scroll_model_hit_test(scroll, x, y);
    if (pressed && hit != UK_SCROLL_HIT_NONE) {
        scroll->drag_y = 1;
        scroll->drag_anchor_y = hit == UK_SCROLL_HIT_THUMB
                                    ? y - scroll->thumb_y
                                    : scroll->thumb_h / 2;
    }
    if (!scroll->drag_y) return 0;
    travel = uk_nonneg(scroll->bar_h - scroll->thumb_h);
    max_offset = uk_scroll_model_max_offset(scroll);
    target = uk_clamp_int(y - scroll->bar_y - scroll->drag_anchor_y, 0, travel);
    scroll->offset_y = travel > 0
                           ? (int)((long long)target * max_offset / travel)
                           : 0;
    uk_scroll_model_layout(scroll, scroll->content_h, scroll->viewport_h,
                           scroll->bar_x, scroll->bar_y, scroll->bar_h);
    if (!held) scroll->drag_y = 0;
    return pressed || held;
}

static void scroll_dependency_dirty(uk_kernel_t *k, uint16_t handle)
{
    uint64_t revision = uk_node_revision_next(k);
    size_t i;
    for (i = 0; i < k->node_count; ++i) {
        if (k->nodes[i].scroll != handle)
            continue;
        uk_node_mark(k, i, UK_NODE_DIRTY_ARRANGE | UK_NODE_DIRTY_PAINT,
                  revision);
        uk_node_mark_descendants(k, i,
                              UK_NODE_DIRTY_ARRANGE | UK_NODE_DIRTY_PAINT,
                              revision);
    }
}

int uk_scroll_by(uk_kernel_t *k, uint16_t handle, int dx, int dy) {
    uk_scroll_t *scroll = uk_scroll_state(k, handle);
    int old_x, old_y;
    long long requested_x, requested_y;
    int max_x, max_y;
    if (scroll == NULL)
        return -1;
    old_x = scroll->offset_x;
    old_y = scroll->offset_y;
    max_x = uk_nonneg(scroll->content_w - scroll->viewport_w);
    max_y = uk_scroll_model_max_offset(scroll);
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

int uk_scroll_pointer(uk_kernel_t *k, size_t node_index, int x, int y) {
    const uk_node_t *node = uk_node_get(k, node_index);
    uk_scroll_t *scroll;
    int old_x, old_y, result;
    if (node == NULL || node->kind != UK_NODE_SCROLL)
        return -1;
    scroll = uk_scroll_state(k, node->scroll);
    if (scroll == NULL)
        return 0;
    old_x = scroll->offset_x;
    old_y = scroll->offset_y;
    result = uk_scroll_model_pointer(scroll, x, y, 1, 0);
    if (scroll->offset_x != old_x || scroll->offset_y != old_y)
        scroll_dependency_dirty(k, node->scroll);
    return result;
}
