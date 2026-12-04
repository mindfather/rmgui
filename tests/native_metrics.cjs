'use strict';

(function(root) {
  const EDGE = 1, INK = 2, EFFECT = 4, LOCK = 8, SUPPORT = 16, UNTOUCHED = 32, LEGACY_STREAK = 64;
  /** Reference-authored fully covered standalone-opacity sites; EFFECT requires exact coverage. */
  const COVERAGE_EXACT = 128;
  // Reference A8 alpha 1 may quantize to zero in RGBA8 scratch, but alpha >= 2 may not.
  const NATIVE_SUPPORT_ALPHA_MIN = 2;
  /** Column order of each frozen tolerance row. */
  const limitFields = Object.freeze([
    'interior_max', 'interior_mae', 'edge_max', 'edge_mae', 'edge_gt64',
    'source_gt8', 'source_gt16', 'filtered_roi', 'alpha_max', 'displacement',
    'coverage_percent', 'coverage_pixels', 'centroid', 'energy'
  ]);
  const limits = {
    EXACT: [1, .05, 1, .05, 0, -1, -1, -1, 1, -1, -1, -1, -1, -1],
    OVER: [2, .20, 2, .20, -1, -1, -1, -1, 2, -1, -1, -1, -1, -1],
    AA: [3, .20, 96, 16, 5, -1, -1, 2, -1, 1, 2, 1, -1, -1],
    LEGACY: [3, -1, 255, 64, -1, -1, -1, 3, -1, 1, -1, -1, -1, -1],
    FIELD: [4, 1, 4, 1, 0, -1, -1, -1, 4, -1, -1, -1, -1, -1],
    SAMPLED: [12, 1.5, 96, 16, 5, 2, -1, 2, 8, 1, 2, 1, -1, -1],
    EFFECT: [48, 3, 48, 3, -1, -1, 5, 2, -1, -1, -1, -1, .5, 5],
    RELIEF: [4, .5, 96, 16, 5, -1, -1, 2, 4, 1, 2, 1, -1, -1]
  };
  const rows = [
    ['REPLACE', 'EXACT'], ['RECT', 'OVER'], ['PIXEL', 'EXACT'], ['HLINE', 'EXACT'],
    ['VLINE', 'EXACT'], ['OUTLINE', 'EXACT'], ['ROUNDED', 'LEGACY'],
    ['LINE', 'LEGACY', [3, -1, 255, 64, -1, -1, -1, 5, -1, 1, -1, -1, -1, -1]],
    ['VGRAD', 'FIELD'], ['AA_DISC', 'AA'], ['AA_RING', 'AA'], ['AA_LINE', 'AA'],
    ['AA_POLYGON', 'AA'], ['BLIT', 'EXACT'], ['BLIT_SCALED', 'EXACT'],
    ['BLIT_STRETCH', 'EXACT'], ['BLIT_FILTERED', 'SAMPLED'], ['BLIT_MASKED', 'SAMPLED'],
    ['BLIT_SHAPED', 'SAMPLED'], ['NINE', 'EXACT'], ['TILE', 'EXACT'],
    ['GLYPH', 'OVER', [2, .20, 32, 4, -1, -1, -1, -1, 2, -1, -1, -1, -1, -1]],
    ['LAYER', 'SAMPLED'], ['COMPOSITE', 'SAMPLED'], ['GRADIENT_LINEAR', 'FIELD'],
    ['GRADIENT_RADIAL', 'FIELD'], ['STROKE_ROUNDED', 'AA'], ['GLOW_ROUNDED', 'EFFECT'],
    ['FRAME_SHADOW', 'EFFECT'], ['LAYER_SHADOW', 'EFFECT'], ['BACKDROP_RADIAL', 'FIELD'],
    ['BACKDROP_NOISE', 'FIELD'], ['BACKDROP_TILE', 'OVER'], ['EMBOSS', 'RELIEF'],
    ['PARTICLES', 'RELIEF'], ['MASK_FILL', 'OVER'], ['INVERT', 'EXACT'],
    ['CAPTURE', 'EXACT'], ['NINE_SHADE', 'SAMPLED'], ['TILE_SHADE', 'SAMPLED'],
    ['AA_ELLIPSE', 'AA'], ['IMAGE_BLUR', 'EFFECT'], ['BACKDROP_BLUR', 'EFFECT']
  ];
  /** Frozen native_tolerances.h rows, indexed by native_class. */
  const classes = Object.freeze(rows.map(([name, policy, values = limits[policy]]) => Object.freeze(
    Object.fromEntries([['name', name], ['policy', policy],
      ...limitFields.map((field, index) => [field, values[index]])]))));
  const roundedAA = Object.freeze({name: 'ROUNDED', policy: 'AA',
    ...Object.fromEntries(limitFields.map((field, index) => [field, limits.AA[index]]))});
  function tolerance(op, meta) {
    return meta.reference_contract === 1 ? roundedAA : classes[op];
  }
  const hardwareTranslucent = Object.freeze({interior_max: 2, interior_mae: .50});
  function hardwareBlendClass(op) {
    return classes[op].policy === 'OVER' || classes[op].policy === 'AA' ||
      ['PIXEL', 'HLINE', 'VLINE', 'OUTLINE', 'ROUNDED', 'NINE', 'TILE'].includes(classes[op].name);
  }
  const numericFields = [
    'max_error', 'mae', 'filtered_mae', 'filtered_alpha_mae', 'interior_max',
    'interior_mae', 'interior_percent_gt8', 'interior_percent_gt16', 'edge_max',
    'edge_mae', 'edge_percent_gt64', 'legacy_edge_max', 'legacy_edge_mae',
    'roi_filtered_mae', 'alpha_interior_max',
    'boundary_displacement', 'coverage_error_percent', 'coverage_error_pixels',
    'coverage_disagreement_percent', 'coverage_disagreement_pixels',
    'centroid_shift', 'alpha_energy_error_percent', 'ink_mae', 'ink_max',
    'reference_alpha_energy', 'candidate_alpha_energy', 'reference_alpha_max', 'candidate_alpha_max',
    'locked_max', 'untouched_max', 'omitted_support', 'fractional_pixels', 'colored_fringe',
    'pixels', 'interior_pixels', 'edge_pixels', 'legacy_edge_pixels', 'ink_pixels', 'effect_pixels'
  ];
  function classIndex(op) {
    return typeof op === 'string' ? classes.findIndex(row => row.name === op) : op;
  }
  function emptyReport(op) {
    const report = {class: classes[op] ? classes[op].name : 'INVALID', pass: false,
      failed_metric: 'invalid_input', failed_value: 0, failed_threshold: 0,
      rounded_contract: null, max_channel: [0, 0, 0, 0], percent_gt: [0, 0, 0, 0]};
    for (const field of numericFields) report[field] = 0;
    return report;
  }
  function integer(value, low, high) {
    return Number.isInteger(value) && value >= low && value <= high;
  }
  function bytes(array, length) {
    if (array == null) return length === 0;
    if ((!Array.isArray(array) && !(array instanceof Uint8Array) &&
        !(array instanceof Uint8ClampedArray)) || array.length < length) return false;
    if (Array.isArray(array)) {
      for (let i = 0; i < length; ++i) if (!integer(array[i], 0, 255)) return false;
    }
    return true;
  }
  function validImage(image) {
    if (!image || !integer(image.width, 0, 536870911) ||
        !integer(image.height, 0, 2147483647) ||
        !integer(image.stride, image.width * 4, Number.MAX_SAFE_INTEGER)) return false;
    const length = image.width && image.height ? (image.height - 1) * image.stride + image.width * 4 : 0;
    return Number.isSafeInteger(length) && bytes(image.rgba, length);
  }
  function validMeta(meta, pixels, op) {
    const roi = meta.roi;
    return roi && integer(roi.x, -2147483648, 2147483647) &&
      integer(roi.y, -2147483648, 2147483647) && integer(roi.w, 0, 2147483647) &&
      integer(roi.h, 0, 2147483647) &&
      (meta.reference_contract === undefined || meta.reference_contract === 0 ||
        (meta.reference_contract === 1 && classes[op].name === 'ROUNDED')) &&
      (meta.filtered_support === undefined || integer(meta.filtered_support, 0, 2147483647)) &&
      ['regions', 'reference_coverage', 'candidate_coverage'].every(field =>
        meta[field] == null || bytes(meta[field], pixels));
  }
  function channel(image, x, y, c) { return image.rgba[y * image.stride + x * 4 + c]; }
  function filtered(image, x, y, c) {
    let sum = 0;
    for (let dy = -1; dy <= 1; ++dy) {
      const yy = Math.max(0, Math.min(image.height - 1, y + dy));
      for (let dx = -1; dx <= 1; ++dx) {
        const xx = Math.max(0, Math.min(image.width - 1, x + dx));
        sum += (dy === 0 ? 2 : 1) * (dx === 0 ? 2 : 1) * channel(image, xx, yy, c);
      }
    }
    return sum / 16;
  }
  function coverage(image, array, x, y) {
    return array == null ? channel(image, x, y, 3) : array[y * image.width + x];
  }
  function flags(meta, width, x, y) { return meta.regions == null ? 0 : meta.regions[y * width + x]; }
  function inRect(roi, x, y) {
    return x >= roi.x && y >= roi.y && x < roi.x + roi.w && y < roi.y + roi.h;
  }
  function selected(meta, width, x, y, selection) {
    return inRect(meta.roi, x, y) && (!selection || (flags(meta, width, x, y) & selection));
  }
  function directedDistance(a, b, ac, bc, meta, selection) {
    const foreground = [];
    const missing = [];
    for (let y = 0; y < a.height; ++y) for (let x = 0; x < a.width; ++x) {
      if (!selected(meta, a.width, x, y, selection)) continue;
      if (coverage(b, bc, x, y) >= 128) foreground.push(x, y);
      else if (coverage(a, ac, x, y) >= 128) missing.push(x, y);
    }
    const absent = Math.hypot(a.width, a.height);
    let result = 0;
    for (let i = 0; i < missing.length; i += 2) {
      let best = absent * absent;
      for (let j = 0; j < foreground.length; j += 2) {
        const dx = missing[i] - foreground[j], dy = missing[i + 1] - foreground[j + 1];
        const distance = dx * dx + dy * dy;
        if (distance < best) best = distance;
      }
      result = Math.max(result, Math.sqrt(best));
    }
    return result;
  }
  function gates(op, meta, report, coverageMax, exactCoverageMax) {
    const t = tolerance(op, meta);
    const interior = meta.hardware_translucent && hardwareBlendClass(op) ? hardwareTranslucent : t;
    report.pass = true;
    report.failed_metric = 'none';
    function fail(field, limit, value = report[field]) {
      if (limit < 0 || value <= limit) return false;
      report.pass = false;
      report.failed_metric = field;
      report.failed_value = value;
      report.failed_threshold = limit;
      return true;
    }
    if (t.policy === 'EFFECT' && fail('exact_coverage_max', 0, exactCoverageMax)) return;
    const checks = [
      ['untouched_max', 0],
      ['locked_max', 1], ['interior_max', interior.interior_max], ['interior_mae', interior.interior_mae],
      ['edge_max', t.edge_max], ['edge_mae', t.edge_mae], ['edge_percent_gt64', t.edge_gt64],
      ...(t.name === 'PARTICLES' ? [
        ['legacy_edge_max', classes[classIndex('LINE')].edge_max],
        ['legacy_edge_mae', classes[classIndex('LINE')].edge_mae]
      ] : []),
      ['interior_percent_gt8', t.source_gt8], ['interior_percent_gt16', t.source_gt16],
      ['alpha_interior_max', t.alpha_max], ['roi_filtered_mae', t.filtered_roi],
      ['boundary_displacement', t.displacement]
    ];
    for (const [field, limit] of checks) if (fail(field, limit)) return;
    if (t.coverage_percent >= 0 && report.coverage_error_percent > t.coverage_percent &&
        report.coverage_error_pixels > t.coverage_pixels &&
        fail('coverage_error_percent', t.coverage_percent)) return;
    // One-code EFFECT coverage may bypass relative energy, not a defined centroid.
    if ((t.policy !== 'EFFECT' || coverageMax > 1 ||
        (report.reference_alpha_energy > 0 && report.candidate_alpha_energy > 0)) &&
        fail('centroid_shift', t.centroid)) return;
    if ((t.policy !== 'EFFECT' || coverageMax > 1) &&
        fail('alpha_energy_error_percent', t.energy)) return;
    if (t.policy === 'EFFECT' && fail('omitted_support', 0)) return;
    if (meta.require_fractional && (report.edge_pixels || report.legacy_edge_pixels) && !report.fractional_pixels) {
      report.pass = false;
      report.failed_metric = 'fractional_pixels';
      report.failed_value = 0;
      report.failed_threshold = 1;
      return;
    }
    if (meta.grayscale && fail('colored_fringe', 2)) return;
    if (t.name === 'GLYPH' && (fail('ink_max', 32) || fail('ink_mae', 4))) return;
    if (!meta.crop) {
      if (fail('mae', 2)) return;
      fail('filtered_mae', 1);
    }
  }

  /** Compare equal-extent RGBA8 images and native_roi metadata; malformed inputs
   * return the finite invalid_input report. Null metadata selects the full image.
   * op is a native_class index or its exact uppercase table name. Inputs are unchanged.
   * meta.crop=true skips only the final full-frame MAE/filtered-MAE ceilings;
   * callers must also compare the complete frame with crop absent or false.
   * meta.filtered_support (integer >= 0) is the fewest pixels roi_filtered_mae
   * averages over, as native_roi.filtered_support in native_metrics.h. */
  function compare(op, reference, candidate, meta = null) {
    op = classIndex(op);
    const r = emptyReport(op);
    if (!integer(op, 0, classes.length - 1) || !validImage(reference) || !validImage(candidate) ||
        reference.width !== candidate.width || reference.height !== candidate.height) return r;
    const a = reference, b = candidate;
    const m = meta == null ? {roi: {x: 0, y: 0, w: a.width, h: a.height}} : meta;
    if (!validMeta(m, a.width * a.height, op)) return r;
    if (classes[op].name === 'ROUNDED')
      r.rounded_contract = m.reference_contract === 1 ? 'display-rounded-aa-v1' : 'cpu-public-api';
    let selection = 0;
    for (let y = 0; y < a.height; ++y) for (let x = 0; x < a.width; ++x) {
      if (!inRect(m.roi, x, y)) continue;
      const region = flags(m, a.width, x, y);
      if (region & INK) selection = INK;
      else if (!selection && (region & EFFECT)) selection = EFFECT;
    }
    let sum = 0, lp = 0, lpa = 0, insum = 0, edgesum = 0, roilp = 0, inksum = 0;
    let legacyEdgesum = 0;
    let refsum = 0, candsum = 0, refx = 0, refy = 0, candx = 0, candy = 0, covdiff = 0;
    let coverageMax = 0, exactCoverageMax = 0;
    let localPixels = 0, inGt8 = 0, inGt16 = 0, edgeGt64 = 0;
    const gt = [0, 0, 0, 0], levels = [4, 8, 16, 64];
    for (let y = 0; y < a.height; ++y) for (let x = 0; x < a.width; ++x) {
      let e = 0, pixelSum = 0, pixelLp = 0;
      for (let c = 0; c < 4; ++c) {
        const d = Math.abs(channel(a, x, y, c) - channel(b, x, y, c));
        const ld = Math.abs(filtered(a, x, y, c) - filtered(b, x, y, c));
        r.max_channel[c] = Math.max(r.max_channel[c], d);
        e = Math.max(e, d);
        pixelSum += d;
        pixelLp += ld;
        if (c === 3) lpa += ld;
      }
      sum += pixelSum;
      lp += pixelLp;
      r.max_error = Math.max(r.max_error, e);
      ++r.pixels;
      for (let j = 0; j < 4; ++j) if (e > levels[j]) ++gt[j];
      const region = flags(m, a.width, x, y);
      if (region & UNTOUCHED) r.untouched_max = Math.max(r.untouched_max, e);
      if (region & LOCK) r.locked_max = Math.max(r.locked_max, e);
      if (!selected(m, a.width, x, y, selection)) continue;
      ++localPixels;
      roilp += pixelLp;
      const ac = coverage(a, m.reference_coverage, x, y);
      const bc = coverage(b, m.candidate_coverage, x, y);
      const difference = Math.abs(ac - bc);
      coverageMax = Math.max(coverageMax, difference);
      if (region & COVERAGE_EXACT) exactCoverageMax = Math.max(exactCoverageMax, difference);
      refsum += ac;
      candsum += bc;
      r.reference_alpha_max = Math.max(r.reference_alpha_max, ac);
      r.candidate_alpha_max = Math.max(r.candidate_alpha_max, bc);
      refx += x * ac;
      refy += y * ac;
      candx += x * bc;
      candy += y * bc;
      covdiff += Math.abs(ac - bc);
      if ((region & SUPPORT) && ac >= NATIVE_SUPPORT_ALPHA_MIN && !bc) ++r.omitted_support;
      if (region & EFFECT) ++r.effect_pixels;
      if (region & INK) {
        ++r.ink_pixels;
        inksum += pixelSum;
        r.ink_max = Math.max(r.ink_max, e);
      }
      const rg = (channel(b, x, y, 0) - channel(b, x, y, 1)) -
        (channel(a, x, y, 0) - channel(a, x, y, 1));
      const gb = (channel(b, x, y, 1) - channel(b, x, y, 2)) -
        (channel(a, x, y, 1) - channel(a, x, y, 2));
      r.colored_fringe = Math.max(r.colored_fringe, Math.abs(rg), Math.abs(gb));
      if (region & EDGE) {
        if (classes[op].name === 'PARTICLES' && (region & LEGACY_STREAK)) {
          ++r.legacy_edge_pixels;
          legacyEdgesum += pixelSum;
          r.legacy_edge_max = Math.max(r.legacy_edge_max, e);
        } else {
          ++r.edge_pixels;
          edgesum += pixelSum;
          r.edge_max = Math.max(r.edge_max, e);
          if (e > 64) ++edgeGt64;
        }
        if (bc > 0 && bc < 255) ++r.fractional_pixels;
      } else {
        ++r.interior_pixels;
        insum += pixelSum;
        r.interior_max = Math.max(r.interior_max, e);
        r.alpha_interior_max = Math.max(r.alpha_interior_max,
          Math.abs(channel(a, x, y, 3) - channel(b, x, y, 3)));
        if (e > 8) ++inGt8;
        if (e > 16) ++inGt16;
      }
    }
    if (r.pixels) {
      r.mae = sum / (4 * r.pixels);
      r.filtered_mae = lp / (4 * r.pixels);
      r.filtered_alpha_mae = lpa / r.pixels;
      for (let j = 0; j < 4; ++j) r.percent_gt[j] = 100 * gt[j] / r.pixels;
    }
    if (r.interior_pixels) {
      r.interior_mae = insum / (4 * r.interior_pixels);
      r.interior_percent_gt8 = 100 * inGt8 / r.interior_pixels;
      r.interior_percent_gt16 = 100 * inGt16 / r.interior_pixels;
    }
    if (r.edge_pixels) {
      r.edge_mae = edgesum / (4 * r.edge_pixels);
      r.edge_percent_gt64 = 100 * edgeGt64 / r.edge_pixels;
    }
    if (r.legacy_edge_pixels) r.legacy_edge_mae = legacyEdgesum / (4 * r.legacy_edge_pixels);
    if (localPixels) r.roi_filtered_mae = roilp / (4 * Math.max(localPixels, m.filtered_support || 0));
    if (r.ink_pixels) r.ink_mae = inksum / (4 * r.ink_pixels);
    r.coverage_disagreement_pixels = covdiff / 255;
    r.coverage_disagreement_percent = refsum ? 100 * covdiff / refsum : (covdiff ? 100 : 0);
    r.coverage_error_pixels = Math.abs(refsum - candsum) / 255;
    r.coverage_error_percent = refsum ? 100 * Math.abs(refsum - candsum) / refsum : (candsum ? 100 : 0);
    r.reference_alpha_energy = refsum;
    r.candidate_alpha_energy = candsum;
    r.alpha_energy_error_percent = r.coverage_error_percent;
    if (refsum && candsum) r.centroid_shift = Math.hypot(refx / refsum - candx / candsum, refy / refsum - candy / candsum);
    else if (refsum || candsum) r.centroid_shift = Math.hypot(a.width, a.height);
    if (tolerance(op, m).displacement >= 0) {
      r.boundary_displacement = Math.max(
        directedDistance(a, b, m.reference_coverage, m.candidate_coverage, m, selection),
        directedDistance(b, a, m.candidate_coverage, m.reference_coverage, m, selection));
    }
    gates(op, m, r, coverageMax, exactCoverageMax);
    return r;
  }

  /** Serialize a compare report as the native_report_print JSON object, without a newline. */
  function reportLine(op, report) {
    op = classIndex(op);
    return JSON.stringify({...report, class: classes[op] ? classes[op].name : 'INVALID'});
  }
  const api = Object.freeze({compare, reportLine, classes, limitFields, hardwareTranslucent, COVERAGE_EXACT});
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.nativeMetrics = api;
})(globalThis);
