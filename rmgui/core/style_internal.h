/*
 * Private seam of the style engine: the schema table, the decode core the
 * KDL frontend drives, and the storage accessors both directions share.
 * Never installed, never included by a consumer.
 */
#ifndef RMGUI_STYLE_INTERNAL_H
#define RMGUI_STYLE_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "style.h"
#include "style_schema.h"

/*
 * The schema table, one row macro per section so a section's rows are
 * contiguous by construction. Sections are listed in rmgui_style_section_t
 * order (style_schema.c asserts it). Row callbacks:
 *   INT(S, name, member, min, max, flags)   an int16_t metric
 *   COLOR(S, name, member, flags)           a 4-byte colour
 *   TEXT(S, member)                         the template's text_style
 * `name` is the normalized KDL leaf name as an identifier; `min..max` is the
 * inclusive valid range rmgui_style_validate enforces, and every builtin
 * value lies inside it.
 */
#define STYLE_SECTIONS(SECTION)                                               \
    SECTION(TOKENS_SPACING)                                                   \
    SECTION(TOKENS_COLORS)                                                    \
    SECTION(TOKENS_TYPOGRAPHY)                                                \
    SECTION(BUTTON)                                                           \
    SECTION(DROPDOWN)                                                         \
    SECTION(SLIDER)                                                           \
    SECTION(RADIO)                                                            \
    SECTION(LIST_ROW)                                                         \
    SECTION(FIELD)                                                            \
    SECTION(TAB)                                                              \
    SECTION(WINDOW_FRAME)                                                     \
    SECTION(CONTEXT_MENU)

#define STYLE_ROWS_TOKENS_SPACING(S, INT, COLOR, TEXT)                        \
    INT(S, xs, spacing.xs, 0, 64, RMGUI_STYLE_FIELD_LITERAL)                  \
    INT(S, sm, spacing.sm, 0, 64, RMGUI_STYLE_FIELD_LITERAL)                  \
    INT(S, md, spacing.md, 0, 64, RMGUI_STYLE_FIELD_LITERAL)                  \
    INT(S, lg, spacing.lg, 0, 64, RMGUI_STYLE_FIELD_LITERAL)                  \
    INT(S, xl, spacing.xl, 0, 64, RMGUI_STYLE_FIELD_LITERAL)

#define STYLE_ROWS_TOKENS_COLORS(S, INT, COLOR, TEXT)                         \
    COLOR(S, surface, colors.surface, 0u)                                     \
    COLOR(S, text, colors.text, 0u)                                           \
    COLOR(S, text_dim, colors.text_dim, 0u)                                   \
    COLOR(S, border, colors.border, 0u)                                       \
    COLOR(S, focus, colors.focus, 0u)

#define STYLE_ROWS_TOKENS_TYPOGRAPHY(S, INT, COLOR, TEXT)                     \
    INT(S, body, typography.body, -8, 48, RMGUI_STYLE_FIELD_LITERAL)          \
    INT(S, heading, typography.heading, -8, 48, RMGUI_STYLE_FIELD_LITERAL)    \
    INT(S, button, typography.button, -8, 48, RMGUI_STYLE_FIELD_LITERAL)

#define STYLE_ROWS_BUTTON(S, INT, COLOR, TEXT)                                \
    INT(S, pad_x, button.pad_x, 0, 64, 0u)                                    \
    INT(S, pad_y, button.pad_y, 0, 64, 0u)                                    \
    INT(S, gap, button.gap, 0, 64, 0u)                                        \
    TEXT(S, button.text_style)                                                \
    COLOR(S, normal, button.normal, 0u)                                       \
    COLOR(S, hover, button.hover, 0u)                                         \
    COLOR(S, pressed, button.pressed, 0u)                                     \
    COLOR(S, text, button.text, 0u)                                           \
    COLOR(S, disabled, button.disabled, 0u)                                   \
    COLOR(S, border, button.border, 0u)                                       \
    COLOR(S, focus, button.focus, 0u)

