/*
 * ui_style.h — schema-v1 retained-mode UI style system.
 *
 * The style types, the resolution kernel (rmgui/ui_style.c, with its
 * ui_style_builtin.c and ui_style_resolve.c satellites, #783), and the
 * bounded KDL codec (rmgui/ui_style_kdl.c, rmgui/ui_style_encode.c) form one
 * library concern: styles are inert, bounded data that layout resolves once
 * and paint consumes. Text measurement (uifont.h) is a dependency of the
 * kernel, not its owner. Where a style file lives and when it is reloaded is
 * the host's policy, not the library's; the library only decodes the bytes
 * or the open stream a host hands it.
 */
#ifndef AUTOMUGEN_UI_STYLE_H
#define AUTOMUGEN_UI_STYLE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Schema-v1 UI style kernel. Styles are inert, bounded data: layout resolves
 * one record and paint consumes it without invoking stylesheet code.
 */
#define UI_STYLE_SCHEMA_VERSION 1u
#define UI_STYLE_ERROR_CAP 160u
#define UI_STYLE_CACHE_CAP 128u
#define UI_STYLE_MAX_BYTES 65536u
#define UI_STYLE_MAX_DEPTH 8u
#define UI_STYLE_MAX_NODES 512u
#define UI_STYLE_MAX_VALUES 512u
#define UI_STYLE_MAX_STRING 128u

typedef struct {
    uint8_t r, g, b, a;
} ui_style_color_t;

typedef enum {
    UI_STYLE_CLASS_BUTTON,
    UI_STYLE_CLASS_DROPDOWN,
    UI_STYLE_CLASS_SLIDER,
    UI_STYLE_CLASS_RADIO,
    UI_STYLE_CLASS_LIST_ROW,
    UI_STYLE_CLASS_FIELD,
    UI_STYLE_CLASS_TAB,
    UI_STYLE_CLASS_WINDOW_FRAME,
    UI_STYLE_CLASS_CONTEXT_MENU,
    UI_STYLE_CLASS_COUNT
} ui_style_class_t;

/*
 * Painted states are a SET, not a ladder: SELECTED+FOCUSED is both, and
 * DISABLED reads as inert whatever else is true. NORMAL is the empty set.
 * Every painted role picks from the set independently; the merge rule lives
 * once, in ui_style_metrics.
 */
typedef enum {
    UI_STYLE_STATE_HOVER    = 1u << 0,
    UI_STYLE_STATE_PRESSED  = 1u << 1,
    UI_STYLE_STATE_FOCUSED  = 1u << 2,
    UI_STYLE_STATE_DISABLED = 1u << 3,
    UI_STYLE_STATE_SELECTED = 1u << 4
} ui_style_state_t;
#define UI_STYLE_STATE_NORMAL     0u
#define UI_STYLE_STATE_FLAG_COUNT 5u
#define UI_STYLE_STATE_ALL        ((1u << UI_STYLE_STATE_FLAG_COUNT) - 1u)
typedef unsigned ui_style_states_t; /* a set of ui_style_state_t */
/*
 * "NORMAL", or the set's flags in flag order joined with '+'
 * ("hover+selected"). Returns the bytes the name needs excluding the NUL,
 * the way snprintf does, and always terminates what it wrote.
 */
size_t ui_style_states_name(ui_style_states_t states, char *out, size_t cap);

typedef enum {
    UI_STYLE_TEXT_BODY,
    UI_STYLE_TEXT_HEADING,
    UI_STYLE_TEXT_BUTTON,
    UI_STYLE_TEXT_COUNT
} ui_style_text_style_t;

typedef struct {
    int xs, sm, md, lg, xl;
} ui_style_spacing_t;

typedef struct {
    ui_style_color_t surface, text, text_dim, border, focus;
} ui_style_colors_t;

typedef struct {
    int body, heading, button;
} ui_style_typography_t;

/*
 * `focus` is declarable but UNNOTABLE by default (operator ruling,
 * 2026-09-16): the builtin assigns it the same colour as `border`, so a
 * focused button looks exactly like an unfocused one unless a declaration
 * opts into a focus treatment. FOCUSED remains a real attribute -- it is
 * what keyboard control routes on -- it simply paints nothing by default.
 */
typedef struct {
    int pad_x, pad_y, gap;
    ui_style_text_style_t text_style;
    ui_style_color_t normal, hover, pressed, text, disabled, border, focus;
} ui_style_button_template_t;

