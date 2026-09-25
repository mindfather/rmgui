/*
 * ui_style_schema.h — the schema-v1 style table, once
 * (docs/rmgui-conformance-design.md §3.4 "one schema table, four consumers").
 *
 * Every scalar of rmgui_style_snapshot_t is ONE row of RMGUI_STYLE_SCHEMA below:
 * its KDL spelling, its storage offset, its kind and the range
 * rmgui_style_validate already enforces. The consumers are expansions of this
 * one table and never keep a second list:
 *
 *   1. the decoder (rmgui/ui_style_decode_core.c): which KDL field names
 *      exist, what kind each carries, and where the decoded value is stored;
 *   2. the encoder (rmgui/ui_style_encode.c): schema-1 KDL text written back
 *      out, so "what would be produced" cannot drift from what is accepted;
 *   3. declaration equality (rmgui_style_first_difference), which is
 *      what makes decode(encode(s)) == s a statement about the whole
 *      declaration and names the field that lost its value;
 *   4. the /rmgui style-variable playground
 *      (src/rmgui-showcase/rmgui_showcase.c), whose control rows ARE these
 *      rows — a field added here becomes editable with no page edit.
 *
 * Completeness is not a convention: rmgui/ui_style_schema.c statically
 * asserts that the rows account for every byte of the snapshot's declaration
 * region, so a dropped row fails the build instead of quietly falling back
 * to the builtin default on the far side of a round trip.
 *
 * The table's rows live in rmgui/ui_style_schema.c; this header is the
 * reader surface. This is the product-facing schema header: hosts and test
 * harnesses include it (never ui_style_decode_internal.h).
 *
 * Provenance: moved from client/src/ui_style_schema.h (#784); the one
 * addition is the section path-prefix reader the split gave the decode
 * core.
 */
#ifndef RMGUI_STYLE_SCHEMA_H
#define RMGUI_STYLE_SCHEMA_H

#include <stddef.h>
#include <stdint.h>

#include "style.h"

/*
 * Sections are the KDL containers: the token groups and the nine
 * templates. `RMGUI_STYLE_SECTION_TOKENS` is the token group that holds bare
 * values; it declares no field of its own today, and a bare token added
 * later belongs there rather than under a prefix.
 */
typedef enum {
    RMGUI_STYLE_SECTION_TOKENS_SPACING,
    RMGUI_STYLE_SECTION_TOKENS,
    RMGUI_STYLE_SECTION_TOKENS_COLORS,
    RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY,
    RMGUI_STYLE_SECTION_BUTTON,
    RMGUI_STYLE_SECTION_DROPDOWN,
    RMGUI_STYLE_SECTION_SLIDER,
    RMGUI_STYLE_SECTION_RADIO,
    RMGUI_STYLE_SECTION_LIST_ROW,
    RMGUI_STYLE_SECTION_FIELD,
    RMGUI_STYLE_SECTION_TAB,
    RMGUI_STYLE_SECTION_WINDOW_FRAME,
    RMGUI_STYLE_SECTION_CONTEXT_MENU,
    RMGUI_STYLE_SECTION_COUNT
} rmgui_style_section_t;

typedef enum {
    RMGUI_STYLE_FIELD_KIND_INT,
    RMGUI_STYLE_FIELD_KIND_COLOR,
    RMGUI_STYLE_FIELD_KIND_TEXT_STYLE
} rmgui_style_field_kind_t;

/*
 * Literal ints refuse the spacing-token spellings ("xs".."xl"): the spacing
 * tokens themselves and the typography deltas are the values those names
 * resolve to, so accepting a name there would be self-referential. Every
 * other metric accepts a token name exactly as the grammar always has.
 */
#define RMGUI_STYLE_FIELD_LITERAL 0x01u
/* A row of window-frame's cursor_pal[]/orb_pal[]: four bytes of an array,
 * written as one entry of a flat palette node in KDL. */
#define RMGUI_STYLE_FIELD_PALETTE 0x02u

typedef struct {
    uint8_t section;  /* rmgui_style_section_t */
    uint8_t kind;     /* rmgui_style_field_kind_t */
    uint8_t flags;
    const char *field; /* normalized (underscored) KDL leaf name */
    uint16_t offset;   /* byte offset inside rmgui_style_snapshot_t */
    int16_t min, max;  /* the range rmgui_style_validate enforces */
} rmgui_style_field_t;

