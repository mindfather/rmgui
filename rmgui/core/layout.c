/* layout.c — kernel lifecycle: initialisation, the text-measure seam and
 * reset. */
#include "layout_internal.h"

#include <string.h>

void rmgui_layout_init(rmgui_layout_t *k)
{
    if (!k)
        return;
    memset(k, 0, sizeof *k);
    k->scale_percent = 100;
}

int rmgui_layout_set_scale(rmgui_layout_t *k, int scale_percent)
{
    size_t i;
    if (!k || scale_percent < 1 || scale_percent > 400)
        return -1;
    if (k->scale_percent == scale_percent)
        return 0;
    for (i = 0; i < k->node_count; ++i)
        if (k->nodes[i].visual.enabled &&
            k->nodes[i].visual.shadow.blur_px >
                (RMGUI_LAYER_BLUR_MAX * scale_percent + 50) / 100)
            return -1;
    k->scale_percent = scale_percent;
    for (i = 0; i < k->scroll_count; ++i)
        k->scrolls[i].scale_percent = scale_percent;
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].measure_avail_w = RMGUI__LAYOUT_NO_KEY;
        k->nodes[i].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT;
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
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].measure_avail_w = RMGUI__LAYOUT_NO_KEY;
        k->nodes[i].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT;
    }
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
    memset(k->id_index, 0, sizeof k->id_index);
    for (i = 0; i < k->scroll_count; ++i) {
        k->scroll_binds[i].node = -1;
        k->scroll_binds[i].live = 0;
    }
}
