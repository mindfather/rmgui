#ifndef RMGUI_DROPDOWN_H
#define RMGUI_DROPDOWN_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

#define RMGUI_DROPDOWN_NONE UINT32_MAX

typedef struct {
    size_t count;
    size_t visible_rows;
    size_t selected;
    size_t highlighted;
    size_t first_visible;
    size_t hover;
    size_t pressed;
    uint8_t open;
    uint8_t capture;
    uint8_t states;
} rmgui_dropdown_t;

/** Borrow an initialized dropdown and its optional array of state->count
 * NUL-terminated labels. A NULL array or entry omits the label. */
typedef struct {
    const rmgui_dropdown_t *state;
    const char *const *labels;
} rmgui_dropdown_view_t;

/** Prepare the selected label and truncation dots before recording; emits no
 * commands. Returns 0, or -1 for invalid arguments, style or preparation. */
int rmgui_dropdown_prepare(const rmgui_ui_t *ui, const rmgui_dropdown_view_t *dropdown);

/** Draw the closed row, even while the host's popup is open. Returns 0 or -1
 * for invalid arguments or style; paint errors latch on the target. */
int rmgui_dropdown_draw(const rmgui_ui_t *ui, const rmgui_dropdown_view_t *dropdown,
                         rmgui_rect_t box);

/** Prepare one option's label before recording, with no commands emitted.
 * Option is an absolute index, not a visible row offset. Returns 0 or -1. */
int rmgui_dropdown_option_prepare(const rmgui_ui_t *ui,
    const rmgui_dropdown_view_t *dropdown, size_t option);

/** Draw a LIST_ROW-styled option, as a menu item, in a host-arranged popup row. Option is an
 * absolute index. Returns 0 or -1 for invalid arguments or style; paint errors
 * latch on the target. */
int rmgui_dropdown_option_draw(const rmgui_ui_t *ui,
    const rmgui_dropdown_view_t *dropdown, size_t option, rmgui_rect_t box);

int rmgui_dropdown_init(rmgui_dropdown_t *self, size_t count,
                        size_t visible_rows, size_t selected);

rmgui_size_t rmgui_dropdown_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *const *labels, size_t count);

void rmgui_dropdown_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label);

rmgui_style_states_t rmgui_dropdown_option_states(const rmgui_dropdown_t *self,
                                                  size_t option);

rmgui_input_result_t rmgui_dropdown_input(rmgui_dropdown_t *self,
                                          rmgui_rect_t row,
                                          const rmgui_rect_t *options,
                                          const rmgui_input_t *in);

void rmgui_dropdown_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

#endif /* RMGUI_DROPDOWN_H */
