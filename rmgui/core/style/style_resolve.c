/* A validated, immutable declaration resolves to a caller-owned paint record. */
#include "style.h"
#include "style_internal.h"
#include "font.h"

#include <limits.h>
#include <string.h>

#define HAS(states, flag) (((states) & RMGUI_STYLE_STATE_##flag) != 0u)
#define I(section, field) rmgui_style_field_int(style, rmgui_style_schema_field(STYLE_ROW_##section##_##field))
#define C(section, field) rmgui_style_field_color(style, rmgui_style_schema_field(STYLE_ROW_##section##_##field))

static int clamp_int(int64_t value)
{
    return value > INT_MAX ? INT_MAX : (int)value;
}

static int scale(int value, int percent)
{
    return clamp_int(((int64_t)value * percent + 50) / 100);
}

static int scale_signed(int value, int percent)
{
    return value < 0 ? -scale(-value, percent) : scale(value, percent);
}

static int text_row_height(const rmgui_style_resolved_t *out)
{
    return clamp_int((int64_t)out->line_height + 2 * (int64_t)out->padding_y + 2);
}

static int text_delta(const rmgui_style_snapshot_t *style, int text_style)
{
    switch (text_style) {
    case RMGUI_STYLE_TEXT_HEADING: return style->font_size_delta.heading;
    case RMGUI_STYLE_TEXT_CONTROL: return style->font_size_delta.control;
    default: return style->font_size_delta.body;
    }
}

/* Presets are in 1/s^2 and 1/s respectively, within motion_spring_init bounds. */
static const uint16_t SPRINGS[RMGUI_STYLE_SPRING_COUNT][2] = {
    {240, 26}, {360, 20}, {120, 24}
};

static void resolve_motion(const rmgui_style_snapshot_t *style,
                           rmgui_style_class_t class_id, int percent,
                           rmgui_style_motion_resolved_t *out)
{
    rmgui_style_section_t section = rmgui_style_schema_class_section(class_id);
    const rmgui_style_field_t *rows;
    size_t count;
    int preset;
    rows = rmgui_style_schema_section_fields(section, &count);
    /* The last eleven rows of every class are in the declared motion order. */
    rows += count - 11;
    out->press_shake_amplitude_px = scale(rmgui_style_field_int(style, &rows[0]), percent);
    out->press_shake_duration_ms = (uint16_t)rmgui_style_field_int(style, &rows[1]);
    out->refusal_shake_amplitude_px = scale(rmgui_style_field_int(style, &rows[2]), percent);
    out->refusal_shake_duration_ms = (uint16_t)rmgui_style_field_int(style, &rows[3]);
    out->press_pop_scale_q16 = (int32_t)(((int64_t)rmgui_style_field_int(style, &rows[4]) * 65536 + 50) / 100);
    out->hover_glow_blur_px = scale(rmgui_style_field_int(style, &rows[5]), percent);
    out->lift_scale_q16 = (int32_t)(((int64_t)rmgui_style_field_int(style, &rows[6]) * 65536 + 50) / 100);
    out->lift_shadow_blur_px = scale(rmgui_style_field_int(style, &rows[7]), percent);
    preset = rmgui_style_field_int(style, &rows[8]);
    out->spring_stiffness = SPRINGS[preset][0];
    out->spring_damping = SPRINGS[preset][1];
    out->hover_glow = rmgui_style_field_color(style, &rows[9]);
    out->lift_shadow = rmgui_style_field_color(style, &rows[10]);
}

/* DISABLED ink of a class that declares no text_disabled of its own: the
 * border_strong colour token, which every builtin text_disabled references. */
static rmgui_color_t token_disabled_ink(const rmgui_style_snapshot_t *style)
{
    return C(COLORS, border_strong);
}

static void resolve_button(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    out->padding_x = scale(I(BUTTON, padding_x), percent);
    out->padding_y = scale(I(BUTTON, padding_y), percent);
    out->background = HAS(states, DISABLED) ? C(BUTTON, background)
        : HAS(states, PRESSED) ? C(BUTTON, background_pressed)
        : HAS(states, SELECTED) || HAS(states, HOVER) ? C(BUTTON, background_hover)
        : C(BUTTON, background);
    out->overlay_disabled = HAS(states, DISABLED) ? C(BUTTON, overlay_disabled)
                                                   : (rmgui_color_t){0};
    out->text_disabled = token_disabled_ink(style);
    out->text = HAS(states, DISABLED) ? out->text_disabled : C(BUTTON, text);
    out->border = HAS(states, FOCUSED) ? C(BUTTON, border_focused) : C(BUTTON, border);
    out->min_height = text_row_height(out);
}

