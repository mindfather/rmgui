#ifndef RMGUI_COMBO_H
#define RMGUI_COMBO_H
#include "field.h"
#include "a11y_types.h"
#include "style_ext.h"
#include "ui_context.h"

#define RMGUI_COMBO_NONE SIZE_MAX
typedef enum { RMGUI_COMBO_PREFIX, RMGUI_COMBO_SUBSTRING } rmgui_combo_match_t;
#define RMGUI_COMBO_FREE_TEXT 1u
#define RMGUI_COMBO_AUTOCOMPLETE 2u
typedef int (*rmgui_combo_match_fn)(const char *label, const char *query,
                                    size_t query_bytes, void *user);
typedef struct {
    rmgui_field_t field;
    const char *const *entries;
    size_t count, *matches, match_capacity, match_count;
    size_t active, selected, first, visible_rows;
    char *committed;
    size_t committed_capacity, committed_length;
    rmgui_combo_match_fn matcher;
    void *matcher_user;
    rmgui_combo_match_t mode;
    unsigned flags;
    uint8_t open;
} rmgui_combo_t;

/** A combo and its borrowed, device-resolved field, normal row and active row styles.
 * Field storage, the entries, match storage and committed text remain caller-owned. */
typedef struct {
    rmgui_combo_t state;
    const rmgui_style_resolved_t *field_style, *row_style, *active_style;
} rmgui_combo_view_t;

/** Stage the laid-out field, completion suffix and visible popup labels before
 * recording. CPU targets need no staging. Returns 0 on success or -1 on error. */
int rmgui_combo_prepare(const rmgui_ui_t *, const rmgui_combo_view_t *,
    const rmgui_field_layout_t *);
/** Draw using the explicit field layout and popup box in target coordinates.
 * Returns -1 for invalid arguments, otherwise 0; paint failures latch on the target. */
int rmgui_combo_draw(const rmgui_ui_t *, const rmgui_combo_view_t *,
    rmgui_rect_t row, rmgui_rect_t popup, const rmgui_field_layout_t *,
    rmgui_field_caret_t);

int rmgui_combo_bind(rmgui_combo_t *, const rmgui_field_t *,
    const char *const *entries, size_t count, size_t *matches, size_t match_capacity,
    char *committed, size_t committed_capacity, size_t visible_rows);
int rmgui_combo_filter(rmgui_combo_t *);
int rmgui_combo_open(rmgui_combo_t *, int open);
int rmgui_combo_commit(rmgui_combo_t *, size_t entry);
int rmgui_combo_revert(rmgui_combo_t *);
const char *rmgui_combo_suggestion(const rmgui_combo_t *);
rmgui_input_result_t rmgui_combo_input(rmgui_combo_t *, rmgui_field_layout_t *,
    rmgui_rect_t row, rmgui_rect_t popup, const rmgui_input_t *);
void rmgui_combo_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *field_style, const rmgui_style_resolved_t *row_style,
    const rmgui_style_resolved_t *active_style, rmgui_rect_t row, rmgui_rect_t popup,
    rmgui_rect_t clip, const rmgui_combo_t *, const rmgui_field_layout_t *,
    rmgui_field_caret_t);
int rmgui_combo_style_register(rmgui_style_ext_t *, size_t *class_id);
void rmgui_combo_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_style_resolved_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t,
    const rmgui_combo_t *, const rmgui_field_layout_t *, rmgui_field_caret_t);
int rmgui_a11y_from_combo(const rmgui_combo_t *, const char *name,
    uint64_t active_id, rmgui_a11y_record_t *out);
#endif
