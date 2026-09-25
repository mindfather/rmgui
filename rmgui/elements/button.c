/* button.c — the button painter. */
#include "button.h"

#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint.h"
#include "text.h"

/* One flowed line of `text` starting at `offset`, at `max_w`: the kernel's
 * own break, so a painter and a measured node agree by construction. */
static int widget_flow_line(const char *text, size_t length, size_t offset,
                            int font_px, int max_w, rmgui_text_line_t *line)
{
    return rmgui_text_flow_line(text, length, offset, font_px,
                             max_w > 0 ? max_w : 0, rmgui_font_measure_layout,
                             NULL, line);
}

void rmgui_button_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                      const rmgui_style_resolved_t *style, const char *text,
                      int font_size, int pad_x, int pad_y)
{
    char line[RMGUI_PAINT_LINE_CAP + 1u];
    rmgui_rect_t content;
    rmgui_text_line_t flow;
    size_t length;
    size_t offset;
    int line_height;
    int rows = 0;
    int y;

    if (fb == NULL || style == NULL)
        return;
    rmgui_draw_fill_rect(fb, r.x, r.y, r.w, r.h,
                   style->face.r, style->face.g, style->face.b, style->face.a);
    rmgui_draw_rect(fb, r.x, r.y, r.w, r.h, style->border.r, style->border.g,
              style->border.b, style->border.a);
    if (text == NULL)
        text = "";
    length = strlen(text);
    /* Stroke outside padding, through the one statement of this box model:
     * the content box is the rect less the pad and the one-pixel stroke, and
     * it is never allowed outside the rect (a padding wider than the element
     * would otherwise centre the label left of its own face). The caller's
     * pads are a parameter because a host may paint a button with its own
     * control metrics, not only with the record's. */
    {
        rmgui_paint_inset_t inset;
        inset.x = pad_x + RMGUI_PAINT_STROKE_PX;
        inset.y = pad_y + RMGUI_PAINT_STROKE_PX;
        content = rmgui_paint_content_box(r, inset);
    }
    line_height = rmgui_font_line_height(font_size);
    if (length != 0 && content.w > 0 && line_height > 0) {
        for (offset = 0; offset < length;) {
            if (widget_flow_line(text, length, offset, font_size, content.w,
                                 &flow) != 0 || flow.next <= offset)
                break;
            ++rows;
            offset = flow.next;
        }
        y = content.y + (content.h - rows * line_height) / 2 +
            ((style->states & RMGUI_STYLE_STATE_PRESSED) != 0);
        for (offset = 0; offset < length;) {
            size_t bytes;
            if (widget_flow_line(text, length, offset, font_size, content.w,
                                 &flow) != 0 || flow.next <= offset)
                break;
            bytes = flow.end > offset ? flow.end - offset : 0;
            if (bytes > RMGUI_PAINT_LINE_CAP)
                bytes = RMGUI_PAINT_LINE_CAP;
            memcpy(line, text + offset, bytes);
            line[bytes] = '\0';
            if (bytes != 0)
                rmgui_paint_text(
                    fb, r, clip,
                    content.x + (content.w - flow.width) / 2, y, line,
                    font_size, style->text);
            y += line_height;
            offset = flow.next;
        }
    }
    /* The disabled tint is a translucent overlay, composited last. */
    if ((style->states & RMGUI_STYLE_STATE_DISABLED) != 0 && style->fill.a != 0)
        rmgui_draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->fill.r, style->fill.g,
                       style->fill.b, style->fill.a);
}