static void resolve_dropdown(const rmgui_style_snapshot_t *style,
                             rmgui_style_states_t states, int percent,
                             rmgui_style_resolved_t *out)
{
    out->padding_x = scale(I(DROPDOWN, padding_x), percent);
    out->padding_y = scale(I(DROPDOWN, padding_y), percent);
    out->chevron_width = scale(I(DROPDOWN, chevron_width), percent);
    out->background = HAS(states, DISABLED) ? C(DROPDOWN, background_disabled)
        : HAS(states, PRESSED) || HAS(states, SELECTED) || HAS(states, HOVER)
            ? C(DROPDOWN, background_hover) : C(DROPDOWN, background);
    out->border = HAS(states, FOCUSED) ? C(DROPDOWN, border_focused) : C(DROPDOWN, border);
    out->text_disabled = token_disabled_ink(style);
    out->text = HAS(states, DISABLED) ? out->text_disabled : C(DROPDOWN, text);
    out->chevron = HAS(states, DISABLED) ? out->text_disabled : C(DROPDOWN, chevron);
    out->min_height = text_row_height(out);
    if (out->min_height < scale(I(DROPDOWN, min_height), percent))
        out->min_height = scale(I(DROPDOWN, min_height), percent);
}

int rmgui__style_slider_thumb_width(const rmgui_style_snapshot_t *style,
                                   int scale_percent)
{
    return scale(I(SLIDER, thumb_width), scale_percent);
}

static void resolve_slider(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    out->track_height = scale(I(SLIDER, track_height), percent);
    out->thumb_width = rmgui__style_slider_thumb_width(style, percent);
    out->background = C(SLIDER, track);
    out->track_filled = HAS(states, DISABLED) ? C(SLIDER, thumb_border)
                                              : C(SLIDER, track_filled);
    out->thumb = HAS(states, DISABLED) ? C(SLIDER, thumb_border)
        : HAS(states, PRESSED) ? C(SLIDER, thumb_pressed) : C(SLIDER, thumb);
    out->border = HAS(states, FOCUSED) ? C(SLIDER, thumb_border_focused)
                                       : C(SLIDER, thumb_border);
    out->tick = C(SLIDER, tick);
}

static void resolve_choice(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    out->indicator_size = scale(I(CHOICE, indicator_size), percent);
    out->background = HAS(states, PRESSED) ? C(CHOICE, indicator_pressed)
        : HAS(states, HOVER) ? C(CHOICE, indicator_hover) : C(CHOICE, indicator);
    out->mark = HAS(states, DISABLED) ? C(CHOICE, text_disabled) : C(CHOICE, mark);
    out->border = HAS(states, FOCUSED) ? C(CHOICE, indicator_border_focused)
        : HAS(states, DISABLED) ? C(COLORS, border) : C(CHOICE, indicator_border);
    out->text = HAS(states, DISABLED) ? C(CHOICE, text_disabled) : C(CHOICE, text);
    out->text_disabled = C(CHOICE, text_disabled);
    out->min_height = clamp_int((int64_t)out->indicator_size + 4);
    if (out->line_height > out->min_height)
        out->min_height = out->line_height;
}

static void resolve_list_row(const rmgui_style_snapshot_t *style,
                             rmgui_style_states_t states, int percent,
                             rmgui_style_resolved_t *out)
{
    out->padding_x = scale(I(LIST_ROW, padding_x), percent);
    out->padding_y = scale(I(LIST_ROW, padding_y), percent);
    out->background = HAS(states, DISABLED) ? C(COLORS, background)
        : HAS(states, PRESSED) ? C(LIST_ROW, background_hover)
        : HAS(states, SELECTED) ? C(LIST_ROW, background_selected)
        : HAS(states, HOVER) ? C(LIST_ROW, background_hover) : C(LIST_ROW, background);
    out->text = HAS(states, DISABLED) ? C(LIST_ROW, text_disabled)
        : HAS(states, SELECTED) ? C(LIST_ROW, text_selected) : C(LIST_ROW, text);
    out->text_disabled = C(LIST_ROW, text_disabled);
    out->border = HAS(states, FOCUSED) ? C(LIST_ROW, border_focused) : C(LIST_ROW, border);
    out->min_height = text_row_height(out);
    if (out->min_height < scale(I(LIST_ROW, min_height), percent))
        out->min_height = scale(I(LIST_ROW, min_height), percent);
}

