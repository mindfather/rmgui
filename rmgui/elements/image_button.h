#ifndef RMGUI_IMAGE_BUTTON_H
#define RMGUI_IMAGE_BUTTON_H

#include "button.h"
#include "mask.h"
#include "ui_context.h"

/** A button state and borrowed vertical sheet of one to four equal frames.
 * The sheet and its pixels must outlive the button and any recorded draw. */
typedef struct {
    rmgui_button_t state;
    const rmgui_fb_t *sheet;
    unsigned frame_count;
} rmgui_image_button_view_t;

/** Draw the current frame. A disabled button without a disabled frame uses
 * the theme's button overlay; keep asset registration and hit routing explicit.
 * Returns 0 or -1 for invalid arguments or an unresolved fallback style.
 * Paint errors latch on the target. */
int rmgui_image_button_draw(const rmgui_ui_t *ui,
                            const rmgui_image_button_view_t *button, rmgui_rect_t box);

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