/*
 * The table. INT(section, field-name, member, min, max, flags),
 * COLOR(section, field-name, member, flags), TEXT_STYLE(section, member).
 * Each INT range is what the property can MEAN on a 720 px-minimum sheet
 * (docs/rmgui-tester-round2-design.md §6), not the validator's coarse
 * 0..4096 sanity bound: it is what an editor's track spans and what
 * rmgui_style_field_set_int clamps to, so an invisible value cannot be
 * declared through a slider. Every builtin value (client/src/ui_style.c)
 * is inside its row's range.
 */
#define RMGUI_STYLE_SCHEMA(INT, COLOR, TEXT_STYLE)                               \
    INT(TOKENS_SPACING, "xs", spacing.xs, 0, 64, RMGUI_STYLE_FIELD_LITERAL)      \
    INT(TOKENS_SPACING, "sm", spacing.sm, 0, 64, RMGUI_STYLE_FIELD_LITERAL)      \
    INT(TOKENS_SPACING, "md", spacing.md, 0, 64, RMGUI_STYLE_FIELD_LITERAL)      \
    INT(TOKENS_SPACING, "lg", spacing.lg, 0, 64, RMGUI_STYLE_FIELD_LITERAL)      \
    INT(TOKENS_SPACING, "xl", spacing.xl, 0, 64, RMGUI_STYLE_FIELD_LITERAL)      \
    COLOR(TOKENS_COLORS, "surface", colors.surface, 0u)                       \
    COLOR(TOKENS_COLORS, "text", colors.text, 0u)                             \
    COLOR(TOKENS_COLORS, "text_dim", colors.text_dim, 0u)                     \
    COLOR(TOKENS_COLORS, "border", colors.border, 0u)                         \
    COLOR(TOKENS_COLORS, "focus", colors.focus, 0u)                           \
    INT(TOKENS_TYPOGRAPHY, "body", typography.body, -8, 48,                   \
        RMGUI_STYLE_FIELD_LITERAL)                                               \
    INT(TOKENS_TYPOGRAPHY, "heading", typography.heading, -8, 48,             \
        RMGUI_STYLE_FIELD_LITERAL)                                               \
    INT(TOKENS_TYPOGRAPHY, "button", typography.button, -8, 48,               \
        RMGUI_STYLE_FIELD_LITERAL)                                               \
    INT(BUTTON, "pad_x", button.pad_x, 0, 64, 0u)                             \
    INT(BUTTON, "pad_y", button.pad_y, 0, 64, 0u)                             \
    INT(BUTTON, "gap", button.gap, 0, 64, 0u)                                 \
    TEXT_STYLE(BUTTON, button.text_style)                                     \
    COLOR(BUTTON, "normal", button.normal, 0u)                                \
    COLOR(BUTTON, "hover", button.hover, 0u)                                  \
    COLOR(BUTTON, "pressed", button.pressed, 0u)                              \
    COLOR(BUTTON, "text", button.text, 0u)                                    \
    COLOR(BUTTON, "disabled", button.disabled, 0u)                            \
    COLOR(BUTTON, "border", button.border, 0u)                                \
    COLOR(BUTTON, "focus", button.focus, 0u)                                  \
    INT(DROPDOWN, "min_h", dropdown.min_h, 0, 128, 0u)                        \
    INT(DROPDOWN, "pad_x", dropdown.pad_x, 0, 64, 0u)                         \
    INT(DROPDOWN, "pad_y", dropdown.pad_y, 0, 64, 0u)                         \
    INT(DROPDOWN, "gap", dropdown.gap, 0, 64, 0u)                             \
    INT(DROPDOWN, "chevron_w", dropdown.chevron_w, 4, 32, 0u)                 \
    TEXT_STYLE(DROPDOWN, dropdown.text_style)                                 \
    COLOR(DROPDOWN, "normal", dropdown.normal, 0u)                            \
    COLOR(DROPDOWN, "hover", dropdown.hover, 0u)                              \
    COLOR(DROPDOWN, "text", dropdown.text, 0u)                                \
    COLOR(DROPDOWN, "disabled", dropdown.disabled, 0u)                        \
    COLOR(DROPDOWN, "border", dropdown.border, 0u)                            \
    COLOR(DROPDOWN, "focus", dropdown.focus, 0u)                              \
    INT(SLIDER, "track_h", slider.track_h, 1, 32, 0u)                         \
    INT(SLIDER, "thumb_w", slider.thumb_w, 4, 48, 0u)                         \
    COLOR(SLIDER, "track", slider.track, 0u)                                  \
    COLOR(SLIDER, "fill", slider.fill, 0u)                                    \
    COLOR(SLIDER, "thumb", slider.thumb, 0u)                                  \
    COLOR(SLIDER, "thumb_pressed", slider.thumb_pressed, 0u)                  \
    COLOR(SLIDER, "notch", slider.notch, 0u)                                  \
    COLOR(SLIDER, "border", slider.border, 0u)                                \
    COLOR(SLIDER, "focus", slider.focus, 0u)                                  \
    INT(RADIO, "indicator_size", radio.indicator_size, 8, 64, 0u)             \
    COLOR(RADIO, "normal", radio.normal, 0u)                                  \
    COLOR(RADIO, "hover", radio.hover, 0u)                                    \
    COLOR(RADIO, "pressed", radio.pressed, 0u)                                \
    COLOR(RADIO, "selected", radio.selected, 0u)                              \
    COLOR(RADIO, "border", radio.border, 0u)                                  \
    COLOR(RADIO, "focus", radio.focus, 0u)                                    \
    INT(LIST_ROW, "min_h", list_row.min_h, 0, 128, 0u)                        \
    INT(LIST_ROW, "pad_x", list_row.pad_x, 0, 64, 0u)                         \
    INT(LIST_ROW, "pad_y", list_row.pad_y, 0, 64, 0u)                         \
    INT(LIST_ROW, "gap", list_row.gap, 0, 64, 0u)                             \
    TEXT_STYLE(LIST_ROW, list_row.text_style)                                 \
    COLOR(LIST_ROW, "normal", list_row.normal, 0u)                            \
    COLOR(LIST_ROW, "hover", list_row.hover, 0u)                              \
    COLOR(LIST_ROW, "selected", list_row.selected, 0u)                        \
    COLOR(LIST_ROW, "text", list_row.text, 0u)                                \
    COLOR(LIST_ROW, "selected_text", list_row.selected_text, 0u)              \
    COLOR(LIST_ROW, "disabled", list_row.disabled, 0u)                        \
    COLOR(LIST_ROW, "border", list_row.border, 0u)                            \
    COLOR(LIST_ROW, "focus", list_row.focus, 0u)                              \
    INT(FIELD, "pad", field.pad, 0, 64, 0u)                                   \
    INT(FIELD, "border_w", field.border_w, 0, 8, 0u)                          \
    COLOR(FIELD, "surface", field.surface, 0u)                                \
    COLOR(FIELD, "border", field.border, 0u)                                  \
    COLOR(FIELD, "focus", field.focus, 0u)                                    \
    INT(TAB, "pad_x", tab.pad_x, 0, 64, 0u)                                   \
    INT(TAB, "pad_y", tab.pad_y, 0, 64, 0u)                                   \
    INT(TAB, "gap", tab.gap, 0, 64, 0u)                                       \
    INT(TAB, "border_w", tab.border_w, 1, 8, 0u)                              \
    TEXT_STYLE(TAB, tab.text_style)                                           \
    COLOR(TAB, "normal", tab.normal, 0u)                                      \
    COLOR(TAB, "hover", tab.hover, 0u)                                        \
    COLOR(TAB, "pressed", tab.pressed, 0u)                                    \
    COLOR(TAB, "selected", tab.selected, 0u)                                  \
    COLOR(TAB, "text", tab.text, 0u)                                          \
    COLOR(TAB, "disabled", tab.disabled, 0u)                                  \
    COLOR(TAB, "border", tab.border, 0u)                                      \
    COLOR(TAB, "focus", tab.focus, 0u)                                        \
    INT(WINDOW_FRAME, "title_pad_h", window_frame.title_pad_h, 0, 32, 0u)     \
    INT(WINDOW_FRAME, "border_w", window_frame.border_w, 1, 8, 0u)            \
    INT(WINDOW_FRAME, "control_size", window_frame.control_size, 8, 48, 0u)   \
    INT(WINDOW_FRAME, "control_gap", window_frame.control_gap, 0, 16, 0u)     \
    INT(WINDOW_FRAME, "frame_inner_inset", window_frame.frame_inner_inset,    \
        0, 16, 0u)                                                            \
    INT(WINDOW_FRAME, "control_right", window_frame.control_right, 0, 16,     \
        0u)                                                                   \
    INT(WINDOW_FRAME, "control_face_inset", window_frame.control_face_inset,  \
        0, 16, 0u)                                                            \
    INT(WINDOW_FRAME, "card_margin", window_frame.card_margin, 0, 32, 0u)     \
    INT(WINDOW_FRAME, "card_close_hit", window_frame.card_close_hit, 8, 48,   \
        0u)                                                                   \
    INT(WINDOW_FRAME, "card_close_face", window_frame.card_close_face, 4,     \
        32, 0u)                                                               \
    INT(WINDOW_FRAME, "tab_gap", window_frame.tab_gap, 0, 16, 0u)             \
    INT(WINDOW_FRAME, "tab_pad_x", window_frame.tab_pad_x, 0, 32, 0u)         \
    INT(WINDOW_FRAME, "tab_start_x", window_frame.tab_start_x, 0, 64, 0u)     \
    INT(WINDOW_FRAME, "orb_x", window_frame.orb_x, 0, 256, 0u)                \
    INT(WINDOW_FRAME, "orb_y", window_frame.orb_y, 0, 256, 0u)                \
    INT(WINDOW_FRAME, "orb_w", window_frame.orb_w, 1, 128, 0u)                \
    INT(WINDOW_FRAME, "orb_h", window_frame.orb_h, 1, 128, 0u)                \
    INT(WINDOW_FRAME, "clock_w", window_frame.clock_w, 1, 256, 0u)            \
    INT(WINDOW_FRAME, "clock_right_pad", window_frame.clock_right_pad, 0,     \
        64, 0u)                                                               \
    INT(WINDOW_FRAME, "mixer_w", window_frame.mixer_w, 1, 512, 0u)            \
    INT(WINDOW_FRAME, "mixer_h", window_frame.mixer_h, 1, 256, 0u)            \
    INT(WINDOW_FRAME, "mixer_margin", window_frame.mixer_margin, 0, 64, 0u)   \
    INT(WINDOW_FRAME, "resize_grip", window_frame.resize_grip, 1, 48, 0u)     \
    INT(WINDOW_FRAME, "resize_edge", window_frame.resize_edge, 1, 16, 0u)     \
    TEXT_STYLE(WINDOW_FRAME, window_frame.text_style)                         \
    COLOR(WINDOW_FRAME, "taskbar_hi", window_frame.taskbar_hi, 0u)            \
    COLOR(WINDOW_FRAME, "taskbar_top", window_frame.taskbar_top, 0u)          \
    COLOR(WINDOW_FRAME, "taskbar_mid", window_frame.taskbar_mid, 0u)          \
    COLOR(WINDOW_FRAME, "taskbar_bot", window_frame.taskbar_bot, 0u)          \
    COLOR(WINDOW_FRAME, "title_edge", window_frame.title_edge, 0u)            \
    COLOR(WINDOW_FRAME, "title_top", window_frame.title_top, 0u)              \
    COLOR(WINDOW_FRAME, "title_bot", window_frame.title_bot, 0u)              \
    COLOR(WINDOW_FRAME, "title_edge_inactive",                                \
          window_frame.title_edge_inactive, 0u)                               \
    COLOR(WINDOW_FRAME, "title_top_inactive",                                 \
          window_frame.title_top_inactive, 0u)                                \
    COLOR(WINDOW_FRAME, "title_bot_inactive",                                 \
          window_frame.title_bot_inactive, 0u)                                \
    COLOR(WINDOW_FRAME, "frame_inner", window_frame.frame_inner, 0u)          \
    COLOR(WINDOW_FRAME, "frame_outer", window_frame.frame_outer, 0u)          \
    COLOR(WINDOW_FRAME, "bevel_light", window_frame.bevel_light, 0u)          \
    COLOR(WINDOW_FRAME, "bevel_dark", window_frame.bevel_dark, 0u)            \
    COLOR(WINDOW_FRAME, "control_face", window_frame.control_face, 0u)        \
    COLOR(WINDOW_FRAME, "tab_face", window_frame.tab_face, 0u)                \
    COLOR(WINDOW_FRAME, "tab_face_selected", window_frame.tab_face_selected,  \
          0u)                                                                 \
    COLOR(WINDOW_FRAME, "text", window_frame.text, 0u)                        \
    COLOR(WINDOW_FRAME, "text_disabled", window_frame.text_disabled, 0u)      \
    COLOR(WINDOW_FRAME, "text_edge", window_frame.text_edge, 0u)              \
    COLOR(WINDOW_FRAME, "desktop", window_frame.desktop, 0u)                  \
    COLOR(WINDOW_FRAME, "cursor_pal_0", window_frame.cursor_pal[0],           \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "cursor_pal_1", window_frame.cursor_pal[1],           \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "cursor_pal_2", window_frame.cursor_pal[2],           \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "cursor_pal_3", window_frame.cursor_pal[3],           \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_0", window_frame.orb_pal[0],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_1", window_frame.orb_pal[1],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_2", window_frame.orb_pal[2],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_3", window_frame.orb_pal[3],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_4", window_frame.orb_pal[4],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    COLOR(WINDOW_FRAME, "orb_pal_5", window_frame.orb_pal[5],                 \
          RMGUI_STYLE_FIELD_PALETTE)                                             \
    INT(CONTEXT_MENU, "min_w", context_menu.min_w, 64, 512, 0u)              \
    INT(CONTEXT_MENU, "min_h", context_menu.min_h, 12, 96, 0u)               \
    INT(CONTEXT_MENU, "pad_x", context_menu.pad_x, 0, 64, 0u)                \
    INT(CONTEXT_MENU, "pad_y", context_menu.pad_y, 0, 64, 0u)                \
    INT(CONTEXT_MENU, "gap", context_menu.gap, 1, 32, 0u)                    \
    INT(CONTEXT_MENU, "border_w", context_menu.border_w, 1, 8, 0u)           \
    TEXT_STYLE(CONTEXT_MENU, context_menu.text_style)                          \
    COLOR(CONTEXT_MENU, "surface", context_menu.surface, 0u)                  \
    COLOR(CONTEXT_MENU, "normal", context_menu.normal, 0u)                    \
    COLOR(CONTEXT_MENU, "hover", context_menu.hover, 0u)                      \
    COLOR(CONTEXT_MENU, "pressed", context_menu.pressed, 0u)                  \
    COLOR(CONTEXT_MENU, "selected", context_menu.selected, 0u)                \
    COLOR(CONTEXT_MENU, "text", context_menu.text, 0u)                        \
    COLOR(CONTEXT_MENU, "selected_text", context_menu.selected_text, 0u)      \
    COLOR(CONTEXT_MENU, "disabled", context_menu.disabled, 0u)                \
    COLOR(CONTEXT_MENU, "border", context_menu.border, 0u)                    \
    COLOR(CONTEXT_MENU, "focus", context_menu.focus, 0u)                      \
    COLOR(CONTEXT_MENU, "separator", context_menu.separator, 0u)

/* Rows, in table order. */
size_t rmgui_style_schema_field_count(void);
const rmgui_style_field_t *rmgui_style_schema_field(size_t index);
/* The rows of one section, as a contiguous run of the table. */
const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t s,
                                                       size_t *count);
/* NULL when `section` declares no such field, which is what makes an unknown
 * KDL key an error rather than a silent no-op. */
const rmgui_style_field_t *rmgui_style_schema_find(rmgui_style_section_t section,
                                             const char *field);
/* KDL/diagnostic spelling of a section: "tokens.spacing", "button", ... */
const char *rmgui_style_schema_section_name(rmgui_style_section_t section);
/* The operation-path prefix a section's keys are spelled with
 * ("tokens.spacing", "templates.button"): the operation-path form the decode
 * core matches incoming (key path, value) operations against. */
const char *rmgui_style_schema_section_path_prefix(rmgui_style_section_t section);
/* The section that carries a style class's template. */
rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id);

int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                       const rmgui_style_field_t *field);
void rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                            const rmgui_style_field_t *field, int value);
rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field);
void rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field,
                              rmgui_color_t color);

#endif /* RMGUI_STYLE_SCHEMA_H */