static void resolve_text_field(const rmgui_style_snapshot_t *style,
                               rmgui_style_states_t states, int percent,
                               rmgui_style_resolved_t *out)
{
    out->padding_x = out->padding_y = scale(I(TEXT_FIELD, padding), percent);
    out->border_width = scale(I(TEXT_FIELD, border_width), percent);
    out->background = C(TEXT_FIELD, background);
    out->border = HAS(states, FOCUSED) ? C(TEXT_FIELD, border_focused)
                                       : C(TEXT_FIELD, border);
    out->text = HAS(states, DISABLED) ? C(TEXT_FIELD, text_disabled) : C(TEXT_FIELD, text);
    out->text_disabled = C(TEXT_FIELD, text_disabled);
    out->text_placeholder = C(TEXT_FIELD, text_placeholder);
}

static void resolve_tab(const rmgui_style_snapshot_t *style,
                        rmgui_style_states_t states, int percent,
                        rmgui_style_resolved_t *out)
{
    out->padding_x = scale(I(TAB, padding_x), percent);
    out->padding_y = scale(I(TAB, padding_y), percent);
    out->gap = scale(I(TAB, gap), percent);
    out->border_width = scale(I(TAB, border_width), percent);
    out->background = HAS(states, DISABLED) ? C(TAB, background_disabled)
        : HAS(states, PRESSED) ? C(TAB, background_pressed)
        : HAS(states, SELECTED) ? C(TAB, background_selected)
        : HAS(states, HOVER) ? C(TAB, background_hover) : C(TAB, background);
    out->text_disabled = token_disabled_ink(style);
    out->text = HAS(states, DISABLED) ? out->text_disabled : C(TAB, text);
    out->border = HAS(states, FOCUSED) ? C(TAB, border_focused) : C(TAB, border);
    out->min_height = text_row_height(out);
}

static int resolve_window_parts(const rmgui_style_snapshot_t *style, int percent,
                                rmgui_style_resolved_t *out)
{
    int title = I(WINDOW, title_height);
    int close = I(WINDOW, close_size), minimize = I(WINDOW, minimize_size);
    int maximize = I(WINDOW, maximize_size);
    int close_gap = I(WINDOW, close_gap), minimize_gap = I(WINDOW, minimize_gap);
    int maximize_gap = I(WINDOW, maximize_gap);
    out->title_height = title ? scale(title, percent) : out->min_height;
    out->min_height = out->title_height;
    out->controls_side = I(WINDOW, controls_side);
    out->controls_order = I(WINDOW, controls_order);
    out->close_size = close ? scale(close, percent) : out->title_button_size;
    out->minimize_size = minimize ? scale(minimize, percent) : out->title_button_size;
    out->maximize_size = maximize ? scale(maximize, percent) : out->title_button_size;
    out->close_gap = close_gap < 0 ? out->title_button_gap : scale(close_gap, percent);
    out->minimize_gap = minimize_gap < 0 ? out->title_button_gap : scale(minimize_gap, percent);
    out->maximize_gap = maximize_gap < 0 ? out->title_button_gap : scale(maximize_gap, percent);
    out->title_alignment = I(WINDOW, title_alignment);
    out->glyph_hover_only = I(WINDOW, glyph_hover_only);
    out->frame_stroke_width = I(WINDOW, frame_stroke_width)
        ? scale(I(WINDOW, frame_stroke_width), percent) : 1;
    out->shadow_offset_x = scale_signed(I(WINDOW, shadow_offset_x), percent);
    out->shadow_offset_y = scale_signed(I(WINDOW, shadow_offset_y), percent);
    out->shadow_blur = scale(I(WINDOW, shadow_blur), percent);
    if (out->shadow_blur > 64) out->shadow_blur = 64;
    out->shadow_inset = scale_signed(I(WINDOW, shadow_inset), percent);
    out->shadow_radius = scale(I(WINDOW, shadow_radius), percent);
    out->opening_radius = scale(I(WINDOW, opening_radius), percent);
    out->title_button_alignment = I(WINDOW, title_button_alignment);
    out->shadow = C(WINDOW, shadow);
    out->title_button_hover = C(WINDOW, title_button_hover);
    out->title_button_pressed = C(WINDOW, title_button_pressed);
    out->title_button_disabled = C(WINDOW, title_button_disabled);
    out->title_button_inactive = C(WINDOW, title_button_inactive);
    if ((close && out->close_size < 2 * out->title_button_bevel_width) ||
        (minimize && out->minimize_size < 2 * out->title_button_bevel_width) ||
        (maximize && out->maximize_size < 2 * out->title_button_bevel_width))
        return -1;
    if (title) {
        int top = (out->title_height - out->line_height) / 2;
        if (out->title_height < out->line_height ||
            top + out->close_size > out->title_height ||
            top + out->minimize_size > out->title_height ||
            top + out->maximize_size > out->title_height ||
            out->close_size < 2 * out->title_button_bevel_width ||
            out->minimize_size < 2 * out->title_button_bevel_width ||
            out->maximize_size < 2 * out->title_button_bevel_width)
            return -1;
    }
    return 0;
}

