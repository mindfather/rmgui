#ifndef RMGUI_TARGET_HSV_H
#define RMGUI_TARGET_HSV_H

#include "draw_target.h"

/* Private RMGUI_CMD_RECT variant: values[0] is hue in tenths of a degree.
 * rect is the uncut SV plane; clip never changes the sampling origin. */
enum { RMGUI__RECT_HSV = 1 };

static inline unsigned rmgui__hsv_rise(unsigned hue, unsigned sector)
{
    unsigned part=hue%600;
    return sector%2 ? 600-part : part;
}

static inline rmgui_color_t rmgui__hsv_color(unsigned sector, unsigned rise,
    unsigned saturation, unsigned value, uint8_t alpha)
{
    unsigned v=(value*255+500)/1000;
    unsigned chroma=(v*saturation+500)/1000;
    unsigned m=v-chroma, x=m+(chroma*rise+300)/600;
    switch (sector) {
    case 0: return (rmgui_color_t){v,x,m,alpha};
    case 1: return (rmgui_color_t){x,v,m,alpha};
    case 2: return (rmgui_color_t){m,v,x,alpha};
    case 3: return (rmgui_color_t){m,x,v,alpha};
    case 4: return (rmgui_color_t){x,m,v,alpha};
    default:return (rmgui_color_t){v,m,x,alpha};
    }
}

/* Draw the opaque SV plane for hue in [0, 3600). Rect is the original
 * square (side >= 2); clipping does not change its sampling coordinates. */
void rmgui__draw_hsv_plane_to(rmgui_target_t *, rmgui_rect_t rect,
    rmgui_rect_t clip, unsigned hue);

#endif
