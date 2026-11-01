'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {spawn} = require('node:child_process');
const readline = require('node:readline');
const metrics = require('./native_metrics.cjs');
const showcase = require('./native_showcase.cjs');

const reportKeys = (`class pass failed_metric failed_value failed_threshold rounded_contract max_channel percent_gt
  max_error mae filtered_mae filtered_alpha_mae interior_max interior_mae interior_percent_gt8
  interior_percent_gt16 edge_max edge_mae edge_percent_gt64 legacy_edge_max legacy_edge_mae
  roi_filtered_mae alpha_interior_max boundary_displacement coverage_error_percent coverage_error_pixels
  coverage_disagreement_percent coverage_disagreement_pixels centroid_shift alpha_energy_error_percent
  ink_mae ink_max reference_alpha_energy candidate_alpha_energy reference_alpha_max candidate_alpha_max
  locked_max untouched_max omitted_support fractional_pixels colored_fringe pixels interior_pixels
  edge_pixels legacy_edge_pixels ink_pixels effect_pixels`).split(/\s+/).sort();

function checkTable(header) {
  const text = fs.readFileSync(header, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');
  const limits = new Map([...text.matchAll(/^#define NATIVE_LIMIT_(\w+)\s+([^\n]+)/gm)]
    .map(([, policy, values]) => [policy, values.split(',').map(Number)]));
  const table = /native_tolerances\[NATIVE_CLASS_COUNT\]\s*=\s*\{([\s\S]*?)\};/.exec(text);
  assert(table, 'cannot parse native tolerance table');
  const rows = [...table[1].matchAll(
    /NATIVE_ROW\((\w+),(\w+)\)|\{\s*"(\w+)"\s*,\s*NATIVE_(\w+)\s*,([^}]+)\}/g
  )].map(([, macroName, macroPolicy, explicitName, explicitPolicy, explicitValues]) => {
      const name = macroName || explicitName, policy = macroPolicy || explicitPolicy;
      const values = explicitValues ? explicitValues.split(',').map(Number) : limits.get(policy);
      assert(values && values.length === metrics.limitFields.length && values.every(Number.isFinite),
        `invalid native limits for ${policy}`);
      return Object.fromEntries([['name', name], ['policy', policy],
        ...metrics.limitFields.map((field, index) => [field, values[index]])]);
    });
  assert.deepEqual(metrics.classes, rows, 'browser class table differs from frozen C thresholds');
  const hardware = /native_hardware_translucent\s*=\s*\{\s*([^,]+),([^}]+)\}/.exec(text);
  assert(hardware, 'cannot parse hardware translucent interior row');
  assert.deepEqual(metrics.hardwareTranslucent,
    {interior_max: Number(hardware[1]), interior_mae: Number(hardware[2])},
    'browser hardware translucent row differs from C thresholds');
  const enumeration = /typedef enum\s*\{([^}]*NATIVE_CLASS_COUNT[^}]*)\}\s*native_class/.exec(text);
  assert(enumeration, 'cannot parse native class enumeration');
  const names = [...enumeration[1].matchAll(/\bNATIVE_(\w+)\b/g)]
    .map(([, name]) => name).filter(name => name !== 'CLASS_COUNT');
  assert.deepEqual(rows.map(row => row.name), names, 'native class table differs from C enum');
}

function agreement(actual, expected, label) {
  assert.equal(typeof actual, typeof expected, `${label}: type differs`);
  if (typeof expected === 'number') {
    assert(Number.isFinite(expected) && Number.isFinite(actual), `${label}: nonfinite metric`);
    assert(Math.abs(actual - expected) <= 1e-9,
      `${label}: JS ${actual}, C ${expected}`);
  } else if (Array.isArray(expected)) {
    assert(Array.isArray(actual), `${label}: expected array`);
    assert.equal(actual.length, expected.length, `${label}: array length differs`);
    expected.forEach((value, index) => agreement(actual[index], value, `${label}[${index}]`));
  } else if (expected !== null && typeof expected === 'object') {
    assert.deepEqual(Object.keys(actual).sort(), Object.keys(expected).sort(), `${label}: fields differ`);
    for (const key of Object.keys(expected)) agreement(actual[key], expected[key], `${label}.${key}`);
  } else {
    assert.equal(actual, expected, `${label}: value differs`);
  }
}

