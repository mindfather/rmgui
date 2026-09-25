/* ui_style_builtin.c — the compiled-in schema-v1 builtin style declaration
 * (#783).
 *
 * Responsibility: the default declaration every session starts from —
 * rmgui__style_builtin_fill's token and template table with its rgba helpers. Fill
 * order and values are the product's default theme; the result is validated
 * like any other snapshot before installation. State/authority owner: none —
 * the unit is stateless and fills caller-owned snapshots only; no I/O, no
 * allocation. Dependencies: the ui_style.h types alone. Boundary: reached
 * only through the family-private rmgui__style_builtin_fill seam declared in
 * ui_style.c.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style.c (#783);
 * the only body-adjacent difference is the static dropped from
 * rmgui__style_builtin_fill.
 */
#include "style.h"

#include <string.h>

static rmgui_color_t style_rgba(int r, int g, int b, int a)
{
    rmgui_color_t color;
    color.r = (uint8_t)r;
    color.g = (uint8_t)g;
    color.b = (uint8_t)b;
    color.a = (uint8_t)a;
    return color;
}

static void style_palette_rgba(uint8_t out[4], int r, int g, int b, int a)
{
    out[0] = (uint8_t)r;
    out[1] = (uint8_t)g;
    out[2] = (uint8_t)b;
    out[3] = (uint8_t)a;
}

