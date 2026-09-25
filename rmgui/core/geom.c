/* geom.c — rect intersection and rounded-rect containment (geom.h). */
#include "geom.h"

/* Largest corner radius rmgui_rect_contains_rounded honours. */
#define ROUNDED_RADIUS_MAX 64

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

int rmgui_rect_contains_rounded(rmgui_rect_t box, int radius, int x, int y)
{
    if (x < box.x || y < box.y || x >= (int64_t)box.x + box.w ||
        y >= (int64_t)box.y + box.h)
        return 0;
    if (radius < 0)
        radius = 0;
    if (radius > ROUNDED_RADIUS_MAX)
        radius = ROUNDED_RADIUS_MAX;
    if (radius > box.w / 2)
        radius = box.w / 2;
    if (radius > box.h / 2)
        radius = box.h / 2;
    int64_t dx = (int64_t)x - box.x;
    int64_t dy = (int64_t)y - box.y;
    if (dx >= box.w / 2)
        dx = box.w - 1 - dx;
    if (dy >= box.h / 2)
        dy = box.h - 1 - dy;
    if (dx >= radius || dy >= radius)
        return 1;
    dx = 2 * (radius - dx) - 1;
    dy = 2 * (radius - dy) - 1;
    return dx * dx + dy * dy <= 4 * radius * radius;
}
