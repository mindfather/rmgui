'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {spawn} = require('node:child_process');
const readline = require('node:readline');
const metrics = require('./native_metrics.cjs');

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
    'crop-full-frame-filter-still-rejects']) {
    assert(names.has(name), `missing synthetic agreement case ${name}`);
  }
  const controls = new Set();
  for (const name of names) {
    const match = /^control-(.+)-[12]x-[01]-[012]$/.exec(name);
    if (match) controls.add(match[1]);
  }
  assert.equal(controls.size, 19, 'agreement must exercise all 19 manufactured controls');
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


async function main() {
  const [binary, header = path.join(__dirname, 'native_tolerances.h'), ...extra] = process.argv.slice(2);
  assert(binary && !extra.length,
    'usage: node tests/native_metrics_agreement.cjs SELFTEST_BINARY [NATIVE_TOLERANCES_HEADER]');
  checkTable(header);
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
      const report = metrics.compare(entry.class, entry.reference, entry.candidate, entry.meta);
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
