/*
 * render.h — deterministic software framebuffer for the spectator client.
 *
 * The framebuffer is a flat array of bytes, 4 per pixel in R, G, B, A order
 * (component-indexed, NOT a packed uint32). Writing components as individual
 * bytes makes the buffer endian-independent by construction: the same source
 * produces the same bytes on any CPU. All fill math is integer-only — no
 * floating point enters the render path, so there is no platform-dependent
 * rounding. These two properties are the foundation of the pixel-hash gate.
 */
#ifndef RMGUI_FB_H
#define RMGUI_FB_H

#include <stddef.h>
#include <stdint.h>

/* Bytes per pixel: R, G, B, A. */
#define RMGUI_FB_BYTES_PER_PIXEL 4

/*
 * Per-surface raster scale (issues #47 and #247). Every draw primitive takes
 * logical coordinates; rmgui_fb_t.scale selects how many stored pixels each
 * logical pixel occupies. Surfaces default to 1x; a caller that wants a
 * supersampled surface picks its own scale when it allocates the surface
 * with rmgui_fb_alloc_scaled(), and compositors resample between scales.
 *
 * RMGUI_FB_DEFAULT_SCALE remains the default for source compatibility with callers
 * whose framebuffers are manually assembled. New code must use RMGUI_FB_SCALE(fb)
 * whenever the destination framebuffer is available.
 */
#define RMGUI_FB_DEFAULT_SCALE 1
#define RMGUI_FB_SCALE(fb) ((fb)->scale > 0 ? (fb)->scale : RMGUI_FB_DEFAULT_SCALE)

/* Logical dimensions of a framebuffer. */
#define RMGUI_FB_LOGICAL_W(fb) ((fb)->width / RMGUI_FB_SCALE(fb))
#define RMGUI_FB_LOGICAL_H(fb) ((fb)->height / RMGUI_FB_SCALE(fb))

/*
 * A software RGBA8 framebuffer.
 *
 * width, height: stored pixel dimensions, both strictly positive.
 * scale: stored pixels per logical pixel. Zero is accepted only for legacy
 * manually assembled framebuffers and is interpreted as RMGUI_FB_DEFAULT_SCALE.
 * pixels: width * height * RMGUI_FB_BYTES_PER_PIXEL bytes, owned by the struct.
 */
typedef struct {
    int width;
    int height;
    uint8_t *pixels;
    int scale;
} rmgui_fb_t;

/*
 * Allocate a transparent-black default 1x framebuffer for the given logical
 * dimensions. rmgui_fb_alloc_scaled selects an explicit per-surface raster scale.
 */
int rmgui_fb_alloc(rmgui_fb_t *out, int width, int height);
int rmgui_fb_alloc_scaled(rmgui_fb_t *out, int width, int height, int scale);

/*
 * Release the pixel buffer owned by fb and reset its fields to zero.
 * Safe to call on a zeroed/already-freed struct (idempotent).
 */
void rmgui_fb_free(rmgui_fb_t *fb);

/*
 * Fill every pixel of fb with the given color.
 *
 * Precondition: fb->pixels is non-NULL. Color components are written verbatim.
 */
void rmgui_fb_clear(rmgui_fb_t *fb, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/*
 * Paint an axis-aligned rectangle of solid color into fb.
 *
 * x, y: top-left corner in LOGICAL pixel coordinates (may be negative);
 * rasterized at RMGUI_FB_DEFAULT_SCALE per the render.h supersampling contract.
 * w, h: logical rectangle dimensions; non-positive sizes paint nothing.
 * The rectangle is clipped to the framebuffer bounds; out-of-range pixels are
 * silently dropped. Integer-only — no anti-aliasing, no partial coverage.
 * Precondition: fb->pixels is non-NULL.
 */
void rmgui_fb_fill_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a);


