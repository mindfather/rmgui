/*
 * draw_sprite.c — the indexed-sprite blits and 8x8 glyph blits of the
 * software RGBA8 draw family: nearest-neighbor scaled, mirrored, constant-
 * alpha, Explod-blended and rotated sprite paths, plus draw_text.
 * Responsibility: the per-pixel straight-over blend idiom (blend_channel,
 * blend_at), the device-grid blit kernels (blit_indexed_sprite_dev,
 * blit_sprite_blended_dev), Ikemen's Explod blend equations (the ADD /
 * ADDALPHA / SUB composition and invertblend flip), the rotation kernel, and
 * the font8x8 text painter.
 * State/authority owner: none — stateless. Palette index 0 stays MUGEN
 * transparency; the opaque blit keeps its verbatim fast path; the alpha
 * channel's over-operator compositing lives only in blend_at so the buffer
 * stays a valid RGBA surface.
 * Dependencies: draw.h (the Framebuffer contract), font8x8.h (glyph table),
 * <limits.h> and <math.h> for the device-anchor bounds and rotation math.
 * Boundary: paints only through fb->pixels and blend_at; no style, layout or
 * scene policy; product callers reach this unit only through draw.h.
 * Provenance: the sprite, blend-equation, rotation and text units of the
 * former client/src/draw.c, relocated verbatim under client/src/rmgui/
 * (issue #780).
 */
#include "draw.h"

#include "font8x8.h"
#include <limits.h>
#include <math.h>

/*
 * Blend a single source channel over a destination channel with straight-over
 * alpha: (a*src + (255-a)*dst)/255, integer-only. The +127 bias rounds to
 * nearest rather than truncating, keeping a fully-opaque source exact
 * (a==255 -> src) and a fully-transparent source a no-op (a==0 -> dst).
 */
static uint8_t blend_channel(uint8_t src, uint8_t dst, uint8_t a)
{
    int numerator = (int)a * (int)src + (255 - (int)a) * (int)dst + 127;
    return (uint8_t)(numerator / 255);
}

/*
 * Blend (r,g,b,a) into the pixel at byte offset `base` of fb. The destination
 * alpha is composited the same straight-over way so the buffer stays a valid
 * RGBA surface; PPM serialization drops it, so it never affects the hash.
 */
static void blend_at(Framebuffer *fb, size_t base,
                     uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    fb->pixels[base + 0] = blend_channel(r, fb->pixels[base + 0], a);
    fb->pixels[base + 1] = blend_channel(g, fb->pixels[base + 1], a);
    fb->pixels[base + 2] = blend_channel(b, fb->pixels[base + 2], a);
    uint8_t dst_a = fb->pixels[base + 3];
    /* out_a = a + dst_a*(255-a)/255, the over operator on the alpha channel. */
    int out_a = (int)a + ((int)dst_a * (255 - (int)a) + 127) / 255;
    fb->pixels[base + 3] = (uint8_t)(out_a > 255 ? 255 : out_a);
}

void draw_indexed_sprite(Framebuffer *fb,
                         const uint8_t *pixels, int sprite_w, int sprite_h,
                         const uint8_t (*palette)[4],
                         int dst_x, int dst_y, int mirror, double scale)
{
    draw_indexed_sprite_scaled(fb, pixels, sprite_w, sprite_h, palette,
                               dst_x, dst_y, mirror, scale, scale);
}

