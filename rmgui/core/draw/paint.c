/* paint.c — the face box model, face box, clipped text and paragraph
 * painters every element composes. */
#include "paint.h"

#include <limits.h>
#include <string.h>

#include "draw.h"
#include "font.h"
#include "target_font.h"
#include "paint_internal.h"
#include "skin.h"
#include "skin_internal.h"
#include "text.h"

rmgui_paint_inset_t rmgui_paint_face_inset(rmgui_style_class_t class_id,
                                           const rmgui_style_resolved_t *style)
{
    rmgui_paint_inset_t inset = {0, 0};

    if (style == NULL)
        return inset;
    inset.x = style->padding_x;
    inset.y = style->padding_y;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        inset.x += RMGUI_PAINT_STROKE_PX;
        inset.y += RMGUI_PAINT_STROKE_PX;
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        inset.x += style->border_width;
        inset.y += style->border_width;
        break;
    default:
        break;
    }
    return inset;
}

rmgui_rect_t rmgui_paint_content_box(rmgui_rect_t r, rmgui_paint_inset_t inset)
{
    rmgui_rect_t content;
    int x = inset.x > 0 ? inset.x : 0;
    int y = inset.y > 0 ? inset.y : 0;

    if (2 * (int64_t)x > r.w) x = r.w > 0 ? r.w / 2 : 0;
    if (2 * (int64_t)y > r.h) y = r.h > 0 ? r.h / 2 : 0;
    content.x = r.x + x;
    content.y = r.y + y;
    content.w = r.w > 2 * x ? r.w - 2 * x : 0;
    content.h = r.h > 2 * y ? r.h - 2 * y : 0;
    return content;
}

void rmgui_paint_box_to(rmgui_target_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *style)
{
    int inset;

    if (fb == NULL || style == NULL)
        return;
    if (rmgui_skin_paint_to(fb, style, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
        style->states, r, (rmgui_rect_t){0, 0, fb->width, fb->height},
        style->skin_origin_x, style->skin_origin_y))
        return;
    rmgui_draw_fill_rect_to(fb, r, style->background);
    for (inset = 0;
         inset < style->border_width && r.w > 2 * inset && r.h > 2 * inset;
         ++inset)
        rmgui_draw_rect_to(fb,
                        (rmgui_rect_t){r.x + inset, r.y + inset,
                                       r.w - 2 * inset, r.h - 2 * inset},
                        style->border);
}

/* The overlap of `a` and `b`, computed without int overflow; empty overlap
 * has zero extent. */
static rmgui_rect_t clip_overlap(rmgui_rect_t a, rmgui_rect_t b)
{
    int64_t left = a.x > b.x ? a.x : b.x;
    int64_t top = a.y > b.y ? a.y : b.y;
    int64_t a_right = (int64_t)a.x + a.w, b_right = (int64_t)b.x + b.w;
    int64_t a_bottom = (int64_t)a.y + a.h, b_bottom = (int64_t)b.y + b.h;
    int64_t right = a_right < b_right ? a_right : b_right;
    int64_t bottom = a_bottom < b_bottom ? a_bottom : b_bottom;
    rmgui_rect_t out;

    out.x = (int)left;
    out.y = (int)top;
    out.w = right > left ? (int)(right - left) : 0;
    out.h = bottom > top ? (int)(bottom - top) : 0;
    return out;
}

static void paint_text_with_metrics_to(rmgui_target_t *fb, rmgui_font_t *font,
    rmgui_font_metrics_t *metrics, rmgui_rect_t r, rmgui_rect_t clip,
    int x, int y, const char *text, size_t length, int font_px,
    rmgui_color_t color)
{
    rmgui_rect_t visible;

    if (fb == NULL || font == NULL || text == NULL)
        return;
    visible = clip_overlap(r, clip);
    if (visible.w == 0 || visible.h == 0)
        return;
    rmgui_font_draw_with_metrics_to(font, metrics, fb, visible,
                                    x, y, text, length, font_px, color);
}

void rmgui_paint_text_to(rmgui_target_t *fb, rmgui_font_t *font, rmgui_rect_t r,
                      rmgui_rect_t clip, int x, int y, const char *text,
                      size_t length, int font_px, rmgui_color_t color)
{
    paint_text_with_metrics_to(fb, font, NULL, r, clip, x, y, text,
                               length, font_px, color);
}

void rmgui__paint_rule_to(rmgui_target_t *fb, int x, int y, int w, int h,
                       rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t span;

    if (w <= 0 || h <= 0)
        return;
    span = clip_overlap((rmgui_rect_t){x, y, w, h}, clip);
    if (span.w == 0 || span.h == 0)
        return;
    rmgui_draw_fill_rect_to(fb, span, color);
}