#define STYLE_ROWS_DROPDOWN(S, INT, COLOR, TEXT)                              \
    INT(S, min_h, dropdown.min_h, 0, 128, 0u)                                 \
    INT(S, pad_x, dropdown.pad_x, 0, 64, 0u)                                  \
    INT(S, pad_y, dropdown.pad_y, 0, 64, 0u)                                  \
    INT(S, gap, dropdown.gap, 0, 64, 0u)                                      \
    INT(S, chevron_w, dropdown.chevron_w, 4, 32, 0u)                          \
    TEXT(S, dropdown.text_style)                                              \
    COLOR(S, normal, dropdown.normal, 0u)                                     \
    COLOR(S, hover, dropdown.hover, 0u)                                       \
    COLOR(S, text, dropdown.text, 0u)                                         \
    COLOR(S, disabled, dropdown.disabled, 0u)                                 \
    COLOR(S, border, dropdown.border, 0u)                                     \
    COLOR(S, focus, dropdown.focus, 0u)

#define STYLE_ROWS_SLIDER(S, INT, COLOR, TEXT)                                \
    INT(S, track_h, slider.track_h, 1, 32, 0u)                                \
    INT(S, thumb_w, slider.thumb_w, 4, 48, 0u)                                \
    COLOR(S, track, slider.track, 0u)                                         \
    COLOR(S, fill, slider.fill, 0u)                                           \
    COLOR(S, thumb, slider.thumb, 0u)                                         \
    COLOR(S, thumb_pressed, slider.thumb_pressed, 0u)                         \
    COLOR(S, notch, slider.notch, 0u)                                         \
    COLOR(S, border, slider.border, 0u)                                       \
    COLOR(S, focus, slider.focus, 0u)

#define STYLE_ROWS_RADIO(S, INT, COLOR, TEXT)                                 \
    INT(S, indicator_size, radio.indicator_size, 8, 64, 0u)                   \
    COLOR(S, normal, radio.normal, 0u)                                        \
    COLOR(S, hover, radio.hover, 0u)                                          \
    COLOR(S, pressed, radio.pressed, 0u)                                      \
    COLOR(S, selected, radio.selected, 0u)                                    \
    COLOR(S, border, radio.border, 0u)                                        \
    COLOR(S, focus, radio.focus, 0u)

#define STYLE_ROWS_LIST_ROW(S, INT, COLOR, TEXT)                              \
    INT(S, min_h, list_row.min_h, 0, 128, 0u)                                 \
    INT(S, pad_x, list_row.pad_x, 0, 64, 0u)                                  \
    INT(S, pad_y, list_row.pad_y, 0, 64, 0u)                                  \
    INT(S, gap, list_row.gap, 0, 64, 0u)                                      \
    TEXT(S, list_row.text_style)                                              \
    COLOR(S, normal, list_row.normal, 0u)                                     \
    COLOR(S, hover, list_row.hover, 0u)                                       \
    COLOR(S, selected, list_row.selected, 0u)                                 \
    COLOR(S, text, list_row.text, 0u)                                         \
    COLOR(S, selected_text, list_row.selected_text, 0u)                       \
    COLOR(S, disabled, list_row.disabled, 0u)                                 \
    COLOR(S, border, list_row.border, 0u)                                     \
    COLOR(S, focus, list_row.focus, 0u)

#define STYLE_ROWS_FIELD(S, INT, COLOR, TEXT)                                 \
    INT(S, pad, field.pad, 0, 64, 0u)                                         \
    INT(S, border_w, field.border_w, 0, 8, 0u)                                \
    COLOR(S, surface, field.surface, 0u)                                      \
    COLOR(S, border, field.border, 0u)                                        \
    COLOR(S, focus, field.focus, 0u)

#define STYLE_ROWS_TAB(S, INT, COLOR, TEXT)                                   \
    INT(S, pad_x, tab.pad_x, 0, 64, 0u)                                       \
    INT(S, pad_y, tab.pad_y, 0, 64, 0u)                                       \
    INT(S, gap, tab.gap, 0, 64, 0u)                                           \
    INT(S, border_w, tab.border_w, 1, 8, 0u)                                  \
    TEXT(S, tab.text_style)                                                   \
    COLOR(S, normal, tab.normal, 0u)                                          \
    COLOR(S, hover, tab.hover, 0u)                                            \
    COLOR(S, pressed, tab.pressed, 0u)                                        \
    COLOR(S, selected, tab.selected, 0u)                                      \
    COLOR(S, text, tab.text, 0u)                                              \
    COLOR(S, disabled, tab.disabled, 0u)                                      \
    COLOR(S, border, tab.border, 0u)                                          \
    COLOR(S, focus, tab.focus, 0u)

