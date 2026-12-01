#ifndef RMGUI_FIELD_H
#define RMGUI_FIELD_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "scroll.h"
#include "style.h"
#include "text.h"
#include "draw_target.h"
#include "host.h"
#include "text_shape.h"
#include "ui_context.h"

typedef struct {
    uint32_t at, removed, inserted, caret, anchor, after_caret, after_anchor;
} rmgui_field_edit_t;

typedef struct {
    rmgui_field_edit_t *records;
    char *bytes;
    size_t capacity, stride, first, count, applied;
    unsigned coalesce;
} rmgui_field_history_t;

typedef enum {
    RMGUI_FIELD_COMMAND_COPY, RMGUI_FIELD_COMMAND_CUT,
    RMGUI_FIELD_COMMAND_PASTE, RMGUI_FIELD_COMMAND_SELECT_ALL,
    RMGUI_FIELD_COMMAND_UNDO, RMGUI_FIELD_COMMAND_REDO
} rmgui_field_command_t;

#define RMGUI_FIELD_CAPACITY_MAX (UINT16_MAX - 1u)

#define RMGUI_FIELD_VISIBLE_MAX 32

#define RMGUI_FIELD_ROWS_CAP (RMGUI_FIELD_VISIBLE_MAX + 4)

typedef enum { RMGUI_FIELD_CARET_HIDDEN, RMGUI_FIELD_CARET_SHOWN } rmgui_field_caret_t;

typedef enum { RMGUI_FIELD_SLOT_LEAD = 0, RMGUI_FIELD_SLOT_TRAIL = 1 } rmgui_field_slot_t;

#define RMGUI_FIELD_ACTION_MAX 8

typedef struct {
    const char *label;
    uint8_t slot;
    uint8_t needs_content;
} rmgui_field_action_t;

typedef struct {
    const rmgui_field_action_t *action;
    uint8_t count;
} rmgui_field_actions_t;

typedef struct {
    uint32_t codepoint;
    char *utf8;
    size_t utf8_capacity;
    uint16_t *offsets;
    size_t offset_capacity;
} rmgui_field_mask_t;

typedef struct {
    char *text;
    const char *hint;
    const rmgui_field_actions_t *actions;
    uint32_t capacity, length, caret, anchor, view_row;
    int nav_x;
    uint8_t view_explicit, capture, states;
    uint64_t revision;
    uint8_t multiline, action, nav_set;
    const rmgui_host_t *host;
    rmgui_field_history_t *history;
    char *preedit, *clipboard;
    size_t preedit_capacity, clipboard_capacity;
    size_t preedit_length, preedit_cursor, preedit_start, preedit_end;
    const rmgui_text_options_t *text_options;
    rmgui_text_affinity_t affinity;
    rmgui_rect_t *selection_rects;
    size_t selection_rect_capacity;
    const rmgui_text_options_t *auxiliary_text_options;
    rmgui_field_mask_t mask;
} rmgui_field_t;

typedef struct {
    const rmgui_font_t *font;
    int font_px, line_height, min_rows, scale_percent, max_rows;
    const rmgui_style_snapshot_t *style;
} rmgui_field_metrics_t;

typedef struct { uint16_t start, end; int width; } rmgui_field_row_t;

typedef struct {
    rmgui_field_metrics_t metrics;
    const char *text;
    rmgui_rect_t box, content;
    rmgui_rect_t action[RMGUI_FIELD_ACTION_MAX];
    rmgui_scroll_t bar;
    rmgui_field_row_t row[RMGUI_FIELD_ROWS_CAP];
    uint32_t length, caret, anchor, view_row;
    int wrap_w, caret_x, caret_y, sel_x0, sel_x1;
    uint16_t rows, first, visible, base, count, tail;
    uint16_t caret_row;
    uint64_t revision;
    uint8_t valid, view_explicit, caret_in_view, has_bar;
    uint8_t has_actions;
    rmgui_text_shaped_t shaped, shaped_aux;
    const rmgui_text_options_t *text_options, *auxiliary_text_options;
    rmgui_text_affinity_t affinity;
    rmgui_rect_t *selection_rects;
    size_t selection_rect_capacity, selection_rect_count;
    uint16_t shaped_full_rows;
    rmgui_field_mask_t mask;
    size_t mask_length, mask_preedit_length, mask_cursor, mask_start, mask_end;
    uint8_t mask_bytes;
} rmgui_field_layout_t;

int rmgui_field_bind(rmgui_field_t *self, char *storage, size_t capacity);

int rmgui_field_adopt(rmgui_field_t *self, const char *text, size_t length);

int rmgui_field_selection(const rmgui_field_t *self, size_t *start, size_t *end);

void rmgui_field_select_all(rmgui_field_t *self);

size_t rmgui_field_insert(rmgui_field_t *self, const char *text, size_t bytes);

int rmgui_field_command(rmgui_field_t *self, rmgui_field_command_t command);

int rmgui_field_layout(const rmgui_field_t *self, const rmgui_field_metrics_t *metrics,
                       rmgui_rect_t content, rmgui_field_layout_t *layout);

void rmgui_field_layout_invalidate(rmgui_field_layout_t *layout);

