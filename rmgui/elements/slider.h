#ifndef RMGUI_SLIDER_H
#define RMGUI_SLIDER_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

/**
 * Retained slider state. rmgui_slider_init() and rmgui_slider_input() keep
 * `minimum < maximum` and `minimum <= value <= maximum`.
 *
 * Input owns HOVER, PRESSED and FOCUSED and sets `capture` to 1 while a
 * press that began inside is dragging. The host owns DISABLED and SELECTED
 * and resolves the paint style from `states`.
 */
typedef struct {
    int64_t minimum, maximum, value;
    uint8_t states;
    uint8_t capture;
} rmgui_slider_t;

int rmgui_slider_init(rmgui_slider_t *self, int64_t minimum, int64_t maximum,
                      int64_t value);

rmgui_size_t rmgui_slider_measure(const rmgui_style_resolved_t *rs);

rmgui_rect_t rmgui_slider_thumb_rect(const rmgui_slider_t *self,
                                     const rmgui_style_resolved_t *rs,
                                     rmgui_rect_t rect);

void rmgui_slider_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        const rmgui_slider_t *self, const int64_t *detents,
                        size_t detent_count);

rmgui_input_result_t rmgui_slider_input(rmgui_slider_t *self,
                                        const rmgui_style_resolved_t *rs,
                                        rmgui_rect_t rect,
                                        const rmgui_input_t *in);

void rmgui_slider_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_rect_t, rmgui_rect_t, const rmgui_slider_t *, const int64_t *, size_t);

#endif /* RMGUI_SLIDER_H */
