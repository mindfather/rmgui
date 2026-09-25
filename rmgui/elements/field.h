/* uk_textentry.h — the text-entry passenger vocabulary (#615, #639, #643;
 * split out in #876): the ONE owner's public surface for every editable
 * text buffer in the client. `text` is host storage bound once;
 * `capacity` excludes the terminator; `view_row` is the ONE retained
 * piece of view state — intent, not geometry, clamped by every pass and
 * dropped by any edit or caret motion. Wrap, growth and the visible line
 * window are one deterministic pass, so two painters cannot disagree
 * about a text origin or a scroll offset.
 *
 * State/authority owner: none — pure vocabulary; buffer and view state are
 * the caller's structs, every mutation goes through rmgui/uk_textentry.c.
 *
 * Dependencies: rmgui_rect_t and the measure seams from uk_kernel.h (mutual
 * include; uk_kernel.h defines both before including this header).
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * so consumers need no new include after the #876 move. Hosts read `text`
 * and the layout result; they never write the bytes themselves.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef RMGUI_FIELD_H
#define RMGUI_FIELD_H

#include <stddef.h>

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "scroll.h"
#include "style.h"
#include "text.h"


/* ---- Shared text-entry authority (#615, #639, #643) --------------------
 * ONE owner for every editable text buffer in the client: the surface's
 * program text inputs, the bug-report description and the replay-report
 * note. The caret is always derived from THIS buffer, never from a
 * published tree, a painter snapshot or a per-frame append; an insert or a
 * delete is only ever applied here. Hosts read `text` and the layout
 * result; they never write the bytes themselves.
 *
 * Wrap, growth and the visible line window are one deterministic pass:
 * `first` follows the caret and is derived, never retained, so two
 * painters cannot disagree about a text origin or a scroll offset. */
#define RMGUI_FIELD_FLOW_LINES 64u
#define RMGUI_FIELD_MENU_ITEMS 4
#define RMGUI_FIELD_MENU_WIDTH 104
#define RMGUI_FIELD_MENU_ROW_HEIGHT 20

typedef enum {
    RMGUI_FIELD_MENU_ACTION_COPY = 0,
    RMGUI_FIELD_MENU_ACTION_CUT,
    RMGUI_FIELD_MENU_ACTION_PASTE,
    RMGUI_FIELD_MENU_ACTION_SELECT_ALL
} rmgui_field_menu_action_t;

/* `text` is host storage bound once; `capacity` excludes the terminator.
 * `view_row` is the ONE retained piece of view state: the row a scroll
 * gesture asked to see first. It is intent, not geometry -- every pass
 * clamps it against the wrap it just computed -- and any edit or caret
 * motion drops it, so the caret is back in view the moment you type. */
typedef struct {
    char *text;
    size_t capacity, length, caret, anchor;
    unsigned dragging;
    size_t view_row;
    unsigned view_explicit;
} rmgui_field_t;

typedef struct {
    int font_px, line_height, content_w;
    unsigned min_lines, max_lines;
    rmgui_text_measure_fn measure;
    rmgui_text_prefix_fn prefix;
    void *userdata;
} rmgui_field_metrics_t;

typedef struct { size_t start, end; } rmgui_field_line_t;
typedef struct {
    rmgui_field_line_t lines[RMGUI_FIELD_FLOW_LINES];
    size_t count, first, visible, caret_line;
    /* Caret offsets are relative to the published text origin of the first
     * visible row, so every consumer adds the same one origin. */
    int caret_x, caret_y, content_h;
    /* 0 when a retained scroll left the caret row outside the window: the
     * caret offsets are then off the box and no host may paint one. */
    int caret_in_view;
} rmgui_field_layout_t;

/* Bind host storage and adopt its current contents. Caret lands at the end. */
void rmgui_field_bind(rmgui_field_t *entry, char *storage, size_t capacity);
/* Replace the buffer from an external authority (a program value, a restored
 * draft, a cleared field). Returns 1 when the bytes changed. */
int rmgui_field_adopt(rmgui_field_t *entry, const char *text, size_t length);
/* Edits. 1 changed the buffer, 0 was a no-op, -1 refused (no storage, no
 * bytes for a nonzero length). Insert and backspace delete the selection
 * first; a bounded field fills with as many whole codepoints as fit. */
int rmgui_field_insert(rmgui_field_t *entry, const char *bytes, size_t length);
int rmgui_field_backspace(rmgui_field_t *entry);
int rmgui_field_delete_selection(rmgui_field_t *entry);
/* Caret motion. `delta` is -1/+1 by codepoint, `edge` is -1 home, +1 end.
 * Motion always collapses the selection: one caret, one authority. */
