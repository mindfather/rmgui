/* section.c — the section element. */
#include "section.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "paint.h"
#include "skin_internal.h"
#include "ui_internal.h"

static int nonneg(int value)
{
    return value > 0 ? value : 0;
}

static int saturate(int64_t value)
{
    return value > INT_MAX ? INT_MAX : (int)value;
}

static int titled(const char *title)
{
    return title != NULL && title[0] != '\0';
}

static int title_width(const rmgui_font_t *font,
                       const rmgui_style_resolved_t *rs, const char *title)
{
    if (font == NULL || !titled(title))
        return 0;
    return nonneg(rmgui_font_measure(font, title, strlen(title), rs->font_px));
}

rmgui_section_insets_t rmgui_section_insets(const rmgui_style_resolved_t *rs,
                                            const char *title)
{
    rmgui_section_insets_t in = {0, 0, 0, 0};
    int64_t side, edge;

    if (rs == NULL)
        return in;
    side = (int64_t)nonneg(rs->border_width) + nonneg(rs->padding_x);
    edge = (int64_t)nonneg(rs->border_width) + nonneg(rs->padding_y);
    in.left = in.right = saturate(side);
    in.bottom = saturate(edge);
    in.top = saturate(titled(title)
                          ? edge + nonneg(rs->line_height) + nonneg(rs->padding_y)
                          : edge);
    return in;
}

rmgui_size_t rmgui_section_measure(const rmgui_font_t *font,
                                   const rmgui_style_resolved_t *rs,
                                   const char *title, rmgui_size_t content)
{
    rmgui_size_t size = {0, 0};
    rmgui_section_insets_t in;
    int inner;

    if (rs == NULL)
        return size;
    in = rmgui_section_insets(rs, title);
    inner = nonneg(content.w);
    if (title_width(font, rs, title) > inner)
        inner = title_width(font, rs, title);
    size.w = saturate((int64_t)inner + in.left + in.right);
    size.h = saturate((int64_t)nonneg(content.h) + in.top + in.bottom);
    return size;
}

int rmgui_section_arrange(const rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          const char *title, rmgui_section_title_t align,
                          rmgui_section_parts_t *out)
{
    rmgui_section_insets_t in;
    rmgui_section_parts_t parts;
    int64_t width, height, top;
    int text_w;

    if (rs == NULL || out == NULL ||
        (align != RMGUI_SECTION_TITLE_START && align != RMGUI_SECTION_TITLE_CENTER))
        return -1;
    in = rmgui_section_insets(rs, title);
    width = (int64_t)rect.w - in.left - in.right;
    height = (int64_t)rect.h - in.top - in.bottom;
    if (width < 0) width = 0;
    if (height < 0) height = 0;
    parts.content = (rmgui_rect_t){
        saturate((int64_t)rect.x + (rect.w > in.left ? in.left : nonneg(rect.w))),
        saturate((int64_t)rect.y + (rect.h > in.top ? in.top : nonneg(rect.h))),
        (int)width, (int)height};
    parts.title = (rmgui_rect_t){parts.content.x, rect.y, 0, 0};
    if (titled(title)) {
        top = (int64_t)nonneg(rs->border_width) + nonneg(rs->padding_y);
        text_w = title_width(font, rs, title);
        if (text_w > width)
            text_w = (int)width;
        parts.title.w = text_w;
        parts.title.h = nonneg(rs->line_height);
        if (top + parts.title.h > rect.h) {
            top = top < rect.h ? top : nonneg(rect.h);
            parts.title.h = saturate((int64_t)nonneg(rect.h) - top);
        }
        parts.title.y = saturate((int64_t)rect.y + top);
        if (align == RMGUI_SECTION_TITLE_CENTER)
            parts.title.x += (int)((width - text_w) / 2);
    }
    *out = parts;
    return 0;
}

static void paint_title(rmgui_target_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t clip,
                        const char *title, const rmgui_section_parts_t *parts)
{
    if (font == NULL || parts->title.w <= 0 || parts->title.h <= 0)
        return;
    rmgui_paint_text_to(fb, font, parts->title, clip, parts->title.x, parts->title.y,
                        title, strlen(title), rs->font_px,
                        rmgui__skin_label_ink(rs, RMGUI_SKIN_TARGET_PANEL,
                                              RMGUI_SKIN_PART_FACE, rs->states));
}

void rmgui_section_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t *rs, rmgui_rect_t rect, rmgui_rect_t clip,
    const char *title, rmgui_section_title_t align)
{
    rmgui_section_parts_t parts;

    if (fb == NULL || rmgui_section_arrange(font, rs, rect, title, align, &parts) != 0)
        return;
    rmgui_paint_box_clipped_to(fb, rect, clip, rs);
    paint_title(fb, font, rs, clip, title, &parts);
}

static int valid_section(const rmgui_section_t *section)
{
    return section != NULL && (section->align == RMGUI_SECTION_TITLE_START ||
                              section->align == RMGUI_SECTION_TITLE_CENTER);
}

int rmgui_section_prepare(const rmgui_ui_t *ui, const rmgui_section_t *section)
{
    if (!valid_section(section))
        return -1;
    return rmgui__ui_prepare_label(ui, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL,
                                  section->title);
}

int rmgui_section_draw(const rmgui_ui_t *ui, const rmgui_section_t *section,
                       rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !valid_section(section) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_section_paint_to(ui->target, ui->font, &style, box, ui->clip, section->title, section->align);
    return 0;
}

void rmgui_section_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         rmgui_rect_t clip, const char *title,
                         rmgui_section_title_t align)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    if (fb == NULL)
        return;
    rmgui_section_paint_to(&target, font, rs, rect, clip, title, align);
}

void rmgui_section_paint_title_to(rmgui_target_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t *rs, rmgui_rect_t rect, rmgui_rect_t clip,
    const char *title, rmgui_section_title_t align)
{
    rmgui_section_parts_t parts;

    if (fb == NULL || rmgui_section_arrange(font, rs, rect, title, align, &parts) != 0)
        return;
    paint_title(fb, font, rs, clip, title, &parts);
}

void rmgui_section_paint_title(rmgui_fb_t *fb, rmgui_font_t *font,
                               const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                               rmgui_rect_t clip, const char *title,
                               rmgui_section_title_t align)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    if (fb == NULL)
        return;
    rmgui_section_paint_title_to(&target, font, rs, rect, clip, title, align);
}
