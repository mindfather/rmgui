#ifndef RMGUI_EMBOSS_H
#define RMGUI_EMBOSS_H

#include "fb.h"
#include "geom.h"
#include "mask.h"

typedef enum {
    RMGUI_EMBOSS_LIGHT_N,
    RMGUI_EMBOSS_LIGHT_NE,
    RMGUI_EMBOSS_LIGHT_E,
    RMGUI_EMBOSS_LIGHT_SE,
    RMGUI_EMBOSS_LIGHT_S,
    RMGUI_EMBOSS_LIGHT_SW,
    RMGUI_EMBOSS_LIGHT_W,
    RMGUI_EMBOSS_LIGHT_NW
} rmgui_emboss_direction_t;

typedef enum { RMGUI_EMBOSS_RAISED, RMGUI_EMBOSS_RECESSED } rmgui_emboss_relief_t;

void rmgui_draw_emboss(rmgui_fb_t *fb, rmgui_rect_t rect, const rmgui_mask_t *mask,
                       int depth_px, rmgui_emboss_direction_t direction,
                       rmgui_emboss_relief_t relief, rmgui_color_t light, rmgui_color_t dark,
                       rmgui_rect_t clip);

#endif /* RMGUI_EMBOSS_H */