void rmgui__style_builtin_fill(rmgui_style_snapshot_t *style)
{
    memset(style, 0, sizeof *style);
    style->schema_version = RMGUI_STYLE_SCHEMA_VERSION;
    style->spacing = (rmgui_style_spacing_t){2, 4, 8, 12, 16};
    style->colors.surface = style_rgba(9, 11, 16, 255);
    style->colors.text = style_rgba(231, 235, 240, 255);
    style->colors.text_dim = style_rgba(171, 181, 194, 255);
    style->colors.border = style_rgba(76, 86, 105, 255);
    style->colors.focus = style_rgba(116, 177, 224, 255);
    style->button.pad_x = 8;
    style->button.pad_y = 4;
    style->button.gap = 8;
    style->button.text_style = RMGUI_STYLE_TEXT_BUTTON;
    style->button.normal = style_rgba(43, 53, 67, 255);
    style->button.hover = style_rgba(58, 72, 91, 255);
    style->button.pressed = style_rgba(31, 40, 52, 255);
    style->button.text = style->colors.text;
    style->button.disabled = style_rgba(40, 45, 52, 180);
    style->button.border = style_rgba(116, 132, 151, 255);
    /*
     * Unnotable by default (operator ruling, 2026-09-16): "I guess we
     * can keep focused, but it shouldn't by default have a notable
     * style". The focus stroke IS the ordinary border, so every set
     * containing FOCUSED resolves exactly like the same set without it;
     * a declaration that wants a visible focus treatment still declares
     * one through the `focus` row this keeps.
     */
    style->button.focus = style->button.border;
    style->dropdown.min_h = 24;
    style->dropdown.pad_x = 6;
    style->dropdown.pad_y = 4;
    style->dropdown.gap = 8;
    style->dropdown.chevron_w = 14;
    style->dropdown.text_style = RMGUI_STYLE_TEXT_BUTTON;
    style->dropdown.normal = style->button.normal;
    style->dropdown.hover = style->button.hover;
    style->dropdown.text = style->button.text;
    style->dropdown.disabled = style->button.disabled;
    style->dropdown.border = style->colors.border;
    style->dropdown.focus = style->colors.focus;
    style->slider.track_h = 4;
    style->slider.thumb_w = 12;
    style->slider.track = style_rgba(37, 46, 59, 255);
    style->slider.fill = style_rgba(65, 159, 206, 255);
    style->slider.thumb = style_rgba(116, 177, 224, 255);
    style->slider.thumb_pressed = style_rgba(145, 199, 232, 255);
    style->slider.notch = style_rgba(116, 132, 151, 255);
    style->slider.border = style->colors.border;
    style->slider.focus = style_rgba(191, 207, 220, 255);
    style->radio.indicator_size = 16;
    style->radio.normal = style_rgba(9, 11, 16, 255);
    style->radio.hover = style_rgba(27, 36, 48, 255);
    style->radio.pressed = style_rgba(20, 27, 37, 255);
    style->radio.selected = style_rgba(65, 159, 206, 255);
    style->radio.border = style_rgba(116, 132, 151, 255);
    style->radio.focus = style_rgba(116, 177, 224, 255);
    style->list_row.pad_x = 8;
    style->list_row.pad_y = 4;
    style->list_row.gap = 8;
    style->list_row.text_style = RMGUI_STYLE_TEXT_BODY;
    style->list_row.normal = style_rgba(30, 37, 48, 255);
    style->list_row.hover = style_rgba(58, 72, 91, 255);
    style->list_row.selected = style_rgba(43, 53, 67, 255);
    style->list_row.text = style_rgba(205, 213, 224, 255);
    style->list_row.selected_text = style->colors.text;
    style->list_row.disabled = style->colors.text_dim;
    style->list_row.border = style->colors.border;
    style->list_row.focus = style->colors.focus;
    style->field.pad = 0;
    style->field.border_w = 1;
    style->field.surface = style->colors.surface;
    style->field.border = style->colors.border;
    style->field.focus = style->colors.focus;
    style->tab.pad_x = 8;
    style->tab.pad_y = 4;
    style->tab.gap = 2;
    style->tab.border_w = 1;
    style->tab.text_style = RMGUI_STYLE_TEXT_BUTTON;
    style->tab.normal = style_rgba(30, 37, 48, 255);
    style->tab.hover = style_rgba(58, 72, 91, 255);
    style->tab.pressed = style_rgba(31, 40, 52, 255);
    style->tab.selected = style->colors.surface;
    style->tab.text = style->colors.text;
    style->tab.disabled = style_rgba(40, 45, 52, 180);
    style->tab.border = style->colors.border;
    style->tab.focus = style->colors.focus;
    style->window_frame.title_pad_h = 7;
    style->window_frame.border_w = 2;
    style->window_frame.control_size = 15;
    style->window_frame.control_gap = 2;
    style->window_frame.frame_inner_inset = 1;
    style->window_frame.control_right = 3;
    style->window_frame.control_face_inset = 1;
    style->window_frame.card_margin = 8;
    style->window_frame.card_close_hit = 32;
    style->window_frame.card_close_face = 18;
    style->window_frame.tab_gap = 2;
    style->window_frame.tab_pad_x = 4;
    style->window_frame.tab_start_x = 24;
    style->window_frame.orb_x = 6;
    style->window_frame.orb_y = 1;
    style->window_frame.orb_w = 14;
    style->window_frame.orb_h = 14;
    style->window_frame.clock_w = 72;
    style->window_frame.clock_right_pad = 10;
    style->window_frame.mixer_w = 280;
    style->window_frame.mixer_h = 160;
    style->window_frame.mixer_margin = 4;
    style->window_frame.resize_grip = 12;
    style->window_frame.resize_edge = 8;
    style->window_frame.text_style = RMGUI_STYLE_TEXT_BODY;
    style->window_frame.taskbar_hi = style_rgba(198, 239, 237, 255);
    style->window_frame.taskbar_top = style_rgba(110, 194, 198, 255);
    style->window_frame.taskbar_mid = style_rgba(61, 150, 157, 255);
    style->window_frame.taskbar_bot = style_rgba(20, 94, 104, 255);
    style->window_frame.title_edge = style_rgba(90, 90, 90, 255);
    style->window_frame.title_top = style_rgba(48, 48, 48, 255);
    style->window_frame.title_bot = style_rgba(110, 110, 110, 255);
    style->window_frame.title_edge_inactive =
        style_rgba(62, 62, 62, 255);
    style->window_frame.title_top_inactive =
        style_rgba(38, 38, 38, 255);
    style->window_frame.title_bot_inactive =
        style_rgba(74, 74, 74, 255);
    style->window_frame.frame_inner = style_rgba(119, 119, 119, 255);
    style->window_frame.frame_outer = style_rgba(26, 26, 26, 255);
    style->window_frame.bevel_light = style_rgba(232, 232, 232, 255);
    style->window_frame.bevel_dark = style_rgba(30, 30, 30, 255);
    style->window_frame.control_face = style_rgba(80, 80, 80, 255);
    style->window_frame.tab_face = style_rgba(46, 136, 145, 255);
    style->window_frame.tab_face_selected =
        style_rgba(27, 100, 112, 255);
    style->window_frame.text = style_rgba(242, 242, 242, 255);
    style->window_frame.text_disabled = style_rgba(184, 196, 196, 255);
    style->window_frame.text_edge = style_rgba(16, 16, 16, 96);
    style->window_frame.desktop = style_rgba(14, 58, 66, 255);
    style_palette_rgba(style->window_frame.cursor_pal[0], 0, 0, 0, 0);
    style_palette_rgba(style->window_frame.cursor_pal[1], 0, 0, 0, 255);
    style_palette_rgba(style->window_frame.cursor_pal[2],
                       61, 150, 157, 255);
    style_palette_rgba(style->window_frame.cursor_pal[3],
                       198, 239, 237, 255);
    style_palette_rgba(style->window_frame.orb_pal[0], 0, 0, 0, 0);
    style_palette_rgba(style->window_frame.orb_pal[1], 11, 61, 22, 255);
    style_palette_rgba(style->window_frame.orb_pal[2], 23, 122, 43, 255);
    style_palette_rgba(style->window_frame.orb_pal[3], 35, 168, 60, 255);
    style_palette_rgba(style->window_frame.orb_pal[4], 60, 210, 92, 255);
    style_palette_rgba(style->window_frame.orb_pal[5],
                       201, 245, 210, 255);
    style->context_menu.min_w = 160;
    style->context_menu.min_h = 26;
    style->context_menu.pad_x = 10;
    style->context_menu.pad_y = 4;
    style->context_menu.gap = 7;
    style->context_menu.border_w = 1;
    style->context_menu.text_style = RMGUI_STYLE_TEXT_BODY;
    style->context_menu.surface = style_rgba(21, 27, 36, 255);
    style->context_menu.normal = style_rgba(30, 37, 48, 255);
    style->context_menu.hover = style_rgba(58, 72, 91, 255);
    style->context_menu.pressed = style_rgba(31, 40, 52, 255);
    style->context_menu.selected = style_rgba(43, 53, 67, 255);
    style->context_menu.text = style->colors.text;
    style->context_menu.selected_text = style->colors.text;
    style->context_menu.disabled = style->colors.text_dim;
    style->context_menu.border = style->colors.border;
    style->context_menu.focus = style->colors.focus;
    style->context_menu.separator = style_rgba(52, 62, 77, 255);
}
