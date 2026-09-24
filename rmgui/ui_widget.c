/*
 * ui_widget.c — stateless RMGui faces and chrome (#781).
 *
 * Responsibility: paint resolved button/choice/slider/tab/menu/list/dropdown,
 * paragraph and window-chrome faces and derive their content/chrome geometry.
 * Editable-field flow, scrollbar geometry and text painting live in the
 * cohesive ui_widget_entry.c satellite.
 *
 * State/authority owner: none. Callers own every framebuffer, style, text
 * byte, layout node and chrome record; this unit only derives geometry or
 * pixels from that borrowed state.
 *
 * Dependencies: ui_widget.h for the family surface and tier-1 RMGui types,
 * draw/render for framebuffer primitives, uifont for measurement/draw, and
 * the trusted kernel's published text/chrome geometry through the header.
 *
 * Boundary: library-side RMGui. There is no product, wm, panel, runtime, SDL
 * or weak-symbol dependency and no allocation or input/event authority here.
 *
 * Provenance: every face body moved from client/src/ui.c without a pixel
 * change. The #781 split moved only the five editable text/scroll bodies to
 * ui_widget_entry.c. widget_intersection and widget_rule gained the
 * family-unique ui_widget_ prefix and external linkage because both face
 * units now call their single definitions; their algorithms are unchanged.
 */
#include "ui_widget.h"

#include <math.h>
#include <string.h>

#include "uifont.h"

static void widget_fill_disc(Framebuffer *fb, int cx, int cy, int radius,
    ui_style_color_t color)
{
    for (int y=-radius;y<=radius;++y) {
        int x=radius;
        while (x>0 && x*x+y*y>radius*radius) --x;
        draw_fill_rect(fb,cx-x,cy+y,2*x+1,1,
            color.r,color.g,color.b,color.a);
    }
}

ui_widget_inset_t ui_widget_face_inset(ui_style_class_t class_id,
                                       const ui_style_resolved_t *style)
{
    ui_widget_inset_t inset;

    inset.x = inset.y = 0;
    if (style == NULL)
        return inset;
    inset.x = style->pad_x;
    inset.y = style->pad_y;
    switch (class_id) {
    case UI_STYLE_CLASS_BUTTON:
        /* The one-pixel face stroke sits outside the padding. */
        inset.x += UI_WIDGET_STROKE_PX;
        inset.y += UI_WIDGET_STROKE_PX;
        break;
    case UI_STYLE_CLASS_FIELD:
        /* A field's stroke is declared, so its content clears border_w. */
        inset.x += style->border_w;
        inset.y += style->border_w;
        break;
    case UI_STYLE_CLASS_CONTEXT_MENU:
        /* The menu's measured rect is its action content plus this container
         * inset. Publishing the same inset to the kernel makes padding grow
         * the popup while the action-content box stays fixed. */
        inset.x += style->border_w;
        inset.y += style->border_w;
        break;
    default:
        /* Row, tab, slider, radio and frame faces stroke under the padding
         * their record already carries. */
        break;
    }
    return inset;
}

uk_rect_t ui_widget_content_box(uk_rect_t r, ui_widget_inset_t inset)
{
    uk_rect_t content;
    int x = inset.x > 0 ? inset.x : 0;
    int y = inset.y > 0 ? inset.y : 0;

    if (2 * x > r.w) x = r.w > 0 ? r.w / 2 : 0;
    if (2 * y > r.h) y = r.h > 0 ? r.h / 2 : 0;
    content.x = r.x + x;
    content.y = r.y + y;
    content.w = r.w > 2 * x ? r.w - 2 * x : 0;
    content.h = r.h > 2 * y ? r.h - 2 * y : 0;
    return content;
}

void ui_widget_box(Framebuffer *fb, uk_rect_t r,
                   const ui_style_resolved_t *style)
{
    int inset;

    if (fb == NULL || style == NULL)
        return;
    draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->face.r, style->face.g,
                   style->face.b, style->face.a);
    for (inset = 0;
         inset < style->border_w && r.w > 2 * inset && r.h > 2 * inset;
         ++inset)
        draw_rect(fb, r.x + inset, r.y + inset, r.w - 2 * inset,
                  r.h - 2 * inset, style->border.r, style->border.g,
                  style->border.b, style->border.a);
}