/*
 * Opaque clipped copy of the whole of `src` into `dst`, with src's top-left
 * corner at LOGICAL offset (x, y) (issue #52). Both surfaces are
 * RMGUI_FB_DEFAULT_SCALE-supersampled (rmgui_fb_alloc), so the logical offset maps to
 * device offset (x*RMGUI_FB_DEFAULT_SCALE, y*RMGUI_FB_DEFAULT_SCALE) and rows copy
 * device-to-device with zero resampling: a straight per-device-row memcpy
 * of all four channels. Alpha is copied verbatim -- this is an opaque
 * surface-composition copy (window content onto a canvas), NOT an alpha
 * blend; draw.c's blended primitives remain the compositing path.
 *
 * The draw.h invariants hold: integer-only -- no float, no double enters
 * the path, the same inputs yield the same bytes on any platform; clipped,
 * never asserted -- (x, y) may be arbitrary, the copy region is clipped to
 * dst's bounds and out-of-range rows/columns are silently dropped, never a
 * crash. Preconditions: dst and src are non-NULL with non-NULL pixels.
 */
void rmgui_fb_blit(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y);

/*
 * Integer-k nearest-replication blit of `src` into `dst` with src's
 * top-left at LOGICAL offset (x, y) (issue #52): each src DEVICE pixel
 * paints a k x k block of dst device pixels. Both surfaces share
 * RMGUI_FB_DEFAULT_SCALE, so logical k equals device k -- k == 1 is byte-identical
 * to rmgui_fb_blit. Direct generalization of replay/replay_render.c's
 * replay_blit_pane_scaled mechanism: dst device pixel (col, row) copies
 * src device pixel ((col - x*S)/k, (row - y*S)/k), all four channels
 * verbatim (opaque copy, no blending, no filtering).
 *
 * The draw.h invariants hold: integer-only, clipped to dst's bounds, never
 * asserted; a partially visible blit replicates exactly the pixels a fully
 * visible one would (the division recovers the source pixel from absolute
 * device coordinates, so clipping never shifts sampling). k <= 0 paints
 * nothing. Preconditions: dst and src are non-NULL with non-NULL pixels.
 */
void rmgui_fb_blit_scaled(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                    int k);

/*
 * Continuous-fill resample of the whole of `src` into the LOGICAL rect
 * (x, y, w, h) of `dst` (issue #76): the destination rect is exactly
 * covered, at any scale factor -- integer or not, up or down -- with no
 * offset and no letterbox. Both surfaces are RMGUI_FB_DEFAULT_SCALE-supersampled;
 * the mapping works in DEVICE space (logical rect scaled by S) and each
 * destination device pixel copies the single nearest source DEVICE
 * pixel -- point sampling over the supersampled surface, so the
 * effective input resolution is 2x the logical scene size.
 *
 * Sampling map: destination device column `col` (relative to the rect)
 * samples source coordinate col * src_dim_device / dst_dim_device --
 * plain edge-anchored scaling; coordinates are non-negative and stay
 * inside the source by construction (the truncated step can only
 * undershoot), so destination corners reproduce the source corners
 * exactly. Coordinates accumulate in Q16 fixed point by addition:
 * INTEGER-ONLY math, no float and no double anywhere, so the same
 * inputs yield the same bytes on any platform (the render.h
 * determinism contract). All four channels copy verbatim -- an opaque
 * surface-composition resample, NOT an alpha blend.
 *
 * Filter CHOICE (#76, measured): fixed-point bilinear was implemented
 * and benchmarked at 18.4 ms/frame for the worst-case compose (640x480
 * device scene -> logical 1280x800 rect on the round-11 build host,
 * cc -O2), which alone exceeds a 16.7 ms 60 fps present budget;
 * point sampling measures 2.4 ms/frame for the same blit. The
 * continuous-fill requirement rules out the integer-k path regardless
 * of filter, so rmgui_fb_blit_stretch ships point-sampled.
 *
 * Clipped, never asserted: the rect may be arbitrary, out-of-canvas
 * parts are silently dropped. Preconditions: dst/src non-NULL with
 * non-NULL pixels; w/h > 0 (else a no-op).
 */
void rmgui_fb_blit_stretch(rmgui_fb_t *dst, const rmgui_fb_t *src, int x, int y,
                     int w, int h);

#endif /* RMGUI_FB_H */
