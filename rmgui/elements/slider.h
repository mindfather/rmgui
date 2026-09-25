/* slider.h — the slider element: integer and continuous track painters. */
#ifndef RMGUI_SLIDER_H
#define RMGUI_SLIDER_H

#include <stddef.h>
#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* Integer slider: track, fill up to value/maximum, thumb. */
void rmgui_slider_paint_int(rmgui_fb_t *fb, rmgui_rect_t r,
                      const rmgui_style_resolved_t *style, int value,
                      int maximum);

/*
 * Continuous slider with detent notches. Kept separate from rmgui_slider_paint_int
 * rather than folded into it: the two host bodies differ in painted pixels
 * (inclusive track width, notch column, focus-coloured thumb border), and this
 * move is required to change none of them.
 */
void rmgui_slider_paint(rmgui_fb_t *fb, rmgui_rect_t r,
                            const rmgui_style_resolved_t *style, double value,
                            double minimum, double maximum,
                            const double *detents, size_t detent_count);

#endif /* RMGUI_SLIDER_H */