void ui_widget_text_clipped(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                            int x, int y, const char *text, int font_size,
                            ui_style_color_t color)
{
    int clip_x;
    int clip_y;
    int clip_r;
    int clip_b;

    if (fb == NULL || text == NULL)
        return;
    clip_x = r.x > clip.x ? r.x : clip.x;
    clip_y = r.y > clip.y ? r.y : clip.y;
    clip_r = r.x + r.w < clip.x + clip.w ? r.x + r.w : clip.x + clip.w;
    clip_b = r.y + r.h < clip.y + clip.h ? r.y + r.h : clip.y + clip.h;
    if (clip_r <= clip_x || clip_b <= clip_y)
        return;
    uifont_draw_scaled_clipped(
        fb, x, y, text, font_size, 1.0,
        clip_x, clip_y, clip_r - clip_x, clip_b - clip_y,
        color.r, color.g, color.b, color.a);
}

/* One flowed line of `text` starting at `offset`, at `max_w`: the kernel's
 * own break, so a painter and a measured node agree by construction. */
static int widget_flow_line(const char *text, size_t length, size_t offset,
                            int font_px, int max_w, uk_text_line_t *line)
{
    return uk_text_flow_line(text, length, offset, font_px,
                             max_w > 0 ? max_w : 0, uifont_measure_layout,
                             NULL, line);
}

void ui_widget_button(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                      const ui_style_resolved_t *style, const char *text,
                      int font_size, int pad_x, int pad_y)
{
    char line[UI_WIDGET_LINE_CAP + 1u];
    uk_rect_t content;
    uk_text_line_t flow;
    size_t length;
    size_t offset;
    int line_height;
    int rows = 0;
    int y;

    if (fb == NULL || style == NULL)
        return;
    draw_fill_rect(fb, r.x, r.y, r.w, r.h,
                   style->face.r, style->face.g, style->face.b, style->face.a);
    draw_rect(fb, r.x, r.y, r.w, r.h, style->border.r, style->border.g,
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
        ui_widget_inset_t inset;
        inset.x = pad_x + UI_WIDGET_STROKE_PX;
        inset.y = pad_y + UI_WIDGET_STROKE_PX;
        content = ui_widget_content_box(r, inset);
    }
    line_height = uifont_line_height(font_size);
    if (length != 0 && content.w > 0 && line_height > 0) {
        for (offset = 0; offset < length;) {
            if (widget_flow_line(text, length, offset, font_size, content.w,
                                 &flow) != 0 || flow.next <= offset)
                break;
            ++rows;
            offset = flow.next;
        }
        y = content.y + (content.h - rows * line_height) / 2 +
            ((style->states & UI_STYLE_STATE_PRESSED) != 0);
        for (offset = 0; offset < length;) {
            size_t bytes;
            if (widget_flow_line(text, length, offset, font_size, content.w,
                                 &flow) != 0 || flow.next <= offset)
                break;
            bytes = flow.end > offset ? flow.end - offset : 0;
            if (bytes > UI_WIDGET_LINE_CAP)
                bytes = UI_WIDGET_LINE_CAP;
            memcpy(line, text + offset, bytes);
            line[bytes] = '\0';
            if (bytes != 0)
                ui_widget_text_clipped(
                    fb, r, clip,
                    content.x + (content.w - flow.width) / 2, y, line,
                    font_size, style->text);
            y += line_height;
            offset = flow.next;
        }
    }
    /* The disabled tint is a translucent overlay, composited last. */
    if ((style->states & UI_STYLE_STATE_DISABLED) != 0 && style->fill.a != 0)
        draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->fill.r, style->fill.g,
                       style->fill.b, style->fill.a);
}

