/*
 * rmgui_showcase_page_overlay.c — the OVERLAY exhibit page: overlay layers, placement and focus scopes.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_overlay(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t OVERLAY_PAGE = {build_overlay, NULL, NULL, NULL, NULL};