typedef struct {
    int min_h, pad_x, pad_y, gap, chevron_w;
    ui_style_text_style_t text_style;
    ui_style_color_t normal, hover, text, disabled, border, focus;
} ui_style_dropdown_template_t;

typedef struct {
    int track_h, thumb_w;
    ui_style_color_t track, fill, thumb, thumb_pressed, notch, border, focus;
} ui_style_slider_template_t;
typedef struct {
    int indicator_size;
    ui_style_color_t normal, hover, pressed, selected, border, focus;
} ui_style_radio_template_t;

typedef struct {
    int min_h, pad_x, pad_y, gap;
    ui_style_text_style_t text_style;
    ui_style_color_t normal, hover, selected;
    ui_style_color_t text, selected_text, disabled, border, focus;
} ui_style_list_row_template_t;

typedef struct {
    int pad, border_w;
    ui_style_color_t surface, border, focus;
} ui_style_field_template_t;
typedef struct {
    int pad_x, pad_y, gap, border_w;
    ui_style_text_style_t text_style;
    ui_style_color_t normal, hover, pressed, selected;
    ui_style_color_t text, disabled, border, focus;
} ui_style_tab_template_t;
/*
 * A context menu is one element with a fixed action vocabulary. `min_h` is
 * the height of each action row; `gap` separates the clipboard actions from
 * SELECT ALL. State colors follow the same combinable-set rule as LIST_ROW.
 */
typedef struct {
    int min_w, min_h, pad_x, pad_y, gap, border_w;
    ui_style_text_style_t text_style;
    ui_style_color_t surface, normal, hover, pressed, selected;
    ui_style_color_t text, selected_text, disabled, border, focus, separator;
} ui_style_context_menu_template_t;



typedef struct {
    int title_pad_h, border_w, control_size, control_gap;
    int frame_inner_inset, control_right, control_face_inset;
    int card_margin, card_close_hit, card_close_face;
    int tab_gap, tab_pad_x, tab_start_x;
    int orb_x, orb_y, orb_w, orb_h;
    int clock_w, clock_right_pad;
    int mixer_w, mixer_h, mixer_margin;
    int resize_grip, resize_edge;
    ui_style_text_style_t text_style;
    ui_style_color_t taskbar_hi, taskbar_top, taskbar_mid, taskbar_bot;
    ui_style_color_t title_edge, title_top, title_bot;
    ui_style_color_t title_edge_inactive, title_top_inactive;
    ui_style_color_t title_bot_inactive;
    ui_style_color_t frame_inner, frame_outer;
    ui_style_color_t bevel_light, bevel_dark, control_face;
    ui_style_color_t tab_face, tab_face_selected;
    ui_style_color_t text, text_disabled, text_edge, desktop;
    uint8_t cursor_pal[4][4];
    uint8_t orb_pal[6][4];
} ui_style_window_frame_template_t;

typedef struct ui_style_snapshot {
    unsigned schema_version;
    uint64_t generation;
    ui_style_spacing_t spacing;
    ui_style_colors_t colors;
    ui_style_typography_t typography;
    ui_style_button_template_t button;
    ui_style_dropdown_template_t dropdown;
    ui_style_slider_template_t slider;
    ui_style_radio_template_t radio;
    ui_style_list_row_template_t list_row;
    ui_style_field_template_t field;
    ui_style_tab_template_t tab;
    ui_style_window_frame_template_t window_frame;
    ui_style_context_menu_template_t context_menu;
} ui_style_snapshot_t;

typedef struct {
    uint64_t widget_id;
    ui_style_class_t class_id;
    ui_style_states_t states;
    uint64_t text_hash;
    int font_px;
    int scale_percent;
    int available_x, available_y, available_w, available_h;
} ui_style_query_t;

typedef struct {
    int min_w, min_h, pad_x, pad_y, gap;
    int font_px, line_height;
    int track_h, thumb_w, indicator_size, border_w;
    int title_pad_h, control_size, control_gap;
    int frame_inner_inset, control_right, control_face_inset;
    int card_margin, card_close_hit, card_close_face;
    int tab_gap, tab_pad_x, tab_start_x;
    int orb_x, orb_y, orb_w, orb_h;
    int clock_w, clock_right_pad;
    int mixer_w, mixer_h, mixer_margin;
    int resize_grip, resize_edge;
    int text_width;
    size_t text_bytes;
    uint8_t truncated;
    ui_style_states_t states; /* the set this record was resolved for */
    ui_style_text_style_t text_style;
    ui_style_color_t face, border, text, focus, fill, thumb, notch;
    ui_style_color_t surface, separator;
    ui_style_color_t taskbar_hi, taskbar_top, taskbar_mid, taskbar_bot;
    ui_style_color_t title_edge, title_top, title_bot;
    ui_style_color_t frame_inner, frame_outer;
    ui_style_color_t bevel_light, bevel_dark, button_face, tab_face;
    ui_style_color_t text_dim, text_edge, desktop;
    uint8_t cursor_pal[4][4];
    uint8_t orb_pal[6][4];
} ui_style_resolved_t;

