#ifndef RMGUI_TAB_H
#define RMGUI_TAB_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"
#include "context_menu.h"
#include "ui_context.h"

#define RMGUI_TAB_NONE UINT32_MAX

typedef struct {
    uint64_t tab_id, panel_id, first_focus;
} rmgui_tab_item_t;

typedef enum {
    RMGUI_TAB_FOCUS_KEEP,
    RMGUI_TAB_FOCUS_ENTER_PANEL
} rmgui_tab_focus_t;

typedef enum {
    RMGUI_TAB_SEGMENT_SINGLE = 0,
    RMGUI_TAB_SEGMENT_FIRST = 1,
    RMGUI_TAB_SEGMENT_MIDDLE = 2,
    RMGUI_TAB_SEGMENT_LAST = 3
} rmgui_tab_segment_t;

typedef struct {
    const rmgui_tab_item_t *items;
    uint64_t *saved_focus;
    uint8_t *disabled;
    size_t count, selected, first_visible, visible_count;
    size_t hover;
    size_t pressed;
    uint8_t states;
} rmgui_tab_t;

/** Borrow an initialized tab model and an optional state->count array of
 * NUL-terminated labels. A NULL array or entry omits the label. */
typedef struct {
    const rmgui_tab_t *state;
    const char *const *labels;
} rmgui_tab_view_t;

/** Prepare one tab's label before recording without emitting commands.
 * Index is an absolute tab index. Returns 0 or -1. */
int rmgui_tab_prepare(const rmgui_ui_t *ui, const rmgui_tab_view_t *tabs, size_t index);

/** Draw one tab face from the model's current state. The host supplies its
 * box and owns panel and popup routing. Returns 0 or -1 for invalid arguments
 * or style; paint errors latch on the target. */
int rmgui_tab_draw(const rmgui_ui_t *ui, const rmgui_tab_view_t *tabs,
                   size_t index, rmgui_rect_t box);

int rmgui_tab_init(rmgui_tab_t *self, const rmgui_tab_item_t *items,
                   size_t count, uint64_t *saved_focus, uint8_t *disabled,
                   size_t capacity, size_t selected);

void rmgui_tab_viewport(rmgui_tab_t *self, size_t capacity);

int rmgui_tab_select(rmgui_tab_t *self, size_t index, uint64_t leaving_focus,
                     rmgui_tab_focus_t focus, uint64_t *out_focus);

uint64_t rmgui_tab_panel(const rmgui_tab_t *self);

uint64_t rmgui_tab_enter(const rmgui_tab_t *self);

rmgui_size_t rmgui_tab_measure(const rmgui_font_t *font,
                               const rmgui_style_resolved_t *rs,
                               const char *label);

void rmgui_tab_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                     const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     rmgui_rect_t clip, const char *label);

void rmgui_tab_paint_shelf(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                           rmgui_rect_t strip, rmgui_rect_t clip,
                           rmgui_rect_t selected);

void rmgui_tab_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

void rmgui_tab_paint_segment_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *,
    rmgui_tab_segment_t);

void rmgui_tab_paint_shelf_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_rect_t, rmgui_rect_t, rmgui_rect_t);

rmgui_style_states_t rmgui_tab_states(const rmgui_tab_t *self, size_t tab);

rmgui_input_result_t rmgui_tab_input(rmgui_tab_t *self,
                                     const rmgui_rect_t *tabs,
                                     const rmgui_input_t *in);

typedef enum { RMGUI_TAB_EVENT_NONE, RMGUI_TAB_EVENT_CLOSE,
    RMGUI_TAB_EVENT_REORDER } rmgui_tab_event_kind_t;
typedef struct { rmgui_tab_event_kind_t kind; size_t from, insertion; }
    rmgui_tab_event_t;
typedef struct {
    rmgui_tab_t *tabs;
    const char *const *labels;
    const uint8_t *closable;
    rmgui_rect_t *rects, *closes;
    rmgui_context_menu_item_t *menu_items;
    size_t capacity, close_pressed, drag_from, insertion;
    int tab_width, button_width, drag_x;
    uint8_t dragging, menu_open;
    rmgui_rect_t bounds, previous, next, list, marker;
    rmgui_context_menu_t menu;
} rmgui_tab_strip_t;

/** Resolve an authored tab or control style on demand, returning 0 or -1.
 * A NULL resolver selects the UI theme's TAB and BUTTON classes. */
typedef int (*rmgui_tab_strip_style_fn)(void *context, rmgui_style_class_t class_id,
    rmgui_style_states_t states, rmgui_style_resolved_t *out);

/** Prepare the arranged strip's visible labels and controls before recording,
 * without emitting commands. Use the same optional resolver as for drawing.
 * Returns 0 or -1 for invalid arguments, style or preparation. */
int rmgui_tab_strip_prepare(const rmgui_ui_t *ui, const rmgui_tab_strip_t *strip,
                            rmgui_tab_strip_style_fn resolve, void *context);

/** Draw the arranged strip, excluding its host-routed popup. The optional
 * resolver supplies styles one at a time without a caller-owned style array.
 * Returns 0 or -1 for invalid arguments or style; paint errors latch on the target.
 * A resolver failure does not roll back tabs that were already drawn. */
int rmgui_tab_strip_draw(const rmgui_ui_t *ui, const rmgui_tab_strip_t *strip,
                         rmgui_tab_strip_style_fn resolve, void *context);

int rmgui_tab_strip_init(rmgui_tab_strip_t *, rmgui_tab_t *,
    const char *const *labels, const uint8_t *closable, rmgui_rect_t *rects,
    rmgui_rect_t *closes, rmgui_context_menu_item_t *menu_items,
    size_t capacity, int tab_width, int button_width);
int rmgui_tab_strip_layout(rmgui_tab_strip_t *, rmgui_rect_t);
int rmgui_tab_strip_scroll(rmgui_tab_strip_t *, int delta);
int rmgui_tab_strip_input(rmgui_tab_strip_t *, rmgui_rect_t popup,
    const rmgui_style_resolved_t *popup_style, const rmgui_input_t *,
    rmgui_input_result_t *result, rmgui_tab_event_t *event);
void rmgui_tab_strip_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_tab_strip_t *, const rmgui_style_resolved_t *tabs,
    const rmgui_style_resolved_t *controls, rmgui_rect_t clip);
void rmgui_tab_strip_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_tab_strip_t *, const rmgui_style_resolved_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t);

#endif /* RMGUI_TAB_H */