void ui_widget_choice(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                      const ui_style_resolved_t *style, const char *text,
                      int font_size, int label_pad_y, int radio)
{
    if (fb == NULL || style == NULL)
        return;
    int selected=(style->states & UI_STYLE_STATE_SELECTED)!=0;
    int size=style->indicator_size;
    if (size>r.h-4) size=r.h-4;
    int x=r.x+2, y=r.y+(r.h-size)/2;
    if (radio) {
        widget_fill_disc(fb,x+size/2,y+size/2,size/2,style->border);
        widget_fill_disc(fb,x+size/2,y+size/2,size/2-1,style->face);
        if (selected)
            widget_fill_disc(fb,x+size/2,y+size/2,size/4,style->fill);
    } else {
        draw_fill_rect(fb,x,y,size,size,
            style->face.r,style->face.g,style->face.b,style->face.a);
        draw_rect(fb,x,y,size,size,
            style->border.r,style->border.g,style->border.b,style->border.a);
        if (selected) {
            for (int i=0;i<size/3;++i)
                draw_fill_rect(fb,x+2+i,y+size/2+i,2,2,
                    style->fill.r,style->fill.g,style->fill.b,style->fill.a);
            for (int i=0;i<size/2;++i)
                draw_fill_rect(fb,x+size/3+i,y+2*size/3-i,2,2,
                    style->fill.r,style->fill.g,style->fill.b,style->fill.a);
        }
    }
    ui_widget_text_clipped(fb,r,clip,x+size+6,r.y+label_pad_y,text,font_size,
        style->text);
}

void ui_widget_slider(Framebuffer *fb, uk_rect_t r,
                      const ui_style_resolved_t *style, int value,
                      int maximum)
{
    if (fb == NULL || style == NULL)
        return;
    int track_x=r.x+style->thumb_w/2;
    int track_w=r.w-style->thumb_w;
    int thumb_x=track_x+(maximum ? track_w*value/maximum : 0);
    int track_y=r.y+(r.h-style->track_h)/2;
    draw_fill_rect(fb,track_x,track_y,track_w,style->track_h,
        style->face.r,style->face.g,style->face.b,style->face.a);
    draw_fill_rect(fb,track_x,track_y,thumb_x-track_x,style->track_h,
        style->fill.r,style->fill.g,style->fill.b,style->fill.a);
    draw_fill_rect(fb,thumb_x-style->thumb_w/2,r.y+2,style->thumb_w,
        r.h-4,style->thumb.r,style->thumb.g,style->thumb.b,style->thumb.a);
    draw_rect(fb,thumb_x-style->thumb_w/2,r.y+2,style->thumb_w,
        r.h-4,style->border.r,style->border.g,style->border.b,
        style->border.a);
}

void ui_widget_slider_range(Framebuffer *fb, uk_rect_t r,
                            const ui_style_resolved_t *style, double value,
                            double minimum, double maximum,
                            const double *detents, size_t detent_count)
{
    int track_x;
    int track_w;
    int track_y;
    int thumb_x;
    double fraction;
    size_t i;

    if (fb == NULL || style == NULL || (detent_count != 0 && detents == NULL))
        return;
    track_x = r.x + style->thumb_w / 2;
    track_w = r.w - style->thumb_w;
    track_y = r.y + (r.h - style->track_h) / 2;
    fraction = (value - minimum) / (maximum - minimum);
    thumb_x = track_x + (int)floor(fraction * track_w + 0.5);
    draw_fill_rect(fb, track_x, track_y, track_w + 1, style->track_h,
                   style->face.r, style->face.g, style->face.b,
                   style->face.a);
    draw_fill_rect(fb, track_x, track_y, thumb_x - track_x + 1,
                   style->track_h, style->fill.r, style->fill.g,
                   style->fill.b, style->fill.a);
    draw_rect(fb, track_x, track_y, track_w + 1, style->track_h,
              style->border.r, style->border.g, style->border.b,
              style->border.a);
    for (i = 0; i < detent_count; ++i) {
        double notch_fraction = (detents[i] - minimum) / (maximum - minimum);
        int notch_x =
            track_x + (int)floor(notch_fraction * track_w + 0.5);
        draw_fill_rect(fb, notch_x, track_y - 2, 1, style->track_h + 4,
                       style->notch.r, style->notch.g, style->notch.b,
                       style->notch.a);
    }
    draw_fill_rect(fb, thumb_x - style->thumb_w / 2, r.y + 2,
                   style->thumb_w, r.h - 4, style->thumb.r, style->thumb.g,
                   style->thumb.b, style->thumb.a);
    draw_rect(fb, thumb_x - style->thumb_w / 2, r.y + 2,
              style->thumb_w, r.h - 4, style->focus.r, style->focus.g,
              style->focus.b, style->focus.a);
}