ui_style_snapshot_t *ui_style_load_builtin(void);
const char *ui_style_last_diagnostic(void);
void ui_style_report_diagnostic(const char *message);
int ui_style_inspect(ui_style_class_t class_id, ui_style_states_t states,
                     int font_px, int scale_percent,
                     char *out, size_t out_cap);
int ui_style_validate(const ui_style_snapshot_t *snapshot,
                      char *error, size_t error_cap);
const ui_style_snapshot_t *ui_style_current(void);
int ui_style_install(ui_style_snapshot_t *snapshot,
                     char *error, size_t error_cap);
void ui_style_release(ui_style_snapshot_t *snapshot);
int ui_style_metrics(const ui_style_snapshot_t *snapshot,
                     ui_style_class_t class_id, ui_style_states_t states,
                     int font_px, int scale_percent,
                     ui_style_resolved_t *out);
int ui_style_measure_control(const ui_style_snapshot_t *snapshot,
                             const ui_style_query_t *query, const char *text,
                             ui_style_resolved_t *out);
uint64_t ui_style_hash_text(const char *text);
uint64_t ui_style_resolution_count(void);
uint64_t ui_style_diagnostic_count(void);
size_t ui_style_ellipsize(const char *text, int font_px, int max_width,
                          char *out, size_t out_cap);

/*
 * The KDL codec (rmgui/ui_style_kdl.c with rmgui/ui_style_decode_core.c),
 * both directions out of one schema table (rmgui/ui_style_schema.h and its
 * rmgui/ui_style_schema.c storage). A host that only reads, writes and
 * verifies declarations links those files alone: no discovery policy.
 *
 * ui_style_encode_kdl returns the bytes the text needs excluding the NUL,
 * the way snprintf does, and always terminates what it did write, so a
 * caller sizes its buffer with one call and detects truncation by comparing
 * the return value with its capacity.
 */
size_t ui_style_encode_kdl(const ui_style_snapshot_t *snapshot, char *out,
                           size_t out_cap);
int ui_style_decode_kdl_text(const char *text, size_t length,
                             ui_style_snapshot_t **out,
                             char *error, size_t error_cap);
/*
 * The same decode over a stream the caller opened and still owns (it is
 * read, never closed): decode + build + validate, never install. Reading
 * stops at UI_STYLE_MAX_BYTES; a longer file or a read error is a decode
 * failure. On success *out is a heap snapshot the caller installs or
 * releases and `error` is empty; on failure *out is NULL and `error` names
 * the token that failed, or "style decode failed" when nothing else did.
 */
int ui_style_decode_kdl_file(FILE *file, ui_style_snapshot_t **out,
                             char *error, size_t error_cap);
/*
 * Declaration equality: every schema field, never the generation (which
 * install assigns) and never struct padding. -1 when the two declarations
 * agree, otherwise the table index of the first field that differs, with a
 * human description of the difference in `out`.
 */
long ui_style_snapshot_first_difference(const ui_style_snapshot_t *a,
                                        const ui_style_snapshot_t *b,
                                        char *out, size_t out_cap);
/* decode(text) == expected, with the losing field named in `error`. */
int ui_style_roundtrip_check(const char *text, size_t length,
                             const ui_style_snapshot_t *expected,
                             char *error, size_t error_cap);

/*
 * Deferred-reload seam. ui_style_current polls the installed handler once
 * before the first lookup of a frame, so a host whose own frame-boundary
 * call was skipped still observes a requested reload. A host's style loader
 * installs its handler the moment a reload can become pending; a kernel
 * linked without such a loader simply has no handler and never polls.
 */
typedef void (*ui_style_reload_handler_t)(void);
void ui_style_set_reload_handler(ui_style_reload_handler_t handler);

#endif /* AUTOMUGEN_UI_STYLE_H */
