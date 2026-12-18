#ifndef RMGUI_STYLE_H
#define RMGUI_STYLE_H

#include <stddef.h>
#include <stdint.h>
#include "geom.h"

#define RMGUI_STYLE_SCHEMA_VERSION 3u
#define RMGUI_STYLE_ERROR_CAP 160u
#define RMGUI_STYLE_DEFAULT_MAX_BYTES 262144u

typedef enum {
    RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_DROPDOWN,
    RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_CLASS_CHOICE,
    RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_CLASS_TEXT_FIELD,
    RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_CLASS_WINDOW,
    RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_CLASS_CHART,
    RMGUI_STYLE_CLASS_PROGRESS, RMGUI_STYLE_CLASS_SCROLLBAR,
    RMGUI_STYLE_CLASS_COUNT
} rmgui_style_class_t;

typedef enum {
    RMGUI_STYLE_STATE_HOVER = 1u << 0,
    RMGUI_STYLE_STATE_PRESSED = 1u << 1,
    RMGUI_STYLE_STATE_FOCUSED = 1u << 2,
    RMGUI_STYLE_STATE_DISABLED = 1u << 3,
    RMGUI_STYLE_STATE_SELECTED = 1u << 4,
    RMGUI_STYLE_STATE_DEFAULT = 1u << 5,
    RMGUI_STYLE_STATE_INACTIVE = 1u << 6
} rmgui_style_state_t;
#define RMGUI_STYLE_STATE_NORMAL 0u
#define RMGUI_STYLE_STATE_FLAG_COUNT 7u
#define RMGUI_STYLE_STATE_ALL ((1u << RMGUI_STYLE_STATE_FLAG_COUNT) - 1u)
typedef unsigned rmgui_style_states_t;
size_t rmgui_style_states_name(rmgui_style_states_t states, char *out, size_t cap);

typedef enum {
    RMGUI_STYLE_TEXT_BODY, RMGUI_STYLE_TEXT_HEADING,
    RMGUI_STYLE_TEXT_CONTROL, RMGUI_STYLE_TEXT_COUNT
} rmgui_style_text_t;
typedef enum {
    RMGUI_STYLE_SPRING_BALANCED, RMGUI_STYLE_SPRING_SPRINGY,
    RMGUI_STYLE_SPRING_SOFT, RMGUI_STYLE_SPRING_COUNT
} rmgui_style_spring_t;
typedef enum {
    RMGUI_STYLE_SCHEME_DEFAULT, RMGUI_STYLE_SCHEME_GRUVBOX_DARK,
    RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT, RMGUI_STYLE_SCHEME_SOLARIZED_DARK,
    RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT, RMGUI_STYLE_SCHEME_TOKYO_NIGHT,
    RMGUI_STYLE_SCHEME_NORD, RMGUI_STYLE_SCHEME_DRACULA,
    RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA, RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE,
    RMGUI_STYLE_SCHEME_AQUA = 10,
    RMGUI_STYLE_SCHEME_AERO = 11,
    RMGUI_STYLE_SCHEME_COUNT = 12
} rmgui_style_scheme_t;

typedef struct { int16_t xs, sm, md, lg, xl; } rmgui_style_spacing_t;
typedef struct {
    rmgui_color_t background, panel, raised, hover, pressed, text,
                  text_muted, border, border_strong, accent, focus;
} rmgui_style_colors_t;
typedef struct { int16_t body, heading, control; } rmgui_style_font_size_delta_t;
typedef struct {
    int16_t press_shake_amplitude, press_shake_duration_ms;
    int16_t refusal_shake_amplitude, refusal_shake_duration_ms;
    int16_t press_pop_scale_pct, hover_glow_blur, lift_scale_pct,
            lift_shadow_blur, spring_preset;
    rmgui_color_t hover_glow, lift_shadow;
} rmgui_style_motion_t;

