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
 *     src verbatim (identical to render.h's fill_rect for opaque colors);
 *     a==0 is a no-op.
 *   - Logical coordinates, supersampled raster (render.h RENDER_SCALE,
 *     issue #47). Every primitive takes the historical 320x240-era LOGICAL
 *     units and paints RENDER_SCALE x RENDER_SCALE device pixels per
 *     logical pixel; sprite blits compose their `scale` with RENDER_SCALE
 *     at raster time so small-scale sprites keep source detail the old
 *     logical-resolution raster destroyed. Each device pixel is blended
 *     exactly once per call, so alpha compositing reads identically.
 *
 * The solid-rectangle fill is named draw_fill_rect (not fill_rect) so it does
 * NOT collide with render.h's opaque, non-blending fill_rect, which remains the
 * 0a/scene primitive. The Luau-visible name stays `ctx.draw.fill_rect`.
 */
#ifndef AUTOMUGEN_CLIENT_DRAW_H
#define AUTOMUGEN_CLIENT_DRAW_H

#include <stdint.h>

#include "render.h"

/*
 * Blend one pixel at (x, y) over fb with straight-over alpha.
 * Out-of-bounds coordinates are silently dropped. a==0 paints nothing.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_pixel(Framebuffer *fb, int x, int y,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a horizontal run of `len` pixels starting at (x, y), extending right.
 * len <= 0 paints nothing; the run is clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_hline(Framebuffer *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a vertical run of `len` pixels starting at (x, y), extending down.
 * len <= 0 paints nothing; the run is clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_vline(Framebuffer *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the one-pixel outline of the rectangle (x, y, w, h).
 * Non-positive w or h paints nothing; edges are clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_rect(Framebuffer *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend the solid interior of the rectangle (x, y, w, h).
 * Non-positive w or h paints nothing; the area is clipped to fb bounds. This
 * is the blending counterpart to render.h's verbatim fill_rect.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_fill_rect(Framebuffer *fb, int x, int y, int w, int h,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend a rounded solid rectangle using integer scanline chords. `rad` is
 * clamped to half the shorter dimension; a non-positive radius is the same
 * as draw_fill_rect. Each logical chord is replicated to the device grid
 * under the same RENDER_SCALE contract as draw_fill_rect.
 */
void draw_fill_rounded(Framebuffer *fb, int x, int y, int w, int h, int rad,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blend an integer Bresenham line from (x0, y0) to (x1, y1), endpoints
 * inclusive. Each plotted pixel is individually clipped to fb bounds.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_line(Framebuffer *fb, int x0, int y0, int x1, int y1,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Blit an indexed sprite (`sprite_w` x `sprite_h`, one palette-index byte per
 * pixel) into `fb` at (`dst_x`, `dst_y`), resolving each index through
 * `palette` (256 RGBA entries; index 0 is MUGEN's fixed transparent index,
 * never painted regardless of the palette's own alpha there). Straight
 * copy, not an alpha blend, so the sprite's own alpha byte is ignored and the
 * result stays the same bytes on any platform. `mirror != 0` flips the sprite
 * horizontally (source column sprite_w-1-x is read for destination column x,
 * BEFORE the `scale` sampling below).
 *
 * `scale` resamples the sprite to `sprite_w*scale` by `sprite_h*scale`
 * LOGICAL pixels, rasterized at scale*RENDER_SCALE device pixels
 * (render.h): device pixel (col, row) reads source pixel
 * (col/(scale*RENDER_SCALE), row/(scale*RENDER_SCALE)). `scale == 1.0` is
 * an exact RENDER_SCALE x RENDER_SCALE block replication of the historical
 * 1:1 blit (no resampling division ever changes a coordinate);
 * `scale == 1.0/RENDER_SCALE` is a true 1:1 device blit — the issue-#47
 * half-scale-sprite case keeps every source pixel. Used for `localscl`
 * (the Development-and-agent-runbook wiki page §12d): a character whose
 * `.def` declares a non-320 `localcoord` was authored at a different
 * native pixel scale than the shared 320-unit world; this parameter lets
 * the caller correct for it without a second sprite-blit code path.
 *
 * Integer-only and per-pixel clipped: any pixel outside fb is silently dropped,
 * never a crash, matching the untrusted-input contract of the other primitives.
 * The palette is passed as a bare (const uint8_t (*)[4]) so draw.c need not know
 * sff.h's sff_palette_entry_t — the layouts are byte-compatible by construction.
 *
 * Preconditions: fb != NULL, fb->pixels != NULL. `pixels == NULL`,
 * `palette == NULL`, a non-positive sprite dimension, or a non-positive
 * `scale` paints nothing.
 */
void draw_indexed_sprite(Framebuffer *fb,
                         const uint8_t *pixels, int sprite_w, int sprite_h,
                         const uint8_t (*palette)[4],
                         int dst_x, int dst_y, int mirror, double scale);

/*
 * Constant-alpha straight-over variant of draw_indexed_sprite. Palette index
 * zero remains transparent and palette-entry alpha is ignored; every other
 * entry's RGB is blended with `alpha`. Scaling and clipping are identical to
 * draw_indexed_sprite, with no mirroring.
 */
void draw_indexed_sprite_alpha(Framebuffer *fb,
                               const uint8_t *pixels, int sprite_w,
                               int sprite_h, const uint8_t (*palette)[4],
                               int dst_x, int dst_y, double scale,
                               uint8_t alpha);
/* Per-axis variant of draw_indexed_sprite (#53): `scale_x` and `scale_y`
 * are independent nearest-neighbor factors so a character's authored
 * [Size] xscale/yscale pair (not necessarily square -- sean is 0.835x1,
 * makoto 0.88x1.05) reaches the blit intact. Same palette, transparency,
 * mirror, and per-pixel clipping contracts; non-positive scales paint
 * nothing. */
void draw_indexed_sprite_scaled(Framebuffer *fb,
                                const uint8_t *pixels, int sprite_w,
                                int sprite_h, const uint8_t (*palette)[4],
                                int dst_x, int dst_y, int mirror,
                                double scale_x, double scale_y);
/* Device-anchored variant of draw_indexed_sprite_scaled (issue #93): the
 * destination anchor arrives in DEVICE pixels (logical * RENDER_SCALE)
 * instead of logical ones, so a caller that lays out copies on an integer
 * device-space stride -- the stage tiler -- keeps anchor and stride on one
 * grid and adjacent tile copies abut exactly. The per-axis scales stay
 * LOGICAL factors and compose with RENDER_SCALE exactly as in
 * draw_indexed_sprite_scaled; the raster is byte-identical for equal
 * effective anchors/strides. Same palette, transparency, mirror, and
 * per-pixel clipping contracts; non-positive scales paint nothing. */
void draw_indexed_sprite_scaled_dev(Framebuffer *fb,
                                    const uint8_t *pixels, int sprite_w,
                                    int sprite_h, const uint8_t (*palette)[4],
                                    int dst_x_dev, int dst_y_dev, int mirror,
                                    double scale_x, double scale_y);
/*
 * Explod-only indexed sprite variant. `scale_x` and `scale_y` are independent
 * nearest-neighbor factors. `blend_mode` is one of DRAW_BLEND_NONE, ADD,
 * ADDALPHA, or SUB; alpha values are the MUGEN 0..256 operands used by
 * ADDALPHA and SUB (F8 #43: SUB composes Ikemen render.go:735-61's two
 * passes -- destination scaled to alpha_dst/256, source scaled by
 * alpha_src/256 subtracted -- so a partial-alpha subtract dims instead of
 * fully carving; the operands stay this codebase's exact 0..256 /256
 * convention, whose 256 endpoint is the same 1.0 as Ikemen's clamped
 * 255/255). Palette index zero remains transparent for every mode.
 *
 * `invert_blend` is the owning PalFX's resolved eInvertblend
 * (render.go:700-05): >= 1 swaps the blend direction -- ADD/ADDALPHA's
 * source term becomes a reverse-subtract, SUB's subtract pass becomes an
 * add -- and 0 (or any value < 1, including a draw with no active PalFX)
 * keeps the plain equations. The paired add-colour negation/invertall
 * suppression halves of invertblend live in the palette transform
 * (replay/replay_render.c palfx_rgb), not here.
 */
enum draw_blend_mode {
    DRAW_BLEND_NONE = 0,
    DRAW_BLEND_ADD = 1,
    DRAW_BLEND_ADDALPHA = 2,
    DRAW_BLEND_SUB = 3
};

void draw_indexed_sprite_blended(
    Framebuffer *fb, const uint8_t *pixels, int sprite_w, int sprite_h,
    const uint8_t (*palette)[4], int dst_x, int dst_y, int mirror_x,
    int mirror_y, double scale_x, double scale_y, enum draw_blend_mode blend_mode,
    int alpha_src, int alpha_dst, int invert_blend);

/*
 * Device-anchored, clipped form of the shared sprite blend path. Exactly one
 * of `pixels` (indexed through `palette`) and `rgba` is required. Destination
 * and clip coordinates are DEVICE pixels; scale remains logical and composes
 * with RENDER_SCALE. This is the fight-HUD path: it preserves the motif's
 * authored clip window without duplicating #516's blend equations.
 */
void draw_sprite_blended_clipped_dev(
    Framebuffer *fb, const uint8_t *pixels, const uint8_t *rgba,
    int sprite_w, int sprite_h, const uint8_t (*palette)[4],
    int dst_x_dev, int dst_y_dev, int mirror_x, int mirror_y,
    double scale_x, double scale_y, int clip_x_dev, int clip_y_dev,
    int clip_width_dev, int clip_height_dev,
    enum draw_blend_mode blend_mode, int alpha_src, int alpha_dst,
    int invert_blend);

/*
 * Rotated variant of draw_indexed_sprite. `angle_degrees` is clockwise in
 * screen coordinates and the rotation pivot is supplied in unscaled source
 * pixels (usually the SFF axis offset), interpreted in UNMIRRORED source
 * coordinates: under either axis mirror the rotation still turns around the
 * sprite's own axis in the flipped image (#55, #70). A zero angle takes the historical
 * draw_indexed_sprite path exactly. The same palette, transparency, mirror,
 * nearest-neighbor scaling, and clipping contracts apply.
 */
void draw_indexed_sprite_rotated(Framebuffer *fb,
                                 const uint8_t *pixels, int sprite_w,
                                 int sprite_h, const uint8_t (*palette)[4],
                                 int dst_x, int dst_y, int mirror_x, int mirror_y,
                                 double scale_x, double scale_y,
                                 double angle_degrees, double pivot_x,
                                 double pivot_y);

/*
 * Blit NUL-terminated string `s` at (x, y) as 8x8 bitmap glyphs, advancing 8
 * LOGICAL pixels per character (each glyph pixel rasterizes as a crisp
 * RENDER_SCALE x RENDER_SCALE device block, so layout stays logical while
 * text stays sharp on the supersampled surface). Code points outside
 * 0x20..0x7E advance the cursor but paint no glyph. Per-pixel clipping means a string that runs off any edge
 * renders only the visible part. `s == NULL` paints nothing.
 * Precondition: fb != NULL, fb->pixels != NULL.
 */
void draw_text(Framebuffer *fb, int x, int y, const char *s,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* Paint the same 8x8 font at an integer logical-pixel scale. Each source
 * glyph pixel becomes a scale x scale logical block; scale <= 0 is a no-op. */
void draw_text_scaled(Framebuffer *fb, int x, int y, const char *s, int scale,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a);


/*
 * Row-anchored vertical-gradient stop for fill_vgrad (issue #52). `row` is
 * the LOGICAL row offset measured from the TOP of the fill_vgrad rect (row
 * 0 is the rect's own first row, independent of clipping); r, g, b is the
 * exact color painted at that row.
 */
typedef struct {
    int row;
    uint8_t r;
    uint8_t g;
    uint8_t b;
} draw_vgrad_stop_t;

/* Stop-array cap: fill_vgrad reads at most this many stops. Sized for the
 * taskbar's top highlight + three-segment ramp (5 stops) with headroom. */
#define DRAW_VGRAD_MAX_STOPS 8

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
 * coordinates, supersampled raster -- each logical row paints RENDER_SCALE
 * device rows of the same color. Rows are written verbatim with a == 255
 * (the render.h fill_rect opaque-chrome idiom), NOT alpha-blended.
 *
 * Non-positive w, h, or n_stops, or NULL stops, paints nothing; n_stops
 * above DRAW_VGRAD_MAX_STOPS reads only the first DRAW_VGRAD_MAX_STOPS
 * stops. A non-ascending stop pair (r1 <= r0) paints c0 flat for its span
 * instead of dividing by zero. Precondition: fb != NULL, fb->pixels !=
 * NULL.
 */
void fill_vgrad(Framebuffer *fb, int x, int y, int w, int h,
                const draw_vgrad_stop_t *stops, int n_stops);

/*
 * Classic 1px raised bevel around the rect (x, y, w, h): light_rgb on the
 * top and left edges, dark_rgb on the bottom and right edges (issue #52).
 * Composed from draw_hline/draw_vline at a == 255 (verbatim writes) with
 * draw_rect's exact edge ownership: the top and bottom runs span the full
 * width and own their corners, the side runs span the h-2 interior rows,
 * so no pixel is painted twice and degenerate 1- and 2-pixel sizes
 * collapse the same way draw_rect's edges do.
 *
 * The draw.h invariants hold: integer-only, clipped to fb bounds, never
 * asserted. light_rgb/dark_rgb are 3-byte R,G,B arrays; NULL paints
 * nothing, as do non-positive w or h. Precondition: fb != NULL,
 * fb->pixels != NULL.
 */
void draw_bevel_raised(Framebuffer *fb, int x, int y, int w, int h,
                       const uint8_t light_rgb[3],
                       const uint8_t dark_rgb[3]);

/*
 * Recessed twin of draw_bevel_raised: the same geometry with the colors
 * swapped -- dark_rgb on top+left, light_rgb on bottom+right -- so a
 * sunken cell reads as lit from the same top-left light source. Same
 * contracts.
 */
void draw_bevel_recessed(Framebuffer *fb, int x, int y, int w, int h,
                         const uint8_t light_rgb[3],
                         const uint8_t dark_rgb[3]);

#endif /* AUTOMUGEN_CLIENT_DRAW_H */
