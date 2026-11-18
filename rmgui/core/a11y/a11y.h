#ifndef RMGUI_A11Y_H
#define RMGUI_A11Y_H

#include "layout.h"
#include "a11y_types.h"
#include "button.h"
#include "choice.h"
#include "slider.h"
#include "list_row.h"
#include "dropdown.h"
#include "tab.h"
#include "field.h"
#include "progress.h"
#include "context_menu.h"
#include "section.h"
#include "window_frame.h"
#include "tree.h"
#include "table.h"
#include "splitter.h"
#include "toggle.h"
#include "spinbox.h"
#include "toolbar.h"
#include "menubar.h"
#include "tooltip.h"
typedef struct {
    uint64_t id, parent_id;
    size_t index, paint_index, depth;
    rmgui_rect_t rect;
    const rmgui_a11y_record_t *record;
} rmgui_a11y_node_t;
typedef int (*rmgui_a11y_visit_fn)(const rmgui_a11y_node_t *node, void *user);
int rmgui_a11y_walk(const rmgui_layout_snapshot_t *snapshot,
                     rmgui_a11y_visit_fn visit, void *user);
int rmgui_a11y_focus(const rmgui_layout_snapshot_t *snapshot, rmgui_a11y_node_t *out);
int rmgui_a11y_hit_test(const rmgui_layout_snapshot_t *snapshot, int x, int y,
                         rmgui_a11y_node_t *out);

int rmgui_a11y_from_button(const rmgui_button_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_choice(const rmgui_choice_t *, size_t item, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_slider(const rmgui_slider_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_list_row(const rmgui_list_row_t *, size_t item, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_dropdown(const rmgui_dropdown_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_tab(const rmgui_tab_t *, size_t item, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_field(const rmgui_field_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_progress(const rmgui_progress_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_context_menu(const rmgui_context_menu_t *, size_t item, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_section(const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_window_frame(const rmgui_window_frame_t *, const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_from_list_view(const rmgui_model_view_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_tree(const rmgui_tree_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_table(const rmgui_table_t *, size_t item, size_t column,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_splitter(const rmgui_splitter_t *, size_t divider,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_toggle(const rmgui_toggle_t *, const char *name,
    rmgui_a11y_record_t *);
int rmgui_a11y_from_spinbox(const rmgui_spinbox_t *, const char *name,
    rmgui_a11y_record_t *);
int rmgui_a11y_from_toolbar(const rmgui_toolbar_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_menubar(const rmgui_menubar_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_tooltip(const rmgui_tooltip_group_t *,
    const rmgui_tooltip_t *, const char *name, rmgui_a11y_record_t *);

typedef struct {
    const char *text;
    size_t length, caret, selection_start, selection_end, line_count;
    rmgui_rect_t caret_rect;
} rmgui_a11y_text_range_t;
typedef struct { size_t start, end, next; rmgui_rect_t rect; uint8_t visible; } rmgui_a11y_text_line_t;
int rmgui_a11y_text_range(const rmgui_field_t *, const rmgui_field_layout_t *,
                           rmgui_a11y_text_range_t *out);
int rmgui_a11y_text_line(const rmgui_field_t *, const rmgui_field_layout_t *,
                          size_t line, rmgui_a11y_text_line_t *out);

typedef enum { RMGUI_A11Y_ACTION_PRESS, RMGUI_A11Y_ACTION_FOCUS,
    RMGUI_A11Y_ACTION_INCREMENT, RMGUI_A11Y_ACTION_DECREMENT,
    RMGUI_A11Y_ACTION_SET_VALUE, RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW,
    RMGUI_A11Y_ACTION_SHOW_MENU, RMGUI_A11Y_ACTION_EXPAND,
    RMGUI_A11Y_ACTION_COLLAPSE, RMGUI_A11Y_ACTION_SELECT,
    RMGUI_A11Y_ACTION_ACTIVATE } rmgui_a11y_action_kind_t;
typedef struct { rmgui_a11y_action_kind_t kind; int64_t value;
                 const char *text; size_t length; } rmgui_a11y_action_t;
typedef enum { RMGUI_A11Y_ELEMENT_GENERIC, RMGUI_A11Y_ELEMENT_BUTTON,
    RMGUI_A11Y_ELEMENT_CHOICE, RMGUI_A11Y_ELEMENT_SLIDER,
    RMGUI_A11Y_ELEMENT_LIST_ROW, RMGUI_A11Y_ELEMENT_DROPDOWN,
    RMGUI_A11Y_ELEMENT_TAB, RMGUI_A11Y_ELEMENT_FIELD,
    RMGUI_A11Y_ELEMENT_PROGRESS, RMGUI_A11Y_ELEMENT_CONTEXT_MENU,
    RMGUI_A11Y_ELEMENT_SECTION, RMGUI_A11Y_ELEMENT_WINDOW_FRAME,
    RMGUI_A11Y_ELEMENT_MODEL_LIST, RMGUI_A11Y_ELEMENT_TREE,
    RMGUI_A11Y_ELEMENT_TABLE,
    RMGUI_A11Y_ELEMENT_COMBO, RMGUI_A11Y_ELEMENT_DATEPICKER,
    RMGUI_A11Y_ELEMENT_COLORPICKER, RMGUI_A11Y_ELEMENT_TOAST,
    RMGUI_A11Y_ELEMENT_RICHTEXT,
    RMGUI_A11Y_ELEMENT_SPLITTER, RMGUI_A11Y_ELEMENT_TOGGLE,
    RMGUI_A11Y_ELEMENT_SPINBOX, RMGUI_A11Y_ELEMENT_TOOLBAR,
    RMGUI_A11Y_ELEMENT_MENUBAR
} rmgui_a11y_element_t;
typedef struct {
    uint64_t id;
    rmgui_a11y_element_t kind;
    void *element;
    size_t item;
    rmgui_rect_t rect;
    const rmgui_rect_t *items;
    const rmgui_style_resolved_t *style;
    const rmgui_field_metrics_t *field_metrics;
    rmgui_field_layout_t *field_layout;
    const rmgui_window_frame_window_t *window;
} rmgui_a11y_binding_t;
int rmgui_a11y_perform(rmgui_layout_t *layout,
    const rmgui_a11y_binding_t *bindings, size_t count, uint64_t id,
    const rmgui_a11y_action_t *action, rmgui_input_result_t *out);

#endif /* RMGUI_A11Y_H */