void ui_widget_tab(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                   const ui_style_resolved_t *style, const char *text)
{
    ui_style_color_t edge;
    int border;

    if (fb == NULL || style == NULL)
        return;
    edge = style->border;
    border = style->border_w;
    if (border > r.w) border = r.w;
    if (border > r.h) border = r.h;
    draw_fill_rect(fb,r.x,r.y,r.w,r.h,
        style->face.r,style->face.g,style->face.b,style->face.a);
    draw_fill_rect(fb,r.x,r.y,r.w,border,
        edge.r,edge.g,edge.b,edge.a);
    draw_fill_rect(fb,r.x,r.y,border,r.h,
        edge.r,edge.g,edge.b,edge.a);
    draw_fill_rect(fb,r.x+r.w-border,r.y,border,r.h,
        edge.r,edge.g,edge.b,edge.a);
    if ((style->states & UI_STYLE_STATE_SELECTED) == 0)
        draw_fill_rect(fb,r.x,r.y+r.h-border,r.w,border,
            edge.r,edge.g,edge.b,edge.a);
    ui_widget_text_clipped(fb,r,clip,r.x+style->pad_x,
        r.y+style->pad_y,text,style->font_px,style->text);
}

/* The clipped span [x, x+w) of one horizontal rule. */
void ui_widget_rule(Framebuffer *fb, int x, int y, int w, int h,
                    uk_rect_t clip, ui_style_color_t color)
{
    int left = x > clip.x ? x : clip.x;
    int right = x + w < clip.x + clip.w ? x + w : clip.x + clip.w;
    int top = y > clip.y ? y : clip.y;
    int bottom = y + h < clip.y + clip.h ? y + h : clip.y + clip.h;

    if (right <= left || bottom <= top)
        return;
    draw_fill_rect(fb, left, top, right - left, bottom - top, color.r,
                   color.g, color.b, color.a);
}
const char *ui_widget_context_action_label(ui_widget_context_action_t action)
{
    static const char *const LABELS[UI_WIDGET_CONTEXT_ACTION_COUNT] = {
        "Cut", "Copy", "Paste", "Select all"
    };
    return action >= UI_WIDGET_CONTEXT_CUT &&
                   action < UI_WIDGET_CONTEXT_ACTION_COUNT
               ? LABELS[action] : "";
}

void ui_widget_context_menu_measure(const ui_style_resolved_t *style,
                                    int *width, int *height)
{
    int w = 0;
    int h = 0;
    if (style != NULL) {
        w = style->min_w + 2 * (style->border_w + style->pad_x);
        h = 2 * (style->border_w + style->pad_y) +
            UI_WIDGET_CONTEXT_ACTION_COUNT * style->min_h + style->gap;
    }
    if (width != NULL)
        *width = w;
    if (height != NULL)
        *height = h;
}

uk_rect_t ui_widget_context_menu_action_rect(
    uk_rect_t menu, const ui_style_resolved_t *style,
    ui_widget_context_action_t action)
{
    uk_rect_t row = {menu.x, menu.y, 0, 0};
    if (style == NULL || action < UI_WIDGET_CONTEXT_CUT ||
        action >= UI_WIDGET_CONTEXT_ACTION_COUNT)
        return row;
    row.x += style->border_w;
    row.y += style->border_w + style->pad_y +
             (int)action * style->min_h;
    if (action >= UI_WIDGET_CONTEXT_SELECT_ALL)
        row.y += style->gap;
    row.w = menu.w - 2 * style->border_w;
    row.h = style->min_h;
    if (row.w < 0)
        row.w = 0;
    if (row.h < 0)
        row.h = 0;
    return row;
}

