/*
 * Style: the declaration a host paints with (rmgui_style_snapshot_t), the
 * per-element templates it embeds, resolution of one template for a state
 * set into a paint record, and the bounded KDL codec.
 *
 * Ownership: every snapshot is caller-owned storage. The style engine keeps
 * no state of its own: it never allocates, never retains a pointer past a
 * call and has no current or installed style.
 */
#ifndef RMGUI_STYLE_H
#define RMGUI_STYLE_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"

/* The KDL schema generation the codec reads (`schema 1`) and writes. */
#define RMGUI_STYLE_SCHEMA_VERSION 1u
/* An error buffer of this many bytes holds every codec/validation message. */
#define RMGUI_STYLE_ERROR_CAP 160u
/* Longest KDL text rmgui_style_decode_kdl accepts, in bytes. */
#define RMGUI_STYLE_MAX_BYTES 65536u

/* The element a template styles. */
typedef enum {
    RMGUI_STYLE_CLASS_BUTTON,
    RMGUI_STYLE_CLASS_DROPDOWN,
    RMGUI_STYLE_CLASS_SLIDER,
    RMGUI_STYLE_CLASS_RADIO,
    RMGUI_STYLE_CLASS_LIST_ROW,
    RMGUI_STYLE_CLASS_FIELD,
    RMGUI_STYLE_CLASS_TAB,
    RMGUI_STYLE_CLASS_WINDOW_FRAME,
    RMGUI_STYLE_CLASS_CONTEXT_MENU,
    RMGUI_STYLE_CLASS_COUNT
} rmgui_style_class_t;

/*
 * One painted state flag. Painted states are a SET, not a ladder:
 * SELECTED+FOCUSED is both, and DISABLED reads as inert whatever else is
 * true. NORMAL is the empty set.
 */
typedef enum {
    RMGUI_STYLE_STATE_HOVER    = 1u << 0,
    RMGUI_STYLE_STATE_PRESSED  = 1u << 1,
    RMGUI_STYLE_STATE_FOCUSED  = 1u << 2,
    RMGUI_STYLE_STATE_DISABLED = 1u << 3,
    RMGUI_STYLE_STATE_SELECTED = 1u << 4
} rmgui_style_state_t;
/* The empty state set. */
#define RMGUI_STYLE_STATE_NORMAL     0u
/* Number of rmgui_style_state_t flags. */
#define RMGUI_STYLE_STATE_FLAG_COUNT 5u
/* Every flag set. */
#define RMGUI_STYLE_STATE_ALL        ((1u << RMGUI_STYLE_STATE_FLAG_COUNT) - 1u)
/* A set of rmgui_style_state_t flags; bits above RMGUI_STYLE_STATE_ALL are
 * never valid. */
typedef unsigned rmgui_style_states_t;

/*
 * Writes "NORMAL", or the set's flags in flag order joined with '+'
 * ("HOVER+SELECTED"); bits outside RMGUI_STYLE_STATE_ALL are ignored.
 * snprintf-shaped: returns the bytes the name needs excluding the NUL,
 * writes what fits into `out` (NULL or cap 0 writes nothing) and always
 * terminates what it wrote.
 */
size_t rmgui_style_states_name(rmgui_style_states_t states, char *out, size_t cap);

/* The typography token a template's text uses. */
typedef enum {
    RMGUI_STYLE_TEXT_BODY,
    RMGUI_STYLE_TEXT_HEADING,
    RMGUI_STYLE_TEXT_BUTTON,
    RMGUI_STYLE_TEXT_COUNT
} rmgui_style_text_t;

/*
 * Snapshot storage. Every metric and text-style field is int16_t (a
 * text-style field holds a rmgui_style_text_t), every colour 4 bytes; the
 * valid range of each field is its row in style_schema.h, enforced by
 * rmgui_style_validate. Metrics are logical pixels at 100 % scale; the
 * typography tokens are signed pixel deltas added to the caller's font size.
 */

/* Spacing tokens; a template metric may name one ("md"). Ordered xs..xl. */
typedef struct {
    int16_t xs, sm, md, lg, xl;
} rmgui_style_spacing_t;

