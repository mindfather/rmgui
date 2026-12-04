#ifndef NATIVE_METRICS_H
#define NATIVE_METRICS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "native_tolerances.h"

/* Packed RGBA8 encoded-space pixels. Stride is bytes, >= width*4. */
typedef struct { const uint8_t *rgba; int width, height; size_t stride; } native_image;
/* Half-open device-pixel rectangle, clipped to image extent by the comparator. */
typedef struct { int x, y, w, h; } native_rect;
/* Minimum reference standalone A8 alpha requiring nonzero candidate support.
 * Alpha 1 may quantize to zero in RGBA8 scratch; alpha >= 2 may not. */
enum { NATIVE_SUPPORT_ALPHA_MIN=2 };
/* Per-pixel reference provenance (width*height bytes, no padding). EDGE is the
 * reference geometry's one-device-pixel band; INK/EFFECT prevent empty-space
 * dilution; LOCK enforces spatial/discontinuity positions (max <= 1).
 * UNTOUCHED requires byte equality (outside damage/clip and sigma-zero copies).
 * SUPPORT requires nonzero candidate standalone coverage when reference
 * coverage >= NATIVE_SUPPORT_ALPHA_MIN; energy and centroid still use all alpha.
 * COVERAGE_EXACT marks reference-authored fully covered standalone-opacity
 * sites; EFFECT first rejects any difference there as exact_coverage_max.
 * Coverage arrays are standalone A8, not framebuffer alpha on opaque roots.
 * Null coverage uses image alpha. Null regions means the entire ROI is interior.
 * Local metrics select INK pixels when any exist in ROI, otherwise EFFECT
 * when any exist, otherwise the entire ROI. Mark the exterior half of an AA
 * band too; never tag arbitrary source translucency as a geometric edge.
 * For glyphs, EDGE permits the transformed/fractional-position edge allowance;
 * integer-aligned untransformed glyph coverage stays under the interior limit.
 * LEGACY_STREAK with EDGE marks only a reference-derived binary particle
 * streak's one-pixel capsule boundary. Only PARTICLES uses the existing LINE
 * legacy edge max/MAE there; other edges and all interiors retain their row.
 * EFFECT rows bypass relative-energy limits only when selected standalone
 * per-pixel coverage differs by at most one code value. Centroid limits still
 * apply when both selected alpha masses are nonzero; only one-code EFFECT
 * coverage may bypass an undefined centroid. All other gates remain active.
 * Centroid and both energies are always reported.
 * Full-frame metrics always inspect every pixel, regardless of ROI/regions.
 * crop=1 enforces only class-local gates, while still reporting aggregate
 * measurements. A caller using crop mode must separately compare the complete
 * frame with crop=0 so MAE<=2 and filtered MAE<=1 remain mandatory.
 * require_fractional is a native-only assertion: binary CPU legacy baselines
 * cannot satisfy it and must be measured with it disabled.
 * hardware_translucent is explicit source provenance: the selected fixture's
 * OVER/ADD source tint alpha is below 255. Never infer it from destination
 * alpha, candidate differences or AA geometry. It opts eligible interiors
 * into native_hardware_translucent; all other frozen limits remain active.
 * filtered_support (>= 0) is the fewest pixels roi_filtered_mae averages over:
 * its low-pass sum divides by max(selected pixels, filtered_support). Zero
 * keeps the selected count. A few-pixel group, such as the anti-aliased tips
 * of a small chevron, would otherwise turn that mean into a per-pixel gate
 * stricter than its own edge limits; faults spread over the group still
 * reject, and every max/MAE gate keeps the selected count. */
enum { NATIVE_REGION_EDGE=1, NATIVE_REGION_INK=2, NATIVE_REGION_EFFECT=4,
       NATIVE_REGION_LOCK=8, NATIVE_REGION_SUPPORT=16, NATIVE_REGION_UNTOUCHED=32,
       NATIVE_REGION_LEGACY_STREAK=64, NATIVE_REGION_COVERAGE_EXACT=128 };
/* Test reference provenance; zero preserves the public CPU reference contract.
 * ROUNDED_AA is valid only for NATIVE_ROUNDED and an independent AA reference. */
typedef enum {
    NATIVE_REFERENCE_CPU_PUBLIC=0,
    NATIVE_REFERENCE_ROUNDED_AA=1
} native_reference_contract;
typedef struct {
    native_rect roi;
    const uint8_t *regions, *reference_coverage, *candidate_coverage;
    int require_fractional, grayscale, hardware_translucent, crop, filtered_support;
    native_reference_contract reference_contract;
} native_roi;
/* All MAE/max values are RGBA8 code values; percentages are [0,100], centroid
 * and boundary distances device pixels, energy/coverage errors percentages.
 * Low-pass is [1,2,1] outer-product /16, clamped at image edges, no rounding.
 * Coverage error is abs(sum(reference)-sum(candidate)), in percent of reference
 * sum and /255 pixel equivalents; disagreement is the sum of absolute per-pixel
 * differences in those units. Centroid uses standalone coverage weights;
 * exactly one zero mass reports hypot(width,height), both zero report zero.
 * reference_alpha_energy/candidate_alpha_energy are selected ROI standalone
 * alpha sums in code values; reference_alpha_max/candidate_alpha_max are their
 * standalone alpha maxima.
 * Boundary displacement is symmetric Hausdorff distance between coverage>=128
 * sets, in the selected ROI. Empty regions produce zero metrics. A missing
 * nonempty candidate coverage has distance hypot(width,height), not zero.
 * Eligible legacy streak pixels are counted only in legacy_edge_*; edge_*
 * describes the remaining edges. fractional_pixels counts both edge bands. */
typedef struct {
    double max_channel[4], max_error, mae, percent_gt[4], filtered_mae,
        filtered_alpha_mae, interior_max, interior_mae, interior_percent_gt8,
        interior_percent_gt16, edge_max, edge_mae, legacy_edge_max, legacy_edge_mae,
        edge_percent_gt64, roi_filtered_mae, alpha_interior_max,
        boundary_displacement, coverage_error_percent, coverage_error_pixels,
        coverage_disagreement_percent, coverage_disagreement_pixels,
        centroid_shift, alpha_energy_error_percent, ink_mae, ink_max,
        reference_alpha_energy, candidate_alpha_energy, reference_alpha_max, candidate_alpha_max,
        locked_max, untouched_max, omitted_support, fractional_pixels, colored_fringe;
    size_t pixels, interior_pixels, edge_pixels, legacy_edge_pixels, ink_pixels, effect_pixels;
    int pass;
    const char *failed_metric;
    double failed_value, failed_threshold;
    /* Reference identity for ROUNDED; NULL for other classes or invalid input. */
    const char *rounded_contract;
} native_report;
/* Returns 1 on every applicable frozen class/local/aggregate gate passing, 0
 * on a metric failure or malformed input. No allocation; inputs unchanged.
 * Images must have equal nonnegative dimensions and valid packed storage.
 * Report failure names are stable and JS uses the identical report shape. */
int native_compare(native_class op, native_image reference, native_image candidate,
    const native_roi *roi_meta, native_report *report);
/* One JSON object/line: {"class":"NAME","pass":bool,"failed_metric":"...",
 * "failed_value":number,"failed_threshold":number,"rounded_contract":string|null,
 * ...all numeric report fields...}. Arrays retain channel/threshold order.
 * Doubles use %.17g; no NaN/Infinity. Caller supplies the line terminator.
 * JS exports compare and reportLine. */
void native_report_print(FILE *out, native_class op, const native_report *report);

#endif
