#ifndef RMGUI_MODEL_H
#define RMGUI_MODEL_H
#include <stddef.h>
#include <stdint.h>
#include "geom.h"
#include "input.h"
#include "style.h"

#define RMGUI_MODEL_NO_ID UINT64_MAX
#define RMGUI_MODEL_NO_ROW SIZE_MAX
#define RMGUI_MODEL_TEXT 1u
#define RMGUI_MODEL_ICON 2u
#define RMGUI_MODEL_STATE 4u
#define RMGUI_MODEL_DEPTH 8u
#define RMGUI_MODEL_HEIGHT 16u
#define RMGUI_MODEL_ALL_FIELDS 31u
typedef struct {
    uint64_t id, icon;
    const char *text;
    size_t length, depth, pos_in_set, set_size;
    rmgui_style_states_t states;
    unsigned char has_children, expanded;
} rmgui_model_row_t;
typedef int (*rmgui_model_get_fn)(void *, size_t row, size_t column, rmgui_model_row_t *);
typedef int (*rmgui_model_find_fn)(void *, uint64_t id, size_t *row);
typedef int (*rmgui_model_prefix_fn)(void *, size_t boundary, int64_t *height);
typedef int (*rmgui_model_match_fn)(void *, size_t after, const char *, size_t, size_t *);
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
int rmgui_model_init(rmgui_model_t *, void *, size_t, int,
    rmgui_model_get_fn, rmgui_model_find_fn, rmgui_model_prefix_fn);
int rmgui_model_rows_inserted(rmgui_model_t *, size_t first, size_t count);
int rmgui_model_rows_removed(rmgui_model_t *, size_t first, size_t count);
int rmgui_model_rows_changed(rmgui_model_t *, size_t first, size_t count, unsigned fields);
int rmgui_model_rows_moved(rmgui_model_t *, size_t first, size_t count, size_t destination);
typedef enum { RMGUI_MODEL_SELECT_NONE, RMGUI_MODEL_SELECT_SINGLE,
    RMGUI_MODEL_SELECT_MULTI, RMGUI_MODEL_SELECT_EXTENDED } rmgui_model_selection_t;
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
typedef enum { RMGUI_MODEL_EVENT_NONE, RMGUI_MODEL_EVENT_SELECT,
    RMGUI_MODEL_EVENT_ACTIVATE, RMGUI_MODEL_EVENT_DRAG,
    RMGUI_MODEL_EVENT_SORT, RMGUI_MODEL_EVENT_REORDER,
    RMGUI_MODEL_EVENT_CLAIM } rmgui_model_event_t;
typedef struct {
    rmgui_input_result_t input;
    rmgui_model_event_t event;
    uint64_t id;
    size_t row, column, destination;
    rmgui_rect_t insertion;
} rmgui_model_result_t;
int rmgui_model_view_init(rmgui_model_view_t *, rmgui_model_t *,
    rmgui_model_selection_t, uint64_t *, size_t);
int rmgui_model_visible(rmgui_model_view_t *, rmgui_rect_t, size_t *first, size_t *end);
int rmgui_model_row_rect(const rmgui_model_view_t *, rmgui_rect_t, size_t, rmgui_rect_t *);
int rmgui_model_hit(rmgui_model_view_t *, rmgui_rect_t, int x, int y, size_t *row);
int rmgui_model_sync(rmgui_model_view_t *);
int rmgui_model_select(rmgui_model_view_t *, size_t row, unsigned mods);
int rmgui_model_is_selected(const rmgui_model_view_t *, uint64_t id);
int rmgui_model_scroll_into_view(rmgui_model_view_t *, rmgui_rect_t, size_t row);
typedef struct rmgui_model_painter rmgui_model_painter_t;
int rmgui_model_input(rmgui_model_view_t *, rmgui_rect_t,
    const rmgui_input_t *, const rmgui_model_painter_t *, rmgui_model_result_t *);
#endif