/* Colour tokens; a template colour may name one ("border"). */
typedef struct {
    rmgui_color_t surface, text, text_dim, border, focus;
} rmgui_style_colors_t;

/* Font-size deltas per rmgui_style_text_t, in pixels. */
typedef struct {
    int16_t body, heading, button;
} rmgui_style_typography_t;

/* Button template. `focus` strokes a FOCUSED button; the builtin sets it
 * equal to `border`, so focus paints nothing unless a declaration opts in. */
typedef struct {
    int16_t pad_x, pad_y, gap;
    int16_t text_style;
    rmgui_color_t normal, hover, pressed, text, disabled, border, focus;
} rmgui_button_style_t;

/* Dropdown template: the closed row. `chevron_w` is the width reserved for
 * the chevron at the row's right edge. */
typedef struct {
    int16_t min_h, pad_x, pad_y, gap, chevron_w;
    int16_t text_style;
    rmgui_color_t normal, hover, text, disabled, border, focus;
} rmgui_dropdown_style_t;

/* Slider template. */
typedef struct {
    int16_t track_h, thumb_w;
    rmgui_color_t track, fill, thumb, thumb_pressed, notch, border, focus;
} rmgui_slider_style_t;

/* Choice (checkbox / radio) template; KDL section `radio`. */
typedef struct {
    int16_t indicator_size;
    rmgui_color_t normal, hover, pressed, selected, border, focus;
} rmgui_choice_style_t;

/* List-row template; also paints dropdown popup rows. */
typedef struct {
    int16_t min_h, pad_x, pad_y, gap;
    int16_t text_style;
    rmgui_color_t normal, hover, selected;
    rmgui_color_t text, selected_text, disabled, border, focus;
} rmgui_list_row_style_t;

/* Text-field template. */
typedef struct {
    int16_t pad, border_w;
    rmgui_color_t surface, border, focus;
} rmgui_field_style_t;

/* Tab template. */
typedef struct {
    int16_t pad_x, pad_y, gap, border_w;
    int16_t text_style;
    rmgui_color_t normal, hover, pressed, selected;
    rmgui_color_t text, disabled, border, focus;
} rmgui_tab_style_t;

/*
 * Context-menu template: one element with a fixed action vocabulary. `min_h`
 * is the height of each action row; `gap` separates the clipboard actions
 * from SELECT ALL.
 */
typedef struct {
    int16_t min_w, min_h, pad_x, pad_y, gap, border_w;
    int16_t text_style;
    rmgui_color_t surface, normal, hover, pressed, selected;
    rmgui_color_t text, selected_text, disabled, border, focus, separator;
} rmgui_context_menu_style_t;

/* Window-frame template: frame, controls, card, taskbar and desktop chrome.
 * `cursor_pal` and `orb_pal` are RGBA palettes of the cursor and orb
 * sprites. */
typedef struct {
    int16_t title_pad_h, border_w, control_size, control_gap;
    int16_t frame_inner_inset, control_right, control_face_inset;
    int16_t card_margin, card_close_hit, card_close_face;
    int16_t tab_gap, tab_pad_x, tab_start_x;
    int16_t orb_x, orb_y, orb_w, orb_h;
    int16_t clock_w, clock_right_pad;
    int16_t mixer_w, mixer_h, mixer_margin;
    int16_t resize_grip, resize_edge;
    int16_t text_style;
    rmgui_color_t taskbar_hi, taskbar_top, taskbar_mid, taskbar_bot;
    rmgui_color_t title_edge, title_top, title_bot;
    rmgui_color_t title_edge_inactive, title_top_inactive;
    rmgui_color_t title_bot_inactive;
    rmgui_color_t frame_inner, frame_outer;
    rmgui_color_t bevel_light, bevel_dark, control_face;
    rmgui_color_t tab_face, tab_face_selected;
    rmgui_color_t text, text_disabled, text_edge, desktop;
    uint8_t cursor_pal[4][4];
    uint8_t orb_pal[6][4];
} rmgui_window_frame_style_t;

/*
 * A whole declaration: tokens plus one template per style class. Plain
 * value data; copy it by assignment. Every byte is a declared field (no
 * padding), so two snapshots with equal declarations compare equal with
 * memcmp.
 */
