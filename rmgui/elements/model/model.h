/* Caller-owned indexed data and virtual windows. No operation allocates. */
#ifndef RMGUI_MODEL_H
#define RMGUI_MODEL_H
#include <stddef.h>
#include <stdint.h>
#include "geom.h"
#include "input.h"
#include "style.h"

/* Reserved identity/index values; all other identities are caller-defined. */
#define RMGUI_MODEL_NO_ID UINT64_MAX
#define RMGUI_MODEL_NO_ROW SIZE_MAX
/* Fields invalidated by rows_changed; unknown bits are refused. */
#define RMGUI_MODEL_TEXT 1u
#define RMGUI_MODEL_ICON 2u
#define RMGUI_MODEL_STATE 4u
#define RMGUI_MODEL_DEPTH 8u
#define RMGUI_MODEL_HEIGHT 16u
#define RMGUI_MODEL_ALL_FIELDS 31u
/* One borrowed UTF-8 cell and row metadata; height comes from the prefix map.
 * Text need not be NUL terminated. IDs must be unique and not NO_ID. Tree
 * accessibility requires one-based pos_in_set and sibling set_size; these
 * fields are optional (zero) for flat lists and tables. */
typedef struct {
    uint64_t id, icon;
    const char *text;
    size_t length, depth, pos_in_set, set_size;
    rmgui_style_states_t states;
    unsigned char has_children, expanded;
} rmgui_model_row_t;
/* Callbacks return 0 or refuse (-1), leaving output unchanged. get and find
 * must describe the same current projection, and repeat calls for unchanged
 * data must return the same status/value. find returns NO_ROW for absent
 * IDs. prefix(i) is strictly increasing for i=0..count, starts at zero and
 * fits INT64_MAX. A NULL prefix selects fixed_height > 0. Callback user data
 * and text are borrowed; the caller serializes all access and mutation. */
typedef int (*rmgui_model_get_fn)(void *, size_t row, size_t column, rmgui_model_row_t *);
typedef int (*rmgui_model_find_fn)(void *, uint64_t id, size_t *row);
typedef int (*rmgui_model_prefix_fn)(void *, size_t boundary, int64_t *height);
/* Matcher searches the caller's index, returning NO_ROW when absent. */
typedef int (*rmgui_model_match_fn)(void *, size_t after, const char *, size_t, size_t *);
/* Expand must atomically update the caller's projection or refuse unchanged.
 * The caller invokes the appropriate mark functions inside the callback. */
typedef int (*rmgui_model_expand_fn)(void *, uint64_t id, int expanded);
typedef struct {
    void *user;
    size_t count;
    int fixed_height;
    rmgui_model_get_fn get;
    rmgui_model_find_fn find;
    rmgui_model_prefix_fn prefix;
    rmgui_model_match_fn match;
    rmgui_model_expand_fn expand;
    uint64_t generation;
    size_t changed_first, changed_count;
    unsigned changed_fields;
} rmgui_model_t;
/* Checked initialization; count < SIZE_MAX; callbacks get/find required.
 * Refusal leaves self unchanged. count=0 is valid. */
int rmgui_model_init(rmgui_model_t *, void *, size_t, int,
    rmgui_model_get_fn, rmgui_model_find_fn, rmgui_model_prefix_fn);
/* Marks follow the caller's data edit, using pre-edit indices for insertion,
 * removal and move. Move destination is an index after removal. No scanning
 * or diffing. Generation overflow, invalid ranges and zero count refuse.
 * On refusal model state is unchanged; data rollback belongs to the caller. */
int rmgui_model_rows_inserted(rmgui_model_t *, size_t first, size_t count);
int rmgui_model_rows_removed(rmgui_model_t *, size_t first, size_t count);
int rmgui_model_rows_changed(rmgui_model_t *, size_t first, size_t count, unsigned fields);
int rmgui_model_rows_moved(rmgui_model_t *, size_t first, size_t count, size_t destination);
/* Selection modes: MULTI toggles ordinary clicks; EXTENDED toggles Ctrl and
 * selects anchor ranges with Shift. NONE still allows focus/activation. */
