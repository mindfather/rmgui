#ifndef RMGUI_DRAW_INTERNAL_H
#define RMGUI_DRAW_INTERNAL_H

#include "draw.h"

/* Intersect requested half-open bounds, an explicit clip and framebuffer extent. */
static inline int rmgui__clip_span(int64_t start, int64_t end, int clip_start,
                                  int clip_len, int limit, int *lo, int *hi)
{
    int64_t clip_end = (int64_t)clip_start + clip_len;
    if (clip_len <= 0)
        return 0;
    if (start < clip_start)
        start = clip_start;
    if (end > clip_end)
        end = clip_end;
    if (start < 0)
        start = 0;
    if (end > limit)
        end = limit;
    if (start >= end)
        return 0;
    *lo = (int)start;
    *hi = (int)end;
    return 1;
}

/* Straight-over runs clipped without changing the requested geometry. */
void rmgui__draw_fill_clip(rmgui_fb_t *, rmgui_rect_t, int64_t, int64_t,
                            int64_t, int64_t, rmgui_color_t);
/* Legacy integer rounded fill, inclusive line and opaque gradient math,
 * restricted to clip without rebasing geometry, endpoints or stop rows. */
void rmgui__draw_rounded_clip(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, int,
                               rmgui_color_t);
void rmgui__draw_line_clip(rmgui_fb_t *, rmgui_rect_t, int, int, int, int,
                            rmgui_color_t);
void rmgui__draw_vgrad_clip(rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t,
                             const rmgui_draw_vgrad_stop_t *, int);

#endif