typedef struct {
    int16_t padding_x, padding_y, text_style;
    rmgui_color_t background, background_hover, background_pressed, text,
                  overlay_disabled, border, border_focused;
    rmgui_style_motion_t motion;
} rmgui_button_style_t;
typedef struct {
    int16_t min_height, padding_x, padding_y, chevron_width, text_style;
    rmgui_color_t background, background_hover, text, background_disabled,
                  border, border_focused, chevron;
    rmgui_style_motion_t motion;
} rmgui_dropdown_style_t;
typedef struct {
    int16_t track_height, thumb_width;
    rmgui_color_t track, track_filled, thumb, thumb_pressed, tick,
                  thumb_border, thumb_border_focused;
    rmgui_style_motion_t motion;
} rmgui_slider_style_t;
typedef struct {
    int16_t indicator_size;
    rmgui_color_t indicator, indicator_hover, indicator_pressed, mark,
                  indicator_border, indicator_border_focused, text, text_disabled;
    rmgui_style_motion_t motion;
} rmgui_choice_style_t;
typedef struct {
    int16_t min_height, padding_x, padding_y, text_style;
    rmgui_color_t background, background_hover, background_selected,
                  text, text_selected, text_disabled, border, border_focused;
    rmgui_style_motion_t motion;
} rmgui_list_row_style_t;
typedef struct {
    int16_t padding, border_width;
    rmgui_color_t background, border, border_focused, text, text_disabled, text_placeholder;
    rmgui_style_motion_t motion;
} rmgui_text_field_style_t;
typedef struct {
    int16_t padding_x, padding_y, gap, border_width, text_style;
    rmgui_color_t background, background_hover, background_pressed,
                  background_selected, text, background_disabled, border,
                  border_focused;
    rmgui_style_motion_t motion;
} rmgui_tab_style_t;
typedef struct {
    int16_t title_extra_height, border_width, title_button_size,
            title_button_gap, inner_border_inset, title_button_margin_right,
            title_button_bevel_width, card_close_margin_right_pct,
            card_close_size_pct, resize_corner_size, resize_edge_width,
            text_style;
    int16_t title_height, controls_side, controls_order;
    int16_t close_size, minimize_size, maximize_size;
    int16_t close_gap, minimize_gap, maximize_gap;
    int16_t title_alignment, glyph_hover_only;
    int16_t shadow_offset_x, shadow_offset_y, shadow_blur, shadow_inset,
            shadow_radius, frame_stroke_width, opening_radius, title_button_alignment;
    rmgui_color_t title_highlight_focused, title_top_focused,
                  title_bottom_focused, title_highlight, title_top, title_bottom,
                  inner_border, border, bevel_light, bevel_dark, title_button,
                  text, text_disabled;
    rmgui_color_t shadow, title_button_hover, title_button_pressed,
                  title_button_disabled, title_button_inactive;
    rmgui_style_motion_t motion;
} rmgui_window_style_t;
typedef struct {
    int16_t min_width, item_height, padding_x, padding_y, separator_gap,
            border_width, text_style;
    rmgui_color_t background, item_background, item_background_hover,
                  item_background_pressed, item_background_selected, text,
                  text_selected, text_disabled, border, item_border_focused,
                  separator;
    rmgui_style_motion_t motion;
} rmgui_context_menu_style_t;
typedef struct {
    int16_t padding_x, padding_y, axis_text_style;
    rmgui_color_t background, grid, grid_strong, border, crosshair;
    rmgui_color_t series[6];
    rmgui_color_t up, down;
    rmgui_style_motion_t motion;
} rmgui_chart_style_t;
typedef struct {
    int16_t min_length, preferred_length, min_thickness, preferred_thickness;
    int16_t border_width, radius, padding;
    int16_t chunk_length, chunk_gap, chunk_cross_size;
    int16_t indeterminate_size_pct, indeterminate_period_ms, stripe_period_ms;
    int16_t fill_mode, text_style;
    rmgui_color_t track, fill, fill_disabled, border, text;
    rmgui_style_motion_t motion;
} rmgui_progress_style_t;
typedef struct {
    int16_t min_thumb_length, arrow_layout, arrow_size, step_size;
    int16_t repeat_delay_ms, repeat_interval_ms, thumb_radius;
    int16_t grip_count, grip_length, grip_gap, track_action;
    rmgui_color_t track, border, thumb, thumb_hover, thumb_pressed, thumb_disabled;
    rmgui_color_t arrow, arrow_hover, arrow_pressed, arrow_disabled;
    rmgui_color_t glyph, glyph_disabled, grip;
    rmgui_style_motion_t motion;
} rmgui_scrollbar_style_t;
typedef struct {
    int16_t taskbar_button_gap, taskbar_button_padding_x, taskbar_buttons_left,
            start_orb_left, start_orb_top, start_orb_width, start_orb_height,
            clock_min_width, clock_margin_right, volume_mixer_width,
            volume_mixer_height, volume_mixer_margin;
    rmgui_color_t taskbar_highlight, taskbar_top, taskbar_middle, taskbar_bottom,
                  taskbar_button, taskbar_button_selected, taskbar_text_shadow,
                  background;
    uint8_t cursor_palette[4][4], start_orb_palette[6][4];
} rmgui_desktop_style_t;

