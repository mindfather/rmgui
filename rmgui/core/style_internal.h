/* Internal schema row source and bounded codec seam. */
#ifndef RMGUI_STYLE_INTERNAL_H
#define RMGUI_STYLE_INTERNAL_H
#include <stddef.h>
#include <stdint.h>
#include "style.h"
#include "style_schema.h"

#define STYLE_SECTIONS(SECTION) \
    SECTION(SPACING) \
    SECTION(FONT_SIZE_DELTA) \
    SECTION(COLORS) \
    SECTION(BUTTON) \
    SECTION(DROPDOWN) \
    SECTION(SLIDER) \
    SECTION(CHOICE) \
    SECTION(LIST_ROW) \
    SECTION(TEXT_FIELD) \
    SECTION(TAB) \
    SECTION(WINDOW) \
    SECTION(CONTEXT_MENU) \
    SECTION(CHART) \
    SECTION(DESKTOP)

#define STYLE_ROWS_SPACING(S, INT, COLOR, TEXT, SPRING) \
    INT(S, xs, "xs", spacing.xs, 0, 64, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, sm, "sm", spacing.sm, 0, 64, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, md, "md", spacing.md, 0, 64, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, lg, "lg", spacing.lg, 0, 64, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, xl, "xl", spacing.xl, 0, 64, RMGUI_STYLE_FIELD_LITERAL)

#define STYLE_ROWS_FONT_SIZE_DELTA(S, INT, COLOR, TEXT, SPRING) \
    INT(S, body, "body", font_size_delta.body, -8, 48, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, heading, "heading", font_size_delta.heading, -8, 48, RMGUI_STYLE_FIELD_LITERAL) \
    INT(S, control, "control", font_size_delta.control, -8, 48, RMGUI_STYLE_FIELD_LITERAL)

#define STYLE_ROWS_COLORS(S, INT, COLOR, TEXT, SPRING) \
    COLOR(S, background, "background", colors.background, 0u) \
    COLOR(S, panel, "panel", colors.panel, 0u) \
    COLOR(S, raised, "raised", colors.raised, 0u) \
    COLOR(S, hover, "hover", colors.hover, 0u) \
    COLOR(S, pressed, "pressed", colors.pressed, 0u) \
    COLOR(S, text, "text", colors.text, 0u) \
    COLOR(S, text_muted, "text-muted", colors.text_muted, 0u) \
    COLOR(S, border, "border", colors.border, 0u) \
    COLOR(S, border_strong, "border-strong", colors.border_strong, 0u) \
    COLOR(S, accent, "accent", colors.accent, 0u) \
    COLOR(S, focus, "focus", colors.focus, 0u)

#define STYLE_ROWS_BUTTON(S, INT, COLOR, TEXT, SPRING) \
    INT(S, padding_x, "padding-x", button.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", button.padding_y, 0, 64, 0u) \
    TEXT(S, text_style, "text-style", button.text_style) \
    COLOR(S, background, "background", button.background, 0u) \
    COLOR(S, background_hover, "background-hover", button.background_hover, 0u) \
    COLOR(S, background_pressed, "background-pressed", button.background_pressed, 0u) \
    COLOR(S, text, "text", button.text, 0u) \
    COLOR(S, overlay_disabled, "overlay-disabled", button.overlay_disabled, 0u) \
    COLOR(S, border, "border", button.border, 0u) \
    COLOR(S, border_focused, "border-focused", button.border_focused, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", button.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", button.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", button.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", button.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", button.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", button.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", button.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", button.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", button.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", button.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", button.motion.lift_shadow, 0u)

