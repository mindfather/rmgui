/*
 * rmgui_showcase_page_about.c — the ABOUT exhibit page: versions, limits and the value macros.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_about(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t ABOUT_PAGE = {build_about, NULL, NULL, NULL, NULL};
