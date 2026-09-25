/*
 * draw.c — the blend entry points of the software RGBA8 draw family: one
 * pixel, one horizontal run, one vertical run, each blended straight-over at
 * the framebuffer's device raster. Responsibility: rasterize the atomic blend
 * operations every other unit in the family composes — draw_shapes.c builds
 * geometry on top, draw_sprite.c blits sprites and glyphs on top — and each
 * entry funnels through draw_math.h's blend_device_rect, where the
 * "one logical pixel == one RMGUI_FB_SCALE x RMGUI_FB_SCALE device block" rule lives.
 * State/authority owner: none; the unit is stateless and the caller owns the
 * framebuffer surface and its lifetime (render.h rmgui_fb_alloc/rmgui_fb_free).
 * Out-of-bounds coordinates are silently dropped — mods are untrusted input.
 * Dependencies: draw.h (the public contract) and draw_math.h (the shared
 * blend kernel). Boundary: public entry points only; no sprite, text or
 * style policy passes through here.
 * Provenance: the blend entry points of the former client/src/draw.c,
 * relocated verbatim under client/src/rmgui/ (issue #780); see draw.h for
 * the per-primitive contract.
 */
#include "draw.h"

#include "draw_math.h"

void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scale = RMGUI_FB_SCALE(fb);
    if (a == 0)
        return;
    blend_device_rect(fb, (long long)x * scale,
                      (long long)y * scale,
                      ((long long)x + 1) * scale,
                      ((long long)y + 1) * scale, r, g, b, a);
}

void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scale = RMGUI_FB_SCALE(fb);
    if (len <= 0 || a == 0)
        return;
    blend_device_rect(fb, (long long)x * scale,
                      (long long)y * scale,
                      ((long long)x + (long long)len) * scale,
                      ((long long)y + 1) * scale, r, g, b, a);
}

void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scale = RMGUI_FB_SCALE(fb);
    if (len <= 0 || a == 0)
        return;
    blend_device_rect(fb, (long long)x * scale,
                      (long long)y * scale,
                      ((long long)x + 1) * scale,
                      ((long long)y + (long long)len) * scale,
                      r, g, b, a);
}
