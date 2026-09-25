/*
 * rmgui_showcase_desktop.c — the window-frame desktop preview shown on the
 * WINDOW_FRAME class page. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 *
 * Skeleton: the preview declares no node, so there is nothing to paint.
 */
#include "rmgui_showcase_internal.h"

int desktop_build(int parent)
{
    (void)parent;
    return 0;
}

void desktop_paint(size_t index, const rmgui_layout_snapshot_node_t *node)
{
    (void)index;
    (void)node;
}
