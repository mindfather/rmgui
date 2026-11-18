#ifndef RMGUI_TARGET_SCROLL_H
#define RMGUI_TARGET_SCROLL_H

#include "draw_target.h"
#include "scroll.h"

/* Explicit CPU/RECORD destinations preserve scroll.h painting, including
 * skins, arrows, grips and clipped rounded thumbs. RECORD emits bounded
 * primitive commands; a capacity failure rejects the whole stream. */
void rmgui_scroll_paint_styled_to(rmgui_target_t *, const rmgui_scroll_t *,
    rmgui_rect_t, const rmgui_style_resolved_t *);

/* The legacy-colour counterpart preserves the same geometry and clipping. */
void rmgui_scroll_paint_to(rmgui_target_t *, const rmgui_scroll_t *, rmgui_rect_t);

#endif