static void blit_indexed_sprite_dev(Framebuffer *fb,
                                    const uint8_t *pixels, int sprite_w,
                                    int sprite_h, const uint8_t (*palette)[4],
                                    int dst_x, int dst_y, int mirror,
                                    double dev_scale_x, double dev_scale_y,
                                    uint8_t alpha)
{
    int raster_scale = FB_SCALE(fb);
    if (pixels == NULL || palette == NULL || sprite_w <= 0 || sprite_h <= 0 ||
        !(dev_scale_x > 0.0) || !(dev_scale_y > 0.0) || alpha == 0)
        return; /* nothing to blit: treated as a no-op, never a fault */
    if (dst_x < INT_MIN / raster_scale || dst_x > INT_MAX / raster_scale ||
        dst_y < INT_MIN / raster_scale || dst_y > INT_MAX / raster_scale)
        return; /* device anchor unrepresentable: certainly off-canvas */
    int dst_w = (int)(sprite_w * dev_scale_x + 0.5);
    int dst_h = (int)(sprite_h * dev_scale_y + 0.5);
    if (dst_w <= 0 || dst_h <= 0)
        return;
    /* Nearest-neighbor sampling on the device grid: device pixel (col, row)
     * reads source pixel (col/dev_scale_x, row/dev_scale_y). Kept in exactly
     * one place so every public entry point rasters byte-identically. */
    for (int row = 0; row < dst_h; ++row) {
        int y = dst_y + row;
        if (y < 0 || y >= fb->height)
            continue; /* whole scanline off-canvas: skip it */
        int src_row = (int)(row / dev_scale_y);
        if (src_row >= sprite_h)
            src_row = sprite_h - 1;
        for (int col = 0; col < dst_w; ++col) {
            int x = dst_x + col;
            if (x < 0 || x >= fb->width)
                continue; /* per-pixel clip, mirrored or not */
            int src_col = (int)(col / dev_scale_x);
            if (src_col >= sprite_w)
                src_col = sprite_w - 1;
            if (mirror)
                src_col = sprite_w - 1 - src_col;
            uint8_t idx = pixels[(size_t)src_row * (size_t)sprite_w
                                 + (size_t)src_col];
            if (idx == 0)
                continue; /* palette index 0 is MUGEN transparency */
            const uint8_t *entry = palette[idx];
            size_t base = ((size_t)y * (size_t)fb->width + (size_t)x)
                          * (size_t)FB_BYTES_PER_PIXEL;
            if (alpha == 255) {
                /* Preserve the opaque blit's verbatim fast path. */
                fb->pixels[base + 0] = entry[0];
                fb->pixels[base + 1] = entry[1];
                fb->pixels[base + 2] = entry[2];
                fb->pixels[base + 3] = 255;
            } else {
                blend_at(fb, base, entry[0], entry[1], entry[2], alpha);
            }
        }
    }
}

void draw_indexed_sprite_alpha(Framebuffer *fb,
                               const uint8_t *pixels, int sprite_w,
                               int sprite_h, const uint8_t (*palette)[4],
                               int dst_x, int dst_y, double scale,
                               uint8_t alpha)
{
    int raster_scale = FB_SCALE(fb);
    if (pixels == NULL || palette == NULL || sprite_w <= 0 || sprite_h <= 0 ||
        !(scale > 0.0) || alpha == 0)
        return;
    if (dst_x < INT_MIN / raster_scale || dst_x > INT_MAX / raster_scale ||
        dst_y < INT_MIN / raster_scale || dst_y > INT_MAX / raster_scale)
        return;
    blit_indexed_sprite_dev(fb, pixels, sprite_w, sprite_h, palette,
                            dst_x * raster_scale, dst_y * raster_scale, 0,
                            scale * raster_scale, scale * raster_scale, alpha);
}

void draw_indexed_sprite_scaled(Framebuffer *fb,
                                const uint8_t *pixels, int sprite_w,
                                int sprite_h, const uint8_t (*palette)[4],
                                int dst_x, int dst_y, int mirror,
                                double scale_x, double scale_y)
{
    int raster_scale = FB_SCALE(fb);
    if (pixels == NULL || palette == NULL || sprite_w <= 0 || sprite_h <= 0 ||
        !(scale_x > 0.0) || !(scale_y > 0.0))
        return; /* nothing to blit: treated as a no-op, never a fault */
    if (dst_x < INT_MIN / raster_scale || dst_x > INT_MAX / raster_scale ||
        dst_y < INT_MIN / raster_scale || dst_y > INT_MAX / raster_scale)
        return;
    blit_indexed_sprite_dev(fb, pixels, sprite_w, sprite_h, palette,
                            dst_x * raster_scale, dst_y * raster_scale,
                            mirror, scale_x * raster_scale,
                            scale_y * raster_scale, 255);
}