#define STYLE_ROWS_WINDOW_FRAME(S, INT, COLOR, TEXT)                          \
    INT(S, title_pad_h, window_frame.title_pad_h, 0, 32, 0u)                  \
    INT(S, border_w, window_frame.border_w, 1, 8, 0u)                         \
    INT(S, control_size, window_frame.control_size, 8, 48, 0u)                \
    INT(S, control_gap, window_frame.control_gap, 0, 16, 0u)                  \
    INT(S, frame_inner_inset, window_frame.frame_inner_inset, 0, 16, 0u)      \
    INT(S, control_right, window_frame.control_right, 0, 16, 0u)              \
    INT(S, control_face_inset, window_frame.control_face_inset, 0, 16, 0u)    \
    INT(S, card_margin, window_frame.card_margin, 0, 32, 0u)                  \
    INT(S, card_close_hit, window_frame.card_close_hit, 8, 48, 0u)            \
    INT(S, card_close_face, window_frame.card_close_face, 4, 32, 0u)          \
    INT(S, tab_gap, window_frame.tab_gap, 0, 16, 0u)                          \
    INT(S, tab_pad_x, window_frame.tab_pad_x, 0, 32, 0u)                      \
    INT(S, tab_start_x, window_frame.tab_start_x, 0, 64, 0u)                  \
    INT(S, orb_x, window_frame.orb_x, 0, 256, 0u)                             \
    INT(S, orb_y, window_frame.orb_y, 0, 256, 0u)                             \
    INT(S, orb_w, window_frame.orb_w, 1, 128, 0u)                             \
    INT(S, orb_h, window_frame.orb_h, 1, 128, 0u)                             \
    INT(S, clock_w, window_frame.clock_w, 1, 256, 0u)                         \
    INT(S, clock_right_pad, window_frame.clock_right_pad, 0, 64, 0u)          \
    INT(S, mixer_w, window_frame.mixer_w, 1, 512, 0u)                         \
    INT(S, mixer_h, window_frame.mixer_h, 1, 256, 0u)                         \
    INT(S, mixer_margin, window_frame.mixer_margin, 0, 64, 0u)                \
    INT(S, resize_grip, window_frame.resize_grip, 1, 48, 0u)                  \
    INT(S, resize_edge, window_frame.resize_edge, 1, 16, 0u)                  \
    TEXT(S, window_frame.text_style)                                          \
    COLOR(S, taskbar_hi, window_frame.taskbar_hi, 0u)                         \
    COLOR(S, taskbar_top, window_frame.taskbar_top, 0u)                       \
    COLOR(S, taskbar_mid, window_frame.taskbar_mid, 0u)                       \
    COLOR(S, taskbar_bot, window_frame.taskbar_bot, 0u)                       \
    COLOR(S, title_edge, window_frame.title_edge, 0u)                         \
    COLOR(S, title_top, window_frame.title_top, 0u)                           \
    COLOR(S, title_bot, window_frame.title_bot, 0u)                           \
    COLOR(S, title_edge_inactive, window_frame.title_edge_inactive, 0u)       \
    COLOR(S, title_top_inactive, window_frame.title_top_inactive, 0u)         \
    COLOR(S, title_bot_inactive, window_frame.title_bot_inactive, 0u)         \
    COLOR(S, frame_inner, window_frame.frame_inner, 0u)                       \
    COLOR(S, frame_outer, window_frame.frame_outer, 0u)                       \
    COLOR(S, bevel_light, window_frame.bevel_light, 0u)                       \
    COLOR(S, bevel_dark, window_frame.bevel_dark, 0u)                         \
    COLOR(S, control_face, window_frame.control_face, 0u)                     \
    COLOR(S, tab_face, window_frame.tab_face, 0u)                             \
    COLOR(S, tab_face_selected, window_frame.tab_face_selected, 0u)           \
    COLOR(S, text, window_frame.text, 0u)                                     \
    COLOR(S, text_disabled, window_frame.text_disabled, 0u)                   \
    COLOR(S, text_edge, window_frame.text_edge, 0u)                           \
    COLOR(S, desktop, window_frame.desktop, 0u)                               \
    COLOR(S, cursor_pal_0, window_frame.cursor_pal[0], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_pal_1, window_frame.cursor_pal[1], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_pal_2, window_frame.cursor_pal[2], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_pal_3, window_frame.cursor_pal[3], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, orb_pal_0, window_frame.orb_pal[0], RMGUI_STYLE_FIELD_PALETTE)   \
    COLOR(S, orb_pal_1, window_frame.orb_pal[1], RMGUI_STYLE_FIELD_PALETTE)   \
    COLOR(S, orb_pal_2, window_frame.orb_pal[2], RMGUI_STYLE_FIELD_PALETTE)   \
    COLOR(S, orb_pal_3, window_frame.orb_pal[3], RMGUI_STYLE_FIELD_PALETTE)   \
    COLOR(S, orb_pal_4, window_frame.orb_pal[4], RMGUI_STYLE_FIELD_PALETTE)   \
    COLOR(S, orb_pal_5, window_frame.orb_pal[5], RMGUI_STYLE_FIELD_PALETTE)

