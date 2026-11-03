#ifndef NATIVE_TOLERANCES_H
#define NATIVE_TOLERANCES_H

/* Native compatibility limits, in RGBA8 encoded code values, percent, and device
 * pixels. -1 means no limit specified by that row (aggregate ceilings still
 * apply). Tiny AA shapes use the stated
 * alternative: <=2 percent OR <=1 pixel-equivalent integrated coverage error.
 * Legacy binary CPU coverage cannot prove native fractional AA; that assertion
 * is explicitly requested through native_roi.require_fractional.
 * PARTICLES retains RELIEF except reference LEGACY_STREAK|EDGE pixels, whose
 * max/MAE use LINE's existing LEGACY edge limits independently.
 * EFFECT requires exact coverage at reference-authored COVERAGE_EXACT sites.
 * EFFECT relative-energy limits apply when selected standalone coverage differs
 * by more than one code value at any pixel. Centroid limits also apply whenever
 * both selected alpha masses are nonzero; an undefined centroid may be bypassed
 * only for one-code EFFECT coverage. All other gates remain active.
 * NINE/TILE are nearest authored skins; shade variants use sampled policy. */
typedef enum {
    NATIVE_REPLACE, NATIVE_RECT, NATIVE_PIXEL, NATIVE_HLINE, NATIVE_VLINE,
    NATIVE_OUTLINE, NATIVE_ROUNDED, NATIVE_LINE, NATIVE_VGRAD,
    NATIVE_AA_DISC, NATIVE_AA_RING, NATIVE_AA_LINE, NATIVE_AA_POLYGON,
    NATIVE_BLIT, NATIVE_BLIT_SCALED, NATIVE_BLIT_STRETCH,
    NATIVE_BLIT_FILTERED, NATIVE_BLIT_MASKED, NATIVE_BLIT_SHAPED,
    NATIVE_NINE, NATIVE_TILE, NATIVE_GLYPH, NATIVE_LAYER, NATIVE_COMPOSITE,
    NATIVE_GRADIENT_LINEAR, NATIVE_GRADIENT_RADIAL, NATIVE_STROKE_ROUNDED,
    NATIVE_GLOW_ROUNDED, NATIVE_FRAME_SHADOW, NATIVE_LAYER_SHADOW,
    NATIVE_BACKDROP_RADIAL, NATIVE_BACKDROP_NOISE, NATIVE_BACKDROP_TILE,
    NATIVE_EMBOSS, NATIVE_PARTICLES, NATIVE_MASK_FILL, NATIVE_INVERT,
    NATIVE_CAPTURE, NATIVE_NINE_SHADE, NATIVE_TILE_SHADE,
    NATIVE_AA_ELLIPSE, NATIVE_IMAGE_BLUR, NATIVE_BACKDROP_BLUR,
    NATIVE_CLASS_COUNT
} native_class;
/* Closed policy families; each opcode has one indexed table row. */
typedef enum { NATIVE_EXACT, NATIVE_OVER, NATIVE_AA, NATIVE_LEGACY,
    NATIVE_FIELD, NATIVE_SAMPLED, NATIVE_EFFECT, NATIVE_RELIEF } native_policy;