#define STYLE_ROWS_DROPDOWN(S, INT, COLOR, TEXT, SPRING) \
    INT(S, min_height, "min-height", dropdown.min_height, 0, 128, 0u) \
    INT(S, padding_x, "padding-x", dropdown.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", dropdown.padding_y, 0, 64, 0u) \
    INT(S, chevron_width, "chevron-width", dropdown.chevron_width, 4, 32, 0u) \
    TEXT(S, text_style, "text-style", dropdown.text_style) \
    COLOR(S, background, "background", dropdown.background, 0u) \
    COLOR(S, background_hover, "background-hover", dropdown.background_hover, 0u) \
    COLOR(S, text, "text", dropdown.text, 0u) \
    COLOR(S, background_disabled, "background-disabled", dropdown.background_disabled, 0u) \
    COLOR(S, border, "border", dropdown.border, 0u) \
    COLOR(S, border_focused, "border-focused", dropdown.border_focused, 0u) \
    COLOR(S, chevron, "chevron", dropdown.chevron, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", dropdown.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", dropdown.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", dropdown.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", dropdown.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", dropdown.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", dropdown.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", dropdown.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", dropdown.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", dropdown.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", dropdown.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", dropdown.motion.lift_shadow, 0u)

#define STYLE_ROWS_SLIDER(S, INT, COLOR, TEXT, SPRING) \
    INT(S, track_height, "track-height", slider.track_height, 1, 32, 0u) \
    INT(S, thumb_width, "thumb-width", slider.thumb_width, 4, 48, 0u) \
    COLOR(S, track, "track", slider.track, 0u) \
    COLOR(S, track_filled, "track-filled", slider.track_filled, 0u) \
    COLOR(S, thumb, "thumb", slider.thumb, 0u) \
    COLOR(S, thumb_pressed, "thumb-pressed", slider.thumb_pressed, 0u) \
    COLOR(S, tick, "tick", slider.tick, 0u) \
    COLOR(S, thumb_border, "thumb-border", slider.thumb_border, 0u) \
    COLOR(S, thumb_border_focused, "thumb-border-focused", slider.thumb_border_focused, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", slider.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", slider.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", slider.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", slider.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", slider.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", slider.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", slider.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", slider.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", slider.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", slider.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", slider.motion.lift_shadow, 0u)

#define STYLE_ROWS_CHOICE(S, INT, COLOR, TEXT, SPRING) \
    INT(S, indicator_size, "indicator-size", choice.indicator_size, 8, 64, 0u) \
    COLOR(S, indicator, "indicator", choice.indicator, 0u) \
    COLOR(S, indicator_hover, "indicator-hover", choice.indicator_hover, 0u) \
    COLOR(S, indicator_pressed, "indicator-pressed", choice.indicator_pressed, 0u) \
    COLOR(S, mark, "mark", choice.mark, 0u) \
    COLOR(S, indicator_border, "indicator-border", choice.indicator_border, 0u) \
    COLOR(S, indicator_border_focused, "indicator-border-focused", choice.indicator_border_focused, 0u) \
    COLOR(S, text, "text", choice.text, 0u) \
    COLOR(S, text_disabled, "text-disabled", choice.text_disabled, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", choice.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", choice.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", choice.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", choice.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", choice.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", choice.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", choice.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", choice.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", choice.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", choice.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", choice.motion.lift_shadow, 0u)

#define STYLE_ROWS_LIST_ROW(S, INT, COLOR, TEXT, SPRING) \
    INT(S, min_height, "min-height", list_row.min_height, 0, 128, 0u) \
    INT(S, padding_x, "padding-x", list_row.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", list_row.padding_y, 0, 64, 0u) \
    TEXT(S, text_style, "text-style", list_row.text_style) \
    COLOR(S, background, "background", list_row.background, 0u) \
    COLOR(S, background_hover, "background-hover", list_row.background_hover, 0u) \
    COLOR(S, background_selected, "background-selected", list_row.background_selected, 0u) \
    COLOR(S, text, "text", list_row.text, 0u) \
    COLOR(S, text_selected, "text-selected", list_row.text_selected, 0u) \
    COLOR(S, text_disabled, "text-disabled", list_row.text_disabled, 0u) \
    COLOR(S, border, "border", list_row.border, 0u) \
    COLOR(S, border_focused, "border-focused", list_row.border_focused, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", list_row.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", list_row.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", list_row.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", list_row.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", list_row.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", list_row.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", list_row.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", list_row.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", list_row.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", list_row.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", list_row.motion.lift_shadow, 0u)

#define STYLE_ROWS_TEXT_FIELD(S, INT, COLOR, TEXT, SPRING) \
    INT(S, padding, "padding", text_field.padding, 0, 64, 0u) \
    INT(S, border_width, "border-width", text_field.border_width, 0, 8, 0u) \
    COLOR(S, background, "background", text_field.background, 0u) \
    COLOR(S, border, "border", text_field.border, 0u) \
    COLOR(S, border_focused, "border-focused", text_field.border_focused, 0u) \
    COLOR(S, text, "text", text_field.text, 0u) \
    COLOR(S, text_disabled, "text-disabled", text_field.text_disabled, 0u) \
    COLOR(S, text_placeholder, "text-placeholder", text_field.text_placeholder, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", text_field.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", text_field.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", text_field.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", text_field.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", text_field.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", text_field.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", text_field.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", text_field.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", text_field.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", text_field.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", text_field.motion.lift_shadow, 0u)

#define STYLE_ROWS_TAB(S, INT, COLOR, TEXT, SPRING) \
    INT(S, padding_x, "padding-x", tab.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", tab.padding_y, 0, 64, 0u) \
    INT(S, gap, "gap", tab.gap, 0, 64, 0u) \
    INT(S, border_width, "border-width", tab.border_width, 1, 8, 0u) \
    TEXT(S, text_style, "text-style", tab.text_style) \
    COLOR(S, background, "background", tab.background, 0u) \
    COLOR(S, background_hover, "background-hover", tab.background_hover, 0u) \
    COLOR(S, background_pressed, "background-pressed", tab.background_pressed, 0u) \
    COLOR(S, background_selected, "background-selected", tab.background_selected, 0u) \
    COLOR(S, text, "text", tab.text, 0u) \
    COLOR(S, background_disabled, "background-disabled", tab.background_disabled, 0u) \
    COLOR(S, border, "border", tab.border, 0u) \
    COLOR(S, border_focused, "border-focused", tab.border_focused, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", tab.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", tab.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", tab.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", tab.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", tab.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", tab.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", tab.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", tab.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", tab.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", tab.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", tab.motion.lift_shadow, 0u)

#define STYLE_ROWS_WINDOW(S, INT, COLOR, TEXT, SPRING) \
    INT(S, title_extra_height, "title-extra-height", window.title_extra_height, 0, 32, 0u) \
    INT(S, border_width, "border-width", window.border_width, 1, 8, 0u) \
    INT(S, title_button_size, "title-button-size", window.title_button_size, 8, 48, 0u) \
    INT(S, title_button_gap, "title-button-gap", window.title_button_gap, 0, 16, 0u) \
    INT(S, inner_border_inset, "inner-border-inset", window.inner_border_inset, 0, 16, 0u) \
    INT(S, title_button_margin_right, "title-button-margin-right", window.title_button_margin_right, 0, 16, 0u) \
    INT(S, title_button_bevel_width, "title-button-bevel-width", window.title_button_bevel_width, 0, 16, 0u) \
    INT(S, card_close_margin_right_pct, "card-close-margin-right-pct", window.card_close_margin_right_pct, 0, 100, 0u) \
    INT(S, card_close_size_pct, "card-close-size-pct", window.card_close_size_pct, 1, 100, 0u) \
    INT(S, resize_corner_size, "resize-corner-size", window.resize_corner_size, 1, 48, 0u) \
    INT(S, resize_edge_width, "resize-edge-width", window.resize_edge_width, 1, 16, 0u) \
    TEXT(S, text_style, "text-style", window.text_style) \
    COLOR(S, title_highlight_focused, "title-highlight-focused", window.title_highlight_focused, 0u) \
    COLOR(S, title_top_focused, "title-top-focused", window.title_top_focused, 0u) \
    COLOR(S, title_bottom_focused, "title-bottom-focused", window.title_bottom_focused, 0u) \
    COLOR(S, title_highlight, "title-highlight", window.title_highlight, 0u) \
    COLOR(S, title_top, "title-top", window.title_top, 0u) \
    COLOR(S, title_bottom, "title-bottom", window.title_bottom, 0u) \
    COLOR(S, inner_border, "inner-border", window.inner_border, 0u) \
    COLOR(S, border, "border", window.border, 0u) \
    COLOR(S, bevel_light, "bevel-light", window.bevel_light, 0u) \
    COLOR(S, bevel_dark, "bevel-dark", window.bevel_dark, 0u) \
    COLOR(S, title_button, "title-button", window.title_button, 0u) \
    COLOR(S, text, "text", window.text, 0u) \
    COLOR(S, text_disabled, "text-disabled", window.text_disabled, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", window.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", window.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", window.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", window.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", window.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", window.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", window.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", window.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", window.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", window.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", window.motion.lift_shadow, 0u)

#define STYLE_ROWS_CONTEXT_MENU(S, INT, COLOR, TEXT, SPRING) \
    INT(S, min_width, "min-width", context_menu.min_width, 64, 512, 0u) \
    INT(S, item_height, "item-height", context_menu.item_height, 12, 96, 0u) \
    INT(S, padding_x, "padding-x", context_menu.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", context_menu.padding_y, 0, 64, 0u) \
    INT(S, separator_gap, "separator-gap", context_menu.separator_gap, 1, 32, 0u) \
    INT(S, border_width, "border-width", context_menu.border_width, 1, 8, 0u) \
    TEXT(S, text_style, "text-style", context_menu.text_style) \
    COLOR(S, background, "background", context_menu.background, 0u) \
    COLOR(S, item_background, "item-background", context_menu.item_background, 0u) \
    COLOR(S, item_background_hover, "item-background-hover", context_menu.item_background_hover, 0u) \
    COLOR(S, item_background_pressed, "item-background-pressed", context_menu.item_background_pressed, 0u) \
    COLOR(S, item_background_selected, "item-background-selected", context_menu.item_background_selected, 0u) \
    COLOR(S, text, "text", context_menu.text, 0u) \
    COLOR(S, text_selected, "text-selected", context_menu.text_selected, 0u) \
    COLOR(S, text_disabled, "text-disabled", context_menu.text_disabled, 0u) \
    COLOR(S, border, "border", context_menu.border, 0u) \
    COLOR(S, item_border_focused, "item-border-focused", context_menu.item_border_focused, 0u) \
    COLOR(S, separator, "separator", context_menu.separator, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", context_menu.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", context_menu.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", context_menu.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", context_menu.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", context_menu.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", context_menu.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", context_menu.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", context_menu.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", context_menu.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", context_menu.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", context_menu.motion.lift_shadow, 0u)
#define STYLE_ROWS_CHART(S, INT, COLOR, TEXT, SPRING) \
    INT(S, padding_x, "padding-x", chart.padding_x, 0, 64, 0u) \
    INT(S, padding_y, "padding-y", chart.padding_y, 0, 64, 0u) \
    TEXT(S, axis_text_style, "axis-text-style", chart.axis_text_style) \
    COLOR(S, background, "background", chart.background, 0u) \
    COLOR(S, grid, "grid", chart.grid, 0u) \
    COLOR(S, grid_strong, "grid-strong", chart.grid_strong, 0u) \
    COLOR(S, border, "border", chart.border, 0u) \
    COLOR(S, crosshair, "crosshair", chart.crosshair, 0u) \
    COLOR(S, series_0, "series-0", chart.series[0], 0u) \
    COLOR(S, series_1, "series-1", chart.series[1], 0u) \
    COLOR(S, series_2, "series-2", chart.series[2], 0u) \
    COLOR(S, series_3, "series-3", chart.series[3], 0u) \
    COLOR(S, series_4, "series-4", chart.series[4], 0u) \
    COLOR(S, series_5, "series-5", chart.series[5], 0u) \
    COLOR(S, up, "up", chart.up, 0u) \
    COLOR(S, down, "down", chart.down, 0u) \
    INT(S, press_shake_amplitude, "press-shake-amplitude", chart.motion.press_shake_amplitude, 0, 32, 0u) \
    INT(S, press_shake_duration_ms, "press-shake-duration-ms", chart.motion.press_shake_duration_ms, 0, 2000, 0u) \
    INT(S, refusal_shake_amplitude, "refusal-shake-amplitude", chart.motion.refusal_shake_amplitude, 0, 32, 0u) \
    INT(S, refusal_shake_duration_ms, "refusal-shake-duration-ms", chart.motion.refusal_shake_duration_ms, 0, 2000, 0u) \
    INT(S, press_pop_scale_pct, "press-pop-scale-pct", chart.motion.press_pop_scale_pct, 100, 150, 0u) \
    INT(S, hover_glow_blur, "hover-glow-blur", chart.motion.hover_glow_blur, 0, 16, 0u) \
    INT(S, lift_scale_pct, "lift-scale-pct", chart.motion.lift_scale_pct, 100, 150, 0u) \
    INT(S, lift_shadow_blur, "lift-shadow-blur", chart.motion.lift_shadow_blur, 0, 16, 0u) \
    SPRING(S, spring_preset, "spring-preset", chart.motion.spring_preset, 0, RMGUI_STYLE_SPRING_COUNT - 1, 0u) \
    COLOR(S, hover_glow, "hover-glow", chart.motion.hover_glow, 0u) \
    COLOR(S, lift_shadow, "lift-shadow", chart.motion.lift_shadow, 0u)

#define STYLE_ROWS_DESKTOP(S, INT, COLOR, TEXT, SPRING) \
    INT(S, taskbar_button_gap, "taskbar-button-gap", desktop.taskbar_button_gap, 0, 16, 0u) \
    INT(S, taskbar_button_padding_x, "taskbar-button-padding-x", desktop.taskbar_button_padding_x, 0, 32, 0u) \
    INT(S, taskbar_buttons_left, "taskbar-buttons-left", desktop.taskbar_buttons_left, 0, 64, 0u) \
    INT(S, start_orb_left, "start-orb-left", desktop.start_orb_left, 0, 256, 0u) \
    INT(S, start_orb_top, "start-orb-top", desktop.start_orb_top, 0, 256, 0u) \
    INT(S, start_orb_width, "start-orb-width", desktop.start_orb_width, 1, 128, 0u) \
    INT(S, start_orb_height, "start-orb-height", desktop.start_orb_height, 1, 128, 0u) \
    INT(S, clock_min_width, "clock-min-width", desktop.clock_min_width, 1, 256, 0u) \
    INT(S, clock_margin_right, "clock-margin-right", desktop.clock_margin_right, 0, 64, 0u) \
    INT(S, volume_mixer_width, "volume-mixer-width", desktop.volume_mixer_width, 1, 512, 0u) \
    INT(S, volume_mixer_height, "volume-mixer-height", desktop.volume_mixer_height, 1, 256, 0u) \
    INT(S, volume_mixer_margin, "volume-mixer-margin", desktop.volume_mixer_margin, 0, 64, 0u) \
    COLOR(S, taskbar_highlight, "taskbar-highlight", desktop.taskbar_highlight, 0u) \
    COLOR(S, taskbar_top, "taskbar-top", desktop.taskbar_top, 0u) \
    COLOR(S, taskbar_middle, "taskbar-middle", desktop.taskbar_middle, 0u) \
    COLOR(S, taskbar_bottom, "taskbar-bottom", desktop.taskbar_bottom, 0u) \
    COLOR(S, taskbar_button, "taskbar-button", desktop.taskbar_button, 0u) \
    COLOR(S, taskbar_button_selected, "taskbar-button-selected", desktop.taskbar_button_selected, 0u) \
    COLOR(S, taskbar_text_shadow, "taskbar-text-shadow", desktop.taskbar_text_shadow, 0u) \
    COLOR(S, background, "background", desktop.background, 0u) \
    COLOR(S, cursor_palette_0, "cursor-palette-0", desktop.cursor_palette[0], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_palette_1, "cursor-palette-1", desktop.cursor_palette[1], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_palette_2, "cursor-palette-2", desktop.cursor_palette[2], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, cursor_palette_3, "cursor-palette-3", desktop.cursor_palette[3], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_0, "start-orb-palette-0", desktop.start_orb_palette[0], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_1, "start-orb-palette-1", desktop.start_orb_palette[1], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_2, "start-orb-palette-2", desktop.start_orb_palette[2], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_3, "start-orb-palette-3", desktop.start_orb_palette[3], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_4, "start-orb-palette-4", desktop.start_orb_palette[4], RMGUI_STYLE_FIELD_PALETTE) \
    COLOR(S, start_orb_palette_5, "start-orb-palette-5", desktop.start_orb_palette[5], RMGUI_STYLE_FIELD_PALETTE)

#define STYLE_ROW_INDEX_INT(S, name, spelling, member, lo, hi, flags) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX_COLOR(S, name, spelling, member, flags) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX_TEXT(S, name, spelling, member) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX_SPRING(S, name, spelling, member, lo, hi, flags) STYLE_ROW_##S##_##name,
#define STYLE_ROW_INDEX(S) STYLE_ROWS_##S(S, STYLE_ROW_INDEX_INT, STYLE_ROW_INDEX_COLOR, STYLE_ROW_INDEX_TEXT, STYLE_ROW_INDEX_SPRING)
enum { STYLE_SECTIONS(STYLE_ROW_INDEX) STYLE_ROW_COUNT };
_Static_assert(STYLE_ROW_COUNT == 291, "schema-2 has exactly 291 rows");
_Static_assert(STYLE_ROW_COUNT <= 320, "snapshot reference capacity");
#define STYLE_NAME_CAP 40u
#define STYLE_MAX_DEPTH 4u
#define STYLE_MAX_ARGUMENTS 24u
#define STYLE_MAX_NODES 512u
#define STYLE_MAX_VALUES 1024u
extern const char rmgui__style_text_names[RMGUI_STYLE_TEXT_COUNT][8];
extern const char rmgui__style_spring_names[RMGUI_STYLE_SPRING_COUNT][9];
const rmgui_style_field_t *rmgui__style_schema_find(rmgui_style_section_t section,
                                                    const char *name);
void rmgui__style_field_store(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value);
void rmgui__style_copy_error(char *error, size_t cap, const char *message);
int rmgui__style_scheme_find(const char *name, rmgui_style_scheme_t *out);
typedef enum { STYLE_VALUE_INTEGER, STYLE_VALUE_NAME, STYLE_VALUE_COLOR } style_value_kind_t;
typedef struct {
    uint8_t kind;
    int16_t integer;
    rmgui_color_t color;
    char name[STYLE_NAME_CAP];
} style_value_t;
typedef struct {
    rmgui_style_snapshot_t candidate;
    uint8_t token_ref[STYLE_ROW_COUNT];
    uint16_t nodes, values;
    uint8_t schema_seen, scheme_seen, scheme, failed;
    char *error;
    size_t error_cap;
} style_decode_t;
typedef enum {
    STYLE_FIELD_UNKNOWN, STYLE_FIELD_INT, STYLE_FIELD_COLOR,
    STYLE_FIELD_TEXT_STYLE, STYLE_FIELD_PAD_SHORTHAND,
    STYLE_FIELD_SPRING
} style_field_shape_t;
void rmgui__style_decode_begin(style_decode_t *decode, rmgui_style_scheme_t base,
                               char *error, size_t error_cap);
int rmgui__style_fail(style_decode_t *decode, const char *format, ...);
int rmgui__style_normalized_name(const char *data, size_t length,
                                 char out[STYLE_NAME_CAP]);
rmgui_style_section_t rmgui__style_template_section(const char *name);
style_field_shape_t rmgui__style_field_shape(rmgui_style_section_t section,
                                             const char *field);
int rmgui__style_decode_set(style_decode_t *decode, rmgui_style_section_t section,
                            const char *field, const style_value_t *value);
int rmgui__style_decode_finish(style_decode_t *decode);
#endif