typedef struct rmgui_style_snapshot {
    rmgui_style_spacing_t spacing;
    rmgui_style_colors_t colors;
    rmgui_style_typography_t typography;
    rmgui_button_style_t button;
    rmgui_dropdown_style_t dropdown;
    rmgui_slider_style_t slider;
    rmgui_choice_style_t radio;
    rmgui_list_row_style_t list_row;
    rmgui_field_style_t field;
    rmgui_tab_style_t tab;
    rmgui_window_frame_style_t window_frame;
    rmgui_context_menu_style_t context_menu;
} rmgui_style_snapshot_t;

/*
 * One template resolved for one class, state set, font size and scale:
 * scaled metrics in pixels and the colour each painted role takes. Metrics
 * a class does not use are zero; `text`, `border` and `focus` default to the
 * colour tokens, every other unused colour is zero.
 */
typedef struct {
    int min_w, min_h, pad_x, pad_y, gap;
    int chevron_w; /* DROPDOWN: scaled chevron reservation; 0 for every other class */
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
    rmgui_style_states_t states; /* the set this record was resolved for */
    rmgui_style_text_t text_style;
    rmgui_color_t face, border, text, focus, fill, thumb, notch;
    rmgui_color_t surface, separator;
    rmgui_color_t taskbar_hi, taskbar_top, taskbar_mid, taskbar_bot;
    rmgui_color_t title_edge, title_top, title_bot;
    rmgui_color_t frame_inner, frame_outer;
    rmgui_color_t bevel_light, bevel_dark, button_face, tab_face;
    rmgui_color_t text_dim, text_edge, desktop;
    uint8_t cursor_pal[4][4];
    uint8_t orb_pal[6][4];
} rmgui_style_resolved_t;

/* The compiled-in default declaration: read-only, valid, never NULL. A host
 * starts from a copy (`rmgui_style_snapshot_t s = *rmgui_style_builtin();`). */
const rmgui_style_snapshot_t *rmgui_style_builtin(void);

/*
 * A built-in colour scheme: one published palette mapped onto every colour
 * field of a declaration. DEFAULT is the builtin's own colours.
 */
typedef enum {
    RMGUI_STYLE_SCHEME_DEFAULT,
    RMGUI_STYLE_SCHEME_GRUVBOX_DARK,
    RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT,
    RMGUI_STYLE_SCHEME_SOLARIZED_DARK,
    RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT,
    RMGUI_STYLE_SCHEME_TOKYO_NIGHT,
    RMGUI_STYLE_SCHEME_NORD,
    RMGUI_STYLE_SCHEME_DRACULA,
    RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA,
    RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE,
    RMGUI_STYLE_SCHEME_COUNT
} rmgui_style_scheme_t;

/* The scheme's lower-case kebab name ("gruvbox-dark"), the spelling the KDL
 * `scheme` node takes: static storage, NULL when `scheme` is out of range. */
const char *rmgui_style_scheme_name(rmgui_style_scheme_t scheme);

/*
 * Rewrites every colour field of `*snapshot` — the colour tokens and every
 * template colour, the window-frame sprite palettes included — from
 * `scheme`; metrics and typography are unchanged. A valid snapshot stays
 * valid. Returns 0, or -1 when `snapshot` is NULL or `scheme` is out of
 * range, in which case `*snapshot` is unchanged.
 */
int rmgui_style_scheme_apply(rmgui_style_snapshot_t *snapshot,
                             rmgui_style_scheme_t scheme);

/*
 * A lexical role in source code, the unit a syntax highlighter colours.
 * PLAIN is everything no other role claims (identifiers, whitespace).
 */
typedef enum {
    RMGUI_STYLE_SYNTAX_PLAIN,
    RMGUI_STYLE_SYNTAX_KEYWORD,
    RMGUI_STYLE_SYNTAX_TYPE,
    RMGUI_STYLE_SYNTAX_FUNCTION,
    RMGUI_STYLE_SYNTAX_STRING,
    RMGUI_STYLE_SYNTAX_NUMBER,
    RMGUI_STYLE_SYNTAX_COMMENT,
    RMGUI_STYLE_SYNTAX_PREPROCESSOR,
    RMGUI_STYLE_SYNTAX_PUNCTUATION,
    RMGUI_STYLE_SYNTAX_COUNT
} rmgui_style_syntax_t;