typedef enum { RMGUI_MODEL_SELECT_NONE, RMGUI_MODEL_SELECT_SINGLE,
    RMGUI_MODEL_SELECT_MULTI, RMGUI_MODEL_SELECT_EXTENDED } rmgui_model_selection_t;
/* IDs live in disjoint caller-owned hash slots; do not mutate slots directly.
 * NO_ID marks empty slots. Capacity N holds floor(N/2) selected identities
 * (capacity 1 holds one). Half occupancy keeps expected membership O(1), so
 * painting is independent of total row/selection counts. Callers can iterate
 * all capacity slots, skipping NO_ID; use is_selected for membership queries.
 * Scroll coordinates are nonnegative logical pixels, bounded by INT64_MAX.
 * Public counters describe the most recent visible query (not wall time). */
typedef struct {
    rmgui_model_t *model;
    uint64_t *selected;
    size_t selected_count, selected_capacity;
    rmgui_model_selection_t selection;
    uint64_t focus, anchor, pressed, hover;
    int64_t scroll_y, scroll_x;
    int press_x, press_y;
    unsigned char focused, dragging, disabled;
    size_t first, end, rows_visited, prefix_queries;
} rmgui_model_view_t;
/* Results retain full-width row identity; input.value is not a row index. */
typedef enum { RMGUI_MODEL_EVENT_NONE, RMGUI_MODEL_EVENT_SELECT,
    RMGUI_MODEL_EVENT_ACTIVATE, RMGUI_MODEL_EVENT_DRAG,
    RMGUI_MODEL_EVENT_SORT, RMGUI_MODEL_EVENT_REORDER } rmgui_model_event_t;
typedef struct {
    rmgui_input_result_t input;
    rmgui_model_event_t event;
    uint64_t id;
    size_t row, column, destination;
    rmgui_rect_t insertion;
} rmgui_model_result_t;
/* Returns 0 or -1 unchanged; NULL selection storage is valid only at zero
 * capacity. Initialization empties all slots. Single selection requires at
 * least one slot. Caller storage must not overlap the view/model records. */
int rmgui_model_view_init(rmgui_model_view_t *, rmgui_model_t *,
    rmgui_model_selection_t, uint64_t *, size_t);
/* O(log count + visible rows) for prefix maps, O(visible rows) fixed height.
 * visible returns a half-open range; hit refuses outside rect/empty content.
 * Rect width/height must be positive and coordinates must fit int. */
int rmgui_model_visible(rmgui_model_view_t *, rmgui_rect_t, size_t *first, size_t *end);
int rmgui_model_row_rect(const rmgui_model_view_t *, rmgui_rect_t, size_t, rmgui_rect_t *);
int rmgui_model_hit(rmgui_model_view_t *, rmgui_rect_t, int x, int y, size_t *row);
/* Retains focus/selection by ID after caller edits; absent IDs are removed.
 * Callback refusal leaves the view and its selection storage unchanged. */
int rmgui_model_sync(rmgui_model_view_t *);
/* Selection is transactional on capacity/accessor failure. Ctrl/Shift use
 * RMGUI_INPUT_MOD bits. Scrolling reveals the row without selecting it. */
int rmgui_model_select(rmgui_model_view_t *, size_t row, unsigned mods);
/* Expected O(1) identity membership; NULL/invalid views and NO_ID yield 0. */
int rmgui_model_is_selected(const rmgui_model_view_t *, uint64_t id);
int rmgui_model_scroll_into_view(rmgui_model_view_t *, rmgui_rect_t, size_t row);
/* Pointer, wheel, keyboard, focus and matcher-backed TEXT events. Drag starts
 * after four pixels; insertion geometry is a two-pixel horizontal marker.
 * EXTENDED Ctrl+SPACE toggles focus selection; Shift+SPACE selects the anchor
 * range. MULTI SPACE toggles; otherwise SPACE and ENTER activate.
 * A refusal returns -1 with view/storage/result unchanged. */
int rmgui_model_input(rmgui_model_view_t *, rmgui_rect_t,
    const rmgui_input_t *, rmgui_model_result_t *);
#endif