void draw_indexed_sprite_scaled_dev(Framebuffer *fb,
                                    const uint8_t *pixels, int sprite_w,
                                    int sprite_h, const uint8_t (*palette)[4],
                                    int dst_x_dev, int dst_y_dev, int mirror,
                                    double scale_x, double scale_y)
{
    int raster_scale = FB_SCALE(fb);
    if (pixels == NULL || palette == NULL || sprite_w <= 0 || sprite_h <= 0 ||
        !(scale_x > 0.0) || !(scale_y > 0.0))
        return; /* nothing to blit: treated as a no-op, never a fault */
    if (dst_x_dev < INT_MIN / raster_scale ||
        dst_x_dev > INT_MAX / raster_scale ||
        dst_y_dev < INT_MIN / raster_scale ||
        dst_y_dev > INT_MAX / raster_scale)
        return;
    blit_indexed_sprite_dev(fb, pixels, sprite_w, sprite_h, palette,
                            dst_x_dev, dst_y_dev, mirror,
                            scale_x * raster_scale, scale_y * raster_scale,
                            255);
}

static int clamp_explod_alpha(int value)
{
    if (value < 0)
        return 0;
    if (value > 256)
        return 256;
    return value;
}

/*
 * One blended channel. `invert` is `invert_blend >= 1` (render.go:700-05):
 * the add-family source term flips to reverse-subtract and SUB's subtract
 * pass flips back to an add. ADD stays the full src+dst fast path
 * (render.go:775-79: a plain Add explod is the src==dst==255 case; the
 * producer's untouched as/ad defaults are NOT Add operands). ADDALPHA and
 * SUB compose Ikemen's two passes in one expression (render.go:735-61,
 * 781-807): the first pass scales the destination to alpha_dst/256, the
 * second adds/subtracts the source scaled by alpha_src/256.
 */
static uint8_t blend_explod_channel(uint8_t src, uint8_t dst,
                                    enum draw_blend_mode mode,
                                    int alpha_src, int alpha_dst,
                                    int invert)
{
    int value;
    switch (mode) {
    case DRAW_BLEND_ADD:
        value = invert ? (int)dst - (int)src : (int)src + (int)dst;
        break;
    case DRAW_BLEND_ADDALPHA:
        value = ((int)dst * alpha_dst +
                 (invert ? -1 : 1) * (int)src * alpha_src) / 256;
        break;
    case DRAW_BLEND_SUB:
        /* F8 (#43): partial-alpha subtract, render.go:735-61. */
        value = ((int)dst * alpha_dst +
                 (invert ? 1 : -1) * (int)src * alpha_src) / 256;
        break;
    case DRAW_BLEND_NONE:
    default:
        value = (int)src;
        break;
    }
    if (value < 0)
        value = 0;
    if (value > 255)
        value = 255;
    return (uint8_t)value;
}

