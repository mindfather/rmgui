#ifndef RMGUI_LIST_ROW_H
#define RMGUI_LIST_ROW_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

#define RMGUI_LIST_ROW_NONE UINT32_MAX

typedef struct {
    size_t count, selected, hover, pressed, focus;
    uint8_t states;
} rmgui_list_row_t;

int rmgui_list_row_init(rmgui_list_row_t *self, size_t count, size_t selected);

rmgui_size_t rmgui_list_row_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *label);

void rmgui_list_row_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label);

void rmgui_list_row_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

void rmgui_list_row_paint_menu_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

rmgui_style_states_t rmgui_list_row_states(const rmgui_list_row_t *self,
                                           size_t row);

rmgui_input_result_t rmgui_list_row_input(rmgui_list_row_t *self,
                                          const rmgui_rect_t *rows,
                                          const rmgui_input_t *in);

/** Caller-owned row selection state and optional borrowed labels, one per row.
 * A NULL array or entry leaves the corresponding row unlabelled. Initialize
 * state with rmgui_list_row_init and route input with rmgui_list_row_input. */
typedef struct {
    rmgui_list_row_t state;
    const char *const *labels;
} rmgui_list_row_view_t;

/** Prepare one row's NUL-terminated label before recording commands. CPU
 * targets and unlabelled rows need no preparation. Returns 0 or -1 on error. */
int rmgui_list_row_prepare(const rmgui_ui_t *, const rmgui_list_row_view_t *, size_t row);

/** Draw one row with its current state-derived style at box. Returns -1 for
 * invalid arguments or style, otherwise 0; paint errors latch on the target. */
int rmgui_list_row_draw(const rmgui_ui_t *, const rmgui_list_row_view_t *,
    size_t row, rmgui_rect_t box);

#include "model.h"
#include "style_ext.h"
typedef struct {
    rmgui_color_t background, text, border, selected, alternate, focus;
    int padding, font_px;
} rmgui_model_style_t;
int rmgui_model_style(const rmgui_style_ext_resolved_t *, rmgui_model_style_t *);
typedef void (*rmgui_model_icon_paint_fn)(void *, rmgui_target_t *,
    uint64_t icon, rmgui_rect_t, rmgui_rect_t);
typedef void (*rmgui_model_row_paint_fn)(void *, rmgui_target_t *, rmgui_font_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_style_t *);
typedef int (*rmgui_model_claim_fn)(void *, const rmgui_model_row_t *,
    size_t row, size_t column, rmgui_rect_t cell, int x, int y);
struct rmgui_model_painter {
    void *user;
    rmgui_model_icon_paint_fn icon;
    rmgui_model_row_paint_fn row;
    rmgui_model_claim_fn claim;
};
int rmgui_list_view_paint_to(rmgui_target_t *, rmgui_font_t *,
    rmgui_model_view_t *, const rmgui_model_style_t *,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);
void rmgui_list_view_cell_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_model_view_t *, const rmgui_model_style_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t, rmgui_rect_t, const rmgui_model_painter_t *);

/** Prepare only the glyphs emitted by a custom row or icon painter. The
 * callback receives the same user data, box and clip as that painter and
 * appends no commands. Return 0 on success or -1 on error. */
typedef int (*rmgui_model_prepare_fn)(void *, const rmgui_ui_t *,
    const rmgui_model_row_t *, size_t row, size_t column,
    rmgui_rect_t box, rmgui_rect_t clip, const rmgui_model_style_t *);

/** Borrowed device-pixel style and optional painter for an indexed model.
 * The host resolves custom styles and keeps the bindings alive. Without a
 * row painter, the built-in text is drawn and prepared. Custom painters that
 * emit text must supply a prepare callback or prepare their text separately. */
typedef struct {
    const rmgui_model_style_t *style;
    const rmgui_model_painter_t *painter;
    rmgui_model_prepare_fn prepare;
} rmgui_model_appearance_t;

/** Prepare visible list labels before recording; CPU targets do no work.
 * Updates view's visible-range counters on the record path. Returns 0 on
 * success or -1 on invalid arguments, model or glyph preparation failure. */
int rmgui_list_view_prepare(const rmgui_ui_t *, rmgui_model_view_t *,
    const rmgui_model_appearance_t *, rmgui_rect_t viewport);

/** Draw the indexed list in viewport using its resolved appearance.
 * Returns -1 for invalid arguments or model errors, otherwise 0; paint
 * errors latch on the target. Route input with rmgui_model_input. */
int rmgui_list_view_draw(const rmgui_ui_t *, rmgui_model_view_t *,
    const rmgui_model_appearance_t *, rmgui_rect_t viewport);

#endif /* RMGUI_LIST_ROW_H */
