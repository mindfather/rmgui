/* list_row.c — the list row painter. */
#include "list_row.h"

#include "draw.h"
#include "paint.h"

void rmgui_list_row_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        const rmgui_style_resolved_t *style, const char *text,
                        int font_size)
{
    if (fb == NULL || style == NULL)
        return;
    rmgui_draw_fill_rect(fb, r.x, r.y, r.w, r.h,
        style->face.r, style->face.g, style->face.b, style->face.a);
    rmgui_draw_rect(fb, r.x, r.y, r.w, r.h,
        style->border.r, style->border.g, style->border.b, style->border.a);
    rmgui_paint_text(fb, r, clip, r.x + style->pad_x,
        r.y + style->pad_y, text ? text : "", font_size, style->text);
}
