#ifndef RMGUI_TARGET_SCROLL_H
#define RMGUI_TARGET_SCROLL_H

#include "draw_target.h"
#include "scroll.h"

void rmgui_scroll_paint_styled_to(rmgui_target_t *, const rmgui_scroll_t *,
    rmgui_rect_t, const rmgui_style_resolved_t *);

void rmgui_scroll_paint_to(rmgui_target_t *, const rmgui_scroll_t *, rmgui_rect_t);

#endif
