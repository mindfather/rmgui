'use strict';
/* Native showcase policy: expected refusals, reference provenance and the
 * frozen J comparator (native_metrics.cjs) applied per provenance group.
 * Pure functions over decoded images and host receipts; the browser driver
 * is gpu_showcase.cjs --native. */
const metrics = require('./native_metrics.cjs');

/* native_metrics.h region flags. */
const EDGE = 1, INK = 2, EFFECT = 4, UNTOUCHED = 32;
const classNames = metrics.classes.map(row => row.name);
const REPLACE = classNames.indexOf('REPLACE'), GLYPH = classNames.indexOf('GLYPH');

/** Operations the native registry refuses until their slice integrates.
 * Must equal the REFUSE() set of rmgui/gpu/native/native_registry.c exactly: an
 * integrated operation leaves this table when the registry changes, never
 * because a page happens to pass. */
const expectedUnsupported = Object.freeze([
  {unsupported: 'PATH_FILL', opcode: 43, slice: 'caller-owned paths'},
  {unsupported: 'PATH_STROKE', opcode: 44, slice: 'caller-owned paths'},
  {unsupported: 'CONIC_GRADIENT', opcode: 45, slice: 'advanced fills'},
  {unsupported: 'FILL_ROUNDED_CORNERS', opcode: 46, slice: 'advanced fills'},
  {unsupported: 'RECT_BORDER', opcode: 47, slice: 'advanced fills'},
  {unsupported: 'NINE_FILTERED', opcode: 48, slice: 'filtered image fills'},
  {unsupported: 'TILE_FILTERED', opcode: 49, slice: 'filtered image fills'}
].map(Object.freeze));
const expectedAsymmetricShadow = Object.freeze({
  unsupported: 'LAYER_SHADOW', opcode: 29, slice: 'asymmetric layer shadows',
  refusalKind: 'asymmetric-layer-shadow'
});

