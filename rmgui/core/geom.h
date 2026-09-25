/* geom.h — the value types every RMGui module shares: integer rectangles,
 * RGBA colours and sizes, all in logical framebuffer pixels, plus the rect
 * operations over them. */
#ifndef RMGUI_GEOM_H
#define RMGUI_GEOM_H

#include <stdint.h>

typedef struct { int x, y, w, h; } rmgui_rect_t;

typedef struct {
    uint8_t r, g, b, a;
} rmgui_color_t;

/* A width and height in logical pixels. */
typedef struct { int w, h; } rmgui_size_t;

/*
 * Family-private geometry seam used by both C units. Coordinates and extents
 * are framebuffer pixels; non-positive overlap returns a zero extent. The
 * function borrows both value rects, cannot fail, and allocates nothing.
 */
rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b);
/* Pixel-center rounded contour shared by paint and semantic hit testing. */
int rmgui_rect_contains_rounded(rmgui_rect_t rect, int radius, int x, int y);

#endif /* RMGUI_GEOM_H */