typedef struct rmgui_style_snapshot {
    rmgui_style_spacing_t spacing;
    rmgui_style_colors_t colors;
    rmgui_style_font_size_delta_t font_size_delta;
    rmgui_button_style_t button;
    rmgui_dropdown_style_t dropdown;
    rmgui_slider_style_t slider;
    rmgui_choice_style_t choice;
    rmgui_list_row_style_t list_row;
    rmgui_text_field_style_t text_field;
    rmgui_tab_style_t tab;
    rmgui_window_style_t window;
    rmgui_context_menu_style_t context_menu;
    rmgui_chart_style_t chart;
    rmgui_progress_style_t progress;
    rmgui_scrollbar_style_t scrollbar;
    rmgui_desktop_style_t desktop;
    uint8_t token_ref[384];
    uint8_t scheme;
} rmgui_style_snapshot_t;

typedef struct {
    int press_shake_amplitude_px, refusal_shake_amplitude_px;
    int hover_glow_blur_px, lift_shadow_blur_px;
    uint16_t press_shake_duration_ms, refusal_shake_duration_ms;
    int32_t press_pop_scale_q16, lift_scale_q16;
    rmgui_color_t hover_glow, lift_shadow;
    uint16_t spring_stiffness, spring_damping;
} rmgui_style_motion_resolved_t;
typedef struct rmgui_skin_binding rmgui_skin_binding_t;
struct rmgui_recipe_set;
struct rmgui_style_ext_resolved;
struct rmgui_recipe_scratch;
typedef struct {
    int min_width, min_height, padding_x, padding_y, gap, chevron_width;
    int font_px, line_height, track_height, thumb_width, indicator_size;
    int border_width, item_height, separator_gap;
    int title_extra_height, title_button_size, title_button_gap;
    int inner_border_inset, title_button_margin_right, title_button_bevel_width;
    int card_close_margin_right_pct, card_close_size_pct;
    int resize_corner_size, resize_edge_width;
    rmgui_style_states_t states;
    rmgui_style_text_t text_style;
    rmgui_color_t background, border, text, text_disabled, text_placeholder, overlay_disabled;
    rmgui_color_t track_filled, thumb, tick, mark, chevron;
    rmgui_color_t item_background, item_border_focused, separator;
    rmgui_color_t title_highlight, title_top, title_bottom, inner_border;
    rmgui_color_t bevel_light, bevel_dark, title_button;
    rmgui_color_t grid, grid_strong, crosshair, series[6], up, down;
    rmgui_style_motion_resolved_t motion;
    int min_length, preferred_length, min_thickness, preferred_thickness;
    int radius, chunk_length, chunk_gap, chunk_cross_size;
    int indeterminate_size_pct;
    uint16_t indeterminate_period_ms, stripe_period_ms;
    int fill_mode;
    rmgui_color_t fill;
    int title_height, controls_side, controls_order;
    int close_size, minimize_size, maximize_size;
    int close_gap, minimize_gap, maximize_gap;
    int title_alignment, glyph_hover_only, frame_stroke_width, opening_radius;
    int title_button_alignment;
    int shadow_offset_x, shadow_offset_y, shadow_blur, shadow_inset, shadow_radius;
    rmgui_color_t shadow;
    rmgui_color_t title_button_hover, title_button_pressed;
    rmgui_color_t title_button_disabled, title_button_inactive;
    int min_thumb_length, arrow_layout, arrow_size, step_size;
    uint16_t repeat_delay_ms, repeat_interval_ms;
    int thumb_radius, grip_count, grip_length, grip_gap, track_action;
    rmgui_color_t thumb_hover, thumb_pressed, thumb_disabled;
    rmgui_color_t arrow, arrow_hover, arrow_pressed, arrow_disabled;
    rmgui_color_t glyph, glyph_disabled, grip;
    const rmgui_skin_binding_t *skin;
    const rmgui_style_colors_t *skin_colors;
    int scale_percent;
    int corner_radius;
    int skin_origin_x, skin_origin_y;
    const struct rmgui_recipe_set *recipes;
    const struct rmgui_style_ext_resolved *recipe_properties;
    struct rmgui_recipe_scratch *recipe_scratch;
} rmgui_style_resolved_t;
typedef struct {
    int taskbar_button_gap, taskbar_button_padding_x, taskbar_buttons_left;
    int start_orb_left, start_orb_top, start_orb_width, start_orb_height;
    int clock_min_width, clock_margin_right;
    int volume_mixer_width, volume_mixer_height, volume_mixer_margin;
    rmgui_color_t taskbar_highlight, taskbar_top, taskbar_middle, taskbar_bottom;
    rmgui_color_t taskbar_button, taskbar_button_selected;
    rmgui_color_t taskbar_text_shadow, background;
    uint8_t cursor_palette[4][4], start_orb_palette[6][4];
} rmgui_desktop_style_resolved_t;

