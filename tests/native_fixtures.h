#ifndef NATIVE_FIXTURES_H
#define NATIVE_FIXTURES_H
#include "native_metrics.h"
/* Test-only CPU oracle. Original 40 classes use public CPU targets/recorders.
 * Until library CPU ellipse/blur entry points land, only the three appended
 * classes use test-side analytic references: ellipse 16x16 center samples;
 * Gaussian exp(-d*d/(2*sigma*sigma)), normalized over ceil(3*sigma), separable
 * convolution in premultiplied encoded RGBA, source edge clamp, byte round.
 * These analytic references are not renderer fallbacks or library behavior. */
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
/* Builds deterministic oracle at scale 1/2, opaque 0/1, variant full=0,
 * clipped=1, damage=2. Returns zero on missing font/storage/API error.
 * Output owns image/metadata storage; do not copy the struct by value. */
int native_fixture_build(native_fixture *out, native_class op, int scale,
    int opaque, int variant);
#endif