static int resolve_window(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    out->title_extra_height = scale(I(WINDOW, title_extra_height), percent);
    out->border_width = scale(I(WINDOW, border_width), percent);
    out->title_button_size = scale(I(WINDOW, title_button_size), percent);
    out->title_button_gap = scale(I(WINDOW, title_button_gap), percent);
    out->inner_border_inset = scale(I(WINDOW, inner_border_inset), percent);
    out->title_button_margin_right = scale(I(WINDOW, title_button_margin_right), percent);
    out->title_button_bevel_width = scale(I(WINDOW, title_button_bevel_width), percent);
    out->card_close_margin_right_pct = I(WINDOW, card_close_margin_right_pct);
    out->card_close_size_pct = I(WINDOW, card_close_size_pct);
    out->resize_corner_size = scale(I(WINDOW, resize_corner_size), percent);
    out->resize_edge_width = scale(I(WINDOW, resize_edge_width), percent);
    if (HAS(states, DISABLED)) {
        out->title_highlight = out->title_top = out->title_bottom = C(COLORS, background);
    } else {
        int focused = HAS(states, FOCUSED) && !HAS(states, INACTIVE);
        out->title_highlight = focused ? C(WINDOW, title_highlight_focused)
                                      : C(WINDOW, title_highlight);
        out->title_top = focused ? C(WINDOW, title_top_focused) : C(WINDOW, title_top);
        out->title_bottom = focused ? C(WINDOW, title_bottom_focused)
                                   : C(WINDOW, title_bottom);
    }
    out->background = C(COLORS, background);
    out->inner_border = C(WINDOW, inner_border);
    out->border = C(WINDOW, border);
    out->bevel_light = HAS(states, DISABLED) ? C(WINDOW, text_disabled)
                                             : C(WINDOW, bevel_light);
    out->bevel_dark = C(WINDOW, bevel_dark);
    out->title_button = C(WINDOW, title_button);
    out->text = HAS(states, DISABLED) ? C(WINDOW, text_disabled) : C(WINDOW, text);
    out->text_disabled = C(WINDOW, text_disabled);
    out->min_height = clamp_int((int64_t)out->line_height + out->title_extra_height);
    return resolve_window_parts(style, percent, out);
}