#define STYLE_ROWS_CONTEXT_MENU(S, INT, COLOR, TEXT)                          \
    INT(S, min_w, context_menu.min_w, 64, 512, 0u)                            \
    INT(S, min_h, context_menu.min_h, 12, 96, 0u)                             \
    INT(S, pad_x, context_menu.pad_x, 0, 64, 0u)                              \
    INT(S, pad_y, context_menu.pad_y, 0, 64, 0u)                              \
    INT(S, gap, context_menu.gap, 1, 32, 0u)                                  \
    INT(S, border_w, context_menu.border_w, 1, 8, 0u)                         \
    TEXT(S, context_menu.text_style)                                          \
    COLOR(S, surface, context_menu.surface, 0u)                               \
    COLOR(S, normal, context_menu.normal, 0u)                                 \
    COLOR(S, hover, context_menu.hover, 0u)                                   \
    COLOR(S, pressed, context_menu.pressed, 0u)                               \
    COLOR(S, selected, context_menu.selected, 0u)                             \
    COLOR(S, text, context_menu.text, 0u)                                     \
    COLOR(S, selected_text, context_menu.selected_text, 0u)                   \
    COLOR(S, disabled, context_menu.disabled, 0u)                             \
    COLOR(S, border, context_menu.border, 0u)                                 \
    COLOR(S, focus, context_menu.focus, 0u)                                   \
    COLOR(S, separator, context_menu.separator, 0u)

/* Row indices in table order: STYLE_ROW_<SECTION>_<name>, STYLE_ROW_COUNT. */
#define STYLE_ROW_INDEX_INT(S, name, member, lo, hi, flags) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX_COLOR(S, name, member, flags) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX_TEXT(S, member) STYLE_ROW_##S##_text_style,
#define STYLE_ROW_INDEX(S)                                                    \
    STYLE_ROWS_##S(S, STYLE_ROW_INDEX_INT, STYLE_ROW_INDEX_COLOR,             \
                   STYLE_ROW_INDEX_TEXT)
enum { STYLE_SECTIONS(STYLE_ROW_INDEX) STYLE_ROW_COUNT };

/* Decoder bounds: the grammar nests at most four nodes deep
 * (templates > window-frame > orb-pal > 0); the longest node takes 24
 * arguments (orb-pal); no valid name reaches STYLE_NAME_CAP - 1 bytes. */
#define STYLE_NAME_CAP 24u
#define STYLE_MAX_DEPTH 4u
#define STYLE_MAX_ARGUMENTS 24u
#define STYLE_MAX_NODES 512u
#define STYLE_MAX_VALUES 512u

/* Spelling of each rmgui_style_text_t in KDL. */
extern const char rmgui__style_text_names[RMGUI_STYLE_TEXT_COUNT][8];