void ui_widget_context_menu(
    Framebuffer *fb, uk_rect_t menu, uk_rect_t clip,
    const ui_style_resolved_t *menu_style,
    const ui_style_resolved_t
        action_styles[UI_WIDGET_CONTEXT_ACTION_COUNT])
{
    uk_rect_t visible;
    int action;
    int border;
    if (fb == NULL || menu_style == NULL || action_styles == NULL ||
        menu.w <= 0 || menu.h <= 0)
        return;
    visible = ui_widget_intersection(menu, clip);
    if (visible.w <= 0 || visible.h <= 0)
        return;
    draw_fill_rect(fb, visible.x, visible.y, visible.w, visible.h,
                   menu_style->surface.r, menu_style->surface.g,
                   menu_style->surface.b, menu_style->surface.a);
    border = menu_style->border_w;
    if (border > 0) {
        ui_widget_rule(fb, menu.x, menu.y, menu.w, border, clip,
                       menu_style->border);
        ui_widget_rule(fb, menu.x, menu.y + menu.h - border, menu.w, border,
                       clip, menu_style->border);
        ui_widget_rule(fb, menu.x, menu.y, border, menu.h, clip,
                       menu_style->border);
        ui_widget_rule(fb, menu.x + menu.w - border, menu.y, border, menu.h,
                       clip, menu_style->border);
    }
    if (menu_style->gap > 0) {
        uk_rect_t select_all = ui_widget_context_menu_action_rect(
            menu, menu_style, UI_WIDGET_CONTEXT_SELECT_ALL);
        int y = select_all.y - (menu_style->gap + 1) / 2;
        ui_widget_rule(fb, menu.x + border, y, menu.w - 2 * border, 1, clip,
                       menu_style->separator);
    }
    for (action = 0; action < UI_WIDGET_CONTEXT_ACTION_COUNT; ++action) {
        const ui_style_resolved_t *item = &action_styles[action];
        uk_rect_t row = ui_widget_context_menu_action_rect(
            menu, menu_style, (ui_widget_context_action_t)action);
        uk_rect_t painted = ui_widget_intersection(row, clip);
        int text_y;
        if (painted.w <= 0 || painted.h <= 0)
            continue;
        draw_fill_rect(fb, painted.x, painted.y, painted.w, painted.h,
                       item->face.r, item->face.g, item->face.b, item->face.a);
        if ((item->states & UI_STYLE_STATE_FOCUSED) != 0) {
            ui_widget_rule(fb, row.x, row.y, row.w, 1, clip, item->focus);
            ui_widget_rule(fb, row.x, row.y + row.h - 1, row.w, 1, clip,
                           item->focus);
            ui_widget_rule(fb, row.x, row.y, 1, row.h, clip, item->focus);
            ui_widget_rule(fb, row.x + row.w - 1, row.y, 1, row.h, clip,
                           item->focus);
        }
        text_y = row.y + (row.h - item->line_height) / 2;
        ui_widget_text_clipped(
            fb, row, clip, row.x + item->pad_x, text_y,
            ui_widget_context_action_label((ui_widget_context_action_t)action),
            item->font_px, item->text);
    }
}

void ui_widget_tab_shelf(Framebuffer *fb, uk_rect_t strip, uk_rect_t clip,
                         const ui_style_resolved_t *style,
                         uk_rect_t selected)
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
        ui_widget_rule(fb, strip.x, y,
                       (gap_left < strip.x + strip.w ? gap_left
                                                     : strip.x + strip.w) -
                           strip.x,
                       border, clip, style->border);
    if (gap_right < strip.x + strip.w)
        ui_widget_rule(fb, gap_right > strip.x ? gap_right : strip.x, y,
                       strip.x + strip.w -
                           (gap_right > strip.x ? gap_right : strip.x),
                       border, clip, style->border);
}

void ui_widget_list_row(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                        const ui_style_resolved_t *style, const char *text,
                        int font_size)
{
    if (fb == NULL || style == NULL)
        return;
    draw_fill_rect(fb, r.x, r.y, r.w, r.h,
        style->face.r, style->face.g, style->face.b, style->face.a);
    draw_rect(fb, r.x, r.y, r.w, r.h,
        style->border.r, style->border.g, style->border.b, style->border.a);
    ui_widget_text_clipped(fb, r, clip, r.x + style->pad_x,
        r.y + style->pad_y, text ? text : "", font_size, style->text);
}

void ui_widget_dropdown_row(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                            const ui_style_resolved_t *style,
                            const char *label, int chevron, int chevron_w,
                            ui_style_color_t chevron_color)
{
    char visible[UI_WIDGET_TEXT_CAP];
    uk_rect_t content;
    uk_rect_t ink;
    int text_width;

    if (fb == NULL || style == NULL)
        return;
    /* This face draws its label straight into the framebuffer rather than
     * through ui_widget_text_clipped, so it is the one face whose label a
     * padding the element did not grow for could push out of the row and
     * over its neighbours. The label lives in the row's own content box, and
     * that box is what clips it. */
    content = ui_widget_content_box(r, ui_widget_face_inset(
                                           UI_STYLE_CLASS_DROPDOWN, style));
    text_width = content.w - chevron_w;
    draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->face.r, style->face.g,
                   style->face.b, style->face.a);
    draw_rect(fb, r.x, r.y, r.w, r.h,
              style->border.r, style->border.g, style->border.b,
              style->border.a);
    if (text_width < 0)
        text_width = 0;
    (void)ui_style_ellipsize(label, style->font_px, text_width,
                             visible, sizeof visible);
    ink = ui_widget_intersection(clip, content);
    uifont_draw_scaled_clipped(
        fb, content.x, r.y + (r.h - style->line_height) / 2,
        visible, style->font_px, 1.0, ink.x, ink.y, ink.w, ink.h,
        style->text.r, style->text.g, style->text.b, style->text.a);
    if (chevron) {
        int cx = content.x + content.w - 3;
        int cy = r.y + r.h / 2 - 1;
        draw_line(fb, cx - 3, cy - 2, cx, cy + 1,
                  chevron_color.r, chevron_color.g, chevron_color.b,
                  chevron_color.a);
        draw_line(fb, cx, cy + 1, cx + 3, cy - 2,
                  chevron_color.r, chevron_color.g, chevron_color.b,
                  chevron_color.a);
    }
}