static void resolve_context_menu(const rmgui_style_snapshot_t *style,
                                 rmgui_style_states_t states, int percent,
                                 rmgui_style_resolved_t *out)
{
    out->min_width = scale(I(CONTEXT_MENU, min_width), percent);
    out->item_height = scale(I(CONTEXT_MENU, item_height), percent);
    out->padding_x = scale(I(CONTEXT_MENU, padding_x), percent);
    out->padding_y = scale(I(CONTEXT_MENU, padding_y), percent);
    out->separator_gap = scale(I(CONTEXT_MENU, separator_gap), percent);
    out->border_width = scale(I(CONTEXT_MENU, border_width), percent);
    out->background = C(CONTEXT_MENU, background);
    out->item_background = HAS(states, DISABLED) ? C(COLORS, background)
        : HAS(states, PRESSED) ? C(CONTEXT_MENU, item_background_pressed)
        : HAS(states, SELECTED) ? C(CONTEXT_MENU, item_background_selected)
        : HAS(states, HOVER) ? C(CONTEXT_MENU, item_background_hover)
        : C(CONTEXT_MENU, item_background);
    out->text = HAS(states, DISABLED) ? C(CONTEXT_MENU, text_disabled)
        : HAS(states, SELECTED) ? C(CONTEXT_MENU, text_selected) : C(CONTEXT_MENU, text);
    out->text_disabled = C(CONTEXT_MENU, text_disabled);
    out->border = C(CONTEXT_MENU, border);
    out->item_border_focused = C(CONTEXT_MENU, item_border_focused);
    out->separator = C(CONTEXT_MENU, separator);
}

static void resolve_chart(const rmgui_style_snapshot_t *style,
                          rmgui_style_states_t states, int percent,
                          rmgui_style_resolved_t *out)
{
    static const size_t series_rows[6] = {
        STYLE_ROW_CHART_series_0, STYLE_ROW_CHART_series_1,
        STYLE_ROW_CHART_series_2, STYLE_ROW_CHART_series_3,
        STYLE_ROW_CHART_series_4, STYLE_ROW_CHART_series_5
    };
    size_t i;
    out->padding_x = scale(I(CHART, padding_x), percent);
    out->padding_y = scale(I(CHART, padding_y), percent);
    out->background = C(CHART, background);
    out->grid = C(CHART, grid);
    out->grid_strong = C(CHART, grid_strong);
    out->border = C(CHART, border);
    out->crosshair = C(CHART, crosshair);
    for (i = 0; i < 6; ++i)
        out->series[i] = rmgui_style_field_color(style, rmgui_style_schema_field(series_rows[i]));
    out->up = C(CHART, up);
    out->down = C(CHART, down);
    out->text = HAS(states, DISABLED) ? token_disabled_ink(style) : C(COLORS, text);
    out->text_disabled = token_disabled_ink(style);
}

static void resolve_progress(const rmgui_style_snapshot_t *style,
                             rmgui_style_states_t states, int percent,
                             rmgui_style_resolved_t *out)
{
    out->min_length = scale(I(PROGRESS, min_length), percent);
    out->preferred_length = scale(I(PROGRESS, preferred_length), percent);
    out->min_thickness = scale(I(PROGRESS, min_thickness), percent);
    out->preferred_thickness = scale(I(PROGRESS, preferred_thickness), percent);
    out->border_width = scale(I(PROGRESS, border_width), percent);
    out->corner_radius = out->radius = scale(I(PROGRESS, radius), percent);
    out->padding_x = out->padding_y = scale(I(PROGRESS, padding), percent);
    out->chunk_length = scale(I(PROGRESS, chunk_length), percent);
    out->chunk_gap = scale(I(PROGRESS, chunk_gap), percent);
    out->chunk_cross_size = scale(I(PROGRESS, chunk_cross_size), percent);
    out->indeterminate_size_pct = I(PROGRESS, indeterminate_size_pct);
    out->indeterminate_period_ms = (uint16_t)I(PROGRESS, indeterminate_period_ms);
    out->stripe_period_ms = (uint16_t)I(PROGRESS, stripe_period_ms);
    out->fill_mode = I(PROGRESS, fill_mode);
    out->background = C(PROGRESS, track);
    out->fill = HAS(states, DISABLED) ? C(PROGRESS, fill_disabled) : C(PROGRESS, fill);
    out->border = C(PROGRESS, border);
    out->text_disabled = token_disabled_ink(style);
    out->text = HAS(states, DISABLED) ? out->text_disabled : C(PROGRESS, text);
    out->min_width = out->min_length;
    out->min_height = out->min_thickness;
}