/* The row of `section` spelled `name` (normalized), or NULL. */
const rmgui_style_field_t *rmgui__style_schema_find(rmgui_style_section_t section,
                                                    const char *name);
/* Stores `value` into an INT or TEXT_STYLE row unclamped (the decoder keeps
 * out-of-range values so validation reports them). Precondition: `value`
 * fits int16_t. */
void rmgui__style_field_store(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value);
/* snprintf of `message` into a caller error buffer; NULL or cap 0 is a
 * no-op. */
void rmgui__style_copy_error(char *error, size_t cap, const char *message);
/* The scheme whose name, normalized, is `name` (so "gruvbox_dark" finds
 * gruvbox-dark): 0 with `*out` set, or -1 when no scheme is spelled so. */
int rmgui__style_scheme_find(const char *name, rmgui_style_scheme_t *out);

/* One declared value as the frontend read it. */
typedef enum {
    STYLE_VALUE_INTEGER,
    STYLE_VALUE_NAME,
    STYLE_VALUE_COLOR
} style_value_kind_t;

typedef struct {
    uint8_t kind;               /* style_value_kind_t */
    int16_t integer;            /* INTEGER, within -4096..4096 */
    rmgui_color_t color;        /* COLOR */
    char name[STYLE_NAME_CAP];  /* NAME: a normalized identifier */
} style_value_t;

/*
 * One decode in flight: the candidate declaration (starts as the builtin
 * with the decode's base scheme applied), the pending token references of
 * template rows, the scheme node read so far, and the error channel. Tokens
 * apply in document order as they are read; a template value that names a
 * token resolves against the final tokens when the decode finishes.
 */
typedef struct {
    rmgui_style_snapshot_t candidate;
    uint8_t token_ref[STYLE_ROW_COUNT]; /* 0, or 1 + the token row it names */
    uint16_t nodes, values;
    uint8_t schema_seen;
    uint8_t scheme_seen;
    uint8_t scheme;                     /* rmgui_style_scheme_t, once seen */
    uint8_t failed;
    char *error;
    size_t error_cap;
} style_decode_t;

/* What a template field looks like in a declaration. */
typedef enum {
    STYLE_FIELD_UNKNOWN,
    STYLE_FIELD_INT,
    STYLE_FIELD_COLOR,
    STYLE_FIELD_TEXT_STYLE,
    STYLE_FIELD_PAD_SHORTHAND,  /* `pad N` sets both pad-x and pad-y */
    STYLE_FIELD_IGNORED         /* `overflow ellipsis`: declared, stores nothing */
} style_field_shape_t;

/* Starts a decode over the builtin with `base` applied, writing its first
 * failure into `error`. Precondition: `base` is in range. */
void rmgui__style_decode_begin(style_decode_t *decode, rmgui_style_scheme_t base,
                               char *error, size_t error_cap);
/* Records the first failure (formatted) and returns -1; later failures
 * leave the first message in place. */
int rmgui__style_fail(style_decode_t *decode, const char *format, ...);
/* Normalizes a KDL identifier ('-' -> '_', [a-z0-9_] only) into `out`.
 * Returns -1 for an empty, invalid or too long name. */
int rmgui__style_normalized_name(const char *data, size_t length,
                                 char out[STYLE_NAME_CAP]);
/* The template section spelled `name`, or RMGUI_STYLE_SECTION_COUNT. */
rmgui_style_section_t rmgui__style_template_section(const char *name);
/* The declared shape of `field` in template `section`. */
style_field_shape_t rmgui__style_field_shape(rmgui_style_section_t section,
                                             const char *field);
/* Applies one declared value to row `field` of `section`. Returns 0, or -1
 * (via rmgui__style_fail) for an unknown field or an invalid value. */
int rmgui__style_decode_set(style_decode_t *decode, rmgui_style_section_t section,
                            const char *field, const style_value_t *value);
/* Resolves pending token references and validates the candidate. Returns 0
 * when `decode->candidate` is a valid declaration. */
int rmgui__style_decode_finish(style_decode_t *decode);

#endif /* RMGUI_STYLE_INTERNAL_H */