uk_rect_t ui_widget_intersection(uk_rect_t a, uk_rect_t b)
{
    int x = a.x > b.x ? a.x : b.x;
    int y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    return (uk_rect_t){x, y, right > x ? right - x : 0,
                       bottom > y ? bottom - y : 0};
}

void ui_widget_paragraph(Framebuffer *fb, const uk_layout_node_t *node,
                         const char *text, int font_px,
                         ui_style_color_t color)
{
    static const char ellipsis[] = "\xe2\x80\xa6";
    char line[UI_WIDGET_LINE_CAP + 1u];
    uk_text_line_t flow;
    size_t length;
    size_t offset;
    int line_height;
    int max_w;
    int y;

    if (fb == NULL || node == NULL || text == NULL)
        return;
    length = strlen(text);
    line_height = uifont_line_height(font_px);
    if (node->text_truncated) {
        /* The kernel already measured the fit: paint that prefix, never a
         * second one. */
        size_t bytes = node->text_bytes < length ? node->text_bytes : length;
        if (bytes > UI_WIDGET_LINE_CAP - sizeof ellipsis)
            bytes = UI_WIDGET_LINE_CAP - sizeof ellipsis;
        memcpy(line, text, bytes);
        line[bytes] = '\0';
        if (node->text_ellipsis)
            memcpy(line + bytes, ellipsis, sizeof ellipsis);
        ui_widget_text_clipped(fb, node->rect, node->clip, node->text_x,
                               node->text_y, line, font_px, color);
        return;
    }
    max_w = node->rect.w - (node->text_x - node->rect.x) * 2;
    if (length == 0 || max_w <= 0 || line_height <= 0)
        return;
    y = node->text_y;
    for (offset = 0; offset < length;) {
        size_t bytes;
        if (uk_text_flow_line_prefix(text, length, offset, font_px, max_w,
                                     uifont_measure_layout,
                                     uifont_measure_prefix, NULL,
                                     &flow) != 0 || flow.next <= offset)
            break;
        bytes = flow.end > offset ? flow.end - offset : 0;
        if (bytes > UI_WIDGET_LINE_CAP)
            bytes = UI_WIDGET_LINE_CAP;
        memcpy(line, text + offset, bytes);
        line[bytes] = '\0';
        if (bytes != 0)
            ui_widget_text_clipped(fb, node->rect, node->clip, node->text_x,
                                   y, line, font_px, color);
        y += line_height;
        offset = flow.next;
    }
}

draw_vgrad_stop_t ui_widget_vgrad_stop(int row, ui_style_color_t color)
{
    draw_vgrad_stop_t stop;
    stop.row = row;
    stop.r = color.r;
    stop.g = color.g;
    stop.b = color.b;
    return stop;
}

const uint8_t *ui_widget_rgb3(const ui_style_color_t *color)
{
    return (const uint8_t *)color;
}