static void resolve_scrollbar(const rmgui_style_snapshot_t *style,
                              rmgui_style_states_t states, int percent,
                              rmgui_style_resolved_t *out)
{
    out->min_thumb_length = scale(I(SCROLLBAR, min_thumb_length), percent);
    out->arrow_layout = I(SCROLLBAR, arrow_layout);
    out->arrow_size = scale(I(SCROLLBAR, arrow_size), percent);
    out->step_size = scale(I(SCROLLBAR, step_size), percent);
    out->repeat_delay_ms = (uint16_t)I(SCROLLBAR, repeat_delay_ms);
    out->repeat_interval_ms = (uint16_t)I(SCROLLBAR, repeat_interval_ms);
    out->thumb_radius = scale(I(SCROLLBAR, thumb_radius), percent);
    out->grip_count = I(SCROLLBAR, grip_count);
    out->grip_length = scale(I(SCROLLBAR, grip_length), percent);
    out->grip_gap = scale(I(SCROLLBAR, grip_gap), percent);
    out->track_action = I(SCROLLBAR, track_action);
    out->background = C(SCROLLBAR, track);
    out->border = C(SCROLLBAR, border);
    out->thumb_hover = C(SCROLLBAR, thumb_hover);
    out->thumb_pressed = C(SCROLLBAR, thumb_pressed);
    out->thumb_disabled = C(SCROLLBAR, thumb_disabled);
    out->thumb = HAS(states, DISABLED) ? out->thumb_disabled
        : HAS(states, PRESSED) ? out->thumb_pressed
        : HAS(states, HOVER) ? out->thumb_hover : C(SCROLLBAR, thumb);
    out->arrow = C(SCROLLBAR, arrow);
    out->arrow_hover = C(SCROLLBAR, arrow_hover);
    out->arrow_pressed = C(SCROLLBAR, arrow_pressed);
    out->arrow_disabled = C(SCROLLBAR, arrow_disabled);
    out->glyph = C(SCROLLBAR, glyph);
    out->glyph_disabled = C(SCROLLBAR, glyph_disabled);
    out->grip = C(SCROLLBAR, grip);
}

