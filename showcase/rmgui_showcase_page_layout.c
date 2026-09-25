/*
 * rmgui_showcase_page_layout.c — the LAYOUT exhibit page: the layout API: declarations, queries and updates.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_layout(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t LAYOUT_PAGE = {build_layout, NULL, NULL, NULL, NULL};
