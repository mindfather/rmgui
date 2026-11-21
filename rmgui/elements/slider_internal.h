#ifndef RMGUI_SLIDER_INTERNAL_H
#define RMGUI_SLIDER_INTERNAL_H

#include "slider.h"

/* Input geometry needs only the resolved device-pixel thumb width. */
rmgui_input_result_t rmgui__slider_input(rmgui_slider_t *, int thumb_width,
                                       rmgui_rect_t, const rmgui_input_t *);

#endif