void rmgui_field_move(rmgui_field_t *entry, int delta, int edge);
void rmgui_field_caret_set(rmgui_field_t *entry, size_t byte);
void rmgui_field_select_all(rmgui_field_t *entry);
void rmgui_field_select_none(rmgui_field_t *entry);
/* 1 when a non-empty span is selected; `start`/`end` are UTF-8 boundaries. */
int rmgui_field_selection(const rmgui_field_t *entry,
    size_t *start, size_t *end);
/* Clamp `byte` into the buffer and back onto a UTF-8 boundary. */
size_t rmgui_field_align(const rmgui_field_t *entry, size_t byte);
/* The one wrap/growth/scroll pass. Returns 0 on success. */
int rmgui_field_layout(const rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics, rmgui_field_layout_t *out);
/* Scroll the visible window by whole rows, clamped by the same pass that
 * wraps. Returns 1 when the window moved, 0 when the field is already at
 * that end (the host then chains the gesture to its scroll container) and
 * -1 when the layout could not be computed. */
int rmgui_field_scroll_rows(rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics, int rows);
/* Drop the retained window: the next pass derives it from the caret. */
void rmgui_field_scroll_to_caret(rmgui_field_t *entry);
/* Same pass over borrowed immutable bytes, for a field nobody is editing. */
int rmgui_field_layout_text(const char *text, size_t length, size_t caret,
    const rmgui_field_metrics_t *metrics, rmgui_field_layout_t *out);
/* Byte under a point expressed relative to the text origin. */
size_t rmgui_field_byte_at(const rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics,
    const rmgui_field_layout_t *layout, int dx, int dy);
/* Menu geometry shared by every host: placement clamped into `bounds`. */
rmgui_rect_t rmgui_field_menu_rect(int x, int y, int bounds_w, int bounds_h);
/* Row under a point, or -1 outside the menu. */
int rmgui_field_menu_row(rmgui_rect_t rect, int x, int y);

/*
 * The rows, selection and caret of one editable field, at the text origin
 * its host published. `flow` is the entry authority's own layout pass
 * (rmgui_field_layout / _text): this painter re-wraps nothing and
 * re-measures nothing but the selection's own x offsets. Selection is the
 * inversion those pixels have always been; `sel_end <= sel_start` means no
 * selection, and `caret_visible` is the host's blink decision.
 */
void rmgui_field_paint_text(rmgui_fb_t *fb, int text_x, int text_y,
                          rmgui_rect_t clip, const char *text,
                          const rmgui_field_layout_t *flow,
                          int line_height, int font_px,
                          rmgui_color_t color, size_t sel_start,
                          size_t sel_end, int caret_visible);

/*
 * The ONE overflow pass every editable field in the client shares. The
 * caller supplies the metrics its arranged box implies; this flows the text
 * at that full width and, when the rows overflow the box, reserves the
 * RMGUI_SCROLL_BAR_WIDTH gutter its scrollbar occupies and flows again --
 * exactly how a scroll container decides its bar from content measured at
 * the full width (uk_kernel.c arrange_scroll). Narrowing can only add rows,
 * so a field that overflows at the full width still overflows in the
 * gutter's shadow: the decision is a pure function of the text and cannot
 * oscillate. `metrics` is updated in place, so one call serves the painter,
 * the hit test, a drag and the wheel with the same width.
 *
 * `entry` is the authority for a field being edited; pass NULL to flow
 * borrowed bytes. Returns 0 on success, -1 when the flow failed.
 */
int rmgui_field_flow(const rmgui_field_t *entry, const char *text,
                         size_t length, size_t caret,
                         rmgui_field_metrics_t *metrics,
                         rmgui_field_layout_t *flow);

/*
 * The overflow affordance for one editable field. Geometry is the desktop's
 * ONE scroll model (rmgui_scroll_layout) over the entry authority's own
 * flow -- rows are the unit, `line_height` the scale -- laid out in the
 * RMGUI_SCROLL_BAR_WIDTH gutter at `box`'s right edge, where `box` is the
 * field's visible row box: text origin, full inner width, visible rows.
 * Returns 1 when the field overflows its visible rows, which is the only
 * state that has a bar, and otherwise 0 with `out` zeroed. One arrangement
 * feeds all three consumers: rmgui_scroll_paint above paints it,
 * rmgui_scroll_hit_test routes a press to it, and the row below turns
 * that press into the window the entry authority should show.
 */
int rmgui_field_scroll(rmgui_rect_t box, const rmgui_field_layout_t *flow,
                           int line_height, rmgui_scroll_t *out);

/*
 * The row a pointer inside the affordance asks to see first: the same
 * absolute thumb placement rmgui_scroll_pointer performs for a track
 * press, expressed in the rows rmgui_field_scroll_rows moves by. Routing
 * is by the bar's x band alone, so a drag that runs off either end still
 * pins the window there instead of dropping the gesture. Returns -1 when
 * the point is outside that band or the bar carries no geometry.
 */
int rmgui_field_scroll_row(const rmgui_scroll_t *bar, int line_height,
                               int x, int y);

#endif /* RMGUI_FIELD_H */