/** Throw unless the registry's refused operations equal the explicit table. */
function checkRegistry(source) {
  const refused = [...source.matchAll(/\b(?:REFUSE|UNSUPPORTED)\("(\w+)"\)/g)].map(match => match[1]);
  if (!/rmgui__native_op_table\[/.test(source)) throw new Error('cannot parse native registry refusals');
  const table = expectedUnsupported.map(entry => entry.unsupported);
  const stale = table.filter(op => !refused.includes(op));
  const missing = refused.filter(op => !table.includes(op));
  if (stale.length || missing.length)
    throw new Error(`expected-refusal table disagrees with native registry: ` +
      `integrated (remove from table)=${stale.join(',') || '-'} ` +
      `undeclared refusals=${missing.join(',') || '-'}`);
  return refused;
}

/** Classify one native frame receipt. meshItems is the core's insertion count
 * for that frame; a presented frame declares exactly one region per insertion.
 * Returns {kind:'supported'} or {kind:'expected-refused', entry}; throws on
 * any refusal outside the G table. */
function classify(info, meshItems, diagnostic) {
  if (!info.refused) {
    if (info.supported === false) throw new Error(`native frame neither supported nor refused ${JSON.stringify(info)}`);
    const regions = info.regions || [];
    if (regions.length !== meshItems)
      throw new Error(`native frame declares ${regions.length} mesh regions for ${meshItems} core insertions`);
    return {kind: 'supported'};
  }
  const name = info.unsupported;
  const radii = info.shadowRadii;
  const asymmetric = name === expectedAsymmetricShadow.unsupported &&
    info.refusalKind === expectedAsymmetricShadow.refusalKind &&
    Array.isArray(radii) && radii.length === 4 &&
    radii.every(value => Number.isInteger(value) && value >= 0) &&
    radii.some(value => value !== radii[0]);
  const expected = asymmetric ? expectedAsymmetricShadow :
    expectedUnsupported.find(item => item.unsupported === name);
  if (!Number.isInteger(info.opcode) || (expected ? expected.opcode : classNames.indexOf(name)) !== info.opcode)
    throw new Error(`native refusal names ${name} but opcode ${info.opcode}`);
  if (!Number.isInteger(info.command) || info.command < 0)
    throw new Error(`native refusal lacks command index ${JSON.stringify(info)}`);
  const entry = expected && (expected.refusalKind ?
    info.refusalKind === expected.refusalKind : info.refusalKind == null) ? expected : null;
  if (!entry) throw new Error(`unexpected native refusal ${name}` +
    `${info.refusalKind == null ? '' : '/' + info.refusalKind} command=${info.command}: ${diagnostic}`);
  return {kind: 'expected-refused', entry};
}

function members(lo, hi) {
  const out = [];
  for (let i = 0; i < 64; ++i) if (((i < 32 ? lo >>> i : hi >>> (i - 32)) & 1) !== 0) out.push(i);
  if (out.some(i => i >= classNames.length)) throw new Error(`provenance names unknown class ${lo},${hi}`);
  return out;
}
/* Only the final contributing writer chooses a pixel's policy; the contributor,
 * edge and source-alpha census remains available for validating provenance.
 * Pixel-art/EXACT and integer glyph writers never inherit an earlier AA band. */
function governing(set) {
  const writer = set.writerTag & 255;
  if (!writer) {
    if (set.writerTag || set.contrib.length || set.edge.length || set.translucent.length)
      throw new Error('untouched provenance contains contributing commands');
    return {op: REPLACE, edge: false, translucent: false, untouched: true};
  }
  const op = writer - 1;
  if (op >= metrics.classes.length || !set.contrib.includes(op))
    throw new Error(`provenance final writer ${writer} is not a contributing class`);
  if ((set.writerTag & 2048) && !(set.writerTag & 1024))
    throw new Error('provenance final OVER after mesh lacks a mesh insertion epoch');
  const visibleEdge = !!(set.writerTag & 256), ownTranslucent = !!(set.writerTag & 512);
  if ((visibleEdge && !set.edge.length) || (ownTranslucent && !set.translucent.includes(op)))
    throw new Error(`provenance final-writer flags outside the census for class ${op}`);
  const geometric = ['AA', 'LEGACY', 'SAMPLED', 'EFFECT', 'RELIEF'].includes(metrics.classes[op].policy);
  return {op, edge: geometric && visibleEdge, translucent: ownTranslucent, untouched: false};
}

/** Decode host provenance {width,height,sets}: contributor, edge, source-alpha
 * lo/hi pairs and writerTag (low8 opcode+1, bit8 unoccluded reference edge,
 * bit9 final source translucency, bit10 preceding mesh insertion epoch, bit11
 * final OVER after that insertion; zero untouched). uint16 indices are little-endian. */
function provenanceGroups(provenance, indexBytes) {
  const {width, height, sets} = provenance;
  if (!Number.isInteger(width) || !Number.isInteger(height) || width <= 0 || height <= 0 ||
      indexBytes.length !== width * height * 2)
    throw new Error('truncated native provenance map');
  if (!Array.isArray(sets) || !sets.length || sets.length > 65536 ||
      !sets.every(set => set.length === 7 && set.every(n => Number.isInteger(n) && n >= 0 && n <= 0xffffffff) &&
        (set[6] & ~4095) === 0 && (set[6] & 255) <= classNames.length))
    throw new Error('malformed native provenance table');
  const keys = new Map(), groups = [];
  const setGroup = sets.map(([cLo, cHi, eLo, eHi, tLo, tHi, writerTag]) => {
    const set = {contrib: members(cLo, cHi), edge: members(eLo, eHi), translucent: members(tLo, tHi), writerTag};
    if (!set.edge.every(op => set.contrib.includes(op)) || !set.translucent.every(op => set.contrib.includes(op)))
      throw new Error(`provenance edge/translucent bits outside contributors ${[cLo, cHi, eLo, eHi, tLo, tHi]}`);
    const g = governing(set);
    const key = g.untouched ? 'UNTOUCHED' : `${classNames[g.op]}${g.translucent ? '+translucent' : ''}`;
    if (!keys.has(key)) {
      keys.set(key, groups.length);
      groups.push({key, op: g.op, translucent: g.translucent, untouched: g.untouched,
        pixels: 0, edgePixels: 0, box: [width, height, -1, -1]});
    }
    return {group: keys.get(key), edge: g.edge, meshEpoch: !!(writerTag & 1024),
      finalOverAfterMesh: !!(writerTag & 2048)};
  });
  const group = new Uint16Array(width * height), edge = new Uint8Array(width * height);
  const meshEpoch = new Uint8Array(width * height), finalOverAfterMesh = new Uint8Array(width * height);
  for (let p = 0; p < group.length; ++p) {
    const k = indexBytes[2 * p] | indexBytes[2 * p + 1] << 8;
    if (k >= setGroup.length) throw new Error(`provenance index ${k} outside its table at pixel ${p}`);
    const s = setGroup[k], g = groups[s.group], x = p % width, y = (p - x) / width;
    group[p] = s.group; edge[p] = s.edge ? 1 : 0;
    meshEpoch[p] = s.meshEpoch ? 1 : 0; finalOverAfterMesh[p] = s.finalOverAfterMesh ? 1 : 0;
    ++g.pixels; if (s.edge) ++g.edgePixels;
    g.box[0] = Math.min(g.box[0], x); g.box[1] = Math.min(g.box[1], y);
    g.box[2] = Math.max(g.box[2], x); g.box[3] = Math.max(g.box[3], y);
  }
  return {width, height, group, edge, meshEpoch, finalOverAfterMesh, groups, censusSets: sets, censusIndex: indexBytes};
}

/** Check saved opaque overlay pixels in a bounded region. Only reference final
 * OVER-after-mesh provenance selects the hardware max/MAE row; other opaque
 * overlay pixels retain max1. Returns measured limits/margins and acceptance;
 * throws when image/map extents, region bounds or saved alpha length differ. */
function checkOverlay(reference, candidate, prov, region, overlayAlpha) {
  const {x, y, w, h} = region, pixels = reference.width * reference.height;
  if (reference.width !== candidate.width || reference.height !== candidate.height ||
      reference.width !== prov.width || reference.height !== prov.height ||
      !prov.finalOverAfterMesh || prov.finalOverAfterMesh.length !== pixels ||
      reference.rgba.length !== pixels * 4 || candidate.rgba.length !== pixels * 4 ||
      ![x, y, w, h].every(Number.isInteger) || x < 0 || y < 0 || w <= 0 || h <= 0 ||
      x + w > reference.width || y + h > reference.height || overlayAlpha.length !== w * h)
    throw new Error('native overlay comparison extents differ');
  let opaquePixels = 0, relaxedPixels = 0, strictMax = 0, max = 0, sum = 0;
  for (let yy = 0; yy < h; ++yy) for (let xx = 0; xx < w; ++xx) {
    if (overlayAlpha[yy * w + xx] !== 255) continue;
    const p = (y + yy) * reference.width + x + xx, relaxed = !!prov.finalOverAfterMesh[p];
    ++opaquePixels;
    if (relaxed) ++relaxedPixels;
    for (let c = 0; c < 4; ++c) {
      const delta = Math.abs(reference.rgba[4 * p + c] - candidate.rgba[4 * p + c]);
      if (relaxed) { max = Math.max(max, delta); sum += delta; }
      else strictMax = Math.max(strictMax, delta);
    }
  }
  const mae = relaxedPixels ? sum / (relaxedPixels * 4) : 0;
  const maxLimit = metrics.hardwareTranslucent.interior_max, maeLimit = metrics.hardwareTranslucent.interior_mae;
  return {ok: strictMax <= 1 && max <= maxLimit && mae <= maeLimit,
    opaquePixels, relaxedPixels, strictMax, strictLimit: 1, max, maxLimit, mae, maeLimit,
    strictMargin: 1 - strictMax, maxMargin: maxLimit - max, maeMargin: maeLimit - mae};
}

function crop(image, x0, y0, w, h) {
  const rgba = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; ++y)
    rgba.set(image.rgba.subarray(((y0 + y) * image.width + x0) * 4, ((y0 + y) * image.width + x0 + w) * 4), y * w * 4);
  return {width: w, height: h, stride: w * 4, rgba};
}

