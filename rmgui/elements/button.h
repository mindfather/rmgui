/* button.h — the button element: face plus flowed, centred label. */
#ifndef RMGUI_BUTTON_H
#define RMGUI_BUTTON_H

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/*
 * Button face, then the label. The state SET comes from the record: PRESSED
 * shifts the label block one pixel down (the host's existing pixel) and
 * DISABLED composites `fill` over the face last. The stroke is reserved
 * OUTSIDE the padding (the HTML box model), so the content box is `r` inset
 * by pad + 1; the label is flowed through rmgui_text_flow_line at the content
 * width -- the same call and width the kernel measured the node with, so
 * line breaks agree by construction -- and each line is centred
 * horizontally with the block centred vertically.
 */
void rmgui_button_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                      const rmgui_style_resolved_t *style, const char *text,
                      int font_size, int pad_x, int pad_y);

#endif /* RMGUI_BUTTON_H */
