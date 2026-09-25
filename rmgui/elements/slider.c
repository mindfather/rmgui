/* slider.c — the slider painters. */
#include "slider.h"

#include <math.h>

#include "draw.h"

void rmgui_slider_paint_int(rmgui_fb_t *fb, rmgui_rect_t r,
                      const rmgui_style_resolved_t *style, int value,
                      int maximum)
{
    if (fb == NULL || style == NULL)
        return;
    int track_x=r.x+style->thumb_w/2;
    int track_w=r.w-style->thumb_w;
    int thumb_x=track_x+(maximum ? track_w*value/maximum : 0);
    int track_y=r.y+(r.h-style->track_h)/2;
    rmgui_draw_fill_rect(fb,track_x,track_y,track_w,style->track_h,
        style->face.r,style->face.g,style->face.b,style->face.a);
    rmgui_draw_fill_rect(fb,track_x,track_y,thumb_x-track_x,style->track_h,
        style->fill.r,style->fill.g,style->fill.b,style->fill.a);
    rmgui_draw_fill_rect(fb,thumb_x-style->thumb_w/2,r.y+2,style->thumb_w,
        r.h-4,style->thumb.r,style->thumb.g,style->thumb.b,style->thumb.a);
    rmgui_draw_rect(fb,thumb_x-style->thumb_w/2,r.y+2,style->thumb_w,
        r.h-4,style->border.r,style->border.g,style->border.b,
        style->border.a);
}

void rmgui_slider_paint(rmgui_fb_t *fb, rmgui_rect_t r,
                            const rmgui_style_resolved_t *style, double value,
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
    rmgui_draw_fill_rect(fb, track_x, track_y, track_w + 1, style->track_h,
                   style->face.r, style->face.g, style->face.b,
                   style->face.a);
    rmgui_draw_fill_rect(fb, track_x, track_y, thumb_x - track_x + 1,
                   style->track_h, style->fill.r, style->fill.g,
                   style->fill.b, style->fill.a);
    rmgui_draw_rect(fb, track_x, track_y, track_w + 1, style->track_h,
              style->border.r, style->border.g, style->border.b,
              style->border.a);
    for (i = 0; i < detent_count; ++i) {
        double notch_fraction = (detents[i] - minimum) / (maximum - minimum);
        int notch_x =
            track_x + (int)floor(notch_fraction * track_w + 0.5);
        rmgui_draw_fill_rect(fb, notch_x, track_y - 2, 1, style->track_h + 4,
                       style->notch.r, style->notch.g, style->notch.b,
                       style->notch.a);
    }
    rmgui_draw_fill_rect(fb, thumb_x - style->thumb_w / 2, r.y + 2,
                   style->thumb_w, r.h - 4, style->thumb.r, style->thumb.g,
                   style->thumb.b, style->thumb.a);
    rmgui_draw_rect(fb, thumb_x - style->thumb_w / 2, r.y + 2,
              style->thumb_w, r.h - 4, style->focus.r, style->focus.g,
              style->focus.b, style->focus.a);
}