/** Fewest pixels a group's low-pass ROI mean averages over: 8x8 device pixels.
 * Smaller groups (the anti-aliased tips of a dropdown chevron are 15 pixels)
 * would otherwise judge one or two vertex pixels by the mean limit instead of
 * their class edge limits; group-wide faults still exceed the mean. */
const FILTERED_SUPPORT = 64;

/** Compare a native candidate with the CPU reference under the frozen J rows.
 * Each provenance group is compared in a crop of its bounding box plus a
 * one-pixel unselected filter apron; only group pixels are selected (EFFECT,
 * or INK for glyphs), so empty space cannot dilute it. Crops enforce their
 * class-local limits, the ROI mean over at least FILTERED_SUPPORT pixels;
 * full-frame aggregate ceilings always run once over
 * the uncropped frame. mask (width*height bytes, nonzero = mesh insertion
 * pixel judged by the bounded mesh checks instead) removes those pixels from
 * every group and takes them from the reference in the candidate, so neither
 * the full-frame aggregate nor neighbouring low-pass samples see mesh pixels.
 * stopOnFailure ends at the first rejecting group. */
function compareFrame(reference, candidate, prov, stopOnFailure = false, mask = null) {
  if (reference.width !== candidate.width || reference.height !== candidate.height ||
      reference.width !== prov.width || reference.height !== prov.height ||
      (mask && mask.length !== prov.width * prov.height))
    throw new Error(`native comparison extents differ ${reference.width}x${reference.height}/` +
      `${candidate.width}x${candidate.height}/${prov.width}x${prov.height}`);
  const full = image => ({width: image.width, height: image.height, stride: image.width * 4, rgba: image.rgba});
  let outside = candidate;
  if (mask) {
    const rgba = Uint8Array.from(candidate.rgba);
    for (let p = 0; p < mask.length; ++p) if (mask[p]) rgba.set(reference.rgba.subarray(4 * p, 4 * p + 4), 4 * p);
    outside = {width: candidate.width, height: candidate.height, rgba};
  }
  const reports = [];
  const aggregate = metrics.compare(REPLACE, full(reference), full(outside), {roi: {x: 0, y: 0, w: 0, h: 0}});
  reports.push({key: 'FULL-FRAME-AGGREGATE', op: REPLACE, pixels: aggregate.pixels, report: aggregate});
  if (!aggregate.pass && stopOnFailure) return {ok: false, reports};
  for (let id = 0; id < prov.groups.length; ++id) {
    const g = prov.groups[id];
    if (!g.pixels) continue;
    const x0 = Math.max(0, g.box[0] - 1), y0 = Math.max(0, g.box[1] - 1);
    const w = Math.min(prov.width, g.box[2] + 2) - x0, h = Math.min(prov.height, g.box[3] + 2) - y0;
    const regions = new Uint8Array(w * h), own = g.untouched ? UNTOUCHED | EFFECT : g.op === GLYPH ? INK : EFFECT;
    let selected = 0;
    for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) {
      const p = (y0 + y) * prov.width + x0 + x;
      if (prov.group[p] !== id || (mask && mask[p])) continue;
      regions[y * w + x] = own | (prov.edge[p] ? EDGE : 0);
      ++selected;
    }
    // An all-unselected crop would make the comparator select the whole ROI.
    if (!selected) continue;
    const report = metrics.compare(g.op, crop(reference, x0, y0, w, h), crop(outside, x0, y0, w, h),
      {roi: {x: 0, y: 0, w, h}, regions, hardware_translucent: g.translucent, crop: true,
        filtered_support: FILTERED_SUPPORT});
    reports.push({key: g.key, op: g.op, pixels: selected, edgePixels: g.edgePixels, box: [x0, y0, w, h], report});
    const samples = [];
    if (!report.pass && prov.censusIndex) {
      for (let y = y0; y < y0 + h && samples.length < 16; ++y)
        for (let x = x0; x < x0 + w && samples.length < 16; ++x) {
          const p = y * prov.width + x;
          if (prov.group[p] !== id || (mask && mask[p])) continue;
          const error = Math.max(...[0,1,2,3].map(c => Math.abs(reference.rgba[4*p+c]-candidate.rgba[4*p+c])));
          if (error <= report.failed_threshold || (report.failed_metric.startsWith('interior_') && prov.edge[p])) continue;
          const k = prov.censusIndex[2*p] | prov.censusIndex[2*p+1] << 8;
          const set = prov.censusSets[k];
          samples.push({x,y,error,reference:[...reference.rgba.subarray(4*p,4*p+4)],
            candidate:[...candidate.rgba.subarray(4*p,4*p+4)],writerTag:set[6],
            contributors:members(set[0],set[1]).map(op=>classNames[op]),
            referenceEdges:members(set[2],set[3]).map(op=>classNames[op])});
        }
    }
    reports[reports.length-1].samples = samples;
    if (!report.pass && stopOnFailure) break;
  }
  return {ok: reports.every(entry => entry.report.pass), reports};
}

