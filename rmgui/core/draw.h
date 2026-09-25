/*
 * draw.h — software RGBA8 draw primitives for the mod surface (v0.1.1).
 *
 * Relocated beside the implementations under client/src/rmgui/ (issue #780).
 * This header stays the family's ONLY public surface; the implementations are
 * draw.c (blend entry points), draw_shapes.c (geometry and style fills),
 * draw_sprite.c (sprite and glyph blits) and the family-private draw_math.h
 * kernel. Every declaration below keeps its historical contract unchanged.
 *
 * These extend the 0a software-fill idiom (render.h) with the shapes a mod can
 * paint from on_frame: pixels, runs, rectangles, lines, and 8x8 bitmap text.
 * Every primitive shares three invariants:
 *
 *   - Integer-only. No float, no double enters the path; the same inputs yield
 *     the same bytes on any platform, preserving the pixel-hash gate.
 *   - Clipped, never asserted. Coordinates may be arbitrary (mod input is
 *     untrusted); anything outside fb is silently dropped, never a crash.
 *   - Straight-over alpha. Each touched channel becomes
 *     (a*src + (255-a)*dst)/255 — integer, non-premultiplied. a==255 writes
 *     src verbatim (identical to render.h's rmgui_fb_fill_rect for opaque colors);
 *     a==0 is a no-op.
 *   - Logical coordinates, supersampled raster (render.h RMGUI_FB_DEFAULT_SCALE,
 *     issue #47). Every primitive takes the historical 320x240-era LOGICAL
 *     units and paints RMGUI_FB_DEFAULT_SCALE x RMGUI_FB_DEFAULT_SCALE device pixels per
 *     logical pixel; sprite blits compose their `scale` with RMGUI_FB_DEFAULT_SCALE
 *     at raster time so small-scale sprites keep source detail the old
 *     logical-resolution raster destroyed. Each device pixel is blended
 *     exactly once per call, so alpha compositing reads identically.
 *
 * The solid-rectangle fill is named rmgui_draw_fill_rect (not rmgui_fb_fill_rect) so it does
 * NOT collide with render.h's opaque, non-blending rmgui_fb_fill_rect, which remains the
 * 0a/scene primitive. The Luau-visible name stays `ctx.draw.rmgui_fb_fill_rect`.
 */
#ifndef RMGUI_DRAW_H
#define RMGUI_DRAW_H

#include <stdint.h>

#include "fb.h"

/*
 * Blend one pixel at (x, y) over fb with straight-over alpha.
 * Out-of-bounds coordinates are silently dropped. a==0 paints nothing.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a horizontal run of `len` pixels starting at (x, y), extending right.
 * len <= 0 paints nothing; the run is clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a vertical run of `len` pixels starting at (x, y), extending down.
 * len <= 0 paints nothing; the run is clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the one-pixel outline of the rectangle (x, y, w, h).
 * Non-positive w or h paints nothing; edges are clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the solid interior of the rectangle (x, y, w, h).
 * Non-positive w or h paints nothing; the area is clipped to fb bounds. This
 * is the blending counterpart to render.h's verbatim rmgui_fb_fill_rect.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_fill_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a rounded solid rectangle using integer scanline chords. `rad` is
 * clamped to half the shorter dimension; a non-positive radius is the same
 * as rmgui_draw_fill_rect. Each logical chord is replicated to the device grid
 * under the same RMGUI_FB_DEFAULT_SCALE contract as rmgui_draw_fill_rect.
 */
