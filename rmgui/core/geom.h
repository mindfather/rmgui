#ifndef RMGUI_GEOM_H
#define RMGUI_GEOM_H

#include <stdint.h>

typedef struct { int x, y, w, h; } rmgui_rect_t;

typedef struct {
    uint8_t r, g, b, a;
} rmgui_color_t;

typedef struct { int w, h; } rmgui_size_t;

rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b);

#endif /* RMGUI_GEOM_H */
