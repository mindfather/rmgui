/* paint.c — the face box model, face box, clipped text and paragraph
 * painters every element composes. */
#include "paint.h"

#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint_internal.h"

rmgui_paint_inset_t rmgui_paint_face_inset(rmgui_style_class_t class_id,
                                       const rmgui_style_resolved_t *style)
{
    rmgui_paint_inset_t inset;

    inset.x = inset.y = 0;
    if (style == NULL)
        return inset;
    inset.x = style->pad_x;
    inset.y = style->pad_y;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /* The one-pixel face stroke sits outside the padding. */
        inset.x += RMGUI_PAINT_STROKE_PX;
        inset.y += RMGUI_PAINT_STROKE_PX;
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        /* A field's stroke is declared, so its content clears border_w. */
        inset.x += style->border_w;
        inset.y += style->border_w;
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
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

rmgui_rect_t rmgui_paint_content_box(rmgui_rect_t r, rmgui_paint_inset_t inset)
{
    rmgui_rect_t content;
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

void rmgui_paint_box(rmgui_fb_t *fb, rmgui_rect_t r,
                   const rmgui_style_resolved_t *style)
{
    int inset;

    if (fb == NULL || style == NULL)
        return;
    rmgui_draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->face.r, style->face.g,
                   style->face.b, style->face.a);
    for (inset = 0;
         inset < style->border_w && r.w > 2 * inset && r.h > 2 * inset;
         ++inset)
        rmgui_draw_rect(fb, r.x + inset, r.y + inset, r.w - 2 * inset,
                  r.h - 2 * inset, style->border.r, style->border.g,
                  style->border.b, style->border.a);
}

void rmgui_paint_text(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                            int x, int y, const char *text, int font_size,
                            rmgui_color_t color)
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
    rmgui_font_draw_scaled_clipped(
        fb, x, y, text, font_size, 1.0,
        clip_x, clip_y, clip_r - clip_x, clip_b - clip_y,
        color.r, color.g, color.b, color.a);
}

/* The clipped span [x, x+w) of one horizontal rule. */
void rmgui__paint_rule(rmgui_fb_t *fb, int x, int y, int w, int h,
                    rmgui_rect_t clip, rmgui_color_t color)
{
    int left = x > clip.x ? x : clip.x;
    int right = x + w < clip.x + clip.w ? x + w : clip.x + clip.w;
    int top = y > clip.y ? y : clip.y;
    int bottom = y + h < clip.y + clip.h ? y + h : clip.y + clip.h;

    if (right <= left || bottom <= top)
        return;
    rmgui_draw_fill_rect(fb, left, top, right - left, bottom - top, color.r,
                   color.g, color.b, color.a);
}

void rmgui_paint_paragraph(rmgui_fb_t *fb, const rmgui_layout_snapshot_node_t *node,
                         const char *text, int font_px,
                         rmgui_color_t color)
{
    static const char ellipsis[] = "\xe2\x80\xa6";
    char line[RMGUI_PAINT_LINE_CAP + 1u];
    rmgui_text_line_t flow;
    size_t length;
    size_t offset;
    int line_height;
    int max_w;
    int y;

    if (fb == NULL || node == NULL || text == NULL)
        return;
    length = strlen(text);
    line_height = rmgui_font_line_height(font_px);
    if (node->text_truncated) {
        /* The kernel already measured the fit: paint that prefix, never a
         * second one. */
        size_t bytes = node->text_bytes < length ? node->text_bytes : length;
        if (bytes > RMGUI_PAINT_LINE_CAP - sizeof ellipsis)
            bytes = RMGUI_PAINT_LINE_CAP - sizeof ellipsis;
        memcpy(line, text, bytes);
        line[bytes] = '\0';
        if (node->text_ellipsis)
            memcpy(line + bytes, ellipsis, sizeof ellipsis);
        rmgui_paint_text(fb, node->rect, node->clip, node->text_x,
                               node->text_y, line, font_px, color);
        return;
    }
    max_w = node->rect.w - (node->text_x - node->rect.x) * 2;
    if (length == 0 || max_w <= 0 || line_height <= 0)
        return;
    y = node->text_y;
    for (offset = 0; offset < length;) {
        size_t bytes;
        if (rmgui_text_flow_line_prefix(text, length, offset, font_px, max_w,
                                     rmgui_font_measure_layout,
                                     rmgui_font_measure_prefix, NULL,
                                     &flow) != 0 || flow.next <= offset)
            break;
        bytes = flow.end > offset ? flow.end - offset : 0;
        if (bytes > RMGUI_PAINT_LINE_CAP)
            bytes = RMGUI_PAINT_LINE_CAP;
        memcpy(line, text + offset, bytes);
        line[bytes] = '\0';
        if (bytes != 0)
            rmgui_paint_text(fb, node->rect, node->clip, node->text_x,
                                   y, line, font_px, color);
        y += line_height;
        offset = flow.next;
    }
}