void rmgui_draw_fill_rounded(rmgui_fb_t *fb, int x, int y, int w, int h, int rad,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend an integer Bresenham line from (x0, y0) to (x1, y1), endpoints
 * inclusive. Each plotted pixel is individually clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Row-anchored vertical-gradient stop for rmgui_draw_vgrad (issue #52). `row` is
 * the LOGICAL row offset measured from the TOP of the rmgui_draw_vgrad rect (row
 * 0 is the rect's own first row, independent of clipping); r, g, b is the
 * exact color painted at that row.
 */
typedef struct {
    int row;
    uint8_t r;
    uint8_t g;
    uint8_t b;
} rmgui_draw_vgrad_stop_t;

/* Stop-array cap: rmgui_draw_vgrad reads at most this many stops. Sized for the
 * taskbar's top highlight + three-segment ramp (5 stops) with headroom. */
#define RMGUI_DRAW_VGRAD_MAX_STOPS 8

/*
 * Fill the rect (x, y, w, h) with a vertical gradient: every LOGICAL row
 * is one flat opaque color derived from `stops` (n_stops entries, rows
 * strictly ascending). Between consecutive stops (r0,c0) -> (r1,c1) the
 * color at row is, per channel,
 *
 *     c0 + (c1 - c0) * (row - r0) / (r1 - r0)
 *
 * with C integer division (truncation toward zero) -- deterministic, so
 * stop rows anchor EXACT colors: color(r0) == c0 and color(r1) == c1.
 * Rows above the first stop clamp to its color; rows at or below the last
 * stop clamp to the last color. n_stops == 1 is a flat fill.
 *
 * The draw.h invariants hold: integer-only -- no float, no double enters
 * the path, the same inputs yield the same bytes on any platform; clipped,
 * never asserted -- the rect is clipped to fb bounds and clipping never
 * shifts the ramp (row stays anchored to the rect's own top); logical
 * coordinates, supersampled raster -- each logical row paints RMGUI_FB_DEFAULT_SCALE
 * device rows of the same color. Rows are written verbatim with a == 255
 * (the render.h rmgui_fb_fill_rect opaque-chrome idiom), NOT alpha-blended.
 *
 * Non-positive w, h, or n_stops, or NULL stops, paints nothing; n_stops
 * above RMGUI_DRAW_VGRAD_MAX_STOPS reads only the first RMGUI_DRAW_VGRAD_MAX_STOPS
 * stops. A non-ascending stop pair (r1 <= r0) paints c0 flat for its span
 * instead of dividing by zero. Precondition: fb != NULL, fb->pixels !=
 * NULL.
 */
void rmgui_draw_vgrad(rmgui_fb_t *fb, int x, int y, int w, int h,
                const rmgui_draw_vgrad_stop_t *stops, int n_stops);

/*
 * Classic 1px raised bevel around the rect (x, y, w, h): light_rgb on the
 * top and left edges, dark_rgb on the bottom and right edges (issue #52).
 * Composed from rmgui_draw_hline/rmgui_draw_vline at a == 255 (verbatim writes) with
 * rmgui_draw_rect's exact edge ownership: the top and bottom runs span the full
 * width and own their corners, the side runs span the h-2 interior rows,
 * so no pixel is painted twice and degenerate 1- and 2-pixel sizes
 * collapse the same way rmgui_draw_rect's edges do.
 *
 * The draw.h invariants hold: integer-only, clipped to fb bounds, never
 * asserted. light_rgb/dark_rgb are 3-byte R,G,B arrays; NULL paints
 * nothing, as do non-positive w or h. Precondition: fb != NULL,
 * fb->pixels != NULL.
 */
void rmgui_draw_bevel_raised(rmgui_fb_t *fb, int x, int y, int w, int h,
                       const uint8_t light_rgb[3],
                       const uint8_t dark_rgb[3]);

/*
 * Recessed twin of rmgui_draw_bevel_raised: the same geometry with the colors
 * swapped -- dark_rgb on top+left, light_rgb on bottom+right -- so a
 * sunken cell reads as lit from the same top-left light source. Same
 * contracts.
 */
void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, int x, int y, int w, int h,
                         const uint8_t light_rgb[3],
                         const uint8_t dark_rgb[3]);

#endif /* RMGUI_DRAW_H */