static void blit_sprite_blended_dev(
    Framebuffer *fb, const uint8_t *pixels, const uint8_t *rgba,
    int sprite_w, int sprite_h, const uint8_t (*palette)[4],
    int dst_x_dev, int dst_y_dev, int mirror_x, int mirror_y,
    double scale_x, double scale_y, int clip_x_dev, int clip_y_dev,
    int clip_width_dev, int clip_height_dev,
    enum draw_blend_mode blend_mode, int alpha_src, int alpha_dst,
    int invert_blend, int honor_source_alpha)
{
    int raster_scale = FB_SCALE(fb);
    int invert = invert_blend >= 1;
    if ((pixels == NULL && rgba == NULL) ||
        (pixels != NULL && palette == NULL) ||
        sprite_w <= 0 || sprite_h <= 0 ||
        !(scale_x > 0.0) || !(scale_y > 0.0) ||
        !isfinite(scale_x) || !isfinite(scale_y) ||
        clip_width_dev <= 0 || clip_height_dev <= 0)
        return;
    scale_x *= raster_scale;
    scale_y *= raster_scale;
    int dst_w = (int)((double)sprite_w * scale_x + 0.5);
    int dst_h = (int)((double)sprite_h * scale_y + 0.5);
    if (dst_w <= 0 || dst_h <= 0)
        return;
    alpha_src = clamp_explod_alpha(alpha_src);
    alpha_dst = clamp_explod_alpha(alpha_dst);
    long long clip_right = (long long)clip_x_dev + clip_width_dev;
    long long clip_bottom = (long long)clip_y_dev + clip_height_dev;
    for (int row = 0; row < dst_h; ++row) {
        int y = dst_y_dev + row;
        if (y < 0 || y >= fb->height || y < clip_y_dev ||
            (long long)y >= clip_bottom)
            continue;
        int src_row = (int)((double)row / scale_y);
        if (src_row >= sprite_h)
            src_row = sprite_h - 1;
        if (mirror_y)
            src_row = sprite_h - 1 - src_row;
        for (int col = 0; col < dst_w; ++col) {
            int x = dst_x_dev + col;
            if (x < 0 || x >= fb->width || x < clip_x_dev ||
                (long long)x >= clip_right)
                continue;
            int src_col = (int)((double)col / scale_x);
            if (src_col >= sprite_w)
                src_col = sprite_w - 1;
            if (mirror_x)
                src_col = sprite_w - 1 - src_col;
            size_t source_pixel =
                (size_t)src_row * (size_t)sprite_w + (size_t)src_col;
            const uint8_t *entry;
            if (rgba != NULL) {
                entry = rgba + source_pixel * 4U;
            } else {
                uint8_t idx = pixels[source_pixel];
                if (idx == 0)
                    continue;
                entry = palette[idx];
            }
            int source_alpha = honor_source_alpha ? entry[3] : 255;
            if (source_alpha <= 0)
                continue;
            size_t base = ((size_t)y * (size_t)fb->width + (size_t)x) *
                          (size_t)FB_BYTES_PER_PIXEL;
            if (blend_mode == DRAW_BLEND_NONE) {
                if (source_alpha >= 255) {
                    fb->pixels[base + 0] = entry[0];
                    fb->pixels[base + 1] = entry[1];
                    fb->pixels[base + 2] = entry[2];
                    fb->pixels[base + 3] = 255;
                } else {
                    blend_at(fb, base, entry[0], entry[1], entry[2],
                             (uint8_t)source_alpha);
                }
                continue;
            }
            int effective_src = alpha_src;
            enum draw_blend_mode effective_mode = blend_mode;
            int effective_dst = alpha_dst;
            if (source_alpha < 255) {
                effective_src =
                    (effective_src * source_alpha + 127) / 255;
                if (effective_mode == DRAW_BLEND_ADD) {
                    effective_mode = DRAW_BLEND_ADDALPHA;
                    effective_dst = 256;
                }
            }
            fb->pixels[base + 0] = blend_explod_channel(
                entry[0], fb->pixels[base + 0], effective_mode,
                effective_src, effective_dst, invert);
            fb->pixels[base + 1] = blend_explod_channel(
                entry[1], fb->pixels[base + 1], effective_mode,
                effective_src, effective_dst, invert);
            fb->pixels[base + 2] = blend_explod_channel(
                entry[2], fb->pixels[base + 2], effective_mode,
                effective_src, effective_dst, invert);
            fb->pixels[base + 3] = 255;
        }
    }
}