function decodeBytes(value, label) {
  if (typeof value !== 'string') return value;
  assert(/^(?:[0-9a-f]{2})*$/.test(value), `${label}: invalid hexadecimal bytes`);
  return new Uint8Array(Buffer.from(value, 'hex'));
}

function decodeCase(entry, label) {
  for (const field of ['reference', 'candidate']) {
    entry[field].rgba = decodeBytes(entry[field].rgba, `${label}.${field}.rgba`);
  }
  if (entry.meta) {
    for (const field of ['regions', 'reference_coverage', 'candidate_coverage']) {
      entry.meta[field] = decodeBytes(entry.meta[field], `${label}.meta.${field}`);
    }
  }
}
function checkCoverage(names) {
  for (const name of ['one-pixel-self', 'alpha-only', 'saturated', 'empty-roi', 'zero-image',
    'invalid-dimensions', 'invalid-roi', 'filter-impulse', 'field-max-plus-one',
    'tiny-coverage-alternative', 'locked-pixel', 'effect-centroid-one-pixel', 'effect-empty-support',
    'exact-mae-at-limit', 'exact-mae-over-limit', 'effect-support-balanced-energy',
    'empty-roi-nondilution', 'strict-percent-thresholds', 'sigma-zero-copy',
    'hardware-translucent-at-limit', 'hardware-translucent-over-limit',
    'hardware-row-never-relaxes-replace', 'opaque-source-retains-frozen-row',
    'hardware-translucent-max-plus-one', 'line-filtered-roi-at-five',
    'rounded-filtered-roi-stays-three', 'line-filtered-roi-over-five',
    'line-no-aa-still-rejected', 'crop-full-frame-still-rejects',
    'crop-class-local-pass', 'crop-class-local-corruption',
    'crop-full-frame-filter-still-rejects',
    'rounded-cpu-filtered-roi-at-three', 'rounded-aa-rejects-legacy-roi-three',
    'rounded-default-contract', 'rounded-invalid-contract--1', 'rounded-invalid-contract-2',
    'rounded-aa-no-fractional', 'rounded-aa-lock-at', 'rounded-aa-lock-over', 'rounded-aa-clip-leak',
    'rounded-aa-preserves-aggregate-filter', 'rounded-aa-preserves-aggregate-mae',
    ...['interior-max', 'interior-mae', 'edge-max', 'edge-mae', 'edge-percent',
      'filtered-roi', 'boundary', 'coverage-percent', 'coverage-pixel']
      .flatMap(gate => [`rounded-aa-${gate}-at`, `rounded-aa-${gate}-over`]),
    ...metrics.classes.filter(row => row.name !== 'ROUNDED')
      .map(row => `rounded-aa-forbidden-${row.name}`),
    'support-alpha-one-balanced-quantization', 'support-alpha-two-compensated-energy',
    'support-alpha-two-uncompensated', 'effect-exact-alpha-one-omitted',
    'effect-exact-alpha-one-raised', 'effect-opaque-root-exact-standalone',
    'effect-one-code-bar-shift', 'effect-one-code-disappearance', 'effect-one-code-appearance',
    'effect-two-code-disappearance', 'effect-two-code-appearance',
    'effect-two-code-bar-shift', 'effect-peak-three-shift', 'effect-peak-three-doubling',
    ...metrics.classes.filter(row => row.policy === 'EFFECT').flatMap(row =>
      [4, 32].map(area => `effect-one-code-falloff-${area}-${row.name}`))]) {
    assert(names.has(name), `missing synthetic agreement case ${name}`);
  }
  const controls = new Set();
  for (const name of names) {
    const match = /^control-(.+)-[12]x-[01]-[012]$/.exec(name);
    if (match) controls.add(match[1]);
  }
  const prefixes = [
    ...metrics.classes.flatMap(row => [`self-${row.name}`, `legal-${row.name}`]),
    ...[...controls].map(name => `control-${name}`)
  ];
  for (const prefix of prefixes) for (const scale of [1, 2]) {
    for (const opaque of [0, 1]) for (const variant of [0, 1, 2]) {
      const name = `${prefix}-${scale}x-${opaque}-${variant}`;
      assert(names.has(name), `missing agreement fixture ${name}`);
    }
  }
}

