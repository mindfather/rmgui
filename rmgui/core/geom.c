/* geom.c — rect intersection (geom.h). */
#include "geom.h"

rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b)
{
    int x = a.x > b.x ? a.x : b.x;
    int y = a.y > b.y ? a.y : b.y;
    int64_t a_right = (int64_t)a.x + a.w, b_right = (int64_t)b.x + b.w;
    int64_t a_bottom = (int64_t)a.y + a.h, b_bottom = (int64_t)b.y + b.h;
    int64_t right = a_right < b_right ? a_right : b_right;
    int64_t bottom = a_bottom < b_bottom ? a_bottom : b_bottom;
    return (rmgui_rect_t){x, y, right > x ? (int)(right - x) : 0,
                          bottom > y ? (int)(bottom - y) : 0};
}
