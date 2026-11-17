/* Deterministic accessibility traversal, element adapters and host actions. */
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
/* One included semantic node. Children are visits with parent_id == id;
 * their visit order defines sibling order. Unannotated containers are
 * flattened; depth counts annotated ancestors. rect is rect intersect clip
 * in device pixels, without an OS window-origin offset. record is borrowed
 * for the snapshot lifetime. index/paint_index address that snapshot. */
typedef struct {
    uint64_t id, parent_id;
    size_t index, paint_index, depth;
    rmgui_rect_t rect;
    const rmgui_a11y_record_t *record;
} rmgui_a11y_node_t;
/* Return zero to continue, positive to stop; negative means host failure. */
typedef int (*rmgui_a11y_visit_fn)(const rmgui_a11y_node_t *node, void *user);
/* Visits annotated visible nodes in snapshot paint/reading order, excluding
 * HIDDEN semantic subtrees. Returns the first nonzero visitor result or 0;
 * -1 for NULL/malformed input before visiting anything. Never allocates. */
int rmgui_a11y_walk(const rmgui_layout_snapshot_t *snapshot,
                     rmgui_a11y_visit_fn visit, void *user);
/* Return 0 with the first included FOCUSED node, or -1 with out unchanged. */
int rmgui_a11y_focus(const rmgui_layout_snapshot_t *snapshot, rmgui_a11y_node_t *out);
/* Return 0 with the last included node hit by layout's rounded/shape policy,
 * or -1 with out unchanged. Visual transforms retain layout's hit policy. */
int rmgui_a11y_hit_test(const rmgui_layout_snapshot_t *snapshot, int x, int y,
                         rmgui_a11y_node_t *out);

/* Builders read initialized public element state, without rescanning sibling
 * arrays or revalidating bound UTF-8. They replace out on success (0), refuse
 * NULL, invalid local state or item index (-1) with out unchanged, and borrow
 * name. NULL name means empty, except progress defaults to its label and
 * field defaults to its hint.
 * Grouped builders describe one option/row/tab/action, not the container.
 * Section has no state. Hosts may enrich descriptions/relations/live flags
 * after building and before attaching a record. No OS calls or allocation. */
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
/* Virtual model builders: item=NO_ROW builds a container. Table column=NO_ROW
 * builds a row, item=NO_ROW with a column builds a header. Metadata's uint32
 * level/set fields impose a UINT32_MAX row/depth ceiling; refusal leaves out
 * unchanged. Names must be NUL terminated (model text spans are not borrowed
 * as names). Tree rows must supply valid sibling pos_in_set/set_size metadata. */
int rmgui_a11y_from_list_view(const rmgui_model_view_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_tree(const rmgui_tree_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_a11y_from_table(const rmgui_table_t *, size_t item, size_t column,
    const char *name, rmgui_a11y_record_t *);
/* Control builders borrow names and leave out unchanged on invalid state.
 * Toolbar/menubar item SIZE_MAX builds the container; otherwise one item.
 * Splitter describes one divider; tooltip visibility becomes HIDDEN. */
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

/* UTF-8 byte offsets, never codepoint or UTF-16 indices. caret_rect is empty
 * when the caret is outside the visible layout. Borrowed text lasts until
 * the field is edited; line_count includes a trailing empty newline row. */
typedef struct {
    const char *text;
    size_t length, caret, selection_start, selection_end, line_count;
    rmgui_rect_t caret_rect;
} rmgui_a11y_text_range_t;
/* One wrapped line: [start,end) is drawn; next skips wrap blanks/newline.
 * rect covers the whole text-column width at its line position; visible
 * says whether it intersects the current field viewport. */
typedef struct { size_t start, end, next; rmgui_rect_t rect; uint8_t visible; } rmgui_a11y_text_line_t;
/* Read a current field/layout pair; -1 for NULL, stale layout or invalid
 * UTF-8 offsets, outputs unchanged. No mutation/allocation. */
int rmgui_a11y_text_range(const rmgui_field_t *, const rmgui_field_layout_t *,
                           rmgui_a11y_text_range_t *out);
/* Query any wrapped row, reflowing only when outside the retained window.
 * -1 for stale/invalid input, invalid row or measure failure, out unchanged. */
int rmgui_a11y_text_line(const rmgui_field_t *, const rmgui_field_layout_t *,
                          size_t line, rmgui_a11y_text_line_t *out);

/* Host intent, independent of any platform accessibility action spelling. */
typedef enum { RMGUI_A11Y_ACTION_PRESS, RMGUI_A11Y_ACTION_FOCUS,
    RMGUI_A11Y_ACTION_INCREMENT, RMGUI_A11Y_ACTION_DECREMENT,
    RMGUI_A11Y_ACTION_SET_VALUE, RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW,
    RMGUI_A11Y_ACTION_SHOW_MENU, RMGUI_A11Y_ACTION_EXPAND,
    RMGUI_A11Y_ACTION_COLLAPSE, RMGUI_A11Y_ACTION_SELECT,
    RMGUI_A11Y_ACTION_ACTIVATE } rmgui_a11y_action_kind_t;
/* SET_VALUE uses value for numeric elements, text/length for a field.
 * text is borrowed for this call only. Other actions ignore these fields. */
typedef struct { rmgui_a11y_action_kind_t kind; int64_t value;
                 const char *text; size_t length; } rmgui_a11y_action_t;
/* Tag of a caller-owned element bound to a node id; GENERIC has no element. */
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
/* Caller-owned action routing. id is unique and nonzero; element points to
 * the tagged public state (NULL only for GENERIC/SECTION). item identifies
 * a grouped option/row/tab/menu action. items supplies group input rects;
 * style is required by slider/menu; field_layout is mutable/current and
 * field_metrics required for field input; window supplies window controls.
 * Unused pointers may be NULL. All borrows last only for perform. */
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
/* Find id in bindings and dispatch through public element operations.
 * layout is required for FOCUS/SCROLL_INTO_VIEW and otherwise may be NULL.
 * Returns 0 with the input result (including REFUSED for disabled actions),
 * 1 for an unsupported action, or -1 for invalid input/id; nonzero leaves
 * out unchanged. Successful mutations require caller re-layout/record
 * refresh before painting/reading accessibility again. Progress values above
 * INT_MAX saturate result.value only; progress state/metadata remain exact.
 * Grouped FOCUS addresses the current input-focus item (selected tab);
 * other items report unsupported instead of activating/changing selection.
 * SCROLL_INTO_VIEW reveals through the nearest bound scroll ancestor.
 * Virtual model bindings use item as row index and rect as viewport; FOCUS
 * and SCROLL_INTO_VIEW need no layout for these bindings. Model list element
 * points to rmgui_model_view_t. SELECT, ACTIVATE, EXPAND and COLLAPSE map to
 * public operations; ACTIVATE reports host intent without changing selection.
 * No OS API/allocation. */
int rmgui_a11y_perform(rmgui_layout_t *layout,
    const rmgui_a11y_binding_t *bindings, size_t count, uint64_t id,
    const rmgui_a11y_action_t *action, rmgui_input_result_t *out);

#endif /* RMGUI_A11Y_H */