/* Limits apply independently; source is interior, edge only geometry-marked. */
typedef struct {
    const char *name;
    native_policy policy;
    double interior_max, interior_mae, edge_max, edge_mae, edge_gt64,
        source_gt8, source_gt16, filtered_roi, alpha_max,
        displacement, coverage_percent, coverage_pixels, centroid, energy;
} native_tolerance;
#define NATIVE_LIMIT_EXACT 1,.05,1,.05,0,-1,-1,-1,1,-1,-1,-1,-1,-1
#define NATIVE_LIMIT_OVER 2,.20,2,.20,-1,-1,-1,-1,2,-1,-1,-1,-1,-1
#define NATIVE_LIMIT_AA 3,.20,96,16,5,-1,-1,2,-1,1,2,1,-1,-1
#define NATIVE_LIMIT_LEGACY 3,-1,255,64,-1,-1,-1,3,-1,1,-1,-1,-1,-1
#define NATIVE_LIMIT_FIELD 4,1,4,1,0,-1,-1,-1,4,-1,-1,-1,-1,-1
#define NATIVE_LIMIT_SAMPLED 12,1.5,96,16,5,2,-1,2,8,1,2,1,-1,-1
#define NATIVE_LIMIT_EFFECT 48,3,48,3,-1,-1,5,2,-1,-1,-1,-1,.5,5
#define NATIVE_LIMIT_RELIEF 4,.5,96,16,5,-1,-1,2,4,1,2,1,-1,-1
#define NATIVE_ROW(name,policy) {#name,NATIVE_##policy,NATIVE_LIMIT_##policy}
static const native_tolerance native_tolerances[NATIVE_CLASS_COUNT] = {
    NATIVE_ROW(REPLACE,EXACT), NATIVE_ROW(RECT,OVER),
    NATIVE_ROW(PIXEL,EXACT), NATIVE_ROW(HLINE,EXACT), NATIVE_ROW(VLINE,EXACT),
    NATIVE_ROW(OUTLINE,EXACT), NATIVE_ROW(ROUNDED,LEGACY),
    /* Area-correct AA versus Bresenham: DRAW fan ROI 3.08, shallow line 4.71. */
    {"LINE",NATIVE_LEGACY,3,-1,255,64,-1,-1,-1,5,-1,1,-1,-1,-1,-1},
    NATIVE_ROW(VGRAD,FIELD), NATIVE_ROW(AA_DISC,AA), NATIVE_ROW(AA_RING,AA),
    NATIVE_ROW(AA_LINE,AA), NATIVE_ROW(AA_POLYGON,AA), NATIVE_ROW(BLIT,EXACT),
    NATIVE_ROW(BLIT_SCALED,EXACT), NATIVE_ROW(BLIT_STRETCH,EXACT),
    NATIVE_ROW(BLIT_FILTERED,SAMPLED), NATIVE_ROW(BLIT_MASKED,SAMPLED),
    NATIVE_ROW(BLIT_SHAPED,SAMPLED), NATIVE_ROW(NINE,EXACT), NATIVE_ROW(TILE,EXACT),
    {"GLYPH",NATIVE_OVER,2,.20,32,4,-1,-1,-1,-1,2,-1,-1,-1,-1,-1},
    NATIVE_ROW(LAYER,SAMPLED), NATIVE_ROW(COMPOSITE,SAMPLED),
    NATIVE_ROW(GRADIENT_LINEAR,FIELD), NATIVE_ROW(GRADIENT_RADIAL,FIELD),
    NATIVE_ROW(STROKE_ROUNDED,AA), NATIVE_ROW(GLOW_ROUNDED,EFFECT),
    NATIVE_ROW(FRAME_SHADOW,EFFECT), NATIVE_ROW(LAYER_SHADOW,EFFECT),
    NATIVE_ROW(BACKDROP_RADIAL,FIELD), NATIVE_ROW(BACKDROP_NOISE,FIELD),
    NATIVE_ROW(BACKDROP_TILE,OVER), NATIVE_ROW(EMBOSS,RELIEF),
    NATIVE_ROW(PARTICLES,RELIEF), NATIVE_ROW(MASK_FILL,OVER), NATIVE_ROW(INVERT,EXACT),
    NATIVE_ROW(CAPTURE,EXACT), NATIVE_ROW(NINE_SHADE,SAMPLED),
    NATIVE_ROW(TILE_SHADE,SAMPLED), NATIVE_ROW(AA_ELLIPSE,AA),
    NATIVE_ROW(IMAGE_BLUR,EFFECT), NATIVE_ROW(BACKDROP_BLUR,EFFECT)
};
/* Independent rounded AA references use the existing AA family unchanged;
 * public CPU rounded references retain the indexed LEGACY row above. */
static const native_tolerance native_rounded_aa_tolerance=NATIVE_ROW(ROUNDED,AA);
/* Fixed-function RGBA8 translucent blending may round source/destination
 * products separately. A one-code-value disagreement on half the channels
 * has MAE .5. This opt-in interior row never changes edge/spatial policies,
 * and never applies to copy, replace, invert, capture or opaque sources. */
typedef struct { double interior_max, interior_mae; } native_blend_tolerance;
static const native_blend_tolerance native_hardware_translucent={2,.50};
static inline int native_hardware_blend_class(native_class op)
{
    return native_tolerances[op].policy==NATIVE_OVER || native_tolerances[op].policy==NATIVE_AA || op==NATIVE_PIXEL ||
        op==NATIVE_HLINE || op==NATIVE_VLINE || op==NATIVE_OUTLINE ||
        op==NATIVE_ROUNDED || op==NATIVE_NINE || op==NATIVE_TILE;
}
#undef NATIVE_ROW
#undef NATIVE_LIMIT_EXACT
#undef NATIVE_LIMIT_OVER
#undef NATIVE_LIMIT_AA
#undef NATIVE_LIMIT_LEGACY
#undef NATIVE_LIMIT_FIELD
#undef NATIVE_LIMIT_SAMPLED
#undef NATIVE_LIMIT_EFFECT
#undef NATIVE_LIMIT_RELIEF
#endif