int rmgui_style_resolve(const rmgui_style_snapshot_t *style,
                        rmgui_style_class_t class_id, rmgui_style_states_t states,
                        int font_px, int scale_percent,
                        rmgui_style_resolved_t *out)
{
    rmgui_style_resolved_t result = {0};
    int text_style = RMGUI_STYLE_TEXT_BODY;
    int64_t text_px;
    if (style == NULL || out == NULL ||
        (unsigned)class_id >= (unsigned)RMGUI_STYLE_CLASS_COUNT ||
        (states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u ||
        font_px <= 0 || scale_percent < 1 || scale_percent > 400)
        return -1;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON: text_style = I(BUTTON, text_style); break;
    case RMGUI_STYLE_CLASS_DROPDOWN: text_style = I(DROPDOWN, text_style); break;
    case RMGUI_STYLE_CLASS_LIST_ROW: text_style = I(LIST_ROW, text_style); break;
    case RMGUI_STYLE_CLASS_TAB: text_style = I(TAB, text_style); break;
    case RMGUI_STYLE_CLASS_WINDOW: text_style = I(WINDOW, text_style); break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: text_style = I(CONTEXT_MENU, text_style); break;
    case RMGUI_STYLE_CLASS_CHART: text_style = I(CHART, axis_text_style); break;
    case RMGUI_STYLE_CLASS_PROGRESS: text_style = I(PROGRESS, text_style); break;
    default: break;
    }
    text_px = (int64_t)font_px + text_delta(style, text_style);
    if (text_px <= 0 || text_px > INT_MAX)
        return -1;
    result.states = states;
    result.scale_percent = scale_percent;
    result.text_style = (rmgui_style_text_t)text_style;
    result.font_px = scale((int)text_px, scale_percent);
    if (class_id != RMGUI_STYLE_CLASS_SLIDER)
        result.line_height = rmgui_font_line_height(result.font_px);
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON: resolve_button(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_DROPDOWN: resolve_dropdown(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_SLIDER: resolve_slider(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_CHOICE: resolve_choice(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_LIST_ROW: resolve_list_row(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD: resolve_text_field(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_TAB: resolve_tab(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_WINDOW:
        if (resolve_window(style, states, scale_percent, &result) != 0) return -1;
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: resolve_context_menu(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_CHART: resolve_chart(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_PROGRESS: resolve_progress(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_SCROLLBAR: resolve_scrollbar(style, states, scale_percent, &result); break;
    case RMGUI_STYLE_CLASS_COUNT: return -1;
    }
    resolve_motion(style, class_id, scale_percent, &result.motion);
    *out = result;
    return 0;
}

int rmgui_style_resolve_desktop(const rmgui_style_snapshot_t *style,
                                int scale_percent,
                                rmgui_desktop_style_resolved_t *out)
{
    rmgui_desktop_style_resolved_t result = {0};
    unsigned i;
    if (style == NULL || out == NULL || scale_percent < 1 || scale_percent > 400)
        return -1;
    result.taskbar_button_gap = scale(I(DESKTOP, taskbar_button_gap), scale_percent);
    result.taskbar_button_padding_x = scale(I(DESKTOP, taskbar_button_padding_x), scale_percent);
    result.taskbar_buttons_left = scale(I(DESKTOP, taskbar_buttons_left), scale_percent);
    result.start_orb_left = scale(I(DESKTOP, start_orb_left), scale_percent);
    result.start_orb_top = scale(I(DESKTOP, start_orb_top), scale_percent);
    result.start_orb_width = scale(I(DESKTOP, start_orb_width), scale_percent);
    result.start_orb_height = scale(I(DESKTOP, start_orb_height), scale_percent);
    result.clock_min_width = scale(I(DESKTOP, clock_min_width), scale_percent);
    result.clock_margin_right = scale(I(DESKTOP, clock_margin_right), scale_percent);
    result.volume_mixer_width = scale(I(DESKTOP, volume_mixer_width), scale_percent);
    result.volume_mixer_height = scale(I(DESKTOP, volume_mixer_height), scale_percent);
    result.volume_mixer_margin = scale(I(DESKTOP, volume_mixer_margin), scale_percent);
    result.taskbar_highlight = C(DESKTOP, taskbar_highlight);
    result.taskbar_top = C(DESKTOP, taskbar_top);
    result.taskbar_middle = C(DESKTOP, taskbar_middle);
    result.taskbar_bottom = C(DESKTOP, taskbar_bottom);
    result.taskbar_button = C(DESKTOP, taskbar_button);
    result.taskbar_button_selected = C(DESKTOP, taskbar_button_selected);
    result.taskbar_text_shadow = C(DESKTOP, taskbar_text_shadow);
    result.background = C(DESKTOP, background);
    for (i = 0; i < 4; ++i) {
        rmgui_color_t c = rmgui_style_field_color(style,
            rmgui_style_schema_field(STYLE_ROW_DESKTOP_cursor_palette_0 + i));
        memcpy(result.cursor_palette[i], &c, sizeof c);
    }
    for (i = 0; i < 6; ++i) {
        rmgui_color_t c = rmgui_style_field_color(style,
            rmgui_style_schema_field(STYLE_ROW_DESKTOP_start_orb_palette_0 + i));
        memcpy(result.start_orb_palette[i], &c, sizeof c);
    }
    *out = result;
    return 0;
}

/* snprintf-shaped append: writes what fits, returns the required length. */
static size_t name_append(char *out, size_t cap, size_t length, const char *text)
{
    size_t needed = strlen(text);
    if (out != NULL && cap != 0 && length + 1u < cap) {
        size_t room = cap - length - 1u;
        size_t take = needed < room ? needed : room;
        memcpy(out + length, text, take);
        out[length + take] = '\0';
    }
    return length + needed;
}

size_t rmgui_style_states_name(rmgui_style_states_t states, char *out, size_t cap)
{
    static const char *const FLAGS[RMGUI_STYLE_STATE_FLAG_COUNT] = {
        "HOVER", "PRESSED", "FOCUSED", "DISABLED", "SELECTED", "DEFAULT", "INACTIVE"
    };
    size_t length = 0;
    unsigned flag;
    if (out != NULL && cap != 0)
        out[0] = '\0';
    states &= (rmgui_style_states_t)RMGUI_STYLE_STATE_ALL;
    if (states == RMGUI_STYLE_STATE_NORMAL)
        return name_append(out, cap, 0, "NORMAL");
    for (flag = 0; flag < RMGUI_STYLE_STATE_FLAG_COUNT; ++flag) {
        if ((states & (1u << flag)) == 0u)
            continue;
        if (length != 0)
            length = name_append(out, cap, length, "+");
        length = name_append(out, cap, length, FLAGS[flag]);
    }
    return length;
}
