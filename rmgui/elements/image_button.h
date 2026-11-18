#ifndef RMGUI_IMAGE_BUTTON_H
#define RMGUI_IMAGE_BUTTON_H

#include "button.h"
#include "mask.h"

unsigned rmgui_image_button_frame(rmgui_style_states_t states,
                                 unsigned frame_count);

rmgui_size_t rmgui_image_button_measure(const rmgui_fb_t *sheet,
                                       unsigned frame_count);

void rmgui_image_button_paint(rmgui_fb_t *fb, const rmgui_fb_t *sheet,
                             unsigned frame_count,
                             const rmgui_style_resolved_t *rs,
                             rmgui_rect_t rect, rmgui_rect_t clip,
                             rmgui_style_states_t states);

int rmgui_image_button_shape(rmgui_mask_t *mask, const rmgui_fb_t *sheet,
                             unsigned frame_count);

void rmgui_image_button_paint_to(rmgui_target_t *, const rmgui_fb_t *, unsigned,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, rmgui_style_states_t);

#endif /* RMGUI_IMAGE_BUTTON_H */
