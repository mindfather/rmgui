/*
 * rmgui_showcase_page_text.c — the TEXT exhibit page: fonts, text measurement and paragraph fitting.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the page frame paints the heading; the body is empty.
 */
#include "rmgui_showcase_internal.h"

static int build_text(int parent)
{
    (void)parent;
    return 0;
}

const page_hooks_t TEXT_PAGE = {build_text, NULL, NULL, NULL, NULL};
