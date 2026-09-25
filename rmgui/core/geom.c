/* geom.c — rect intersection and rounded-rect containment. */
#include "geom.h"

#include "layout_internal.h"

rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b)
{
    int x = a.x > b.x ? a.x : b.x;
    int y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    return (rmgui_rect_t){x, y, right > x ? right - x : 0,
                       bottom > y ? bottom - y : 0};
}

int rmgui_rect_contains_rounded(rmgui_rect_t box, int radius, int x, int y) {
    if (x < box.x || y < box.y || x >= box.x + box.w || y >= box.y + box.h) return 0;
    radius = rmgui__layout_clamp(radius, 0, 64);
    if (radius > box.w / 2) radius = box.w / 2;
    if (radius > box.h / 2) radius = box.h / 2;
    int dx = x - box.x, dy = y - box.y;
    if (dx >= box.w / 2) dx = box.w - 1 - dx;
    if (dy >= box.h / 2) dy = box.h - 1 - dy;
    if (dx >= radius || dy >= radius) return 1;
    dx = 2 * (radius - dx) - 1; dy = 2 * (radius - dy) - 1;
    return dx * dx + dy * dy <= 4 * radius * radius;
}
