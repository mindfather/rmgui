/*
 * rmgui_showcase_page_draw.c — the DRAW exhibit page: the framebuffer and draw primitives.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_draw(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t DRAW_PAGE = {build_draw, NULL, NULL, NULL, NULL};
