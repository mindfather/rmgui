/* tab.c — the content-tabs model and the tab and shelf painters. */
#include "tab.h"

#include <string.h>

#include "draw.h"
#include "paint.h"
#include "paint_internal.h"

void rmgui_tab_viewport(rmgui_tab_t *tabs, size_t capacity)
{
    if (!tabs || !tabs->count) return;
    if (!capacity) capacity = 1;
    tabs->visible_count = capacity < tabs->count ? capacity : tabs->count;
    if (tabs->selected < tabs->first_visible)
        tabs->first_visible = tabs->selected;
    if (tabs->selected >= tabs->first_visible + tabs->visible_count)
        tabs->first_visible = tabs->selected - tabs->visible_count + 1;
    if (tabs->first_visible > tabs->count - tabs->visible_count)
        tabs->first_visible = tabs->count - tabs->visible_count;
}

int rmgui_tab_init(rmgui_tab_t *tabs,
    const rmgui_tab_item_t *items, size_t count, size_t selected)
{
    if (!tabs || !items || !count || count > RMGUI_TAB_MAX ||
        selected >= count || items[selected].disabled) return -1;
    for (size_t i = 0; i < count; ++i) {
        if (!items[i].tab_id || !items[i].panel_id) return -1;
        for (size_t j = 0; j < i; ++j)
            if (items[i].tab_id == items[j].tab_id ||
                items[i].panel_id == items[j].panel_id) return -1;
    }
    memset(tabs, 0, sizeof *tabs);
    memcpy(tabs->items, items, count * sizeof *items);
    tabs->count = count;
    tabs->selected = selected;
    rmgui_tab_viewport(tabs, count);
    return 0;
}

uint64_t rmgui_tab_panel(const rmgui_tab_t *tabs)
{
    return tabs && tabs->count ? tabs->items[tabs->selected].panel_id : 0;
}

uint64_t rmgui_tab_enter(const rmgui_tab_t *tabs)
{
    if (!tabs || !tabs->count) return 0;
    return tabs->saved_focus[tabs->selected] ?
        tabs->saved_focus[tabs->selected] : tabs->items[tabs->selected].first_focus;
}

int rmgui_tab_select(rmgui_tab_t *tabs, size_t selected,
    uint64_t leaving_focus, int enter_panel, uint64_t *focus)
{
    if (!tabs || selected >= tabs->count || tabs->items[selected].disabled)
        return -1;
    if (leaving_focus) {
        int is_tab = 0;
        for (size_t i = 0; i < tabs->count; ++i)
            if (leaving_focus == tabs->items[i].tab_id) is_tab = 1;
        if (!is_tab) tabs->saved_focus[tabs->selected] = leaving_focus;
    }
    tabs->selected = selected;
    rmgui_tab_viewport(tabs, tabs->visible_count);
    if (focus) *focus = enter_panel ? rmgui_tab_enter(tabs) :
        tabs->items[selected].tab_id;
    return 0;
}

int rmgui_tab_navigate(rmgui_tab_t *tabs, int direction, int edge,
    uint64_t leaving_focus, uint64_t *focus)
{
    if (!tabs || !tabs->count || (!direction && !edge)) return -1;
    size_t target = edge < 0 ? tabs->count - 1 :
        edge > 0 ? 0 : tabs->selected;
    int step = edge < 0 ? 1 : edge > 0 ? -1 : direction;
    for (size_t i = 0; i < tabs->count; ++i) {
        target = step < 0 ? (target + tabs->count - 1) % tabs->count :
            (target + 1) % tabs->count;
        if (!tabs->items[target].disabled)
            return rmgui_tab_select(tabs, target, leaving_focus, 0, focus);
    }
    return -1;
}

void rmgui_tab_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                   const rmgui_style_resolved_t *style, const char *text)
{
    rmgui_color_t edge;
    int border;

    if (fb == NULL || style == NULL)
        return;
    edge = style->border;
    border = style->border_w;
    if (border > r.w) border = r.w;
    if (border > r.h) border = r.h;
    rmgui_draw_fill_rect(fb,r.x,r.y,r.w,r.h,
        style->face.r,style->face.g,style->face.b,style->face.a);
    rmgui_draw_fill_rect(fb,r.x,r.y,r.w,border,
        edge.r,edge.g,edge.b,edge.a);
    rmgui_draw_fill_rect(fb,r.x,r.y,border,r.h,
        edge.r,edge.g,edge.b,edge.a);
    rmgui_draw_fill_rect(fb,r.x+r.w-border,r.y,border,r.h,
        edge.r,edge.g,edge.b,edge.a);
    if ((style->states & RMGUI_STYLE_STATE_SELECTED) == 0)
        rmgui_draw_fill_rect(fb,r.x,r.y+r.h-border,r.w,border,
            edge.r,edge.g,edge.b,edge.a);
    rmgui_paint_text(fb,r,clip,r.x+style->pad_x,
        r.y+style->pad_y,text,style->font_px,style->text);
}

void rmgui_tab_paint_shelf(rmgui_fb_t *fb, rmgui_rect_t strip, rmgui_rect_t clip,
                         const rmgui_style_resolved_t *style,
                         rmgui_rect_t selected)
{
    int border;
    int y;
    int gap_left;
    int gap_right;

    if (fb == NULL || style == NULL || strip.w <= 0 || strip.h <= 0)
        return;
    border = style->border_w;
    if (border <= 0)
        border = 1;
    if (border > strip.h)
        border = strip.h;
    y = strip.y + strip.h - border;
    gap_left = selected.w > 0 ? selected.x : strip.x + strip.w;
    gap_right = selected.w > 0 ? selected.x + selected.w : strip.x + strip.w;
    if (gap_left > strip.x)
        rmgui__paint_rule(fb, strip.x, y,
                       (gap_left < strip.x + strip.w ? gap_left
                                                     : strip.x + strip.w) -
                           strip.x,
                       border, clip, style->border);
    if (gap_right < strip.x + strip.w)
        rmgui__paint_rule(fb, gap_right > strip.x ? gap_right : strip.x, y,
                       strip.x + strip.w -
                           (gap_right > strip.x ? gap_right : strip.x),
                       border, clip, style->border);
}