/*
 * Writes to `*out` the opaque colour `scheme` gives source text in `role`,
 * for painting on the scheme's text surface: `colors.surface` of a snapshot
 * `scheme` was applied to (rmgui_style_scheme_apply). PLAIN is that
 * snapshot's `colors.text`; every other role differs from PLAIN (PUNCTUATION
 * may equal PLAIN or `colors.text_dim`) and contrasts with the surface at
 * least 4.5:1, COMMENT at least 3:1. Returns 0, or -1 when `out` is NULL or
 * `scheme` or `role` is out of range, in which case `*out` is unchanged.
 */
int rmgui_style_scheme_syntax(rmgui_style_scheme_t scheme,
                              rmgui_style_syntax_t role, rmgui_color_t *out);

/*
 * The one validity check: every field inside its schema row's range
 * (style_schema.h) and the spacing tokens ordered xs <= sm <= md <= lg <= xl.
 * Returns 0 when `snapshot` is valid (and writes "" to `error`), -1 when it
 * is not or is NULL (and writes a message naming the first offending field).
 * `error` may be NULL or `error_cap` 0; a message that does not fit is
 * truncated.
 */
int rmgui_style_validate(const rmgui_style_snapshot_t *snapshot,
                         char *error, size_t error_cap);

/*
 * Resolves `class_id`'s template for the state set `states` at the caller's
 * body font size `font_px` (> 0) and scale `scale_percent` (> 0), into
 * `*out`. Precondition: `snapshot` passed rmgui_style_validate (the builtin
 * and every decode result do); resolution does not re-check template values.
 * Text-bearing classes add their typography delta to `font_px` before
 * scaling. Returns 0 on success; -1 when an argument is NULL or out of
 * range, or when font_px plus the class's typography delta is not a
 * positive int, in which case `*out` is unchanged.
 */
int rmgui_style_resolve(const rmgui_style_snapshot_t *snapshot,
                        rmgui_style_class_t class_id, rmgui_style_states_t states,
                        int font_px, int scale_percent,
                        rmgui_style_resolved_t *out);

/*
 * Writes `snapshot` as schema-1 KDL that rmgui_style_decode_kdl reads back
 * to an equal declaration. snprintf-shaped: returns the bytes the text needs
 * excluding the NUL, writes what fits into `out` (NULL or cap 0 writes
 * nothing) and always terminates what it wrote; a return >= `out_cap` means
 * the text was truncated. Returns 0 when `snapshot` is NULL.
 */
size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *snapshot, char *out,
                              size_t out_cap);

/*
 * Decodes `length` bytes of schema-1 KDL (at most RMGUI_STYLE_MAX_BYTES)
 * into `*out`: the builtin declaration — with the scheme a top-level
 * `scheme "<name>"` node names applied first (rmgui_style_scheme_apply),
 * wherever the node stands — with every declared field replaced, then
 * validated. Returns 0 on success (and writes "" to `error`); -1 when an
 * argument is NULL, the text is too long, malformed, names an unknown node,
 * template, field, token or scheme, declares a second scheme, or declares an
 * invalid value, in which case `*out` is unchanged and `error` names the
 * token that failed. `error` may be NULL or `error_cap` 0. Allocates nothing
 * itself; the KDL parser (vendored ckdl) allocates and frees its own buffers
 * within the call.
 */
int rmgui_style_decode_kdl(const char *text, size_t length,
                           rmgui_style_snapshot_t *out,
                           char *error, size_t error_cap);

/*
 * Checks that decoding `text` yields exactly `expected` (every schema
 * field). Returns 0 when it does (and writes "" to `error`); -1 when decode
 * fails, an argument is NULL, or a field differs, with `error` naming the
 * decode failure or the first differing field and both values.
 */
int rmgui_style_roundtrip_check(const char *text, size_t length,
                                const rmgui_style_snapshot_t *expected,
                                char *error, size_t error_cap);

#endif /* RMGUI_STYLE_H */
