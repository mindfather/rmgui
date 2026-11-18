#ifndef RMGUI_CHOICE_H
#define RMGUI_CHOICE_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

typedef enum { RMGUI_CHOICE_KIND_CHECK, RMGUI_CHOICE_KIND_RADIO } rmgui_choice_kind_t;

#define RMGUI_CHOICE_NONE UINT32_MAX

typedef struct {
    uint8_t kind;
    size_t count;
    uint8_t *selected;
    size_t hover;
    size_t pressed;
    size_t focus;
    uint8_t states;
} rmgui_choice_t;

int rmgui_choice_init(rmgui_choice_t *self, rmgui_choice_kind_t kind,
                      size_t count, uint8_t *selected, size_t capacity);

rmgui_size_t rmgui_choice_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  int scale_percent, const char *label);

void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, int scale_percent,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        rmgui_choice_kind_t kind, const char *label);

rmgui_rect_t rmgui_choice_indicator_rect(const rmgui_style_resolved_t *rs,
                                         int scale_percent, rmgui_rect_t rect);

rmgui_style_states_t rmgui_choice_states(const rmgui_choice_t *self,
                                         size_t option);

rmgui_input_result_t rmgui_choice_input(rmgui_choice_t *self,
                                        const rmgui_rect_t *options,
                                        const rmgui_input_t *in);

void rmgui_choice_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, int, rmgui_rect_t, rmgui_rect_t,
    rmgui_choice_kind_t, const char *);

#endif /* RMGUI_CHOICE_H */