void rmgui__paint_outline_to(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                          rmgui_color_t color)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    rmgui__paint_rule_to(fb, r.x, r.y, r.w, 1, clip, color);
    if (r.h > 1)
        rmgui__paint_rule_to(fb, r.x, r.y + r.h - 1, r.w, 1, clip, color);
    if (r.h <= 2)
        return;
    rmgui__paint_rule_to(fb, r.x, r.y + 1, 1, r.h - 2, clip, color);
    if (r.w > 1)
        rmgui__paint_rule_to(fb, r.x + r.w - 1, r.y + 1, 1, r.h - 2, clip, color);
}

void rmgui_paint_skin_box_to(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                             rmgui_skin_target_t skin_target,
                             const rmgui_style_resolved_t *style)
{
    int inset;

    if (fb == NULL || style == NULL)
        return;
    if (rmgui_skin_paint_to(fb, style, skin_target, RMGUI_SKIN_PART_FACE,
        style->states, r, clip, style->skin_origin_x, style->skin_origin_y))
        return;
    rmgui__paint_rule_to(fb, r.x, r.y, r.w, r.h, clip, style->background);
    for (inset = 0;
         inset < style->border_width && r.w > 2 * inset && r.h > 2 * inset;
         ++inset)
        rmgui__paint_outline_to(fb,
                             (rmgui_rect_t){r.x + inset, r.y + inset,
                                            r.w - 2 * inset, r.h - 2 * inset},
                             clip, style->border);
}

void rmgui_paint_box_clipped_to(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *style)
{
    rmgui_paint_skin_box_to(fb, r, clip, RMGUI_SKIN_TARGET_PANEL, style);
}

static unsigned ground_coverage(const uint8_t *pixel, const uint8_t *centre)
{
    enum { CONTRAST = 32 };
    int difference = 0, channel;
    for (channel = 0; channel < 4; ++channel) {
        int d = (int)pixel[channel] - (int)centre[channel];
        if (d < 0) d = -d;
        if (d > difference) difference = d;
    }
    if (difference >= CONTRAST)
        return 0;
    return 255u - (unsigned)(difference * 255 + CONTRAST / 2) / CONTRAST;
}

/* Allocates *out as `part` of the two renders: each pixel the lesser of
 * its coverages against the centre pixel (cx, cy). An empty part stays an
 * empty mask. */
static int ground_mask(rmgui_mask_t *out, const rmgui_fb_t renders[2],
                       rmgui_rect_t part, int cx, int cy)
{
    int x, y, i;
    if (part.w <= 0 || part.h <= 0)
        return 0;
    if (rmgui_mask_alloc(out, part.w, part.h) != 0)
        return -1;
    for (y = 0; y < part.h; ++y)
        for (x = 0; x < part.w; ++x) {
            unsigned coverage = 255;
            for (i = 0; i < 2; ++i) {
                size_t stride = (size_t)renders[i].width * RMGUI_FB_BYTES_PER_PIXEL;
                const uint8_t *base = renders[i].pixels;
                unsigned c = ground_coverage(
                    base + (size_t)(part.y + y) * stride +
                        (size_t)(part.x + x) * RMGUI_FB_BYTES_PER_PIXEL,
                    base + (size_t)cy * stride + (size_t)cx * RMGUI_FB_BYTES_PER_PIXEL);
                if (c < coverage) coverage = c;
            }
            out->coverage[(size_t)y * (size_t)part.w + (size_t)x] = (uint8_t)coverage;
        }
    return 0;
}

int rmgui_paint_box_ground(const rmgui_style_resolved_t *style,
                           rmgui_mask_nine_t *ground)
{
    enum { PROBE = 1 << 16 };
    static const rmgui_color_t under[2] = {{0, 0, 0, 255}, {255, 255, 255, 255}};
    const rmgui_skin_target_t target = RMGUI_SKIN_TARGET_PANEL;
    const rmgui_skin_part_t part = RMGUI_SKIN_PART_FACE;
    rmgui_fb_t renders[2] = {{0, 0, NULL}, {0, 0, NULL}};
    rmgui_rect_t centre, all;
    int left, top, right, bottom, i, result = -1;

    if (ground == NULL)
        return -1;
    rmgui_mask_nine_free(ground);
    if (style == NULL)
        return -1;
    if (!rmgui__skin_bound(style, target, part, style->states)) {
        int width = style->border_width > 0 ? style->border_width : 0;
        ground->left = ground->top = ground->right = ground->bottom = width;
        return 0;
    }
    centre = rmgui__skin_opaque_center(style, target, part, style->states,
                                       (rmgui_rect_t){0, 0, PROBE, PROBE});
    if (centre.w <= 0 || centre.h <= 0)
        return 0;
    left = centre.x;
    top = centre.y;
    right = PROBE - left - centre.w;
    bottom = PROBE - top - centre.h;
    all = (rmgui_rect_t){0, 0, left + 1 + right, top + 1 + bottom};
    for (i = 0; i < 2; ++i) {
        if (rmgui_fb_alloc(&renders[i], all.w, all.h) != 0)
            goto done;
        rmgui_fb_clear(&renders[i], under[i]);
        if (rmgui_skin_paint(&renders[i], style, target, part, style->states, all, all,
                             style->skin_origin_x, style->skin_origin_y) != 1)
            goto done;
    }
    {
        const rmgui_rect_t corners[4] = {
            {0, 0, left, top}, {left + 1, 0, right, top},
            {0, top + 1, left, bottom}, {left + 1, top + 1, right, bottom}};
        const rmgui_rect_t edges[4] = {
            {left, 0, 1, top}, {left, top + 1, 1, bottom},
            {0, top, left, 1}, {left + 1, top, right, 1}};
        for (i = 0; i < 4; ++i)
            if (ground_mask(&ground->corner[i], renders, corners[i], left, top) != 0 ||
                ground_mask(&ground->edge[i], renders, edges[i], left, top) != 0)
                goto done;
    }
    ground->left = left;
    ground->top = top;
    ground->right = right;
    ground->bottom = bottom;
    result = 0;
done:
    rmgui_fb_free(&renders[0]);
    rmgui_fb_free(&renders[1]);
    if (result != 0)
        rmgui_mask_nine_free(ground);
    return result;
}