const rmgui_style_snapshot_t *rmgui_style_builtin(void);
const char *rmgui_style_scheme_name(rmgui_style_scheme_t scheme);
int rmgui_style_scheme_apply(rmgui_style_snapshot_t *snapshot,
                             rmgui_style_scheme_t scheme);
typedef enum {
    RMGUI_STYLE_SYNTAX_PLAIN, RMGUI_STYLE_SYNTAX_KEYWORD,
    RMGUI_STYLE_SYNTAX_TYPE, RMGUI_STYLE_SYNTAX_FUNCTION,
    RMGUI_STYLE_SYNTAX_STRING, RMGUI_STYLE_SYNTAX_NUMBER,
    RMGUI_STYLE_SYNTAX_COMMENT, RMGUI_STYLE_SYNTAX_PREPROCESSOR,
    RMGUI_STYLE_SYNTAX_PUNCTUATION, RMGUI_STYLE_SYNTAX_COUNT
} rmgui_style_syntax_t;
int rmgui_style_scheme_syntax(rmgui_style_scheme_t scheme,
                              rmgui_style_syntax_t role, rmgui_color_t *out);
int rmgui_style_validate(const rmgui_style_snapshot_t *snapshot,
                         char *error, size_t error_cap);
int rmgui_style_resolve(const rmgui_style_snapshot_t *snapshot,
                        rmgui_style_class_t class_id, rmgui_style_states_t states,
                        int font_px, int scale_percent,
                        rmgui_style_resolved_t *out);
int rmgui_style_resolve_desktop(const rmgui_style_snapshot_t *snapshot,
                                int scale_percent,
                                rmgui_desktop_style_resolved_t *out);
#endif
