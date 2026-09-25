/* choice.h — the choice element: checkbox and radio indicators with their label. */
#ifndef RMGUI_CHOICE_H
#define RMGUI_CHOICE_H

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/*
 * Checkbox (radio == 0) or radio (radio != 0) indicator plus its label. The
 * indicator is filled iff the record's set holds SELECTED, and the label
 * takes the record's own text colour (for RADIO that is colors.text, or
 * colors.text_dim under DISABLED).
 */
void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                      const rmgui_style_resolved_t *style, const char *text,
                      int font_size, int label_pad_y, int radio);

#endif /* RMGUI_CHOICE_H */