/* The kernel's measured prefix, then U+2026 where the prefix ends when it
 * ellipsized: the two runs rmgui__layout_measure_ellipsis measured. */
static void paint_truncated(rmgui_target_t *fb, rmgui_font_t *font,
                            const rmgui_layout_snapshot_node_t *node,
                            const char *text, size_t length, int font_px,
                            rmgui_color_t color)
{
    static const char ellipsis[] = "\xe2\x80\xa6";
    size_t bytes = node->text_bytes < length ? node->text_bytes : length;
    int64_t x;

    paint_text_with_metrics_to(fb, font, node->text_metrics,
        node->rect, node->clip, node->text_x, node->text_y,
        text, bytes, font_px, color);
    if (!node->text_ellipsis)
        return;
    x = (int64_t)node->text_x + rmgui_font_measure(font, text, bytes, font_px);
    if (x > INT_MAX)
        return;
    paint_text_with_metrics_to(fb, font, node->text_metrics,
        node->rect, node->clip, (int)x, node->text_y,
        ellipsis, sizeof ellipsis - 1u, font_px, color);
}

void rmgui_paint_paragraph_to(rmgui_target_t *fb, rmgui_font_t *font,
                           const rmgui_layout_snapshot_node_t *node,
                           const char *text, int font_px,
                           rmgui_color_t color)
{
    rmgui_text_line_t flow;
    rmgui_rect_t visible;
    size_t length;
    size_t offset;
    int64_t bottom;
    int64_t y;
    int line_height;
    size_t line_index = 0;

    if (fb == NULL || font == NULL || node == NULL || text == NULL)
        return;
    length = strlen(text);
    if (node->text_truncated) {
        paint_truncated(fb, font, node, text, length, font_px, color);
        return;
    }
    visible = clip_overlap(node->rect, node->clip);
    line_height = rmgui_font_line_height(font_px);
    if (length == 0 || line_height <= 0 || visible.h == 0)
        return;
    bottom = (int64_t)visible.y + visible.h;
    y = node->text_y;
    for (offset = 0; offset < length && y < bottom; y += line_height) {
        if (node->text_lines) {
            if (line_index >= node->text_line_count)
                return;
            flow = node->text_lines[line_index++];
        } else if (rmgui_text_flow_line_prefix(text, length, offset, font_px,
                node->flow_w, rmgui_font_measure_layout,
                rmgui_font_measure_prefix, font, NULL, 0, &flow) != 0) {
            return;
        }
        if (flow.next <= offset)
            return;
        if (flow.end > offset && y + line_height > visible.y)
            paint_text_with_metrics_to(fb, font, node->text_metrics,
                node->rect, node->clip, node->text_x, (int)y,
                text + offset, flow.end - offset, font_px, color);
        offset = flow.next;
    }
}

void rmgui_paint_box(rmgui_fb_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *style)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_paint_box_to(&target, r, style);
}

void rmgui_paint_box_clipped(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *style)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_paint_box_clipped_to(&target, r, clip, style);
}

void rmgui_paint_skin_box(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                          rmgui_skin_target_t skin_target,
                          const rmgui_style_resolved_t *style)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_paint_skin_box_to(&target, r, clip, skin_target, style);
}

void rmgui_paint_text(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t r,
                      rmgui_rect_t clip, int x, int y, const char *text,
                      size_t length, int font_px, rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_paint_text_to(&target, font, r, clip, x, y, text, length, font_px, color);
}

void rmgui_paint_paragraph(rmgui_fb_t *fb, rmgui_font_t *font,
                           const rmgui_layout_snapshot_node_t *node,
                           const char *text, int font_px, rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_paint_paragraph_to(&target, font, node, text, font_px, color);
}

void rmgui__paint_rule(rmgui_fb_t *fb, int x, int y, int w, int h,
                       rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui__paint_rule_to(&target, x, y, w, h, clip, color);
}

void rmgui__paint_outline(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                          rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui__paint_outline_to(&target, r, clip, color);
}
