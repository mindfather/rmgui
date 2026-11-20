/**
 * @file
 * @brief Value types shared by RMGui modules and passed by value.
 */

#ifndef RMGUI_GEOM_H
#define RMGUI_GEOM_H

#include <stdint.h>

/** @brief Half-open rectangle `[x, x + w)` by `[y, y + h)` in logical framebuffer pixels. */
typedef struct { int x, y, w, h; } rmgui_rect_t;

/** @brief Straight (non-premultiplied) RGBA8. Alpha is coverage; 255 is opaque. */
typedef struct {
    uint8_t r, g, b, a;
} rmgui_color_t;

/** @brief Width and height in logical framebuffer pixels. */
typedef struct { int w, h; } rmgui_size_t;

/**
 * @brief Intersection of two rectangles in logical framebuffer pixels.
 *
 * The origin is the larger input origin on each axis. An axis with no
 * overlap has extent zero. The result is exact for any `int` rectangle
 * coordinates and extents; far edges are computed in 64 bits.
 */
rmgui_rect_t rmgui_rect_intersect(rmgui_rect_t a, rmgui_rect_t b);

#endif /* RMGUI_GEOM_H */
