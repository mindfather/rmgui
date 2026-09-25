/*
 * rmgui_showcase_page_scroll.c — the SCROLL exhibit page: scroll containers, wheels and scrollbars.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_scroll(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t SCROLL_PAGE = {build_scroll, NULL, NULL, NULL, NULL};