/** True when two equal-extent RGBA images agree byte-for-byte outside mask. */
function equalOutside(a, b, mask) {
  if (a.width !== b.width || a.height !== b.height) return false;
  for (let p = 0; p < a.width * a.height; ++p) {
    if (mask && mask[p]) continue;
    for (let c = 0; c < 4; ++c) if (a.rgba[4 * p + c] !== b.rgba[4 * p + c]) return false;
  }
  return true;
}

/** One line per failing group, J report JSON included. */
function failureText(label, result) {
  return result.reports.filter(entry => !entry.report.pass).map(entry =>
    `${label}: group=${entry.key} pixels=${entry.pixels} edge=${entry.edgePixels ?? 0} ` +
    `box=${entry.box ? entry.box.join(',') : 'full'} ${metrics.reportLine(entry.op, entry.report)}`).join('\n');
}

/** Candidate equal to `base` except inside rect, where `mutated` pixels are used. */
function splice(base, mutated, rect) {
  const rgba = Buffer.from(base.rgba);
  for (let y = Math.max(0, rect.y); y < Math.min(base.height, rect.y + rect.h); ++y) {
    const x0 = Math.max(0, rect.x), x1 = Math.min(base.width, rect.x + rect.w);
    if (x1 > x0) mutated.rgba.copy(rgba, (y * base.width + x0) * 4, (y * base.width + x0) * 4, (y * base.width + x1) * 4);
  }
  return {width: base.width, height: base.height, rgba};
}

/** Recorded-stream controls [gpuControl mode, name, fixture]. Drop mutates the
 * page stream and must be rejected on at least one passing page per scale.
 * Fixture controls inject two saturated translucent overlapping AA_POLYGON
 * quads; fixtureBaseline injects them unmutated and must pass against the
 * host's pre-mutation CPU replay, then swap/wrong-blend must be rejected on
 * every passing page. */
const controls = Object.freeze([[1, 'drop-command', false], [3, 'swap-saturated-overlap', true],
  [4, 'wrong-blend', true]]);
const fixtureBaseline = 5;

module.exports = Object.freeze({expectedUnsupported, checkRegistry, classify,
  provenanceGroups, checkOverlay, compareFrame, equalOutside, failureText, splice, controls, fixtureBaseline});
