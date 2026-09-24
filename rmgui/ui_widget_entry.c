/*
 * ui_widget_entry.c — editable text and scroll faces (#781).
 *
 * Responsibility: compute the one editable-field flow, arrange its overflow
 * scrollbar, map scrollbar presses back to text rows, and paint the scrollbar,
 * visible text rows, selection and caret in their original order.
 *
 * State/authority owner: none. The caller owns uk_textentry_t, text bytes,
 * metrics, layout, scrollbar model and framebuffer; this unit only derives
 * geometry or pixels from that borrowed state.
 *
 * Dependencies: ui_widget.h for the family surface and shared clip/rule seam,
 * uk_kernel through that header for text-entry and scroll models, draw/render
 * for framebuffer primitives, and uifont for bounded glyph measurement/draw.
 *
 * Boundary: library-side RMGui. This unit has no product, wm, panel, runtime,
 * SDL or weak-symbol dependency, allocates nothing, and never owns an input
 * gesture. Hosts remain the authorities for editing state and event routing.
 *
 * Provenance: the five bodies below moved whole and in their original order
 * from ui_widget.c (#781). widget_intersection and widget_rule gained the
 * family-unique ui_widget_ prefix and external linkage in ui_widget.c because
 * both face units call their one definition; their behavior is unchanged.
 */
#include "ui_widget.h"

#include <string.h>

#include "uifont.h"

void ui_widget_scrollbar(Framebuffer *fb, const uk_scroll_t *scroll)
{
    if (fb == NULL || scroll == NULL || scroll->bar_w <= 0 ||
        scroll->bar_h <= 0)
        return;
    draw_fill_rect(fb, scroll->bar_x, scroll->bar_y,
                   scroll->bar_w, scroll->bar_h, 25, 31, 40, 255);
    draw_rect(fb, scroll->bar_x, scroll->bar_y,
              scroll->bar_w, scroll->bar_h, 76, 86, 105, 255);
    if (scroll->thumb_w > 4 && scroll->thumb_h > 2)
        draw_fill_rect(fb, scroll->thumb_x + 2, scroll->thumb_y + 1,
                       scroll->thumb_w - 4, scroll->thumb_h - 2,
                       116, 132, 151, 255);
}

int ui_widget_field_flow(const uk_textentry_t *entry, const char *text,
                         size_t length, size_t caret,
                         uk_textentry_metrics_t *metrics,
                         uk_textentry_layout_t *flow)
{
    if (metrics == NULL || flow == NULL)
        return -1;
    if (entry != NULL ? uk_textentry_layout_compute(entry, metrics, flow)
                      : uk_textentry_layout_text(text, length, caret,
                                                 metrics, flow))
        return -1;
    if (flow->count <= flow->visible ||
        metrics->content_w <= UK_SCROLLBAR_WIDTH)
        return 0;
    metrics->content_w -= UK_SCROLLBAR_WIDTH;
    return entry != NULL
               ? uk_textentry_layout_compute(entry, metrics, flow)
               : uk_textentry_layout_text(text, length, caret, metrics,
                                          flow);
}

int ui_widget_field_scroll(uk_rect_t box, const uk_textentry_layout_t *flow,
                           int line_height, uk_scroll_t *out)
{
    if (out == NULL)
        return 0;
    memset(out, 0, sizeof *out);
    if (flow == NULL || line_height < 1 || box.h < 1 || !flow->visible ||
        box.w <= UK_SCROLLBAR_WIDTH || flow->count <= flow->visible)
        return 0;
    out->axes = UK_SCROLL_Y;
    out->scrollbar = UK_SCROLLBAR_AUTOMATIC;
    out->thickness = UK_SCROLLBAR_WIDTH;
    out->offset_y = (int)flow->first * line_height;
    uk_scroll_model_layout(out, (int)flow->count * line_height,
                           (int)flow->visible * line_height,
                           box.x + box.w - UK_SCROLLBAR_WIDTH, box.y, box.h);
    return out->bar_w > 0 && out->bar_h > 0;
}

int ui_widget_field_scroll_row(const uk_scroll_t *bar, int line_height,
                               int x, int y)
{
    int travel;
    int max_offset;
    int target;

    if (bar == NULL || line_height < 1 || bar->bar_w <= 0 ||
        bar->bar_h <= 0 || x < bar->bar_x || x >= bar->bar_x + bar->bar_w)
        return -1;
    travel = bar->bar_h - bar->thumb_h;
    max_offset = bar->content_h - bar->viewport_h;
    if (travel <= 0 || max_offset <= 0)
        return 0;
    target = y - bar->bar_y - bar->thumb_h / 2;
    if (target < 0)
        target = 0;
    if (target > travel)
        target = travel;
    return (int)(((long long)target * max_offset / travel +
                  line_height / 2) / line_height);
}

void ui_widget_field_text(Framebuffer *fb, int text_x, int text_y,
                          uk_rect_t clip, const char *text,
                          const uk_textentry_layout_t *flow,
                          int line_height, int font_px,
                          ui_style_color_t color, size_t sel_start,
                          size_t sel_end, int caret_visible)
{
    if (fb == NULL || text == NULL || flow == NULL)
        return;
    for (size_t row=flow->first;row<flow->count &&
            row<flow->first+flow->visible;++row) {
        size_t start=flow->lines[row].start, end=flow->lines[row].end;
        int y=text_y+(int)(row-flow->first)*line_height;
        if (end>start) {
            char line[UI_WIDGET_LINE_CAP+1];
            size_t bytes=end-start<UI_WIDGET_LINE_CAP ? end-start :
                UI_WIDGET_LINE_CAP;
            memcpy(line,text+start,bytes);
            line[bytes]=0;
            uifont_draw_scaled_clipped(fb,text_x,y,line,font_px,1.0,
                clip.x,clip.y,clip.w,clip.h,color.r,color.g,color.b,color.a);
        }
        if (sel_end<=sel_start) continue;
        size_t a=sel_start>start?sel_start:start;
        size_t b=sel_end<end?sel_end:end;
        if (a>=b) continue;
        int width=uifont_measure_n(text+start,end-start,font_px);
        int x0=width-uifont_measure_n(text+a,end-a,font_px);
        int x1=width-uifont_measure_n(text+b,end-b,font_px);
        uk_rect_t box=ui_widget_intersection((uk_rect_t){text_x+x0,y,
            x1-x0,line_height},clip);
        int scale=FB_SCALE(fb);
        for (int py=box.y*scale;py<(box.y+box.h)*scale;++py)
            for (int px=box.x*scale;px<(box.x+box.w)*scale;++px) {
                uint8_t *pixel=fb->pixels+((size_t)py*fb->width+px)*4;
                pixel[0]=255-pixel[0];
                pixel[1]=255-pixel[1];
                pixel[2]=255-pixel[2];
            }
    }
    if (!caret_visible) return;
    ui_widget_rule(fb, text_x + flow->caret_x, text_y + flow->caret_y, 1,
                   line_height, clip, color);
}
