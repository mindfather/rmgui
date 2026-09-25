/* dropdown.c — dropdown selection/viewport state and the row painter. */
#include "dropdown.h"

#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint.h"

static size_t dropdown_clamp(size_t value, size_t option_count)
{
    return option_count == 0 ? 0 :
           value < option_count ? value : option_count - 1u;
}

static void dropdown_reveal(rmgui_dropdown_t *dropdown, size_t option_count,
                            size_t visible_rows)
{
    size_t maximum_first;
    if (dropdown == NULL)
        return;
    if (visible_rows == 0)
        visible_rows = 1;
    if (visible_rows > option_count)
        visible_rows = option_count;
    maximum_first = option_count > visible_rows
                        ? option_count - visible_rows : 0;
    if (dropdown->highlighted < dropdown->first_visible)
        dropdown->first_visible = dropdown->highlighted;
    else if (visible_rows != 0 &&
             dropdown->highlighted >=
                 dropdown->first_visible + visible_rows)
        dropdown->first_visible =
            dropdown->highlighted - visible_rows + 1u;
    if (dropdown->first_visible > maximum_first)
        dropdown->first_visible = maximum_first;
}

void rmgui_dropdown_init(rmgui_dropdown_t *dropdown, size_t selected)
{
    if (dropdown == NULL)
        return;
    memset(dropdown, 0, sizeof *dropdown);
    dropdown->selected = selected;
    dropdown->highlighted = selected;
}

void rmgui_dropdown_sync(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t selected)
{
    if (dropdown == NULL)
        return;
    dropdown->selected = dropdown_clamp(selected, option_count);
    if (!dropdown->open)
        dropdown->highlighted = dropdown->selected;
    else
        dropdown->highlighted =
            dropdown_clamp(dropdown->highlighted, option_count);
    if (dropdown->first_visible >= option_count)
        dropdown->first_visible = 0;
}

void rmgui_dropdown_open(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows)
{
    if (dropdown == NULL || option_count == 0)
        return;
    dropdown->open = 1;
    dropdown->highlighted =
        dropdown_clamp(dropdown->selected, option_count);
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void rmgui_dropdown_close(rmgui_dropdown_t *dropdown)
{
    if (dropdown == NULL)
        return;
    dropdown->open = 0;
    dropdown->dragging = 0;
    dropdown->highlighted = dropdown->selected;
}

void rmgui_dropdown_move(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int delta)
{
    size_t amount;
    if (dropdown == NULL || !dropdown->open || option_count == 0 ||
        delta == 0)
        return;
    amount = delta < 0 ? (size_t)(-(long long)delta) : (size_t)delta;
    amount %= option_count;
    if (delta < 0)
        dropdown->highlighted =
            (dropdown->highlighted + option_count - amount) % option_count;
    else
        dropdown->highlighted =
            (dropdown->highlighted + amount) % option_count;
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void rmgui_dropdown_scroll(rmgui_dropdown_t *dropdown, size_t option_count,
                        size_t visible_rows, int delta)
{
    long long target;
    if (dropdown == NULL || !dropdown->open || option_count == 0 ||
        delta == 0)
        return;
    target = (long long)dropdown->highlighted + delta;
    if (target < 0)
        target = 0;
    if ((size_t)target >= option_count)
        target = (long long)option_count - 1;
    dropdown->highlighted = (size_t)target;
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void rmgui_dropdown_drag_begin(rmgui_dropdown_t *dropdown, int pointer_y,
                            int thumb_y)
{
    if (dropdown == NULL || !dropdown->open)
        return;
    dropdown->dragging = 1;
    dropdown->drag_anchor_y = pointer_y - thumb_y;
}

void rmgui_dropdown_drag(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int pointer_y,
                      int track_y, int track_h, int thumb_h)
{
    size_t maximum_first;
    int travel;
    int position;
    if (dropdown == NULL || !dropdown->open || !dropdown->dragging ||
        option_count <= visible_rows || track_h <= 0 || thumb_h <= 0)
        return;
    maximum_first = option_count - visible_rows;
    travel = track_h - thumb_h;
    if (travel <= 0) {
        dropdown->first_visible = 0;
        return;
    }
    position = pointer_y - dropdown->drag_anchor_y - track_y;
    if (position < 0)
        position = 0;
    if (position > travel)
        position = travel;
    dropdown->first_visible =
        (size_t)(((long long)position * (long long)maximum_first +
                  travel / 2) / travel);
    if (dropdown->highlighted < dropdown->first_visible)
        dropdown->highlighted = dropdown->first_visible;
    else if (dropdown->highlighted >=
             dropdown->first_visible + visible_rows)
        dropdown->highlighted =
            dropdown->first_visible + visible_rows - 1u;
}

void rmgui_dropdown_drag_end(rmgui_dropdown_t *dropdown)
{
    if (dropdown != NULL)
        dropdown->dragging = 0;
}

int rmgui_dropdown_commit(rmgui_dropdown_t *dropdown, size_t option_count,
                       size_t *selected)
{
    if (dropdown == NULL || selected == NULL || !dropdown->open ||
        option_count == 0)
        return 0;
    dropdown->selected =
        dropdown_clamp(dropdown->highlighted, option_count);
    *selected = dropdown->selected;
    rmgui_dropdown_close(dropdown);
    return 1;
}

void rmgui_dropdown_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                            const rmgui_style_resolved_t *style,
                            const char *label, int chevron, int chevron_w,
                            rmgui_color_t chevron_color)
{
    char visible[RMGUI_PAINT_TEXT_CAP];
    rmgui_rect_t content;
    rmgui_rect_t ink;
    int text_width;

    if (fb == NULL || style == NULL)
        return;
    /* This face draws its label straight into the framebuffer rather than
     * through rmgui_paint_text, so it is the one face whose label a
     * padding the element did not grow for could push out of the row and
     * over its neighbours. The label lives in the row's own content box, and
     * that box is what clips it. */
    content = rmgui_paint_content_box(r, rmgui_paint_face_inset(
                                           RMGUI_STYLE_CLASS_DROPDOWN, style));
    text_width = content.w - chevron_w;
    rmgui_draw_fill_rect(fb, r.x, r.y, r.w, r.h, style->face.r, style->face.g,
                   style->face.b, style->face.a);
    rmgui_draw_rect(fb, r.x, r.y, r.w, r.h,
              style->border.r, style->border.g, style->border.b,
              style->border.a);
    if (text_width < 0)
        text_width = 0;
    (void)rmgui_style_ellipsize(label, style->font_px, text_width,
                             visible, sizeof visible);
    ink = rmgui_rect_intersect(clip, content);
    rmgui_font_draw_scaled_clipped(
        fb, content.x, r.y + (r.h - style->line_height) / 2,
        visible, style->font_px, 1.0, ink.x, ink.y, ink.w, ink.h,
        style->text.r, style->text.g, style->text.b, style->text.a);
    if (chevron) {
        int cx = content.x + content.w - 3;
        int cy = r.y + r.h / 2 - 1;
        rmgui_draw_line(fb, cx - 3, cy - 2, cx, cy + 1,
                  chevron_color.r, chevron_color.g, chevron_color.b,
                  chevron_color.a);
        rmgui_draw_line(fb, cx, cy + 1, cx + 3, cy - 2,
                  chevron_color.r, chevron_color.g, chevron_color.b,
                  chevron_color.a);
    }
}
