#ifndef RMGUI_UI_CONTEXT_H
#define RMGUI_UI_CONTEXT_H

#include "draw_target.h"
#include "font.h"
#include "geom.h"
#include "style.h"

/**
 * Borrowed settings for a batch of typed controls. The host supplies the clip
 * in target coordinates; a zero clip is empty. A NULL theme uses the built-in
 * style; a NULL skin binding uses plain painting. Zero font_px and
 * scale_percent mean 17 logical px and 100%, respectively. Operations do not
 * retain the context. Layout, focus, capture and clocks belong to the host.
 */
typedef struct {
    rmgui_target_t *target;
    rmgui_font_t *font;
    rmgui_rect_t clip;
    const rmgui_style_snapshot_t *theme;
    int font_px;
    int scale_percent;
    const rmgui_skin_binding_t *skins;
} rmgui_ui_t;

#endif /* RMGUI_UI_CONTEXT_H */
