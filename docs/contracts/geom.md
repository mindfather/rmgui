# geom.h contracts

geom.h — the value types every RMGui module shares: integer rectangles,
RGBA colours and sizes, all in logical framebuffer pixels, plus the rect
operations over them. Every module passes them by value.

## `rmgui_rect_t`

The half-open pixel rect [x, x + w) x [y, y + h).

## `rmgui_color_t`

Straight (non-premultiplied) RGBA8; a is coverage, 255 opaque.

## `rmgui_size_t`

A width and height in logical pixels.

## `rmgui_rect_intersect`

The overlap of `a` and `b`: its origin is the larger of the two origins
per axis, and an axis on which they do not overlap has extent 0. Exact
for any int rects (the far edges are computed in 64 bits).
