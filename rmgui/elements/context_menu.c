/* context_menu.c — context menu geometry and painter. */
#include "context_menu.h"

#include "draw.h"
#include "paint.h"
#include "paint_internal.h"

const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action)
{
    static const char *const LABELS[RMGUI_CONTEXT_MENU_ACTION_COUNT] = {
        "Cut", "Copy", "Paste", "Select all"
    };
    return action >= RMGUI_CONTEXT_MENU_ACTION_CUT &&
                   action < RMGUI_CONTEXT_MENU_ACTION_COUNT
               ? LABELS[action] : "";
}

void rmgui_context_menu_measure(const rmgui_style_resolved_t *style,
                                    int *width, int *height)
{
    int w = 0;
    int h = 0;
    if (style != NULL) {
        w = style->min_w + 2 * (style->border_w + style->pad_x);
        h = 2 * (style->border_w + style->pad_y) +
            RMGUI_CONTEXT_MENU_ACTION_COUNT * style->min_h + style->gap;
    }
    if (width != NULL)
        *width = w;
    if (height != NULL)
        *height = h;
}

rmgui_rect_t rmgui_context_menu_action_rect(
    rmgui_rect_t menu, const rmgui_style_resolved_t *style,
    rmgui_context_menu_action_t action)
{
    rmgui_rect_t row = {menu.x, menu.y, 0, 0};
    if (style == NULL || action < RMGUI_CONTEXT_MENU_ACTION_CUT ||
        action >= RMGUI_CONTEXT_MENU_ACTION_COUNT)
        return row;
    row.x += style->border_w;
    row.y += style->border_w + style->pad_y +
             (int)action * style->min_h;
    if (action >= RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL)
        row.y += style->gap;
    row.w = menu.w - 2 * style->border_w;
    row.h = style->min_h;
    if (row.w < 0)
        row.w = 0;
    if (row.h < 0)
        row.h = 0;
    return row;
}

void rmgui_context_menu_paint(
    rmgui_fb_t *fb, rmgui_rect_t menu, rmgui_rect_t clip,
    const rmgui_style_resolved_t *menu_style,
    const rmgui_style_resolved_t
        action_styles[RMGUI_CONTEXT_MENU_ACTION_COUNT])
{
    rmgui_rect_t visible;
    int action;
    int border;
    if (fb == NULL || menu_style == NULL || action_styles == NULL ||
        menu.w <= 0 || menu.h <= 0)
        return;
    visible = rmgui_rect_intersect(menu, clip);
    if (visible.w <= 0 || visible.h <= 0)
        return;
    rmgui_draw_fill_rect(fb, visible.x, visible.y, visible.w, visible.h,
                   menu_style->surface.r, menu_style->surface.g,
                   menu_style->surface.b, menu_style->surface.a);
    border = menu_style->border_w;
    if (border > 0) {
        rmgui__paint_rule(fb, menu.x, menu.y, menu.w, border, clip,
                       menu_style->border);
        rmgui__paint_rule(fb, menu.x, menu.y + menu.h - border, menu.w, border,
                       clip, menu_style->border);
        rmgui__paint_rule(fb, menu.x, menu.y, border, menu.h, clip,
                       menu_style->border);
        rmgui__paint_rule(fb, menu.x + menu.w - border, menu.y, border, menu.h,
                       clip, menu_style->border);
    }
    if (menu_style->gap > 0) {
        rmgui_rect_t select_all = rmgui_context_menu_action_rect(
            menu, menu_style, RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL);
        int y = select_all.y - (menu_style->gap + 1) / 2;
        rmgui__paint_rule(fb, menu.x + border, y, menu.w - 2 * border, 1, clip,
                       menu_style->separator);
    }
    for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
        const rmgui_style_resolved_t *item = &action_styles[action];
        rmgui_rect_t row = rmgui_context_menu_action_rect(
            menu, menu_style, (rmgui_context_menu_action_t)action);
        rmgui_rect_t painted = rmgui_rect_intersect(row, clip);
        int text_y;
        if (painted.w <= 0 || painted.h <= 0)
            continue;
        rmgui_draw_fill_rect(fb, painted.x, painted.y, painted.w, painted.h,
                       item->face.r, item->face.g, item->face.b, item->face.a);
        if ((item->states & RMGUI_STYLE_STATE_FOCUSED) != 0) {
            rmgui__paint_rule(fb, row.x, row.y, row.w, 1, clip, item->focus);
            rmgui__paint_rule(fb, row.x, row.y + row.h - 1, row.w, 1, clip,
                           item->focus);
            rmgui__paint_rule(fb, row.x, row.y, 1, row.h, clip, item->focus);
            rmgui__paint_rule(fb, row.x + row.w - 1, row.y, 1, row.h, clip,
                           item->focus);
        }
        text_y = row.y + (row.h - item->line_height) / 2;
        rmgui_paint_text(
            fb, row, clip, row.x + item->pad_x, text_y,
            rmgui_context_menu_action_label((rmgui_context_menu_action_t)action),
            item->font_px, item->text);
    }
}
