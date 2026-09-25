/* paint_internal.h — library-private painter seams shared by element units. */
#ifndef RMGUI_PAINT_INTERNAL_H
#define RMGUI_PAINT_INTERNAL_H

#include "paint.h"

/*
 * Family-private clipped horizontal/rectangular rule painter. Coordinates,
 * width and height are framebuffer pixels; pixels outside `clip` are never
 * touched. `fb` remains caller-owned; callers provide valid storage. The
 * function has no return value or recoverable failure.
 */
void rmgui__paint_rule(rmgui_fb_t *fb, int x, int y, int w, int h,
                    rmgui_rect_t clip, rmgui_color_t color);

#endif /* RMGUI_PAINT_INTERNAL_H */
