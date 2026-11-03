#ifndef NATIVE_FIXTURES_H
#define NATIVE_FIXTURES_H
#include "native_metrics.h"
#include "fb.h"
#include "geom.h"
/* Test-only references; never renderer fallbacks or installed API behavior.
 * CPU replay remains binary-exact. Rounded native acceptance uses independent
 * double geometry and unclipped framebuffer-aligned 2x2 neighborhoods.
 * Ellipse uses 16x16 center samples; blur uses normalized separable Gaussian
 * convolution in premultiplied encoded RGBA with edge clamp and byte rounding. */
#define NATIVE_FIXTURE_MAX_WIDTH 128
#define NATIVE_FIXTURE_MAX_HEIGHT 112
#define NATIVE_FIXTURE_MAX_PIXELS (NATIVE_FIXTURE_MAX_WIDTH*NATIVE_FIXTURE_MAX_HEIGHT)
typedef struct {
    native_class op;
    int scale, opaque, variant;
    native_image reference;
    native_roi meta;
    uint8_t rgba[NATIVE_FIXTURE_MAX_PIXELS*4];
    uint8_t initial[NATIVE_FIXTURE_MAX_PIXELS*4];
    uint8_t coverage[NATIVE_FIXTURE_MAX_PIXELS];
    uint8_t regions[NATIVE_FIXTURE_MAX_PIXELS];
} native_fixture;
/* Paint encoded premultiplied OVER into tightly packed destination storage.
 * Geometry uses the original rect/radius; painting is restricted to rect,
 * image and clip. Optional image-sized A8 outputs receive coverage and preclip
 * boundary flags; outside clip is zero coverage and LOCK|UNTOUCHED.
 * Storage must not overlap. Returns zero on invalid storage without mutation. */
int native_rounded_reference(rmgui_fb_t *destination, rmgui_rect_t rect,
    int radius, rmgui_rect_t clip, rmgui_color_t tint, uint8_t *coverage,
    uint8_t *regions);
/* Builds deterministic oracle at scale 1/2, opaque 0/1, variant full=0,
 * clipped=1, damage=2. Returns zero on missing font/storage/API error.
 * Output owns image/metadata storage; do not copy the struct by value. */
int native_fixture_build(native_fixture *out, native_class op, int scale,
    int opaque, int variant);
#endif
