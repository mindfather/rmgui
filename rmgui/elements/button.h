#ifndef RMGUI_BUTTON_H
#define RMGUI_BUTTON_H

#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

/**
 * Retained, zero-initialized button state. rmgui_button_input() owns the
 * HOVER, PRESSED and FOCUSED bits; the host owns DISABLED and SELECTED and
 * resolves the paint style from `states`.
 *
 * Input owns `capture`: it is 1 while a press that began inside is held.
 */
typedef struct {
    uint8_t states;
    uint8_t capture;
} rmgui_button_t;

rmgui_size_t rmgui_button_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  const char *label, int max_w);

void rmgui_button_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, const char *label);
void rmgui_button_paint_to(rmgui_target_t *, rmgui_font_t *,
                           const rmgui_style_resolved_t *, rmgui_rect_t,
                           rmgui_rect_t, const char *);

rmgui_input_result_t rmgui_button_input(rmgui_button_t *self, rmgui_rect_t rect,
                                        const rmgui_input_t *in);

#endif /* RMGUI_BUTTON_H */
