/* scroll.c — the standalone scroll model shared by kernel-backed and
 * host-painted panes, and its scrollbar painter. */
#include "scroll.h"

#include "draw.h"
#include "layout_internal.h"

int rmgui_scroll_max_offset(const rmgui_scroll_t *scroll) {
    return scroll == NULL ? 0 :
           rmgui__layout_nonneg(scroll->content_h - scroll->viewport_h);
}

void rmgui_scroll_layout(rmgui_scroll_t *scroll, int content_height,
                            int viewport_height, int track_x, int track_y,
                            int track_height) {
    int max_offset;
    int travel;
    int thumb;
    if (scroll == NULL) return;
    scroll->content_h = rmgui__layout_nonneg(content_height);
    scroll->viewport_h = rmgui__layout_nonneg(viewport_height);
    scroll->bar_x = track_x;
    scroll->bar_y = track_y;
    scroll->bar_w = RMGUI_SCROLL_BAR_WIDTH;
    scroll->bar_h = rmgui__layout_nonneg(track_height);
    max_offset = rmgui_scroll_max_offset(scroll);
    scroll->offset_y = rmgui__layout_clamp(scroll->offset_y, 0, max_offset);
    if (max_offset == 0 || scroll->bar_h == 0 ||
        scroll->viewport_h == 0 || scroll->content_h == 0) {
        if (scroll->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS &&
            scroll->bar_h > 0 && scroll->viewport_h > 0 &&
            scroll->content_h > 0) {
            scroll->thumb_x = track_x;
            scroll->thumb_y = track_y;
            scroll->thumb_w = RMGUI_SCROLL_BAR_WIDTH;
            scroll->thumb_h = scroll->bar_h;
            scroll->drag_y = 0;
            return;
        }
        scroll->bar_w = scroll->bar_h = 0;
        scroll->thumb_x = scroll->thumb_y = 0;
        scroll->thumb_w = scroll->thumb_h = 0;
        scroll->drag_y = 0;
        return;
    }
    thumb = (int)((long long)scroll->bar_h * scroll->viewport_h /
                  scroll->content_h);
    if (thumb < RMGUI_SCROLL_MIN_THUMB) thumb = RMGUI_SCROLL_MIN_THUMB;
    if (thumb > scroll->bar_h) thumb = scroll->bar_h;
    travel = scroll->bar_h - thumb;
    scroll->thumb_x = track_x;
    scroll->thumb_y = track_y +
        (int)((long long)travel * scroll->offset_y / max_offset);
    scroll->thumb_w = RMGUI_SCROLL_BAR_WIDTH;
    scroll->thumb_h = thumb;
}

int rmgui_scroll_set_offset(rmgui_scroll_t *scroll, int offset) {
    int previous;
    if (scroll == NULL) return 0;
    previous = scroll->offset_y;
    scroll->offset_y =
        rmgui__layout_clamp(offset, 0, rmgui_scroll_max_offset(scroll));
    rmgui_scroll_layout(scroll, scroll->content_h, scroll->viewport_h,
                           scroll->bar_x, scroll->bar_y, scroll->bar_h);
    return scroll->offset_y != previous;
}

int rmgui_scroll_wheel(rmgui_scroll_t *scroll, int wheel_y) {
    long long offset;
    if (scroll == NULL) return 0;
    offset = (long long)scroll->offset_y -
             (long long)wheel_y * RMGUI_SCROLL_WHEEL_STEP;
    if (offset < 0) offset = 0;
    if (offset > rmgui_scroll_max_offset(scroll))
        offset = rmgui_scroll_max_offset(scroll);
    return rmgui_scroll_set_offset(scroll, (int)offset);
}

rmgui_scroll_hit_t rmgui_scroll_hit_test(const rmgui_scroll_t *scroll,
                                         int x, int y) {
    if (scroll == NULL || scroll->bar_w <= 0 || scroll->bar_h <= 0 ||
        x < scroll->bar_x || x >= scroll->bar_x + scroll->bar_w ||
        y < scroll->bar_y || y >= scroll->bar_y + scroll->bar_h)
        return RMGUI_SCROLL_HIT_NONE;
    if (x >= scroll->thumb_x && x < scroll->thumb_x + scroll->thumb_w &&
        y >= scroll->thumb_y && y < scroll->thumb_y + scroll->thumb_h)
        return RMGUI_SCROLL_HIT_THUMB;
    return RMGUI_SCROLL_HIT_TRACK;
}

int rmgui_scroll_pointer(rmgui_scroll_t *scroll, int x, int y,
                            int pressed, int held) {
    rmgui_scroll_hit_t hit;
    int target;
    int travel;
    int max_offset;
    if (scroll == NULL) return 0;
    hit = rmgui_scroll_hit_test(scroll, x, y);
    if (pressed && hit != RMGUI_SCROLL_HIT_NONE) {
        scroll->drag_y = 1;
        scroll->drag_anchor_y = hit == RMGUI_SCROLL_HIT_THUMB
                                    ? y - scroll->thumb_y
                                    : scroll->thumb_h / 2;
    }
    if (!scroll->drag_y) return 0;
    travel = rmgui__layout_nonneg(scroll->bar_h - scroll->thumb_h);
    max_offset = rmgui_scroll_max_offset(scroll);
    target = rmgui__layout_clamp(y - scroll->bar_y - scroll->drag_anchor_y, 0, travel);
    scroll->offset_y = travel > 0
                           ? (int)((long long)target * max_offset / travel)
                           : 0;
    rmgui_scroll_layout(scroll, scroll->content_h, scroll->viewport_h,
                           scroll->bar_x, scroll->bar_y, scroll->bar_h);
    if (!held) scroll->drag_y = 0;
    return pressed || held;
}

void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *scroll)
{
    if (fb == NULL || scroll == NULL || scroll->bar_w <= 0 ||
        scroll->bar_h <= 0)
        return;
    rmgui_draw_fill_rect(fb, scroll->bar_x, scroll->bar_y,
                   scroll->bar_w, scroll->bar_h, 25, 31, 40, 255);
    rmgui_draw_rect(fb, scroll->bar_x, scroll->bar_y,
              scroll->bar_w, scroll->bar_h, 76, 86, 105, 255);
    if (scroll->thumb_w > 4 && scroll->thumb_h > 2)
        rmgui_draw_fill_rect(fb, scroll->thumb_x + 2, scroll->thumb_y + 1,
                       scroll->thumb_w - 4, scroll->thumb_h - 2,
                       116, 132, 151, 255);
}