function checkRoundedReferenceContract() {
  const reference = {width: 4, height: 1, stride: 16, rgba: new Uint8Array(16).fill(100)};
  const candidate = {...reference, rgba: new Uint8Array(16).fill(103)};
  const meta = {roi: {x: 0, y: 0, w: 4, h: 1}, regions: new Uint8Array(4).fill(1),
    reference_coverage: new Uint8Array(4).fill(128),
    candidate_coverage: new Uint8Array(4).fill(128), crop: 1};
  const legacy = metrics.compare('ROUNDED', reference, candidate, meta);
  assert(legacy.pass && legacy.roi_filtered_mae === 3);
  assert.equal(legacy.rounded_contract, 'cpu-public-api');
  assert.deepEqual(metrics.compare('ROUNDED', reference, candidate,
    {...meta, reference_contract: 0}), legacy, 'missing provenance must default to CPU reference');
  const aa = metrics.compare('ROUNDED', reference, candidate, {...meta, reference_contract: 1});
  assert(!aa.pass && aa.failed_metric === 'roi_filtered_mae' && aa.failed_threshold === 2);
  assert.equal(aa.rounded_contract, 'display-rounded-aa-v1');
  for (const reference_contract of [-1, 2, null, '1', true, NaN]) {
    const report = metrics.compare('ROUNDED', reference, candidate, {...meta, reference_contract});
    assert.equal(report.failed_metric, 'invalid_input', `malformed contract ${reference_contract}`);
    assert.equal(report.rounded_contract, null);
  }
}

function checkOverlayPolicy() {
  const reference = {width: 4, height: 1, rgba: Buffer.from([100,100,100,255,100,100,100,255,
    100,100,100,255,100,100,100,255])};
  const region = {x: 0, y: 0, w: 4, h: 1}, alpha = Uint8Array.of(255,255,255,255);
  const census = tag => [2,0,0,0,0,0,2 | tag];
  const decode = (sets, indices = Buffer.alloc(8)) => showcase.provenanceGroups(
    {width: 4, height: 1, sets}, indices);
  const selected = decode([census(1024 | 2048)]);
  assert.deepEqual([...selected.meshEpoch], [1,1,1,1]);
  assert.deepEqual([...selected.finalOverAfterMesh], [1,1,1,1]);
  const candidate = deltas => {
    const rgba = Buffer.from(reference.rgba);
    for (const [offset, delta] of deltas) rgba[offset] += delta;
    return {...reference, rgba};
  };
  const atLimit = candidate([[0,2],[4,2],[8,2],[12,2]]);
  const allowed = showcase.checkOverlay(reference, atLimit, selected, region, alpha);
  assert(allowed.ok && allowed.max === 2 && allowed.mae === .50, 'overlay hardware row at limit rejected');
  assert(!showcase.checkOverlay(reference, candidate([[0,3]]), selected, region, alpha).ok,
    'overlay max3 accepted');
  assert(!showcase.checkOverlay(reference, atLimit, decode([census(1024)]), region, alpha).ok,
    'mesh insertion epoch alone relaxed an overlay writer');
  assert(!showcase.checkOverlay(reference, atLimit, decode([census(0)]), region, alpha).ok,
    'ordinary opaque overlay inherited the hardware row');
  const mixed = decode([census(1024 | 2048), census(0)], Buffer.from([1,0,0,0,0,0,0,0]));
  assert(!showcase.checkOverlay(reference, candidate([[0,2]]), mixed, region, alpha).ok,
    'unselected provenance pixel inherited another pixel hardware row');
  const overMean = candidate([[0,2],[1,2],[4,2],[8,2],[12,2]]);
  assert(!showcase.checkOverlay(reference, overMean, selected, region, alpha).ok,
    'overlay RGBA MAE above .50 accepted');
  assert(!showcase.checkOverlay(reference, candidate([[0,2],[1,2]]), selected,
    {x: 0, y: 0, w: 1, h: 1}, Uint8Array.of(255)).ok,
  'overlay local mean diluted by pixels outside its region');
  assert(showcase.checkOverlay(reference, candidate([[0,1]]), decode([census(0)]), region, alpha).ok,
    'ordinary opaque overlay max1 rejected');
  const old = decode([[2,0,2,0,2,0,2 | 256 | 512]]);
  assert(old.groups[0].translucent && old.censusSets[0][6] === (2 | 256 | 512),
    'additive mesh flags changed the existing writer census');
  assert.throws(() => decode([census(2048)]), /lacks a mesh insertion epoch/);
  assert.throws(() => decode([census(4096)]), /malformed native provenance table/);
  assert.throws(() => decode([[0,0,0,0,0,0,1024]]), /untouched provenance/);
  assert.throws(() => decode([[2,0,0,0,0,0,2 | 512]]), /outside the census/);
  console.log('native overlay policy: max2/MAE .50 selected only; max3, wrong provenance and excess local mean reject');
}