rmgui_size_t rmgui_field_measure(const rmgui_style_resolved_t *rs,
                                 const rmgui_field_metrics_t *metrics,
                                 const rmgui_field_t *self, const rmgui_field_layout_t *layout);

void rmgui_field_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout, rmgui_field_caret_t caret);

void rmgui_field_paint_to(rmgui_target_t *, rmgui_font_t *,
                          const rmgui_style_resolved_t *, rmgui_rect_t,
                          rmgui_rect_t, const rmgui_field_t *,
                          const rmgui_field_layout_t *, rmgui_field_caret_t);

/** Stage the current layout's display runs, including masked text, shaping,
 * composition and action labels, before recording. The bound field and
 * caller-owned layout are borrowed; ui->font must match the layout font.
 * A CPU target only needs preparation for shaped text. Returns 0 or -1 on
 * error. */
int rmgui_field_prepare(const rmgui_ui_t *ui, const rmgui_field_t *field,
                         const rmgui_field_layout_t *layout);

/** Draw a bound field using its current caller-owned layout and device-space
 * text metrics. The layout and box must share target coordinates, and the
 * layout font must match ui->font. Caret timing is caller-owned. Returns -1
 * for invalid arguments or style, otherwise 0; check the target for errors. */
int rmgui_field_draw(const rmgui_ui_t *ui, const rmgui_field_t *field,
                      const rmgui_field_layout_t *layout, rmgui_rect_t box,
                      rmgui_field_caret_t caret);

rmgui_input_result_t rmgui_field_input(rmgui_field_t *self, rmgui_field_layout_t *layout,
                                       rmgui_rect_t rect, const rmgui_input_t *in);

int rmgui_field_step(rmgui_field_t *self, rmgui_field_layout_t *layout, uint16_t dt_ms);

typedef enum {
    RMGUI_FIELD_GLYPHS_WIPE,
    RMGUI_FIELD_GLYPHS_LAND
} rmgui_field_glyphs_mode_t;

#define RMGUI_FIELD_GLYPHS_WIPE_MS 200

#define RMGUI_FIELD_GLYPHS_LAND_MS 180

#define RMGUI_FIELD_GLYPHS_ERASE_MS 140

#define RMGUI_FIELD_GLYPHS_DURATION_MS 200

#define RMGUI_FIELD_GLYPHS_CAP 8

#define RMGUI_FIELD_GLYPHS_GHOST_CAP 32

typedef struct {
    uint32_t at, length;
    uint16_t age_ms;
    uint8_t ghost_length;
    char ghost[RMGUI_FIELD_GLYPHS_GHOST_CAP];
} rmgui_field_glyph_t;

typedef struct {
    rmgui_field_glyph_t glyph[RMGUI_FIELD_GLYPHS_CAP];
    const char *text;
    uint32_t length;
    uint8_t count;
    uint64_t revision;
    uint8_t caret_after_ghost;
} rmgui_field_glyphs_t;

rmgui_input_result_t rmgui_field_glyphs_input(rmgui_field_glyphs_t *glyphs, rmgui_field_t *self,
                                              rmgui_field_layout_t *layout, rmgui_rect_t rect,
                                              const rmgui_input_t *in);

int rmgui_field_glyphs_step(rmgui_field_glyphs_t *glyphs, uint32_t dt_ms);

int rmgui_field_glyphs_is_moving(const rmgui_field_glyphs_t *glyphs);

void rmgui_field_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                              rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                              const rmgui_field_layout_t *layout, rmgui_field_caret_t caret,
                              const rmgui_field_glyphs_t *glyphs, rmgui_field_glyphs_mode_t mode);

typedef struct {
    uint32_t length;
    rmgui_color_t color;
} rmgui_label_run_t;

typedef struct {
    const char *text;
    uint32_t length;
    const rmgui_label_run_t *runs;
    uint32_t run_count;
    rmgui_color_t color;
} rmgui_label_text_t;

typedef struct {
    rmgui_field_glyph_t glyph[RMGUI_FIELD_GLYPHS_CAP];
    rmgui_color_t ghost_color[RMGUI_FIELD_GLYPHS_CAP][RMGUI_FIELD_GLYPHS_GHOST_CAP];
    uint32_t length;
    uint8_t count;
} rmgui_label_glyphs_t;

int rmgui_label_glyphs_note(rmgui_label_glyphs_t *glyphs, const rmgui_label_text_t *before,
                            const rmgui_label_text_t *after);

int rmgui_label_glyphs_step(rmgui_label_glyphs_t *glyphs, uint32_t dt_ms);

int rmgui_label_glyphs_is_moving(const rmgui_label_glyphs_t *glyphs);

void rmgui_label_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode);

void rmgui_field_glyphs_paint_to(rmgui_target_t *, rmgui_font_t *,
                                 const rmgui_style_resolved_t *, rmgui_rect_t,
                                 rmgui_rect_t, const rmgui_field_t *,
                                 const rmgui_field_layout_t *, rmgui_field_caret_t,
                                 const rmgui_field_glyphs_t *, rmgui_field_glyphs_mode_t);
void rmgui_label_glyphs_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_rect_t,
                                 rmgui_rect_t, int, int, const rmgui_label_text_t *,
                                 const rmgui_label_glyphs_t *, rmgui_field_glyphs_mode_t);

#endif /* RMGUI_FIELD_H */