void draw_indexed_sprite_blended(
    Framebuffer *fb, const uint8_t *pixels, int sprite_w, int sprite_h,
    const uint8_t (*palette)[4], int dst_x, int dst_y, int mirror_x,
    int mirror_y, double scale_x, double scale_y,
    enum draw_blend_mode blend_mode, int alpha_src, int alpha_dst,
    int invert_blend)
{
    int raster_scale = FB_SCALE(fb);
    if (blend_mode == DRAW_BLEND_NONE && scale_x == scale_y && !mirror_y) {
        draw_indexed_sprite(fb, pixels, sprite_w, sprite_h, palette,
                            dst_x, dst_y, mirror_x, scale_x);
        return;
    }
    if (dst_x < INT_MIN / raster_scale || dst_x > INT_MAX / raster_scale ||
        dst_y < INT_MIN / raster_scale || dst_y > INT_MAX / raster_scale)
        return;
    blit_sprite_blended_dev(
        fb, pixels, NULL, sprite_w, sprite_h, palette,
        dst_x * raster_scale, dst_y * raster_scale, mirror_x, mirror_y,
        scale_x, scale_y, 0, 0, fb->width, fb->height, blend_mode,
        alpha_src, alpha_dst, invert_blend, 0);
}

void draw_sprite_blended_clipped_dev(
    Framebuffer *fb, const uint8_t *pixels, const uint8_t *rgba,
    int sprite_w, int sprite_h, const uint8_t (*palette)[4],
    int dst_x_dev, int dst_y_dev, int mirror_x, int mirror_y,
    double scale_x, double scale_y, int clip_x_dev, int clip_y_dev,
    int clip_width_dev, int clip_height_dev,
    enum draw_blend_mode blend_mode, int alpha_src, int alpha_dst,
    int invert_blend)
{
    blit_sprite_blended_dev(
        fb, pixels, rgba, sprite_w, sprite_h, palette,
        dst_x_dev, dst_y_dev, mirror_x, mirror_y, scale_x, scale_y,
        clip_x_dev, clip_y_dev, clip_width_dev, clip_height_dev,
        blend_mode, alpha_src, alpha_dst, invert_blend, 1);
}

