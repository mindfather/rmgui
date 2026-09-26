/* geom.h — the value types every RMGui module shares: integer rectangles,
 * RGBA colours and sizes, all in logical framebuffer pixels, plus the rect
 * operations over them. Every module passes them by value. */
#ifndef RMGUI_GEOM_H
#define RMGUI_GEOM_H

#include <stdint.h>

/* The half-open pixel rect [x, x + w) x [y, y + h). */
typedef struct { int x, y, w, h; } rmgui_rect_t;

/* Straight (non-premultiplied) RGBA8; a is coverage, 255 opaque. */
typedef struct {
    uint8_t r, g, b, a;
} rmgui_color_t;

/* A width and height in logical pixels. */
typedef struct { int w, h; } rmgui_size_t;

/*
 * The overlap of `a` and `b`: its origin is the larger of the two origins
 * per axis, and an axis on which they do not overlap has extent 0. Exact
 * for any int rects (the far edges are computed in 64 bits).
 */
rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b);

#endif /* RMGUI_GEOM_H */