async function main() {
  const [binary, header = path.join(__dirname, 'native_tolerances.h'), ...extra] = process.argv.slice(2);
  assert(binary && !extra.length,
    'usage: node tests/native_metrics_agreement.cjs SELFTEST_BINARY [NATIVE_TOLERANCES_HEADER]');
  checkTable(header);
  checkOverlayPolicy();
  checkRoundedReferenceContract();
  const child = spawn(path.resolve(binary), ['--agreement'], {stdio: ['ignore', 'pipe', 'inherit']});
  const completion = new Promise((resolve, reject) => {
    child.once('error', reject);
    child.once('exit', (code, signal) => resolve({code, signal}));
  });
  // Keep rejection observed while consuming stdout; spawn errors precede exit.
  completion.catch(() => {});
  let count = 0;
  const names = new Set();
  try {
    for await (const line of readline.createInterface({input: child.stdout, crlfDelay: Infinity})) {
      if (!line.trim()) continue;
      const entry = JSON.parse(line);
      const label = `${entry.name || entry.class || 'case'}#${count + 1}`;
      assert(entry.reference && entry.candidate && entry.report, `${label}: incomplete agreement case`);
      assert(typeof entry.name === 'string' && !names.has(entry.name), `${label}: missing/duplicate case name`);
      names.add(entry.name);
      decodeCase(entry, label);
      assert.deepEqual(Object.keys(entry.report).sort(), reportKeys, `${label}: report contract changed`);
      if (/^effect-(?:exact-alpha-one-|opaque-root-exact-standalone)/.test(entry.name)) {
        assert.equal(entry.meta.regions[4], metrics.COVERAGE_EXACT | 4,
          `${label}: reference-authored exact provenance lost in metadata`);
      }
      if (/^(?:(?:self|legal)-ROUNDED|control-no-aa-rounded)-/.test(entry.name)) {
        assert.equal(entry.meta.reference_contract, 1,
          `${label}: rounded fixture producer must author the independent AA contract`);
      }
      if (['rounded-filtered-roi-stays-three', 'rounded-cpu-filtered-roi-at-three'].includes(entry.name)) {
        assert.equal(entry.meta.reference_contract, 0,
          `${label}: explicit CPU reference producer must retain the CPU contract`);
      }
      const report = metrics.compare(entry.class, entry.reference, entry.candidate, entry.meta);
      const expectedRoundedContract = entry.report.failed_metric === 'invalid_input' ||
        metrics.classes[entry.class]?.name !== 'ROUNDED' ? null :
        entry.meta?.reference_contract === 1 ? 'display-rounded-aa-v1' : 'cpu-public-api';
      assert.equal(entry.report.rounded_contract, expectedRoundedContract,
        `${label}: rounded report must identify reference provenance`);
      agreement(report, entry.report, label);
      agreement(JSON.parse(metrics.reportLine(entry.class, report)), entry.report, `${label}.reportLine`);
      if (/^(?:self|legal)-/.test(entry.name)) assert(report.pass, `${label}: legal image rejected`);
      if (entry.name.startsWith('control-')) assert(!report.pass, `${label}: manufactured fault accepted`);
      ++count;
    }
    const {code, signal} = await completion;
    assert.equal(signal, null, `native agreement producer terminated by ${signal}`);
    assert.equal(code, 0, `native agreement producer exited ${code}`);
    checkCoverage(names);
    console.log(`native C/JS metric agreement: ${count} cases; frozen class table identical`);
  } catch (error) {
    if (child.exitCode === null && child.signalCode === null) child.kill();
    await completion.catch(() => {});
    throw error;
  }
}

main().catch(error => {
  console.error(error.stack || error.message);
  process.exitCode = 1;
});