void draw_indexed_sprite_rotated(Framebuffer *fb,
                                 const uint8_t *pixels, int sprite_w,
                                 int sprite_h, const uint8_t (*palette)[4],
                                 int dst_x, int dst_y, int mirror_x, int mirror_y,
                                 double scale_x, double scale_y,
                                 double angle_degrees, double pivot_x,
                                 double pivot_y)
{
    int raster_scale = FB_SCALE(fb);
    if (!(angle_degrees != 0.0)) {
        draw_indexed_sprite_blended(
            fb, pixels, sprite_w, sprite_h, palette, dst_x, dst_y,
            mirror_x, mirror_y, scale_x, scale_y, DRAW_BLEND_NONE, 256, 0, 0);
        return;
    }
    if (pixels == NULL || palette == NULL || sprite_w <= 0 || sprite_h <= 0 ||
        !(scale_x > 0.0) || !(scale_y > 0.0) || !isfinite(angle_degrees) ||
        !isfinite(pivot_x) || !isfinite(pivot_y))
        return;
    if (dst_x < INT_MIN / raster_scale || dst_x > INT_MAX / raster_scale ||
        dst_y < INT_MIN / raster_scale || dst_y > INT_MAX / raster_scale)
        return;
    scale_x *= raster_scale;
    scale_y *= raster_scale;
    dst_x *= raster_scale;
    dst_y *= raster_scale;
    int dst_w = (int)((double)sprite_w * scale_x + 0.5);
    int dst_h = (int)((double)sprite_h * scale_y + 0.5);
    if (dst_w <= 0 || dst_h <= 0)
        return;

    /* #55: the pivot is the sprite's UNMIRRORED axis. Under mirror the
     * image flips inside the dest rect, so that axis sits at
     * (sprite_w - pivot_x) from the rect's left edge -- rotate around
     * THAT, matching the axis-anchored dest rects of the callers
     * (Ikemen rotates the signed-scale quad around its axis,
     * anim.go:846-930). */
    double px = (mirror_x ? (double)sprite_w - pivot_x : pivot_x) * scale_x;
    double py = (mirror_y ? (double)sprite_h - pivot_y : pivot_y) * scale_y;
    double radians = angle_degrees * (acos(-1.0) / 180.0);
    double cs = cos(radians);
    double sn = sin(radians);
    double min_x = 0.0;
    double max_x = 0.0;
    double min_y = 0.0;
    double max_y = 0.0;
    const double corners[4][2] = {
        {0.0, 0.0},
        {(double)dst_w, 0.0},
        {0.0, (double)dst_h},
        {(double)dst_w, (double)dst_h},
    };
    for (int i = 0; i < 4; ++i) {
        double dx = corners[i][0] - px;
        double dy = corners[i][1] - py;
        double rx = cs * dx - sn * dy + px;
        double ry = sn * dx + cs * dy + py;
        if (i == 0) {
            min_x = max_x = rx;
            min_y = max_y = ry;
        } else {
            if (rx < min_x) min_x = rx;
            if (rx > max_x) max_x = rx;
            if (ry < min_y) min_y = ry;
            if (ry > max_y) max_y = ry;
        }
    }
    int x0 = dst_x + (int)floor(min_x);
    int x1 = dst_x + (int)ceil(max_x);
    int y0 = dst_y + (int)floor(min_y);
    int y1 = dst_y + (int)ceil(max_y);
    for (int y = y0; y < y1; ++y) {
        if (y < 0 || y >= fb->height)
            continue;
        for (int x = x0; x < x1; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            double dx = (double)(x - dst_x) + 0.5 - px;
            double dy = (double)(y - dst_y) + 0.5 - py;
            /* Inverse of clockwise screen-space rotation. */
            double sx = cs * dx + sn * dy + px;
            double sy = -sn * dx + cs * dy + py;
            int src_col = (int)floor(sx / scale_x);
            int src_row = (int)floor(sy / scale_y);
            if (src_col < 0 || src_col >= sprite_w ||
                src_row < 0 || src_row >= sprite_h)
                continue;
            if (mirror_x)
                src_col = sprite_w - 1 - src_col;
            if (mirror_y)
                src_row = sprite_h - 1 - src_row;
            uint8_t idx = pixels[(size_t)src_row * (size_t)sprite_w
                                 + (size_t)src_col];
            if (idx == 0)
                continue;
            const uint8_t *entry = palette[idx];
            size_t base = ((size_t)y * (size_t)fb->width + (size_t)x)
                          * (size_t)FB_BYTES_PER_PIXEL;
            fb->pixels[base + 0] = entry[0];
            fb->pixels[base + 1] = entry[1];
            fb->pixels[base + 2] = entry[2];
            fb->pixels[base + 3] = 255;
        }
    }
}

void draw_text(Framebuffer *fb, int x, int y, const char *s,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (s == NULL || a == 0)
        return;
    int cursor = x;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (c >= FONT8X8_FIRST && c <= FONT8X8_LAST) {
            const unsigned char *glyph = FONT8X8_BASIC[c - FONT8X8_FIRST];
            for (int row = 0; row < FONT8X8_H; ++row) {
                unsigned char bits = glyph[row];
                for (int col = 0; col < FONT8X8_W; ++col) {
                    if ((bits >> col) & 1u)
                        draw_pixel(fb, cursor + col, y + row, r, g, b, a);
                }
            }
        }
        cursor += FONT8X8_W; /* glyphs outside the range still advance */
    }
}

void draw_text_scaled(Framebuffer *fb, int x, int y, const char *s, int scale,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (s == NULL || a == 0 || scale <= 0)
        return;
    int cursor = x;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (c >= FONT8X8_FIRST && c <= FONT8X8_LAST) {
            const unsigned char *glyph = FONT8X8_BASIC[c - FONT8X8_FIRST];
            for (int row = 0; row < FONT8X8_H; ++row) {
                unsigned char bits = glyph[row];
                for (int col = 0; col < FONT8X8_W; ++col) {
                    if ((bits >> col) & 1u) {
                        draw_fill_rect(fb, cursor + col * scale,
                                       y + row * scale, scale, scale,
                                       r, g, b, a);
                    }
                }
            }
        }
        cursor += FONT8X8_W * scale;
    }
}
