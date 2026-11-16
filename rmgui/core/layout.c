/* layout.c — kernel lifecycle: initialisation, the text-measure seam and
 * reset. */
#include "layout_internal.h"

#include "font.h"
#include <string.h>

int rmgui_layout_init(rmgui_layout_t *k, const rmgui_layout_storage_t *storage)
{
    rmgui_layout_t next;
    size_t i;
    if (!k || !storage || storage->node_capacity > INT32_MAX ||
        storage->node_capacity > SIZE_MAX / (2u * sizeof(uint32_t)) ||
        storage->grid_capacity > INT32_MAX || storage->scroll_capacity > INT32_MAX ||
        storage->overlay_capacity > INT32_MAX ||
        (storage->node_capacity && (!storage->nodes || !storage->id_index || !storage->changed)) ||
        (storage->grid_capacity && !storage->grids) ||
        (storage->scroll_capacity && (!storage->scrolls || !storage->scroll_binds)) ||
        (storage->overlay_capacity && (!storage->overlays || !storage->overlay_binds)) ||
        (storage->work_capacity && !storage->work) ||
        (storage->text_scratch_capacity && !storage->text_scratch) ||
        ((storage->a11y_records[0] == NULL) != (storage->a11y_records[1] == NULL)) ||
        (storage->a11y_records[0] &&
         storage->a11y_records[0] == storage->a11y_records[1]) ||
        !storage->damage || !storage->damage_capacity)
        return -1;
    for (i = 0; i < 2; ++i)
        if ((storage->node_capacity &&
             (!storage->snapshots[i].nodes || !storage->snapshots[i].paint_order)) ||
            (storage->overlay_capacity && !storage->snapshots[i].overlay_layers))
            return -1;
    memset(&next, 0, sizeof next);
    next.nodes = storage->nodes; next.node_capacity = storage->node_capacity;
    next.changed = storage->changed;
    next.full_sync = next.order_dirty = 1;
    next.id_index = storage->id_index;
    next.grids = storage->grids; next.grid_capacity = storage->grid_capacity;
    next.scrolls = storage->scrolls; next.scroll_binds = storage->scroll_binds;
    next.scroll_capacity = storage->scroll_capacity;
    next.overlays = storage->overlays; next.overlay_binds = storage->overlay_binds;
    next.overlay_capacity = storage->overlay_capacity;
    next.work = storage->work; next.work_capacity = storage->work_capacity;
    next.text_scratch = storage->text_scratch;
    next.text_scratch_capacity = storage->text_scratch_capacity;
    next.damage = storage->damage; next.damage_capacity = storage->damage_capacity;
    for (i = 0; i < 2; ++i) {
        next.snapshots[i].nodes = storage->snapshots[i].nodes;
        next.snapshots[i].paint_order = storage->snapshots[i].paint_order;
        next.snapshots[i].overlay_layers = storage->snapshots[i].overlay_layers;
        next.a11y_records[i] = storage->a11y_records[i];
    }
    next.scale_percent = 100;
    if (next.node_capacity)
        memset(next.id_index, 0, 2u * next.node_capacity * sizeof *next.id_index);
    *k = next;
    return 0;
}

int rmgui_layout_set_scale(rmgui_layout_t *k, int scale_percent)
{
    size_t i;
    if (!k || scale_percent < 1 || scale_percent > 400)
        return -1;
    if (k->scale_percent == scale_percent)
        return 0;
    k->scale_percent = scale_percent;
    for (i = 0; i < k->scroll_count; ++i)
        k->scrolls[i].scale_percent = scale_percent;
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].measure_avail_w = RMGUI__LAYOUT_NO_KEY;
        k->nodes[i].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT |
                             RMGUI__LAYOUT_DIRTY_LAYOUT;
    }
    return 0;
}

void rmgui_layout_set_text_measure(rmgui_layout_t *k, rmgui_text_measure_fn callback,
                                   const void *ud)
{
    size_t i;
    if (!k)
        return;
    k->measure_text = callback;
    k->measure_text_ud = ud;
    k->measure_prefix = callback == rmgui_font_measure_layout ?
        rmgui_font_measure_prefix :
        callback == rmgui_font_metrics_measure_layout ?
        rmgui_font_metrics_measure_prefix : NULL;
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].measure_avail_w = RMGUI__LAYOUT_NO_KEY;
        k->nodes[i].text_flow_valid = 0;
        k->nodes[i].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT |
                             RMGUI__LAYOUT_DIRTY_LAYOUT;
        if (rmgui__layout_is_text_leaf(k->nodes[i].kind))
            k->nodes[i].flags |= RMGUI__LAYOUT_FLAG_DAMAGE;
    }
}

void rmgui_layout_set_text_prefix(rmgui_layout_t *k, rmgui_text_prefix_fn prefix)
{
    if (!k)
        return;
    rmgui_layout_set_text_measure(k, k->measure_text, k->measure_text_ud);
    k->measure_prefix = prefix;
}

void rmgui_layout_reset(rmgui_layout_t *k)
{
    size_t i;
    if (!k)
        return;
    k->node_count = 0;
    k->grid_count = 0;
    k->overlay_count = 0;
    k->focus_node = 0;
    k->full_sync = k->order_dirty = 1;
    if (k->node_capacity)
        memset(k->id_index, 0, 2u * k->node_capacity * sizeof *k->id_index);
    for (i = 0; i < k->scroll_count; ++i) {
        k->scroll_binds[i].node = -1;
        k->scroll_binds[i].live = 0;
    }
}