void ui_widget_window_frame(Framebuffer *fb,
                            const uk_chrome_window_t *chrome,
                            const ui_style_resolved_t *t, const char *title,
                            int font_px)
{
    const uk_rect_t *frame;
    const uk_rect_t *inner;
    const uk_rect_t *titlebar;
    const uk_rect_t *label;
    const uk_rect_t *button;
    const uk_rect_t *face;
    const uk_rect_t *min_button;
    const uk_rect_t *min_face;
    draw_vgrad_stop_t bar[3];

    if (fb == NULL || chrome == NULL || t == NULL)
        return;
    frame = &chrome->frame;
    inner = &chrome->frame_inner;
    titlebar = &chrome->title;
    label = &chrome->title_label;
    button = &chrome->close_button;
    face = &chrome->close_face;
    min_button = &chrome->minimize_button;
    min_face = &chrome->minimize_face;

    draw_rect(fb, frame->x, frame->y, frame->w, frame->h,
              t->frame_outer.r, t->frame_outer.g, t->frame_outer.b, 255);
    draw_rect(fb, inner->x, inner->y, inner->w, inner->h,
              t->frame_inner.r, t->frame_inner.g, t->frame_inner.b, 255);

    bar[0] = ui_widget_vgrad_stop(0, t->title_edge);
    bar[1] = ui_widget_vgrad_stop(1, t->title_top);
    bar[2] = ui_widget_vgrad_stop(titlebar->h - 1, t->title_bot);
    fill_vgrad(fb, titlebar->x, titlebar->y, titlebar->w, titlebar->h, bar, 3);

    uifont_draw(fb, label->x, label->y, title != NULL ? title : "", font_px,
                t->text.r, t->text.g, t->text.b, t->text.a);

    fill_rect(fb, face->x, face->y, face->w, face->h,
              t->button_face.r, t->button_face.g, t->button_face.b, 255);
    draw_bevel_raised(fb, button->x, button->y, button->w, button->h,
                      ui_widget_rgb3(&t->bevel_light),
                      ui_widget_rgb3(&t->bevel_dark));
    draw_line(fb, button->x + button->w / 4,
              button->y + button->h / 4,
              button->x + (3 * button->w) / 4,
              button->y + (3 * button->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
    draw_line(fb, button->x + (3 * button->w) / 4,
              button->y + button->h / 4,
              button->x + button->w / 4,
              button->y + (3 * button->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
    fill_rect(fb, min_face->x, min_face->y, min_face->w, min_face->h,
              t->button_face.r, t->button_face.g, t->button_face.b, 255);
    draw_bevel_raised(fb, min_button->x, min_button->y,
                      min_button->w, min_button->h,
                      ui_widget_rgb3(&t->bevel_light),
                      ui_widget_rgb3(&t->bevel_dark));
    draw_line(fb, min_face->x + min_face->w / 4,
              min_face->y + (3 * min_face->h) / 4,
              min_face->x + (3 * min_face->w) / 4,
              min_face->y + (3 * min_face->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
}

void ui_widget_chrome_metrics(const ui_style_resolved_t *t, int taskbar_h,
                              int clock_label_w, int cursor_w, int cursor_h,
                              uk_chrome_metrics_t *out)
{
    int border;
    int title_h;

    if (t == NULL || out == NULL)
        return;
    memset(out, 0, sizeof *out);
    border = t->border_w;
    title_h = t->min_h;
    out->border = border;
    out->frame_inner_inset = t->frame_inner_inset;
    out->title_h = title_h;
    out->content_top = border + title_h;
    out->close_w = t->control_size;
    out->close_h = t->control_size;
    out->close_right = border + t->control_right;
    out->close_face_inset = t->control_face_inset;
    out->card_margin = t->card_margin;
    out->card_close_hit = t->card_close_hit;
    out->card_close_face = t->card_close_face;
    out->minimize_gap = t->control_gap;
    out->resize_grip = t->resize_grip;
    out->resize_edge = t->resize_edge;
    out->font_h = t->line_height;
    /* The label's row is what the close control aligns to. */
    out->title_label_top = border + (title_h - t->line_height) / 2;
    out->close_top = out->title_label_top;
    out->taskbar_y = 0;
    out->taskbar_h = taskbar_h;
    out->taskbar_first_x = t->tab_start_x;
    out->taskbar_gap = t->tab_gap;
    out->taskbar_label_pad_x = t->tab_pad_x;
    /* Tray slots are square and therefore always fit the taskbar's height. */
    out->tray_cell_w = taskbar_h;
    out->clock_w = t->clock_w;
    out->clock_right_pad = t->clock_right_pad;
    out->clock_label_w = clock_label_w;
    out->start_orb = (uk_rect_t){t->orb_x, t->orb_y, t->orb_w, t->orb_h};
    out->cursor_w = cursor_w;
    out->cursor_h = cursor_h;
}
