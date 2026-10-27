'use strict';

const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const crypto = require('node:crypto');
const zlib = require('node:zlib');
const {spawn} = require('node:child_process');
const assert = require('node:assert/strict');
const [site, chromium, header, toleranceHeader, mode] = process.argv.slice(2);
assert(mode === undefined || mode === '--pool-first-entry' || mode === '--native',
  'usage: gpu_showcase.cjs site chromium header toleranceHeader [--pool-first-entry|--native]');
// Strict globe interiors exclude only CPU owning-triangle edges within the
// reported raster-grid unit plus floating projection epsilon (1/16px at 4 bits).
// This reference-only geometry mask never sees GPU pixels. The 48k-triangle
// globe at 84px has 160/444 (36.04%) reference-flat samples near true microedges.
// Legacy globes exclude at most 50%. Period-shell insertions additionally budget
// their 5x5 flat-sample stencil's three-pixel rim footprint, but never every
// candidate. All pixels still participate in global-MAE/silhouette checks.
// Strict .1 on the remainder rejects omit/flip/shift/texture; wrong underlay fails global MAE.
// Native globes with fewer than 32 reference-flat candidates use the unchanged
// whole-region bounds plus same-size omit/flip/shift/texture controls instead.
// One run directory holds all scratch: logs, failure receipts, selected
// screenshots and contact sheets. Chromium profiles are removed at exit.
const root = path.join(require('node:os').tmpdir(), 'show-replay');
fs.mkdirSync(root, {recursive: true});
const work = fs.mkdtempSync(path.join(root, 'run-'));
const sheets = path.join(work, 'sheets');
fs.mkdirSync(sheets);
const declarations = [...fs.readFileSync(header, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '').matchAll(
  /(?:^|\n)\s*([\w\s*]+?)\s*\b(rmgui_showcase_\w+)\s*\(([^)]*)\)\s*;/g
)].map(([, result, name, args]) => ({result: result.trim(), name, args: args.trim()}));
assert(declarations.length > 100, 'cannot enumerate showcase header exports');
const labels = 'BUTTON DROPDOWN SLIDER CHOICE TEXT_FIELD TAB WINDOW CONTEXT_MENU CHARTS DOCKING IMAGES SCROLL OVERLAY PROGRESS SKINS KERNEL DRAW TEXT LAYOUT MOTION EFFECTS BACKDROPS ABOUT TASKBAR'.split(' ');
const captures = new Set('BUTTON TEXT_FIELD WINDOW CHARTS DOCKING IMAGES TEXT ABOUT TASKBAR'.split(' '));
const failures = [];
function check(condition, message) { assert(condition, message); }
function same(a, b, message) { assert.deepEqual(a, b, message); }
// Original forty replay opcodes, then TOL_PAINTER..TOL_EXACT. Native-only
// opcodes do not name exact classes; the GPU host's class map uses these indices.
const tolerance = (() => {
  const text = fs.readFileSync(toleranceHeader, 'utf8');
  const table = /tolerances\[\]\s*=\s*\{([\s\S]*?)\n\};/.exec(text);
  const extra = /enum\s*\{\s*(TOL_PAINTER\s*=\s*RMGUI_CMD_TILE_SHADE\s*\+\s*1[^}]*)\}/.exec(text);
  check(table && extra, 'cannot parse shared GPU replay tolerance header');
  const rows = [...table[1].matchAll(/\{\s*(\d+)\s*,\s*([\d.]+)\s*\}\s*,\s*\/\*\s*([^*]*?)\s*\*\//g)]
    .map(([, maximum, mean, name]) => ({maximum: +maximum, mean: +mean, name: name.split(/[,:]/)[0].trim()}));
  const names = extra[1].split(',').map(name => /\w+/.exec(name)[0]);
  check(rows.length === 40 + names.length && rows[39].name === 'tile-shade' &&
    names[names.length - 1] === 'TOL_EXACT' &&
    rows[0].name === 'replace' && rows[0].maximum === 0 && rows[0].mean === 0,
    'shared tolerance table does not match its class enum');
  return {rows};
})();
/* Per-pixel bound from the oracle recording's class set: every command that
 * touched the pixel since the last opaque rectangular overwrite. Exact-only
 * regions stay exact; overlapping classes never gain a wider blanket bound. */
function setTolerance(lo, hi) {
  const members = [];
  for (let i = 0; i < 64; ++i) if (((i < 32 ? lo >>> i : hi >>> (i - 32)) & 1) !== 0) members.push(i);
  check(members.every(i => i < tolerance.rows.length), `replay class set ${lo},${hi} names an unknown tolerance class`);
  if (!members.length) return {name: 'uncovered', members, limitMax: 0, limitMean: 0};
  let limitMax = 0, limitMean = 0;
  for (const i of members) {
    limitMax = Math.max(limitMax, tolerance.rows[i].maximum);
    limitMean = Math.max(limitMean, tolerance.rows[i].mean);
  }
  return {name: members.map(i => tolerance.rows[i].name).join('+'), members, limitMax, limitMean};
}
/* Class-aware CPU/GPU comparison outside takeover masks. Each class region's
 * mean is its channel-error sum divided by its own covered channels.
 * status: 0 equal, 1 within bound, 2 exceeding, 3 masked. */
function classParity(cpu, gpu, classes, mask) {
  same([classes.width, classes.height], [cpu.width, cpu.height], 'replay class map does not cover the canvas');
  const sets = classes.sets.map(([lo, hi]) => ({...setTolerance(lo, hi), pixels: 0, exceeding: 0, max: [0, 0, 0, 0], sum: 0, first: ''}));
  const status = new Uint8Array(cpu.width * cpu.height);
  let maximum = 0;
  for (let p = 0; p < status.length; ++p) {
    if (mask[p]) { status[p] = 3; continue; }
    const k = classes.index[p];
    check(k < sets.length, `replay class index ${k} outside its class table at pixel ${p}`);
    const s = sets[k];
    let delta = 0;
    ++s.pixels;
    for (let c = 0; c < 4; ++c) {
      const d = Math.abs(cpu.rgba[p*4+c] - gpu.rgba[p*4+c]);
      s.max[c] = Math.max(s.max[c], d); s.sum += d; delta = Math.max(delta, d);
    }
    maximum = Math.max(maximum, delta);
    if (delta > s.limitMax) {
      status[p] = 2;
      if (!s.exceeding++) s.first = `${p % cpu.width},${Math.floor(p / cpu.width)} CPU=${[...cpu.rgba.subarray(p*4, p*4+4)]} GPU=${[...gpu.rgba.subarray(p*4, p*4+4)]}`;
    } else if (delta) status[p] = 1;
  }
  const used = sets.filter(s => s.pixels).map(({sum, ...s}) =>
    ({...s, mean: sum / (s.pixels * 4), ok: !s.exceeding && sum / (s.pixels * 4) <= s.limitMean}));
  return {ok: used.every(s => s.ok), sets: used, status, maximum};
}
function parityFailure(label, parity) {
  return `${label}: replay class parity failed: ` + parity.sets.filter(s => !s.ok).map(s =>
    `class=${s.name} pixels=${s.pixels} exceeding=${s.exceeding} max_rgba=${s.max} limit_max=${s.limitMax} ` +
    `mean=${s.mean.toFixed(6)} limit_mean=${s.limitMean} first=${s.first}`).join('; ');
}
function takeoverMask(width, height, regions) {
  const mask = Buffer.alloc(width * height);
  for (const r of regions) for (let y = r.y; y < r.y + r.h; ++y) mask.fill(1, y*width + r.x, y*width + r.x + r.w);
  return mask;
}
const crcTable = Array.from({length: 256}, (_, n) => {
  for (let k = 0; k < 8; ++k) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1;
  return n >>> 0;
});
function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = crcTable[(c ^ b) & 255] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function encodePNG(width, height, rgba) {
  const raw = Buffer.alloc((width*4 + 1) * height);
  for (let y = 0; y < height; ++y) rgba.copy(raw, y*(width*4 + 1) + 1, y*width*4, (y + 1)*width*4);
  const chunk = (type, data) => {
    const out = Buffer.alloc(data.length + 12);
    out.writeUInt32BE(data.length, 0); out.write(type, 4, 'ascii'); data.copy(out, 8);
    out.writeUInt32BE(crc32(out.subarray(4, 8 + data.length)), 8 + data.length);
    return out;
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0); ihdr.writeUInt32BE(height, 4); ihdr[8] = 8; ihdr[9] = 6;
  return Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]), chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
const THUMB = 4;
function thumbnail(image) {
  const width = Math.floor(image.width / THUMB), height = Math.floor(image.height / THUMB);
  const rgba = Buffer.alloc(width * height * 4, 255);
  for (let y = 0; y < height; ++y) for (let x = 0; x < width; ++x) for (let c = 0; c < 3; ++c) {
    let sum = 0;
    for (let dy = 0; dy < THUMB; ++dy) for (let dx = 0; dx < THUMB; ++dx)
      sum += image.rgba[((y*THUMB + dy)*image.width + x*THUMB + dx)*4 + c];
    rgba[(y*width + x)*4 + c] = Math.round(sum / (THUMB * THUMB));
  }
  return {width, height, rgba};
}
// Worst status per block: black equal, blue within class bound, red exceeding, olive masked takeover.
const statusColors = [[0,0,0], [60,110,220], [255,40,40], [90,90,40]];
function statusThumbnail(status, imageWidth, imageHeight) {
  const width = Math.floor(imageWidth / THUMB), height = Math.floor(imageHeight / THUMB);
  const rgba = Buffer.alloc(width * height * 4, 255);
  for (let y = 0; y < height; ++y) for (let x = 0; x < width; ++x) {
    let worst = 0;
    for (let dy = 0; dy < THUMB; ++dy) for (let dx = 0; dx < THUMB; ++dx) {
      const s = status[(y*THUMB + dy)*imageWidth + x*THUMB + dx];
      if (s === 2 || (s > worst && worst !== 2)) worst = s;
    }
    for (let c = 0; c < 3; ++c) rgba[(y*width + x)*4 + c] = statusColors[worst][c];
  }
  return {width, height, rgba};
}
// One PNG plus a plain-text index naming each entry's grid cell and tile order.
function writeSheet(name, entries, columns) {
  check(entries.length, `empty contact sheet ${name}`);
  const {width, height} = entries[0].tiles[0], tiles = entries[0].tiles.length, gap = 4;
  const entryWidth = tiles*(width + gap) + gap, entryHeight = height + 2*gap;
  const sheetWidth = columns * entryWidth, sheetHeight = Math.ceil(entries.length / columns) * entryHeight;
  const rgba = Buffer.alloc(sheetWidth * sheetHeight * 4, 48);
  for (let i = 3; i < rgba.length; i += 4) rgba[i] = 255;
  entries.forEach((entry, n) => {
    const ox = (n % columns)*entryWidth + gap, oy = Math.floor(n / columns)*entryHeight + gap;
    check(entry.tiles.length === tiles, `${name} ${entry.label} tile count differs`);
    entry.tiles.forEach((tile, k) => {
      same([tile.width, tile.height], [width, height], `${name} ${entry.label} tile size differs`);
      for (let y = 0; y < height; ++y)
        tile.rgba.copy(rgba, ((oy + y)*sheetWidth + ox + k*(width + gap))*4, y*width*4, (y + 1)*width*4);
    });
  });
  const file = path.join(sheets, name + '.png');
  fs.writeFileSync(file, encodePNG(sheetWidth, sheetHeight, rgba));
  fs.writeFileSync(path.join(sheets, name + '.txt'), entries.map((entry, n) =>
    `${n} row=${Math.floor(n / columns)} column=${n % columns} ${entry.label} tiles=${entry.kinds}`).join('\n') + '\n');
  console.log(`SHEET ${file}: ${entries.length} entries; tiles=${entries[0].kinds}`);
}
const features = new Map();
const requiredFeatures = [...labels.map(label=>'page:'+label),
  'boot:shared-core-renderer','taskbar:bell-hover-drag','keyboard:text-shortcuts-clipboard',
  'pointer:wheel-middle-pan','pointer:context-click','pointer:capture-cancel',
  'presentation:host-cursor','presentation:canvas-core-oracle',
  'settings:scheme','settings:skin','settings:font','settings:sans-serif-font','settings:scale',
  'transport:export-import-roundtrip','authoring:palette-schema-mutation',
  'navigation:page-bank-tabs','pointer:touch','keyboard:composition-contract',
  'navigation:settings-group-tabs','settings:schema-editing','settings:palette',
  'presentation:resize-DPR','host:hotspot-script',
  'taskbar:globe-ink-motion',
  'taskbar:globe-geometry','taskbar:globe-priority','taskbar:globe-containment',
  'taskbar:unplated-skins',
  'taskbar:tray-geometry','taskbar:tray-actions','taskbar:tray-badge',
  'taskbar:tray-priority',
  'pacing:idle','pacing:TASKBAR-idle','renderer:WebGL2-unavailable-visible-fallback',
  'replay:default-none','replay:default-experience','replay:default-lion',
  'replay:settings','replay:taskbar-hover-drag','replay:negative-drop','replay:negative-clip-shift'];
const browsers = [];
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
function record(name, evidence) {
  check(evidence.cpu && evidence.gpu, `unexercised JS feature ${name}`);
  features.set(name, evidence);
}

// Chromium's CDP pipe uses NUL-delimited JSON; no WebSocket package or port is needed.
class Browser {
  constructor(extra, name) {
    this.pending = new Map(); this.serial = 0; this.buffer = ''; this.errors = [];
    this.fileChoosers=[];
    this.downloads=path.join(work,name+'-downloads');fs.mkdirSync(this.downloads);
    this.log = fs.openSync(path.join(work, `${name}-chromium.log`), 'w');
    this.profile = path.join(work, name);
    this.process = spawn(chromium, ['--headless', '--no-sandbox', '--disable-dev-shm-usage',
      '--no-first-run', '--no-default-browser-check', '--remote-debugging-pipe',
      '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
      '--force-device-scale-factor=1', '--hide-scrollbars', '--window-size=1180,760',
      `--user-data-dir=${this.profile}`, ...extra, 'about:blank'],
    {stdio: ['ignore', this.log, this.log, 'pipe', 'pipe']});
    browsers.push(this);
    this.process.on('error', error => this.reject(error));
    this.process.on('exit', (code, signal) => this.reject(new Error(`Chromium exited ${code}/${signal}`)));
    this.process.stdio[4].setEncoding('utf8');
    this.process.stdio[4].on('data', chunk => {
      this.buffer += chunk;
      for (let end; (end = this.buffer.indexOf('\0')) >= 0;) {
        const message = JSON.parse(this.buffer.slice(0, end));
        this.buffer = this.buffer.slice(end + 1);
        if (message.id) {
          const pending = this.pending.get(message.id);
          if (!pending) continue;
          this.pending.delete(message.id); clearTimeout(pending.timer);
          if (message.error) pending.reject(new Error(JSON.stringify(message.error)));
          else pending.resolve(message.result);
        } else if (message.method === 'Runtime.exceptionThrown') {
          this.errors.push(message.params.exceptionDetails);
        } else if (message.method === 'Log.entryAdded' && message.params.entry.level === 'error') {
          this.errors.push(message.params.entry);
        } else if (message.method === 'Runtime.consoleAPICalled' &&
                   ['error', 'assert'].includes(message.params.type)) {
          this.errors.push(message.params);
        } else if(message.method==='Page.fileChooserOpened') {
          this.fileChoosers.push({session:message.sessionId,...message.params});
        }
      }
    });
  }
  reject(error) {
    for (const pending of this.pending.values()) { clearTimeout(pending.timer); pending.reject(error); }
    this.pending.clear();
  }
  send(method, params = {}, sessionId) {
    const id = ++this.serial;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id); reject(new Error(`CDP timeout ${method}`));
      }, 30000);
      this.pending.set(id, {resolve, reject, timer});
      this.process.stdio[3].write(JSON.stringify({id, method, params, sessionId}) + '\0');
    });
  }
  async page(url, {forceNativeInitFailure = false} = {}) {
    const {targetId} = await this.send('Target.createTarget', {url: 'about:blank'});
    const {sessionId} = await this.send('Target.attachToTarget', {targetId, flatten: true});
    const page = new Page(this, sessionId,targetId);
    await page.send('Runtime.enable'); await page.send('Log.enable');
    await page.send('Page.enable');
    await this.send('Browser.grantPermissions',{origin:new URL(url).origin,permissions:['clipboardReadWrite','clipboardSanitizedWrite']});
    await this.send('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:this.downloads});
    await page.send('Page.setInterceptFileChooserDialog',{enabled:true});
    await page.send('Emulation.setDeviceMetricsOverride',
      {width: 1180, height: 760, deviceScaleFactor: 1, mobile: false});
    if(forceNativeInitFailure)await page.send('Page.addScriptToEvaluateOnNewDocument',{source:`
      window.__nativeStartFault={initResults:[],context2DCalls:[]};
      const faultGetContext=HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext=function(type,...args){
        if(type==='2d')window.__nativeStartFault.context2DCalls.push({id:this.id,type});
        return faultGetContext.call(this,type,...args);
      };`});
    await page.send('Page.addScriptToEvaluateOnNewDocument', {source:
      `window.__transports={clipboard:[],downloads:[],blobs:[],chooser:0};
       window.__ratioQueries=[];
       const nativeMatchMedia=window.matchMedia.bind(window);
       window.matchMedia=function(query){const result=nativeMatchMedia(query);
         if(query.includes("resolution:"))window.__ratioQueries.push(result);return result;};
       const nativeClipboard=navigator.clipboard;
       const nativeWrite=nativeClipboard.writeText.bind(nativeClipboard);
       Object.defineProperty(navigator,'clipboard',{value:{
         readText:nativeClipboard.readText.bind(nativeClipboard),
         writeText:function(text){window.__transports.clipboard.push(text);return nativeWrite(text);}}});
       const originalAnchorClick=HTMLAnchorElement.prototype.click;
       HTMLAnchorElement.prototype.click=function(){window.__transports.downloads.push({name:this.download,href:this.href});originalAnchorClick.call(this);};
       const originalCreateURL=URL.createObjectURL;
       URL.createObjectURL=function(blob){blob.text().then(text=>window.__transports.blobs.push(text));return originalCreateURL.call(URL,blob);};
       const originalInputClick=HTMLInputElement.prototype.click;
       HTMLInputElement.prototype.click=function(){if(this.type==='file')window.__transports.chooser++;originalInputClick.call(this);};
       let showcaseFactory;
       Object.defineProperty(window,'createRmguiShowcase',{configurable:true,
         get:function(){return showcaseFactory;},set:function(factory){
           showcaseFactory=function(options){return factory(options).then(function(module){
             window.__showcaseCalls={};
             for(const name of Object.keys(module))if(/^_rmgui_showcase_/.test(name)&&typeof module[name]==='function'){
               let fn=module[name];const key=name.slice(1);window.__showcaseCalls[key]=0;
               const observed=function(...args){
                 ++window.__showcaseCalls[key];
                 const result=fn(...args),fault=window.__nativeStartFault;
                 if(fault&&key==='rmgui_showcase_gpu_init'){
                   fault.initResults.push(result);
                   return -1;
                 }
                 return result;
               };
               Object.defineProperty(module,name,{configurable:true,enumerable:true,
                 get:function(){return observed;},set:function(value){fn=value;}});
             }
             return module;
           });};
         }});`
    });
    await page.send('Page.navigate', {url});
    for (let i = 0; i < 300; ++i) {
      if (await page.eval('!!window.__rmguiShowcase')) return page;
      const error = await page.eval(`(()=>{const e=document.getElementById('rmgui-error')||document.getElementById('rmgui-gpu-error');return e&&!e.hidden?e.textContent:''})()`);
      if (error && !/WebGL2|fallback/i.test(error)) throw new Error(`boot failed: ${error}`);
      await delay(100);
    }
    throw new Error(`showcase boot timeout ${url}`);
  }
  async close() {
    if (this.process.exitCode === null && this.process.signalCode === null) {
      const exited = new Promise(resolve => this.process.once('exit', resolve));
      this.process.kill('SIGTERM');
      await Promise.race([exited, delay(5000)]);
    }
    fs.closeSync(this.log);
    fs.rmSync(this.profile, {recursive: true, force: true});
  }
}
class Page {
  constructor(browser, session,target) { this.browser = browser; this.session = session;this.target=target; }
  activate(){return this.browser.send('Target.activateTarget',{targetId:this.target});}
  send(method, params) { return this.browser.send(method, params, this.session); }
  async eval(expression) {
    let value;
    try { value = await this.send('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true}); }
    catch (error) { error.message += ` expression=${expression.slice(0,240)}`; throw error; }
    if (value.exceptionDetails) throw new Error(JSON.stringify(value.exceptionDetails));
    return value.result.value;
  }
  run(fn, ...args) { return this.eval(`(${fn.toString()})(...${JSON.stringify(args)})`); }
  async render(dt = 0) { return this.eval(`__rmguiShowcase.render(${dt})`); }
  async viewportFlush() {
    await this.activate();
    for(const scale of [200,100]) {
      await this.send('Emulation.setDeviceMetricsOverride',
        {width:1180,height:760,deviceScaleFactor:scale/100,mobile:false});
      const state=await this.eval(`(()=>{
        __ratioQueries.slice().filter(query=>!query.matches).forEach(query=>
          query.dispatchEvent(new MediaQueryListEvent('change',{matches:query.matches,media:query.media})));
        const m=__rmguiShowcase.module;
        return [m._rmgui_showcase_width(),m._rmgui_showcase_height(),
          m.UTF8ToString(m._rmgui_showcase_scale_line())];
      })()`);
      same(state.slice(0,2),[1180*scale/100,760*scale/100],
        `DPR-flush ${scale}% must reach the frozen core before event readback`);
      check(new RegExp(`percent=${scale}(?: |$)`).test(state[2]),`DPR-flush ${scale}% UI scale`);
      await this.render();
    }
    const burst=await this.eval(`(()=>{
      const host=__rmguiShowcase,m=host.module,counts=__showcaseCalls;
      const descriptor=Object.getOwnPropertyDescriptor(window,'innerWidth'),width=innerWidth;
      const resize=counts.rmgui_showcase_resize,frame=counts.rmgui_showcase_frame;
      try {
        Object.defineProperty(window,'innerWidth',{configurable:true,value:width+8});
        for(let i=0;i<4;++i)window.dispatchEvent(new Event('resize'));
        host.render(0);
        return [m._rmgui_showcase_width(),counts.rmgui_showcase_resize-resize,
          counts.rmgui_showcase_frame-frame];
      } finally {
        Object.defineProperty(window,'innerWidth',descriptor);
        window.dispatchEvent(new Event('resize'));host.render(0);
      }
    })()`);
    same(burst,[1188,1,0],'same-DPR viewport bursts must resize once without duplicate frame');
    console.log('PASS DPR-flush 200/100: synchronous frozen readback; viewport burst 4->1');
  }
  async call(name, ...args) { return this.run((name, args) => window.__gate.call(name, ...args), name, args); }
  async textCall(name, ...args) { return this.run((name, args) => window.__gate.textCall(name, ...args), name, args); }
  async hot(kind, index = 0) {
    return this.run((kind, index) => {
      const rows = __rmguiShowcase.hotspots().filter(line => line.startsWith(`hotspot=${kind} `));
      if (!rows[index]) throw new Error(`unwired hotspot ${kind}:${index}; ${__rmguiShowcase.hotspots().join('\n')}`);
      const match = /center=(-?\d+),(-?\d+)/.exec(rows[index]);
      return {x: +match[1], y: +match[2], line: rows[index]};
    }, kind, index);
  }
  async mouse(type, point, button = 'none', buttons = 0) {
    await this.activate();
    const css = await this.run(point => {
      const canvas=document.getElementById('rmgui-canvas'),box=canvas.getBoundingClientRect();
      return {x:box.left+point.x*box.width/canvas.width,y:box.top+point.y*box.height/canvas.height};
    }, point);
    await this.send('Input.dispatchMouseEvent', {type, x: css.x, y: css.y, button, buttons,
      clickCount: type === 'mouseMoved' ? 0 : 1});
    await this.render();
  }
  async click(kind, index = 0) {
    const p = await this.hot(kind, index);
    await this.mouse('mouseMoved', p);
    await this.mouse('mousePressed', p, 'left', 1);
    await this.mouse('mouseReleased', p, 'left', 0);
  }
  async key(key, modifiers = 0) {
    await this.activate();
    const virtual=key.length===1?key.toUpperCase().charCodeAt(0):
      {Tab:9,ArrowLeft:37,ArrowRight:39,Backspace:8,Escape:27}[key];
    await this.send('Input.dispatchKeyEvent', {type: 'keyDown', key, modifiers,windowsVirtualKeyCode:virtual});
    await this.send('Input.dispatchKeyEvent', {type: 'keyUp', key, modifiers: 0,windowsVirtualKeyCode:virtual});
    await this.render();
  }
  async snapshot() { return this.eval('__gate.snapshot()'); }
  async png() {
    return Buffer.from(await this.eval(`document.getElementById('rmgui-canvas').toDataURL('image/png').split(',')[1]`), 'base64');
  }
  async screenshot() {
    await this.activate();
    const result=await this.send('Page.captureScreenshot',{format:'png',fromSurface:true});
    return Buffer.from(result.data,'base64');
  }
}

function installGate(api) {
  const host = window.__rmguiShowcase, module = host.module;
  if (!host.freeze || !host.render || !host.rendererInfo) throw new Error('unwired deterministic renderer hooks');
  host.freeze(true);
  const counts = window.__showcaseCalls, roles = {}, strings = new Set();
  if(!counts)throw new Error('unwired pre-boot API instrumentation');
  for (const entry of api) {
    const fn = module['_' + entry.name];
    if (typeof fn !== 'function') throw new Error(`unwired exported API ${entry.name}`);
    if(!(entry.name in counts))throw new Error(`unwired boot export ${entry.name}`);
    if (/char\s*\*/.test(entry.result)) strings.add(entry.name);
    // Recording/target entry points take host-owned C streams; JS never drives them.
    roles[entry.name] = /\brmgui_(draw_stream|target)_t\s*\*/.test(entry.args) ? 'host-presenter' :
      /_(init|shutdown|resize|frame|repaint|reset|export|select_\w+|assign_font|install_\w+|paste_text|variable_set|advance|seed|pointer_\w+|context_click|command|wheel|key|text|mesh_presenter|damage)$/.test(entry.name)
      ? 'driver' : 'observer';
  }
  for(const name of Object.keys(counts))if(!api.some(entry=>entry.name===name)) {
    if(!/^rmgui_showcase_gpu_(init|shutdown|present|info|diagnostic|control|inspect|mode)$/.test(name))
      throw new Error(`unmapped exported showcase entry ${name}`);
    roles[name]='renderer-only';
  }
  const full = name => name.startsWith('rmgui_showcase_') ? name : 'rmgui_showcase_' + name;
  function call(name, ...args) {
    name = full(name);
    const result = module['_' + name](...args);
    if (strings.has(name)) return result ? module.UTF8ToString(result) : null;
    return typeof result === 'bigint' ? String(result) : result;
  }
  function textCall(name, ...args) {
    const pointers = [];
    try {
      return call(name, ...args.map(arg => {
        if (typeof arg !== 'string') return arg;
        const p = module._malloc(module.lengthBytesUTF8(arg) + 1);
        if (!p) throw new Error('test string allocation failed');
        pointers.push(p); module.stringToUTF8(arg, p, module.lengthBytesUTF8(arg) + 1); return p;
      }));
    } finally { pointers.forEach(p => module._free(p)); }
  }
  const singleton = api.filter(entry => strings.has(entry.name) && entry.args === 'void');
  const indexed = api.filter(entry => /_line$/.test(entry.name) && /^int /.test(entry.args));
  const observer = api.filter(entry => entry.args === 'void' && !strings.has(entry.name) &&
    roles[entry.name] === 'observer');
  function snapshot() {
    const receipt = {};
    for (const entry of singleton) receipt[entry.name] = call(entry.name);
    for (const entry of indexed) {
      let countName = entry.name.replace(/_line$/, '_count');
      let n;
      if (entry.name === full('role_line')) n = 11;
      else if (entry.name === full('font_class_line')) n = 3;
      else {
        if (typeof module['_' + countName] !== 'function') throw new Error(`unwired receipt counter ${entry.name}`);
        n = call(countName);
      }
      if (n < 0 || n > 8192) throw new Error(`invalid receipt count ${entry.name}: ${n}`);
      receipt[entry.name] = Array.from({length: n}, (_, i) => call(entry.name, i));
      call(entry.name, -1);
    }
    for (const entry of observer) {
      // Addresses belong to each wasm instance, not the semantic receipt.
      const result = call(entry.name);
      if (!['pixels', 'framebuffer', 'mesh_item_count'].some(name => entry.name === full(name))) receipt[entry.name] = result;
      if(entry.name===full('pixels')) {
        const width=call('width'),height=call('height');
        const expected=module.HEAPU8[result]|(module.HEAPU8[result+1]<<8)|(module.HEAPU8[result+2]<<16);
        const actual=call('pixel',0,0)>>>0;
        if(actual!==((expected&255)<<16|(expected&65280)|((expected>>>16)&255)))throw new Error('pixel observer disagrees with framebuffer');
        if((call('pixel',width,height)>>>0)!==0xffffffff)throw new Error('pixel observer out-of-bounds sentinel');
      }
    }
    for (const name of ['specimen', 'variable', 'mesh_item']) {
      const countName = name === 'mesh_item' ? 'mesh_item_count' : name + '_count';
      const n = call(countName), p = module._malloc(4096);
      if (!p) throw new Error('test observer allocation failed');
      try {
        for (let i = 0; i < n; ++i) {
          if (call(name, i, p) !== 0) throw new Error(`unwired struct observer ${name}:${i}`);
        }
        if (call(name, -1, p) !== -1) throw new Error(`invalid-index observer ${name}`);
      } finally { module._free(p); }
    }
    for (const [name, n] of [['page_label', call('page_count')], ['group_label', call('group_count')],
      ['skin_name', call('skin_count')], ['font_name', 3], ['font_class_name', 3]]) {
      receipt[full(name)] = Array.from({length: n}, (_, i) => call(name, i));
    }
    // CPU layer allocation and record-layer composition intentionally exercise
    // different renderer APIs. Their instrumentation and sampled CPU pixels
    // are renderer observations, not UI state; real canvases are class-checked.
    const observations = {specimens: receipt[full('specimen_line')], exhibits: {}};
    for (const name of ['exhibit_count', 'exhibit_line', 'exhibit_dropped']) {
      observations.exhibits[name] = receipt[full(name)];
      delete receipt[full(name)];
    }
    receipt[full('specimen_line')] = receipt[full('specimen_line')].map(line =>
      line.replace(/ (?:painted|edge_painted)=[^ ]+/g, ''));
    const info=host.rendererInfo();
    if(info.renderer==='cpu') {
      const canvas=document.getElementById('rmgui-canvas'),base=call('pixels');
      const image=canvas.getContext('2d').getImageData(0,0,canvas.width,canvas.height).data;
      for(let i=0;i<image.length;++i)if(image[i]!==module.HEAPU8[base+i])
        throw new Error(`unwired CPU canvas presentation: channel ${i}, canvas=${image[i]}, core=${module.HEAPU8[base+i]}`);
    }
    return {receipt, observations, info, counts: {...counts}, roles};
  }
  function base64(bytes) {
    let text='';
    for(let i=0;i<bytes.length;i+=32768)text+=String.fromCharCode.apply(null,bytes.subarray(i,i+32768));
    return btoa(text);
  }
  // The GPU host's oracle class map for the last replayed frame (inspect mode only).
  function classes() {
    const info=host.rendererInfo(),map=info.classMap;
    if(!info.replay||!map)throw new Error(`unwired replay class map ${JSON.stringify({replay:info.replay,error:info.frameError})}`);
    return {width:map.width,height:map.height,sets:map.classes,
      index:base64(module.HEAPU8.subarray(map.pixels,map.pixels+map.width*map.height*2)),info};
  }
  function meshUnderlays(regions,bits) {
    const result = [];
    call('mesh_presenter', 1);
    if (call('frame') !== 0) throw new Error('CPU mesh oracle frame refused');
    try {
      const base = call('pixels'), width = call('width');
      for (let i = 0; i < regions.length; ++i) {
        const r = regions[i], pixels = call('mesh_underlay_pixels', i);
        if (!pixels) throw new Error('CPU underlay observer refused insertion ' + i);
        const overlay = new Uint8Array(r.w * r.h);
        for (let y = 0; y < r.h; ++y) for (let x = 0; x < r.w; ++x)
          overlay[y*r.w+x] = module.HEAPU8[base + ((r.y+y)*width+r.x+x)*4+3];
        let edges=null;
        if(r.kind==='globe') {
          const count=r.rect.w*r.rect.h,p=module._malloc(count);
          if(!p)throw new Error('CPU mesh edge allocation failed');
          try {
            if(module._rmgui_test_mesh_edges(i,p,count,bits)!==0)
              throw new Error('CPU mesh edge provenance refused');
            edges=base64(module.HEAPU8.subarray(p,p+count));
          } finally {module._free(p);}
        }
        result.push({icon:r.icon,width:r.rect.w,height:r.rect.h,
          pixels:base64(module.HEAPU8.subarray(pixels,pixels+r.rect.w*r.rect.h*4)),
          overlay:base64(overlay),edges});
      }
    } finally {
      call('mesh_presenter', 0);
      if (call('frame') !== 0)
        throw new Error('CPU mesh oracle restoration refused');
    }
    return result;
  }
  window.__gate = {call, textCall, snapshot, classes, meshUnderlays};
  call('shutdown');
  if (call('init', 1180, 760, 100) !== 0) throw new Error('test init failed');
  call('mesh_underlay_pixels', -1);
  const gpu=host.rendererInfo().renderer === 'gpu';
  call('mesh_presenter', gpu ? 1 : 0);
  // gpu_inspect repaints once; the CPU page repaints too so paint generations stay equal.
  if(gpu)module._rmgui_showcase_gpu_inspect(1); else call('repaint');
  call('seed', 12345); call('resize', 1180, 760, 100);
  call('damage', 0, 0, 0, 0);
  call('repaint'); host.render(0);
  return {pageCount: call('page_count'), info: host.rendererInfo()};
}

function decodePNG(bytes) {
  check(bytes.subarray(0, 8).equals(Buffer.from([137,80,78,71,13,10,26,10])), 'invalid PNG signature');
  let width, height, channels; const idat = [];
  for (let at = 8; at < bytes.length;) {
    const n = bytes.readUInt32BE(at), type = bytes.toString('ascii', at + 4, at + 8);
    const data = bytes.subarray(at + 8, at + 8 + n);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0); height = data.readUInt32BE(4);
      check(data[8] === 8 && [2,6].includes(data[9]) && data[12] === 0, 'unsupported browser PNG format');
      channels = data[9] === 6 ? 4 : 3;
    }
    if (type === 'IDAT') idat.push(data);
    at += n + 12;
  }
  const packed = zlib.inflateSync(Buffer.concat(idat)), stride = width * channels;
  check(packed.length === height * (stride + 1), 'invalid PNG row length');
  const raw = Buffer.alloc(height * stride), rgba = Buffer.alloc(width * height * 4, 255);
  function paeth(a,b,c) { const p=a+b-c, x=Math.abs(p-a), y=Math.abs(p-b), z=Math.abs(p-c); return x<=y&&x<=z?a:y<=z?b:c; }
  for (let y = 0; y < height; ++y) {
    const filter = packed[y * (stride + 1)]; check(filter <= 4, 'invalid PNG filter');
    for (let x = 0; x < stride; ++x) {
      const i = y * stride + x, left = x >= channels ? raw[i-channels] : 0;
      const up = y ? raw[i-stride] : 0, corner = y && x >= channels ? raw[i-stride-channels] : 0;
      raw[i] = packed[y*(stride+1)+x+1] + [0,left,up,(left+up)>>1,paeth(left,up,corner)][filter];
    }
  }
  for (let p = 0; p < width * height; ++p)
    for (let c = 0; c < channels; ++c) rgba[p*4+c] = raw[p*channels+c];
  return {width, height, rgba};
}
const defaultMeshContrast = new Map();
let meshUnderlayOracle = null;
/* Mesh contrast is measured against independent CPU-host insertion underlays;
 * the GPU host never CPU-rasterizes an oracle sheet. */
function globeExclusionBudget(rect, candidates, shell) {
  const period=/^shell=(tiger|vista)(?: |$)/.test(shell||'');
  // A flat sample owns a two-pixel neighbourhood plus the rounded-up geometry
  // edge epsilon (at most one pixel). The footprint is relative to this insertion.
  const rim=period?Math.min(3,Math.ceil(Math.min(rect.w,rect.h)/2)):0;
  const pixels=rect.w*rect.h;
  const rimPixels=pixels-Math.max(0,rect.w-2*rim)*Math.max(0,rect.h-2*rim);
  const fraction=0.5+rimPixels/pixels;
  const maximum=period&&candidates?Math.min(candidates-1,Math.floor(candidates*fraction)):
    Math.floor(candidates*0.5);
  return {period,rimPixels,pixels,maximum};
}

function boundedMesh(cpu, gpu, region, label, nativePolicy = null, shell = null) {
  const {x,y,w,h} = region, max = [0,0,0], contrast = [0,0,0];
  const maskedMax=[0,0,0];
  const oracle = meshUnderlayOracle && meshUnderlayOracle.find(item => item.icon === region.icon);
  check(oracle,`${label} missing CPU underlay oracle`);
  let sum = 0, interiorSum = 0, interiors = 0, intersection = 0, union = 0, occluded = 0;
  let interiorCandidates=0,interiorExcluded=0,omittedInteriorSum=0;
  let flippedInteriorSum=0,shiftedInteriorSum=0,textureInteriorSum=0;
  let wrongUnderlaySum=0;
  let interiorWorst={delta:0};
  for (let yy = y; yy < y+h; ++yy) for (let xx = x; xx < x+w; ++xx) {
    const p = (yy*cpu.width+xx)*4;
    const source = ((yy-region.rect.y)*oracle.width+xx-region.rect.x)*4;
    const local = (yy-y)*w+xx-x, unoccluded = oracle.overlay[local] === 0;
    if (!unoccluded) ++occluded;
    const cpuInk = unoccluded && [0,1,2].some(c=>Math.abs(cpu.rgba[p+c]-oracle.pixels[source+c])>8);
    const gpuInk = unoccluded && [0,1,2].some(c=>Math.abs(gpu.rgba[p+c]-oracle.pixels[source+c])>8);
    if (cpuInk || gpuInk) ++union;
    if (cpuInk && gpuInk) ++intersection;
    let flat = cpuInk && xx >= x+2 && yy >= y+2 && xx < x+w-2 && yy < y+h-2;
    for (let dy=-2; flat && dy<=2; ++dy) for (let dx=-2; flat && dx<=2; ++dx) {
      const q = ((yy+dy)*cpu.width+xx+dx)*4;
      if (oracle.overlay[(yy+dy-y)*w+xx+dx-x] !== 0) flat=false;
      for (let c=0;c<3;++c) if (Math.abs(cpu.rgba[q+c]-cpu.rgba[p+c])>2) flat=false;
    }
    if (flat) {
      ++interiorCandidates;
      if(oracle.edges&&oracle.edges[source/4]){++interiorExcluded;flat=false;}
    }
    if (flat) ++interiors;
    for (let c=0;c<3;++c) {
      const delta=Math.abs(cpu.rgba[p+c]-gpu.rgba[p+c]);
      if(flat&&delta>interiorWorst.delta)
        interiorWorst={delta,x:xx,y:yy,channel:c,cpu:cpu.rgba[p+c],gpu:gpu.rgba[p+c]};
      if (cpuInk) contrast[c] = Math.max(contrast[c], Math.abs(cpu.rgba[p+c]-oracle.pixels[source+c]));
      if(oracle.edges&&oracle.edges[source/4])maskedMax[c]=Math.max(maskedMax[c],delta);
      else max[c]=Math.max(max[c],delta);
      sum+=delta;if(flat)interiorSum+=delta;
      if(region.kind==='globe'&&unoccluded&&!cpuInk)
        wrongUnderlaySum+=Math.abs(cpu.rgba[p+c]-(255-oracle.pixels[source+c]));
      if(flat&&region.kind==='globe') {
        const flipped=((region.rect.y+region.rect.h-1-(yy-region.rect.y))*cpu.width+xx)*4+c;
        const shifted=(yy*cpu.width+region.rect.x+(xx-region.rect.x+Math.floor(region.rect.w/2))%region.rect.w)*4+c;
        flippedInteriorSum+=Math.abs(cpu.rgba[p+c]-cpu.rgba[flipped]);
        shiftedInteriorSum+=Math.abs(cpu.rgba[p+c]-cpu.rgba[shifted]);
        textureInteriorSum+=Math.abs(cpu.rgba[p+c]-[255,0,255][c]);
      }
      if(flat)omittedInteriorSum+=Math.abs(cpu.rgba[p+c]-oracle.pixels[source+c]);
    }
  }
  const mae=sum/(w*h*3), interiorMae=interiors?interiorSum/(interiors*3):0;
  // Interpolate the module's 48/64/256 px bounds. TASKBAR zooms its camera
  // from the oracle's 2.8 to 2.2; bound full-slot error and support loss by
  // the corresponding projected-area ratio, without relaxing colour/interior.
  const size=region.rect.w,small=Math.min(1,Math.max(0,(size-48)/16));
  const large=Math.min(1,Math.max(0,(size-64)/192)),area=(2.8/2.2)**2;
  const limit=(size<=64?8.5+(6.3-8.5)*small:6.3+(2.0-6.3)*large)*area;
  const referenceIoU=size<=64?0.90+(0.925-0.90)*small:0.925+(0.975-0.925)*large;
  const minimumIoU=1-(1-referenceIoU)*area;
  const iou=union?intersection/union:0,supportLoss=(union-intersection)/(w*h);
  const supportOK=occluded?supportLoss<=1-minimumIoU:iou>=minimumIoU;
  const maxLimit=[205,200,215];
  const skinCase=/^TASKBAR-default-(none|bevel-classic|flat-hairline|pixel-retro|remix)-(\d+|page|hover|drag)$/.exec(label);
  // Plated skins scale colour bounds by CPU slot contrast against unplated `none` in the same phase.
  const contrastKey=`${skinCase&&/^\d+$/.test(skinCase[2])?'size':skinCase?.[2]}:${region.icon}:${size}`;
  if(skinCase && skinCase[1]==='none')defaultMeshContrast.set(contrastKey,contrast);
  if(skinCase && skinCase[1]!=='none') {
    const reference=defaultMeshContrast.get(contrastKey);
    check(reference && reference.every(n=>n>0),`${label} missing none/default contrast oracle`);
    for(let c=0;c<3;++c)maxLimit[c]=Math.min(255,Math.ceil(maxLimit[c]*Math.max(1,contrast[c]/reference[c])));
  }
  const excludedFraction=interiorCandidates?interiorExcluded/interiorCandidates:0;
  const wrongUnderlayMae=wrongUnderlaySum/(w*h*3);
  const omittedInteriorMae=interiors?omittedInteriorSum/(interiors*3):0;
  const negativeInteriorMae=Object.fromEntries(['omit','flip','shift','texture'].map((name,i)=>
    [name,interiors?[omittedInteriorSum,flippedInteriorSum,shiftedInteriorSum,textureInteriorSum][i]/(interiors*3):null]));
  const strictInteriorSkipped=!!nativePolicy&&region.kind==='globe'&&interiorCandidates<32;
  const exclusionBudget=globeExclusionBudget(region.rect,interiorCandidates,shell);
  if(region.kind==='globe') {
    check(oracle.edges&&oracle.edges.length===oracle.width*oracle.height,
      `${label} missing geometry-derived globe edge map`);
    if(!strictInteriorSkipped||exclusionBudget.period)check(interiorExcluded<=exclusionBudget.maximum,
      `${label} globe edge exclusion ${interiorExcluded}/${interiorCandidates} exceeds budget ${JSON.stringify(exclusionBudget)}`);
    if(exclusionBudget.period&&interiorCandidates) {
      check(interiorCandidates>exclusionBudget.maximum,
        `${label} globe edge budget accepts a manufactured whole-interior edge mask`);
      console.log(`NEGATIVE ${label}: whole-interior edge mask excluded=${interiorCandidates}/${interiorCandidates} budget=${exclusionBudget.maximum} verdict=FAIL`);
    }
    if(label==='TASKBAR-default-none-page')
      check(interiors>0&&wrongUnderlayMae>limit,`${label} mandatory fixture accepts wrong-skin underlay control`);
    if(interiorCandidates&&!strictInteriorSkipped)
      check(interiors>0&&[omittedInteriorSum,flippedInteriorSum,shiftedInteriorSum,textureInteriorSum]
        .every(sum=>sum/(interiors*3)>0.1),`${label} strict globe remainder accepts omit/flip/shift/texture control`);
  }
  const boundedOK=max.every((n,c)=>n<=maxLimit[c]) && mae<=limit && (strictInteriorSkipped||interiorMae<=0.1) && supportOK;
  if(nativePolicy&&nativePolicy.counterfactual)return {ok:boundedOK,max,maxLimit,mae,limit,
    interiorMae,strictInteriorSkipped,iou,minimumIoU,supportLoss,occluded,
    margins:{max:max.map((value,c)=>maxLimit[c]-value),mae:limit-mae,
      interior:strictInteriorSkipped?null:0.1-interiorMae,
      support:occluded?1-minimumIoU-supportLoss:iou-minimumIoU}};
  let nativeControls;
  if(strictInteriorSkipped) {
    nativeControls=nativeGlobeControls(cpu,region,label,oracle);
    console.log(`GLOBE ${label}: referenceFlatSamples=${interiorCandidates} strictInteriorSamples=${interiors} capAndInterior=SKIPPED (<32 reference samples); same-size controls=${JSON.stringify(nativeControls)}`);
  }
  check(boundedOK,
    `${label} TASKBAR mesh ${region.icon} bounds: max=${max}/${maxLimit}, contrast=${contrast}, mae=${mae}/${limit}, interior=${interiorMae}/0.1 over ${interiors} flat CPU pixels, silhouette IoU=${iou}/${minimumIoU}, occluded=${occluded}, support loss=${supportLoss}, interiorWorst=${JSON.stringify(interiorWorst)}`);
  return {max, maskedMax, maxLimit, contrast, mae, interiorMae, interiors, interiorCandidates, interiorExcluded,
    excludedFraction, exclusionBudget, omittedInteriorMae, negativeInteriorMae, wrongUnderlayMae, limit, iou, minimumIoU, occluded, supportLoss,
    ...(nativePolicy?{referenceFlatSamples:interiorCandidates,strictInteriorSamples:interiors,strictInteriorSkipped,nativeControls}: {})};
}
/* Same-size disagreements for a native globe with too few reference-flat samples.
 * Transform mesh colour relative to the independently rendered underlay, leaving
 * the overlay and pixels outside the insertion untouched. Remaining bounds must
 * reject each control without a strict-interior or exclusion-cap assertion. */
function nativeGlobeControls(cpu,region,label,oracle) {
  const results={};
  for(const kind of ['omit','flip','shift','texture']) {
    const rgba=Buffer.from(cpu.rgba),r=region.rect;
    for(let y=region.y;y<region.y+region.h;++y)for(let x=region.x;x<region.x+region.w;++x) {
      const local=(y-region.y)*region.w+x-region.x;
      if(oracle.overlay[local]!==0)continue;
      const p=(y*cpu.width+x)*4,dst=((y-r.y)*oracle.width+x-r.x)*4;
      const ink=[0,1,2].some(c=>Math.abs(cpu.rgba[p+c]-oracle.pixels[dst+c])>8);
      const sx=kind==='shift'?r.x+(x-r.x+Math.floor(r.w/2))%r.w:x;
      const sy=kind==='flip'?2*r.y+r.h-1-y:y;
      const eligible=sx>=region.x&&sx<region.x+region.w&&sy>=region.y&&sy<region.y+region.h&&
        oracle.overlay[(sy-region.y)*region.w+sx-region.x]===0;
      const src=((sy-r.y)*oracle.width+sx-r.x)*4,q=(sy*cpu.width+sx)*4;
      for(let c=0;c<3;++c) {
        if(kind==='omit')rgba[p+c]=oracle.pixels[dst+c];
        else if(kind==='texture')rgba[p+c]=ink?[255,0,255][c]:cpu.rgba[p+c];
        else rgba[p+c]=Math.max(0,Math.min(255,oracle.pixels[dst+c]+
          (eligible?cpu.rgba[q+c]-oracle.pixels[src+c]:0)));
      }
    }
    const result=boundedMesh(cpu,{width:cpu.width,height:cpu.height,rgba},region,label,{counterfactual:true});
    check(!result.ok,`${label}: native globe with <32 strict samples accepts same-size ${kind} control ${JSON.stringify(result)}`);
    results[kind]=result;
  }
  return results;
}
/* Globe ink is bounded by the insertion and compared with the CPU mesh/sprite. */
function globeContainment(cpu, gpu, region, regions, label) {
  const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===region.icon);
  check(oracle,`${label} missing CPU globe underlay`);
  function measure(sample) {
    let eligible=0,ink=0,outside=0;
    for(let y=region.y;y<region.y+region.h;++y)for(let x=region.x;x<region.x+region.w;++x) {
      const local=(y-region.y)*region.w+x-region.x;
      const source=((y-region.rect.y)*oracle.width+x-region.rect.x)*4;
      const p=(y*gpu.width+x)*4;
      if(oracle.overlay[local]!==0||oracle.pixels[source+3]!==255||
         regions.some(other=>other!==region&&x>=other.x&&y>=other.y&&x<other.x+other.w&&y<other.y+other.h))continue;
      ++eligible;
      if(![0,1,2].some(c=>Math.abs(sample(p,source,c)-oracle.pixels[source+c])>3))continue;
      ++ink;
      const nx=2*(x+0.5-region.rect.x)/region.rect.w-1,ny=2*(y+0.5-region.rect.y)/region.rect.h-1;
      if(nx*nx+ny*ny>1.05*1.05)++outside;
    }
    return {eligible,ink,outside,coverage:eligible?ink/eligible:0};
  }
  const within=m=>m.eligible>=32&&m.ink>=Math.max(16,m.eligible*0.05)&&m.coverage<=0.9&&m.outside<=Math.max(4,m.ink*0.01);
  const actual=measure((p,source,c)=>gpu.rgba[p+c]);
  const blank=measure((p,source,c)=>oracle.pixels[source+c]);
  check(blank.ink===0&&!within(blank),`${label} globe bounds accept missing draw`);
  check(within(actual),`${label} GPU globe lacks bounded visible ink: ${JSON.stringify(actual)}`);
  return {...actual,blankCounterfactual:blank};
}
function globeOrientation(cpu, gpu, region, regions, label) {
  const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===region.icon);
  check(oracle,`${label} missing CPU globe orientation oracle`);
  const actual={actualError:0,invertedError:0},blank={actualError:0,invertedError:0},flipped={actualError:0,invertedError:0};
  let eligible=0;
  function accumulate(metric,sample,reference,inverted) {
    metric.actualError+=(sample-reference)**2;
    metric.invertedError+=(sample-inverted)**2;
  }
  for(let y=region.y;y<region.y+region.h;++y)for(let x=region.x;x<region.x+region.w;++x) {
    const flippedY=2*region.rect.y+region.rect.h-1-y;
    if(flippedY<region.y||flippedY>=region.y+region.h)continue;
    const local=(y-region.y)*region.w+x-region.x;
    const flippedLocal=(flippedY-region.y)*region.w+x-region.x;
    const source=((y-region.rect.y)*oracle.width+x-region.rect.x)*4;
    const flippedSource=((flippedY-region.rect.y)*oracle.width+x-region.rect.x)*4;
    if(oracle.overlay[local]!==0||oracle.overlay[flippedLocal]!==0||
       oracle.pixels[source+3]!==255||oracle.pixels[flippedSource+3]!==255||
       regions.some(other=>other!==region&&x>=other.x&&x<other.x+other.w&&
         ((y>=other.y&&y<other.y+other.h)||(flippedY>=other.y&&flippedY<other.y+other.h))))continue;
    const p=(y*cpu.width+x)*4,q=(flippedY*cpu.width+x)*4;
    ++eligible;
    for(let c=0;c<3;++c) {
      const reference=cpu.rgba[p+c]-oracle.pixels[source+c];
      const inverted=cpu.rgba[q+c]-oracle.pixels[flippedSource+c];
      const sample=gpu.rgba[p+c]-oracle.pixels[source+c];
      accumulate(actual,sample,reference,inverted);
      accumulate(blank,0,reference,inverted);
      accumulate(flipped,inverted,reference,inverted);
    }
  }
  const oriented=metric=>metric.actualError<metric.invertedError;
  check(eligible>=32&&flipped.actualError>0,`${label} globe orientation fixture is not discriminating`);
  check(!oriented(blank),`${label} globe orientation accepts missing-draw counterfactual`);
  check(!oriented(flipped),`${label} globe orientation accepts vertically inverted counterfactual`);
  check(oriented(actual),`${label} missing/inverted globe: CPU error=${actual.actualError}, inverted=${actual.invertedError}`);
  return {eligible,...actual,blankCounterfactual:blank,invertedCounterfactual:flipped};
}
function clippedMeshSignature(r, bound) {
  return ['mesh','globe'].includes(r.kind)&&r.rect&&r.clip&&
    [r.x,r.y,r.w,r.h,r.rect.x,r.rect.y,r.rect.w,r.rect.h].every(Number.isInteger)&&
    r.w>=0&&r.h>=0&&(!r.w||!r.h)&&r.rect.w>0&&r.rect.h>0&&
    r.rect.w<=bound&&r.rect.h<=bound&&
    [r.x,r.y,r.w,r.h].every((value,i)=>value===[r.clip.x,r.clip.y,r.clip.w,r.clip.h][i])&&
    r.x>=r.rect.x&&r.y>=r.rect.y&&r.x+r.w<=r.rect.x+r.rect.w&&
    r.y+r.h<=r.rect.y+r.rect.h&&r.meshDraws===0&&r.underlayPixels===0;
}

function clippedMeshRegion(r, bound, label) {
  if(r.w!==0&&r.h!==0)return false;
  check(clippedMeshSignature(r,bound),`${label} invalid clipped insertion ${JSON.stringify(r)}`);
  const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===r.icon);
  check(oracle&&oracle.overlay.length===0,`${label} clipped insertion has visible CPU overlay samples`);
  check(!clippedMeshSignature({...r,meshDraws:1},bound),
    `${label} clipped insertion oracle accepts a manufactured hidden draw`);
  r.metrics={clipped:true,visibleEvidence:0};
  console.log(`CLIPPED ${label}: icon=${r.icon} visibleEvidence=0 hidden-draw-counterfactual=REJECTED`);
  return true;
}

function compareImages(cpuPNG, gpuPNG, label, info, scale, classes, meshBounds=true, shell=null) {
  const cpu=decodePNG(cpuPNG), gpu=decodePNG(gpuPNG);
  same([cpu.width,cpu.height],[gpu.width,gpu.height],`${label} browser canvas size`);
  const regions=info.regions || [];
  check(label.startsWith('TASKBAR') || label.startsWith('WINDOW') || regions.length===0, `${label} unexpected GPU meshes`);
  const mask=Buffer.alloc(cpu.width*cpu.height);
  check(Number.isInteger(scale)&&scale>=100&&scale<=400,`${label} missing renderer UI scale`);
  for(const r of regions) {
    const bound=Math.ceil((r.kind==='globe'?96:64)*scale/100);
    if(clippedMeshRegion(r,bound,label))continue;
    check(['mesh','globe'].includes(r.kind) && [r.x,r.y,r.w,r.h].every(Number.isInteger) &&
      r.w>0 && r.h>0 && r.w<=bound && r.h<=bound && r.x>=0 && r.y>=0 &&
      r.x+r.w<=cpu.width && r.y+r.h<=cpu.height, `${label} invalid takeover region ${JSON.stringify(r)}`);
    for(let y=r.y;y<r.y+r.h;++y)mask.fill(1,y*cpu.width+r.x,y*cpu.width+r.x+r.w);
    if(!meshBounds)continue;
    const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===r.icon);
    check(oracle,`${label} missing CPU overlay oracle`);
    let protectedPixels=0;
    for(let y=0;y<r.h;++y)for(let x=0;x<r.w;++x)if(oracle.overlay[y*r.w+x]===255) {
      ++protectedPixels;
      const p=((r.y+y)*cpu.width+r.x+x)*4;
      for(let c=0;c<4;++c)check(Math.abs(cpu.rgba[p+c]-gpu.rgba[p+c])<=1,
        `${label} badge/window overlay obscured at ${r.x+x},${r.y+y}`);
    }
    r.protectedOverlayPixels=protectedPixels;
    r.metrics=boundedMesh(cpu,gpu,r,label,null,shell);
    if(r.kind==='globe') {
      r.containment=globeContainment(cpu,gpu,r,regions,label);
      r.orientation=globeOrientation(cpu,gpu,r,regions,label);
      console.log(`GLOBE ${label}: strictInteriorMae=${r.metrics.interiorMae} excluded=${r.metrics.interiorExcluded}/${r.metrics.interiorCandidates} fraction=${r.metrics.excludedFraction} maskedMax=${r.metrics.maskedMax} negativeStrictInteriorMae=${JSON.stringify(r.metrics.negativeInteriorMae)} wrongUnderlayGlobalMae=${r.metrics.wrongUnderlayMae}/${r.metrics.limit}`);
    }
  }
  const parity=classParity(cpu,gpu,classes,mask);
  fs.appendFileSync(path.join(work,'pixels.jsonl'),JSON.stringify({label,maximum:parity.maximum,classes:parity.sets,
    regions})+'\n');
  if (!parity.ok) failures.push(parityFailure(label,parity));
  if(label.startsWith('TASKBAR')&&!shell)
    check(regions.some(r=>r.kind==='mesh')&&regions.some(r=>r.kind==='globe'),`${label} missing tray/globe meshes`);
  return {maximum:parity.maximum, regions, parity, cpu, gpu};
}

function desktopRect(line,key) {
  const match=new RegExp(`(?:^| )${key}=(-?\\d+),(-?\\d+),(\\d+),(\\d+)`).exec(line);
  check(match,`missing desktop ${key}: ${line}`);
  return match.slice(1).map(Number);
}
function insideRect(inner,outer) {
  return inner[2]>0&&inner[3]>0&&inner[0]>=outer[0]&&inner[1]>=outer[1]&&
    inner[0]+inner[2]<=outer[0]+outer[2]&&inner[1]+inner[3]<=outer[1]+outer[3];
}
function globeGeometry(state,size,scale,label) {
  const rows=state.receipt.rmgui_showcase_desktop_line,summary=rows[0];
  const desktop=desktopRect(summary,'desktop'),bar=desktopRect(summary,'taskbar'),globe=desktopRect(summary,'start');
  const h=Math.round(size*scale/100),diameter=Math.floor(3*h/2);
  same(bar[3],h,`${label} taskbar height`);
  same(globe.slice(1),[bar[1]+h-diameter,diameter,diameter],`${label} 1.5x bottom-aligned globe`);
  check(insideRect(bar,desktop)&&insideRect(globe,desktop),`${label} taskbar/globe escaped desktop`);
  const sheet=[0,0,state.receipt.rmgui_showcase_width,state.receipt.rmgui_showcase_height];
  check(insideRect(bar,sheet)&&insideRect(globe,sheet),`${label} taskbar/globe clipped by sheet`);
  const tray=desktopRect(summary,'tray'),clock=desktopRect(summary,'clock');
  same(tray.slice(2),[4*h,h],`${label} four tray squares`);
  check(insideRect(tray,bar)&&insideRect(clock,bar),`${label} tray/clock escaped bar`);
  same(clock[0],tray[0]+tray[2],`${label} clock is not immediately right of tray`);
  for(const [index,row] of rows.slice(1).entries()) {
    const slot=desktopRect(row,'tray');
    same(slot,[tray[0]+index*h,tray[1],h,h],`${label} persistent tray icon geometry`);
    check(insideRect(slot,tray),`${label} icon escaped tray`);
    if(!/state=closed/.test(row)) {
      const cell=desktopRect(row,'task');
      check(insideRect(cell,bar)&&cell[0]>=globe[0]+diameter&&cell[0]+cell[2]<=tray[0],
        `${label} window cell overlaps globe/tray or escapes bar`);
    }
  }
  if(state.info.renderer==='gpu') {
    const region=state.info.regions.find(r=>r.kind==='globe');
    check(region,`${label} no declared GPU globe region`);
    same(region.meshDraws,2,`${label} globe did not use exactly two GPU mesh draws`);
    same([region.rect.x,region.rect.y,region.rect.w,region.rect.h],globe,`${label} globe draw rect clipped or undersized`);
    same([region.x,region.y,region.w,region.h],globe,`${label} globe insertion clipped or undersized`);
    const meshes=state.info.regions.filter(r=>r.kind==='mesh');
    same(meshes.map(r=>r.icon),[1,2,3,4],`${label} missing or duplicate tray meshes`);
    for(const r of meshes) {
      same(r.slot,'tray',`${label} GPU host did not identify tray slot`);
      same([r.rect.x,r.rect.y,r.rect.w,r.rect.h],desktopRect(rows[r.icon],'tray'),
        `${label} GPU insertion does not match tray hit area`);
    }
  }
  return {bar,globe,rows};
}
function protrusionInk(image,region,label) {
  const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===region.icon);
  check(oracle,`${label} missing CPU protrusion underlay`);
  let eligible=0,ink=0;
  for(let y=Math.ceil(region.h*0.15);y<Math.floor(region.h*0.28);++y)
    for(let x=Math.ceil(region.w*0.35);x<Math.floor(region.w*0.65);++x) {
      const local=y*region.w+x;
      const source=((region.y+y-region.rect.y)*oracle.width+region.x+x-region.rect.x)*4;
      const p=((region.y+y)*image.width+region.x+x)*4;
      check(oracle.pixels[source+3]===255,`${label} no opaque content beneath protruding cap`);
      check(oracle.overlay[local]===0,`${label} opaque window overlay occludes protruding globe`);
      ++eligible;
      if([0,1,2].some(c=>Math.abs(image.rgba[p+c]-oracle.pixels[source+c])>3))++ink;
    }
  check(eligible>16&&ink>=eligible*0.3,`${label} small/clipped/occluded globe cap: ${ink}/${eligible}`);
  return {eligible,ink};
}

/* Native route (gpu.html?mode=native) against the CPU page, every declared
 * page at 100% and 200%, under the frozen J comparator with host reference
 * provenance. Expected refusals are labelled EXPECTED-REFUSED, never passes;
 * policy and the refusal table live in native_showcase.cjs. */
async function nativeGate(origin) {
  const policy=require('./native_showcase.cjs');
  policy.checkRegistry(fs.readFileSync(path.join(__dirname,'..','rmgui','gpu','native_registry.c'),'utf8'));
  const cpuBrowser=new Browser([],'cpu'),nativeBrowser=new Browser([],'native');
  const cpu=await cpuBrowser.page(origin+'/index.html'),nat=await nativeBrowser.page(origin+'/gpu.html?mode=native');
  const each=async fn=>{for(const page of [cpu,nat])await fn(page);};
  const failures=[],refused=[],inapplicable=[];
  let supported=0;
  function nativeReceipt(info,label) {
    check(info.mode==='native'&&info.native===true&&!info.fallback,
      `${label}: native route left ${JSON.stringify({renderer:info.renderer,mode:info.mode,fallback:info.fallback,error:info.error})}`);
    check(info.cpuFallbacks===0,`${label}: native CPU fallbacks ${info.cpuFallbacks}`);
    check(info.cpuDynamicSurfaces===0,`${label}: CPU dynamic UI surfaces on native route ${info.cpuDynamicSurfaces}`);
  }
  const backdropSource=fs.readFileSync(path.join(__dirname,'..','showcase','rmgui_showcase_page_backdrops.c'),'utf8');
  check(/"cache=%dx%d heap=%zu"/.test(backdropSource)&&
    /bd\.cache\.width,\s*bd\.cache\.height,\s*heap_bytes\(\)/.test(backdropSource)&&
    /fb_bytes\(&bd\.cache\)/.test(backdropSource)&&/fb_bytes\(&bd\.ground_fb\)/.test(backdropSource)&&
    /fb_bytes\(&bd\.canvas\[i\]\)/.test(backdropSource)&&
    /if \(show_is_native\(target\)\) \{\s*if \(record_scene_ground\(target, prepare, vis, r\)/.test(backdropSource)&&
    /if \(show_is_native\(target\) \|\|[\s\S]*?paint_cell\(target, prepare, cell, &g\.fb, vis, r\)/.test(backdropSource),
    'BACKDROPS cache/heap normalization requires the documented receipt and native dynamic-cache bypasses');
  const patternSource=fs.readFileSync(path.join(__dirname,'..','showcase','rmgui_showcase_page_patterns.c'),'utf8');
  const plateStart=patternSource.indexOf('static void plate_samples(');
  const plateEnd=patternSource.indexOf('const char *rmgui_showcase_patterns_line(');
  const plateSource=patternSource.slice(plateStart,plateEnd);
  check(plateStart>=0&&plateEnd>plateStart&&
    (plateSource.match(/pixel_at\(&g\.fb,/g)||[]).length===6&&
    plateSource.includes('"n:#%06lx,e:#%06lx,s:#%06lx,w:#%06lx,in:#%06lx,face:#%06lx"')&&
    /plate_samples\(plate, sizeof plate\)/.test(patternSource),
    'pattern plate observer contract requires six direct CPU-framebuffer samples');
  function sameCore(cpuReceipt,nativeReceipt,label) {
    const plateKey='rmgui_showcase_patterns_line';
    const plate=/ plate=(n:#[0-9a-f]{6},e:#[0-9a-f]{6},s:#[0-9a-f]{6},w:#[0-9a-f]{6},in:#[0-9a-f]{6},face:#[0-9a-f]{6})(?= )/;
    const cpuPlate=plate.exec(cpuReceipt[plateKey]||'');
    if(cpuPlate) {
      const hostPlate=plate.exec(nativeReceipt[plateKey]||'');
      check(hostPlate,`${label}: native plate observer availability differs from CPU reference`);
      fs.appendFileSync(path.join(work,'native-observers.jsonl'),JSON.stringify({
        label,observer:plateKey+'.plate',observerSource:'CPU-reference-render',
        reference:cpuPlate[1],nativeHostFramebuffer:hostPlate[1]
      })+'\n');
      // This observer samples the CPU framebuffer, not GPU output. J still checks every plate pixel.
      nativeReceipt={...nativeReceipt,[plateKey]:nativeReceipt[plateKey].replace(plate,' plate='+cpuPlate[1])};
    }
    const key='rmgui_showcase_backdrops_line',a=cpuReceipt[key],b=nativeReceipt[key];
    if(!a&&!b){same(cpuReceipt,nativeReceipt,`${label}: identical core receipts`);return;}
    const fields=/ cache=(\d+)x(\d+) heap=(\d+)$/;
    const ac=fields.exec(a),bc=fields.exec(b);
    check(ac&&bc,`${label}: malformed documented BACKDROPS cache/heap receipt`);
    const [cw,ch,cpuHeap]=ac.slice(1).map(Number),[nw,nh,nativeHeap]=bc.slice(1).map(Number);
    check([cw,ch,cpuHeap,nw,nh,nativeHeap].every(Number.isSafeInteger)&&
      nw===0&&nh===0&&nativeHeap<=cpuHeap&&cpuHeap-nativeHeap>=cw*ch*4,
      `${label}: BACKDROPS native cache bypass not observed: CPU=${ac[0]} native=${bc[0]}`);
    // Only allocation observations differ; clock, palette, offsets, and every other receipt stay exact.
    same({...cpuReceipt,[key]:a.replace(fields,' cache=<renderer> heap=<renderer>')},
      {...nativeReceipt,[key]:b.replace(fields,' cache=<renderer> heap=<renderer>')},
      `${label}: identical core receipts except source-asserted BACKDROPS cache/heap`);
  }
  for(const [name,page] of [['cpu',cpu],['native',nat]]) {
    const boot=await page.run(installGate,declarations);
    check(boot.pageCount===labels.length,`${name} expected ${labels.length}-page core`);
    if(name==='cpu')check(boot.info.renderer==='cpu'&&!boot.info.fallback,`cpu wrong renderer ${JSON.stringify(boot.info)}`);
    else nativeReceipt(boot.info,'native boot');
  }
  await each(page=>page.viewportFlush());
  // installGate enables host mesh presentation and inspection only for renderer 'gpu'.
  if(await nat.eval('__rmguiShowcase.rendererInfo().renderer')!=='gpu') {
    await nat.call('mesh_presenter',1);
    await nat.eval('__rmguiShowcase.module._rmgui_showcase_gpu_inspect(1)');
    await cpu.call('repaint');
    await each(page=>page.render(0));
  }
  await each(async page=>{
    await page.call('reset');
    check(await page.textCall('select_scheme','default')===0,'default scheme refused');
    check(await page.textCall('select_skin','none')===0,'none skin refused');
  });
  async function nativeScale(scale) {
    const width=1180*scale/100,height=760*scale/100;
    await each(async page=>{
      await page.activate();
      await page.send('Emulation.setDeviceMetricsOverride',{width:1180,height:760,deviceScaleFactor:scale/100,mobile:false});
      await page.eval(`__ratioQueries.slice().filter(query=>!query.matches).forEach(query=>
        query.dispatchEvent(new MediaQueryListEvent('change',{matches:query.matches,media:query.media})))`);
      for(let i=0;i<100;++i) {
        if(await page.call('width')===width&&await page.call('height')===height&&
           new RegExp(`percent=${scale}(?: |$)`).test(await page.textCall('scale_line')))break;
        await delay(20);
      }
      same([await page.call('width'),await page.call('height')],[width,height],`native gate DPR ${scale}% did not reach the core`);
      check(new RegExp(`percent=${scale}(?: |$)`).test(await page.textCall('scale_line')),`native gate UI scale ${scale}% mismatch`);
      await page.render();
    });
  }
  // Native wasm heap ceiling, including inspection-only oracle storage.
  let heapPeak=0;
  async function heap(label) {
    const bytes=await nat.eval('__rmguiShowcase.module.HEAPU8.buffer.byteLength');
    check(Number.isInteger(bytes)&&bytes>0&&bytes<=768*1024*1024,`${label}: native HEAPU8 ${bytes} bytes exceeds 768 MiB`);
    heapPeak=Math.max(heapPeak,bytes);
  }
  async function nativeFrame(label) {
    await heap(label);
    const a=await cpu.snapshot(),b=await nat.snapshot();
    if(JSON.stringify(a.receipt)!==JSON.stringify(b.receipt)) {
      fs.writeFileSync(path.join(work,label+'-cpu.json'),JSON.stringify(a.receipt,null,2)+'\n');
      fs.writeFileSync(path.join(work,label+'-native.json'),JSON.stringify(b.receipt,null,2)+'\n');
    }
    sameCore(a.receipt,b.receipt,label);
    const meshItems=await nat.call('mesh_item_count');
    const diagnostic=await nat.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_gpu_diagnostic())');
    return {info:b.info,meshItems,diagnostic};
  }
  // Inspection-only host oracle for the presented frame: reference provenance
  // and the private CPU replay of the pre-mutation stream (incl. fixtures).
  async function oracle(label,frames) {
    const raw=await nat.eval(`(()=>{const h=__rmguiShowcase,m=h.module,i=h.rendererInfo(),p=i.provenance,r=i.reference;
      if(!p||!p.pixels||!r||!r.pixels)throw new Error('unwired native inspection oracle '+JSON.stringify({frames:i.frames,error:i.frameError}));
      const text=b=>{let t='';for(let k=0;k<b.length;k+=32768)t+=String.fromCharCode.apply(null,b.subarray(k,k+32768));return btoa(t);};
      return {frames:i.frames,width:p.width,height:p.height,sets:p.sets,edgeSource:p.edgeSource,
        index:text(m.HEAPU8.subarray(p.pixels,p.pixels+p.width*p.height*2)),referenceWidth:r.width,referenceHeight:r.height,
        reference:text(m.HEAPU8.subarray(r.pixels,r.pixels+r.width*r.height*4))};})()`);
    check(raw.frames===frames,`${label}: oracle and image describe different native frames`);
    check(raw.edgeSource==='standalone',`${label}: provenance edge source ${raw.edgeSource} is not standalone CPU reference geometry`);
    same([raw.referenceWidth,raw.referenceHeight],[raw.width,raw.height],`${label}: reference and provenance extents differ`);
    return {prov:policy.provenanceGroups(raw,Buffer.from(raw.index,'base64')),
      reference:{width:raw.width,height:raw.height,rgba:Buffer.from(raw.reference,'base64')}};
  }
  async function controlFrame(control,label) {
    await nat.eval(`__rmguiShowcase.gpuControl(${control})`);await cpu.call('repaint');
    await each(page=>page.render(0));
    sameCore((await cpu.snapshot()).receipt,(await nat.snapshot()).receipt,`${label}: control state`);
    const info=await nat.eval('__rmguiShowcase.rendererInfo()');
    nativeReceipt(info,label);await heap(label);
    check(!info.refused&&info.control&&info.control.mode===control,
      `${label}: control receipt ${JSON.stringify({refused:info.refused,unsupported:info.unsupported,control:info.control})}`);
    return {info,image:decodePNG(await nat.png()),cpuImage:decodePNG(await cpu.png()),oracle:await oracle(label,info.frames)};
  }
  // Mesh insertion pixels (union of declared regions) are judged by the bounded mesh checks only.
  const maskOf=(info,image)=>info.regions&&info.regions.length?takeoverMask(image.width,image.height,info.regions):null;
  function cpuAgreement(reference,cpuImage,mask,label) {
    if(policy.equalOutside(reference,cpuImage,mask))return;
    fs.writeFileSync(path.join(work,label+'-reference.png'),encodePNG(reference.width,reference.height,reference.rgba));
    fs.writeFileSync(path.join(work,label+'-cpu-canvas.png'),encodePNG(cpuImage.width,cpuImage.height,cpuImage.rgba));
    throw new Error(`${label}: pre-mutation CPU replay differs from its synchronized CPU canvas`);
  }
  async function controlGate(label,applied) {
    for(const [control,name,fixture] of policy.controls) {
      // Each control owns a fresh unmutated baseline; page-view input can repaint
      // after the scenario screenshot, which must not serve as a later frame's oracle.
      const plain=await controlFrame(0,`${label} ${name} baseline`),plainMask=maskOf(plain.info,plain.image);
      cpuAgreement(plain.oracle.reference,plain.cpuImage,plainMask,`${label}-${name}-baseline`);
      const normal=policy.compareFrame(plain.cpuImage,plain.image,plain.oracle.prov,false,plainMask);
      check(normal.ok,`${label} ${name}: unmutated synchronized baseline rejected\n${policy.failureText(label,normal)}`);
      let baseline=plain;
      if(fixture) {
        baseline=await controlFrame(policy.fixtureBaseline,`${label} ${name} fixture-baseline`);
        check(baseline.info.control.applied===true&&baseline.info.control.fixture===true,
          `${label}: fixture baseline not injected ${JSON.stringify(baseline.info.control)}`);
        const accepted=policy.compareFrame(baseline.oracle.reference,baseline.image,baseline.oracle.prov,false,maskOf(baseline.info,baseline.image));
        check(accepted.ok,`${label}: unmutated fixture baseline rejected\n${policy.failureText(label+' fixture-baseline',accepted)}`);
      }
      const run=await controlFrame(control,`${label} ${name}`),c=run.info.control,mask=maskOf(run.info,run.image);
      if(!c.applied) {
        check(!fixture,`${label} ${name}: injected fixture control not applied ${JSON.stringify(c)}`);
        inapplicable.push(`${label} ${name}`);
        console.log(`INAPPLICABLE ${label} native control ${name}: ${c.reason||'no eligible recorded command'}`);
        continue;
      }
      check(fixture?c.fixture===true:!c.fixture,`${label} ${name}: fixture flag ${c.fixture}`);
      if(fixture)check(policy.equalOutside(run.oracle.reference,baseline.oracle.reference,mask),
        `${label} ${name}: pre-mutation CPU replay differs from its fixture baseline`);
      else cpuAgreement(run.oracle.reference,run.cpuImage,mask,`${label}-${name}`);
      const r=c.rect;
      check(r&&[r.x,r.y,r.w,r.h].every(Number.isInteger)&&r.w>0&&r.h>0,`${label} ${name}: no mutated command rect ${JSON.stringify(c)}`);
      const rejected=policy.compareFrame(run.oracle.reference,run.image,run.oracle.prov,true,mask);
      check(!rejected.ok,`${label} ${name}: J comparator accepted the recorded-stream control ${JSON.stringify(c)}`);
      const local=policy.compareFrame(run.oracle.reference,policy.splice(run.oracle.reference,run.image,r),run.oracle.prov,true,mask);
      check(!local.ok,`${label} ${name}: rejection lies outside mutated command rect ${JSON.stringify(r)}`);
      applied.set(control,applied.get(control)+1);
      const first=rejected.reports.find(entry=>!entry.report.pass);
      console.log(`PASS ${label} native control ${name}: rejected group=${first.key} metric=${first.report.failed_metric} value=${first.report.failed_value} threshold=${first.report.failed_threshold} command=${c.command} op=${c.op}${fixture?' fixture':''}`);
    }
    const restored=await controlFrame(0,`${label} restored`),mask=maskOf(restored.info,restored.image);
    cpuAgreement(restored.oracle.reference,restored.cpuImage,mask,`${label}-restored`);
    const result=policy.compareFrame(restored.cpuImage,restored.image,restored.oracle.prov,false,mask);
    check(result.ok,`${label}: restored native frame rejected\n${policy.failureText(label+' restored',result)}`);
  }
  // CPU-page insertion underlays/edges for the native frame's regions, as the exact gate's syncMeshOracle.
  async function syncMesh() {
    meshUnderlayOracle=null;
    const info=await nat.eval('__rmguiShowcase.rendererInfo()');
    if(info.refused||!info.regions||!info.regions.length)return;
    const bits=await nat.eval(`(()=>{const gl=document.getElementById('rmgui-canvas').getContext('webgl2');return gl.getParameter(gl.SUBPIXEL_BITS);})()`);
    check(Number.isInteger(bits)&&bits>=4&&bits<=16,`unsupported raster precision ${bits}`);
    const encoded=await cpu.eval(`__gate.meshUnderlays(${JSON.stringify(info.regions)},${bits})`);
    meshUnderlayOracle=encoded.map(item=>({...item,pixels:Buffer.from(item.pixels,'base64'),
      overlay:Buffer.from(item.overlay,'base64'),edges:item.edges?Buffer.from(item.edges,'base64'):null}));
    await nat.eval(`(()=>{__gate.call('mesh_underlay_pixels',-1);__gate.call('repaint');__gate.call('repaint');})()`);
    await each(page=>page.render(0));
  }
  const meshControlScales=new Set();
  function meshOverlayComparison(reference,candidate,region,label,prov,oracle,counterfactual=false) {
    const overlay=policy.checkOverlay(reference,candidate,prov,region,oracle.overlay);
    if(!counterfactual)check(overlay.ok,`${label} badge/window overlay rejected ${JSON.stringify(overlay)}`);
    const mesh=boundedMesh(reference,candidate,region,label,{native:true,counterfactual});
    return {ok:overlay.ok&&(counterfactual?mesh.ok:true),overlay,mesh};
  }
  function meshOverlayControls(reference,region,label,prov,oracle) {
    const selected=(x,y)=>x>=region.x&&x<region.x+region.w&&y>=region.y&&y<region.y+region.h&&
      oracle.overlay[(y-region.y)*region.w+x-region.x]===255&&
      prov.finalOverAfterMesh[y*reference.width+x]!==0;
    const visible=(x,y)=>x>=region.x&&x<region.x+region.w&&y>=region.y&&y<region.y+region.h&&
      oracle.overlay[(y-region.y)*region.w+x-region.x]===0&&prov.meshEpoch[y*reference.width+x]!==0;
    const underlay=(x,y)=>((y-region.rect.y)*oracle.width+x-region.rect.x)*4;
    let strongest=[0,0,0],strength=0;
    for(let y=region.y;y<region.y+region.h;++y)for(let x=region.x;x<region.x+region.w;++x) {
      if(!visible(x,y))continue;
      const p=(y*reference.width+x)*4,s=underlay(x,y);
      const residual=[0,1,2].map(c=>reference.rgba[p+c]-oracle.pixels[s+c]);
      const score=residual.reduce((sum,value)=>sum+Math.abs(value),0);
      if(score>strength){strongest=residual;strength=score;}
    }
    const results={};
    for(const kind of ['omit-badge','wrong-badge-colour','shift-badge-position','swap-badge-below-mesh',
      'drop-mesh-texture','flip-orientation']) {
      const rgba=Buffer.from(reference.rgba);
      let changedPixels=0;
      for(let y=region.y;y<region.y+region.h;++y)for(let x=region.x;x<region.x+region.w;++x) {
        const badge=selected(x,y),mesh=visible(x,y),p=(y*reference.width+x)*4,s=underlay(x,y);
        if(kind==='drop-mesh-texture'||kind==='flip-orientation') {
          if(!mesh)continue;
        } else if(!badge)continue;
        const sx=region.rect.x+(x-region.rect.x+Math.floor(region.rect.w/2))%region.rect.w;
        const sy=2*region.rect.y+region.rect.h-1-y;
        const ink=[0,1,2].some(c=>Math.abs(reference.rgba[p+c]-oracle.pixels[s+c])>8);
        for(let c=0;c<3;++c) {
          let value;
          if(kind==='omit-badge')value=oracle.pixels[s+c];
          else if(kind==='wrong-badge-colour')value=255-reference.rgba[p+c];
          else if(kind==='shift-badge-position')value=selected(sx,y)?
            reference.rgba[(y*reference.width+sx)*4+c]:oracle.pixels[s+c];
          else if(kind==='swap-badge-below-mesh')value=reference.rgba[p+c]+strongest[c];
          else if(kind==='drop-mesh-texture')value=ink?[255,0,255][c]:reference.rgba[p+c];
          else value=oracle.pixels[s+c]+(visible(x,sy)?
            reference.rgba[(sy*reference.width+x)*4+c]-oracle.pixels[underlay(x,sy)+c]:0);
          rgba[p+c]=Math.max(0,Math.min(255,value));
        }
        if([0,1,2,3].some(c=>rgba[p+c]!==reference.rgba[p+c]))++changedPixels;
      }
      const result=meshOverlayComparison(reference,{...reference,rgba},region,label,prov,oracle,true);
      check(changedPixels>0&&!result.ok,
        `${label} mesh/overlay ${kind} control accepted or unchanged ${JSON.stringify({changedPixels,...result})}`);
      results[kind]={changedPixels,...result};
      console.log(`PASS ${label} mesh/overlay control ${kind}: changedPixels=${changedPixels} `+
        `overlayMargins=${JSON.stringify({strict:result.overlay.strictMargin,max:result.overlay.maxMargin,
          mae:result.overlay.maeMargin})} meshMargins=${JSON.stringify(result.mesh.margins)}`);
    }
    return results;
  }
  // Bounded insertion checks shared with the exact gate; returns the takeover mask.
  function meshChecks(cpuImage,nativeImage,regions,label,scale,taskbar,info,prov) {
    // Preserve complete abort evidence before any insertion or bounded-mesh assertion.
    fs.writeFileSync(path.join(work,label+'-mesh-cpu.png'),encodePNG(cpuImage.width,cpuImage.height,cpuImage.rgba));
    fs.writeFileSync(path.join(work,label+'-mesh-native.png'),encodePNG(nativeImage.width,nativeImage.height,nativeImage.rgba));
    fs.writeFileSync(path.join(work,label+'-mesh-info.json'),JSON.stringify(info,null,2)+'\n');
    fs.writeFileSync(path.join(work,label+'-mesh-oracles.json'),JSON.stringify(
      meshUnderlayOracle&&meshUnderlayOracle.map(item=>({...item,pixels:item.pixels.toString('base64'),
        overlay:item.overlay.toString('base64'),edges:item.edges?item.edges.toString('base64'):null})),null,2)+'\n');
    if(taskbar)check(regions.some(r=>r.kind==='mesh')&&regions.some(r=>r.kind==='globe'),`${label} missing tray/globe meshes`);
    for(const r of regions) {
      const bound=Math.ceil((r.kind==='globe'?96:64)*scale/100);
      if(clippedMeshRegion(r,bound,label))continue;
      check(['mesh','globe'].includes(r.kind)&&[r.x,r.y,r.w,r.h].every(Number.isInteger)&&
        r.w>0&&r.h>0&&r.w<=bound&&r.h<=bound&&r.x>=0&&r.y>=0&&
        r.x+r.w<=cpuImage.width&&r.y+r.h<=cpuImage.height,`${label} invalid takeover region ${JSON.stringify(r)}`);
      const oracle=meshUnderlayOracle&&meshUnderlayOracle.find(item=>item.icon===r.icon);
      check(oracle,`${label} missing CPU overlay oracle`);
      const comparison=meshOverlayComparison(cpuImage,nativeImage,r,label,prov,oracle);
      r.metrics=comparison.mesh;r.overlay=comparison.overlay;
      if(r.overlay.relaxedPixels)r.controls=meshOverlayControls(cpuImage,r,label,prov,oracle);
      else console.log(`INAPPLICABLE ${label} mesh/overlay controls icon=${r.icon}: no reference opaque OVER after mesh`);
      fs.appendFileSync(path.join(work,'native-mesh.jsonl'),JSON.stringify({label,kind:r.kind,icon:r.icon,
        size:r.rect.w,strictInteriorSamples:r.metrics.strictInteriorSamples,
        strictInteriorSkipped:r.metrics.strictInteriorSkipped,metrics:r.metrics,overlay:r.overlay,controls:r.controls})+'\n');
      if(r.kind==='globe') {
        r.containment=globeContainment(cpuImage,nativeImage,r,regions,label);
        r.orientation=globeOrientation(cpuImage,nativeImage,r,regions,label);
      }
      console.log(`MESH ${label} ${r.kind} icon=${r.icon} mae=${r.metrics.mae}/${r.metrics.limit} strictInteriorSamples=${r.metrics.strictInteriorSamples} interior=${r.metrics.interiorMae}/${r.metrics.strictInteriorSkipped?'SKIPPED':'0.1'} iou=${r.metrics.iou}/${r.metrics.minimumIoU}`);
    }
    return takeoverMask(cpuImage.width,cpuImage.height,regions);
  }
  async function checkScenario(label,before,scale,taskbar,applied,entries) {
      await syncMesh();
      const {info,meshItems,diagnostic}=await nativeFrame(label);
      nativeReceipt(info,label);
      const verdict=policy.classify(info,meshItems,diagnostic);
      const reference=decodePNG(await cpu.png()),candidate=decodePNG(await nat.png());
      if(verdict.kind==='expected-refused') {
        const attemptBefore=info.frames;
        await each(async page=>{await page.call('repaint');await page.render(0);});
        const retried=await nativeFrame(label+' refusal-retry');
        nativeReceipt(retried.info,label+' refusal-retry');
        check(retried.info.refused&&retried.info.opcode===info.opcode&&retried.info.frames===attemptBefore,
          `${label}: refused repaint advanced native frames ${attemptBefore}->${retried.info.frames}`);
        check(!reference.rgba.equals(candidate.rgba),`${label}: refused native page presents the CPU raster`);
        check(diagnostic.includes(info.unsupported)||/unsupported/i.test(diagnostic),`${label}: refusal diagnostic ${diagnostic}`);
        const kind=verdict.entry.refusalKind||'registry';
        refused.push({label,slice:verdict.entry.slice,unsupported:info.unsupported,kind,command:info.command,meshItems});
        fs.appendFileSync(path.join(work,'native.jsonl'),JSON.stringify({label,verdict:'EXPECTED-REFUSED',...refused[refused.length-1],diagnostic})+'\n');
        console.log(`EXPECTED-REFUSED ${label}: slice=${verdict.entry.slice} unsupported=${info.unsupported} kind=${kind} command=${info.command} meshItems=${meshItems} (not a pass)`);
        return;
      }
      check(info.frames>before,`${label}: supported page presented no new native frame`);
      const counters={commands:info.commands,draws:info.draws,instances:info.instances,uploadBytes:info.uploadBytes,
        glyphUploadBytes:info.glyphUploadBytes,imageUploadBytes:info.imageUploadBytes};
      check(['commands','draws','instances'].every(key=>Number.isInteger(counters[key])&&counters[key]>0)&&
        ['uploadBytes','glyphUploadBytes','imageUploadBytes'].every(key=>Number.isInteger(counters[key])&&counters[key]>=0),
        `${label}: invalid native counters ${JSON.stringify(counters)}`);
      const {prov,reference:replayed}=await oracle(label,info.frames);
      const mask=(info.regions||[]).length?meshChecks(reference,candidate,info.regions,label,scale,taskbar,info,prov):null;
      check(policy.equalOutside(replayed,reference,mask),`${label}: host CPU replay oracle differs from the CPU page canvas outside mesh insertions`);
      const result=policy.compareFrame(reference,candidate,prov,false,mask);
      const verdictText=result.ok?'PASS':'FAIL';
      fs.appendFileSync(path.join(work,'native.jsonl'),JSON.stringify({label,verdict:verdictText,...counters,regions:info.regions||[],
        groups:result.reports.map(entry=>({key:entry.key,pixels:entry.pixels,edge:entry.edgePixels,box:entry.box,
          samples:entry.samples||[],report:entry.report}))})+'\n');
      entries.push({label,kinds:'cpu|native',tiles:[thumbnail(reference),thumbnail(candidate)]});
      console.log(`NATIVE ${label} commands=${counters.commands} draws=${counters.draws} instances=${counters.instances} uploadBytes=${counters.uploadBytes} glyphUploadBytes=${counters.glyphUploadBytes} imageUploadBytes=${counters.imageUploadBytes} timing=SwiftShader-software-only-proxy`);
      if(!result.ok) {
        fs.writeFileSync(path.join(work,label+'-cpu-canvas.png'),encodePNG(reference.width,reference.height,reference.rgba));
        fs.writeFileSync(path.join(work,label+'-native-canvas.png'),encodePNG(candidate.width,candidate.height,candidate.rgba));
        failures.push(policy.failureText(label,result));
        console.log(`FAIL ${label}: J comparator rejected native scenario; recorded-stream controls not run on a failing baseline`);
        return;
      }
      if((info.regions||[]).some(region=>region.controls))meshControlScales.add(scale);
      ++supported;
      console.log(`PASS ${label}: core state CPU=native (source-asserted allocation observations checked); J groups=${result.reports.length} max=${result.reports[0].report.max_error} LSB`);
      await controlGate(label,applied);
  }
  const pageNames=await cpu.eval(`Array.from({length:__gate.call('page_count')},(_,i)=>__gate.call('page_label',i))`);
  same(pageNames,await nat.eval(`Array.from({length:__gate.call('page_count')},(_,i)=>__gate.call('page_label',i))`),
    'CPU/native declared pages');
  same(pageNames,labels,'default page coverage preserved');
  async function views(page) {
    const state=await page.snapshot();
    return state.receipt.rmgui_showcase_hotspot_line.filter(line=>line.startsWith('hotspot=page-view ')).map(line=>{
      const match=/ label="([^"]*)"/.exec(line);
      check(match&&match[1],`page-view hotspot lacks declared label: ${line}`);
      return match[1];
    });
  }
  const scenarios=[];
  for(const scale of [100,200]) {
    await each(async page=>{
      await page.call('reset');
      check(await page.textCall('select_scheme','default')===0,'default scheme refused');
      check(await page.textCall('select_skin','none')===0,'none skin refused');
    });
    await nativeScale(scale);
    const applied=new Map(policy.controls.map(([control])=>[control,0])),entries=[],topics=new Set();
    for(let i=0;i<pageNames.length;++i) {
      const page=pageNames[i],label=`${page}-native-${scale}`;
      const before=await nat.eval('__rmguiShowcase.rendererInfo().frames');
      await each(async view=>{
        check(await view.call('select_page',i)===0,`select ${page}`);
        await view.call('pointer_leave');await view.render(2000);
      });
      scenarios.push({page,view:null,scale,label});
      await checkScenario(label,before,scale,page==='TASKBAR',applied,entries);
      const declared=await views(cpu);
      same(await views(nat),declared,`${label}: declared page views`);
      check(new Set(declared).size===declared.length,`${label}: duplicate page-view labels`);
      for(let index=0;index<declared.length;++index) {
        const topic=declared[index],topicLabel=`${page}-view-${index}-${topic.replace(/[^A-Za-z0-9_-]/g,'_')}-native-${scale}`;
        const topicBefore=await nat.eval('__rmguiShowcase.rendererInfo().frames');
        await each(async view=>{
          same(await views(view),declared,`${topicLabel}: page-view declarations changed`);
          await view.click('page-view',index);
          await view.call('pointer_leave');
          await view.call('repaint');
          await view.render(2000);
        });
        topics.add(topic);
        scenarios.push({page,view:topic,index,scale,label:topicLabel});
        console.log(`SCENARIO ${topicLabel}: declared page=${page} view=${JSON.stringify(topic)} index=${index}`);
        await checkScenario(topicLabel,topicBefore,scale,page==='TASKBAR',applied,entries);
      }
    }
    for(const topic of ['SHAPES','GRADIENTS','STROKES'])
      check(topics.has(topic),`declared-topic coverage missing ${topic} at ${scale}%`);
    for(const [control,name] of policy.controls)
      if(!applied.get(control))failures.push(`native control ${name} was never applied and rejected on a passing scenario at ${scale}%`);
    if(!meshControlScales.has(scale))
      failures.push(`six mesh/overlay source-image controls were never rejected on a passing scenario at ${scale}%`);
    if(entries.length)writeSheet(`native-${scale}`,entries,2);
  }
  fs.writeFileSync(path.join(work,'native-scenarios.json'),JSON.stringify(scenarios,null,2)+'\n');
  check(!cpuBrowser.errors.length&&!nativeBrowser.errors.length,
    `browser JS/wasm/GL errors ${JSON.stringify([...cpuBrowser.errors,...nativeBrowser.errors])}`);
  const unavailable=new Browser(['--disable-webgl'],'native-unavailable');
  const fallback=await unavailable.page(origin+'/gpu.html?mode=native');
  const info=await fallback.eval('__rmguiShowcase.rendererInfo()');
  const visible=await fallback.eval(`(()=>{const e=document.getElementById('rmgui-error')||document.getElementById('rmgui-gpu-error');return e&&!e.hidden&&getComputedStyle(e).display!=='none'?e.textContent:''})()`);
  check(info.fallback&&info.renderer==='cpu'&&/WebGL2|GPU.*unavailable|fallback/i.test(visible),
    `native route without WebGL2 has no visible pre-init CPU fallback: ${JSON.stringify({info,visible})}`);
  check(!unavailable.errors.length,`fallback browser errors ${JSON.stringify(unavailable.errors)}`);
  const failedStartBrowser=new Browser([],'native-failed-start');
  const failedStart=await failedStartBrowser.page(origin+'/gpu.html?mode=native',{forceNativeInitFailure:true});
  const failedInfo=await failedStart.eval('__rmguiShowcase.rendererInfo()');
  const fault=await failedStart.eval('({fault:__nativeStartFault,calls:__showcaseCalls})');
  const failedVisible=await failedStart.eval(`(()=>{const e=document.getElementById('rmgui-error')||document.getElementById('rmgui-gpu-error');return e&&!e.hidden&&getComputedStyle(e).display!=='none'?e.textContent:''})()`);
  same(fault.fault.initResults,[0],'native startup fault must execute and observe one successful real C init');
  check(failedInfo.renderer==='none'&&failedInfo.mode==='native'&&failedInfo.fallback===false,
    `native post-init failure silently selected another renderer ${JSON.stringify(failedInfo)}`);
  check(/native.*failed to start/i.test(failedVisible)&&/no CPU fallback/i.test(failedVisible),
    `native post-init failure is not visibly disclosed ${JSON.stringify({failedInfo,failedVisible})}`);
  check(fault.calls.rmgui_showcase_gpu_init===1&&fault.calls.rmgui_showcase_gpu_present===0,
    `native post-init failure presented a frame ${JSON.stringify(fault.calls)}`);
  same(fault.fault.context2DCalls,[],'native post-init failure acquired a 2D canvas context');
  check(!failedStartBrowser.errors.length,`native failed-start browser errors ${JSON.stringify(failedStartBrowser.errors)}`);
  fs.writeFileSync(path.join(work,'native-failed-start.json'),JSON.stringify({
    info:failedInfo,visible:failedVisible,...fault
  },null,2)+'\n');
  console.log('PASS native post-init failure: real C init succeeded, injected JS boundary -1; visible error, renderer=none, no fallback, no present, no 2D context');
  console.log('\nEXPECTED-REFUSED (declared unlanded slices; not passes)');
  for(const row of refused)console.log(`${row.label.padEnd(32)} slice=${row.slice} unsupported=${row.unsupported} kind=${row.kind} command=${row.command} meshItems=${row.meshItems}`);
  console.log(`INAPPLICABLE controls: ${inapplicable.length}`);
  check(!failures.length,failures.join('\n'));
  console.log(`PASS native showcase gate: ${supported} supported page/topic frames J-compared; controls 1/3/4 and six mesh/overlay source-image controls rejected at 100%/200%; ${refused.length} EXPECTED-REFUSED frames are not passes; native HEAPU8 peak=${heapPeak} bytes <= 768 MiB; WebGL2-unavailable native request shows visible CPU fallback; SwiftShader (not hardware evidence); scratch ${work}`);
}

async function main() {
  const server=http.createServer((request,response)=>{
    const pathname=decodeURIComponent(new URL(request.url,'http://localhost').pathname);
    if(pathname==='/favicon.ico'){response.writeHead(204).end();return;}
    const file=path.resolve(site,'.'+pathname);
    if(!file.startsWith(site+path.sep)){response.writeHead(403).end();return;}
    fs.readFile(file,(error,bytes)=>{
      if(error){response.writeHead(404).end();return;}
      response.writeHead(200,{'Content-Type':{'.html':'text/html','.js':'text/javascript','.wasm':'application/wasm'}[path.extname(file)]||'application/octet-stream'});
      response.end(bytes);
    });
  });
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  try {
    const origin=`http://127.0.0.1:${server.address().port}`;
    if(mode==='--native'){await nativeGate(origin);return;}
    const cpuBrowser=new Browser([], 'cpu'),gpuBrowser=new Browser([], 'gpu');
    const cpu=await cpuBrowser.page(origin+'/index.html'), gpu=await gpuBrowser.page(origin+'/gpu.html');
    const pages={cpu,gpu};
    for(const [name,page]of Object.entries(pages)) {
      const boot=await page.run(installGate,declarations);
      check(boot.pageCount===24,`${name} expected same 24-page core`);
      check(boot.info.renderer===name&&!boot.info.fallback,`${name} wrong renderer ${JSON.stringify(boot.info)}`);
    }
    for(const page of Object.values(pages))await page.viewportFlush();
    record('boot:shared-core-renderer',{cpu:'24-page CPU host',gpu:'24-page GPU host'});
    const each=async fn=>{for(const [name,page]of Object.entries(pages))await fn(page,name);};
    // Separate timing-only probe accepts both pre-grow and current receipts.
    // The default differential gate below still requires every current field.
    if(mode==='--pool-first-entry') {
      for(const skin of ['none','experience','lion']) {
        await each(async page=>{
          await page.call('reset');
          check(await page.textCall('select_scheme','default')===0,'default scheme refused');
          check(await page.textCall('select_skin',skin)===0,`${skin} skin refused`);
        });
        for(let i=0;i<labels.length;++i) {
          const before=await gpu.eval('__rmguiShowcase.rendererInfo()');
          await each(async page=>{
            check(await page.call('select_page',i)===0,`select ${labels[i]}`);
            await page.call('pointer_leave');
          });
          await cpu.render(2000);
          const sample=await gpu.eval(`(()=>{
            const start=performance.now();
            __rmguiShowcase.render(2000);
            const fullRenderMs=performance.now()-start;
            return {fullRenderMs,info:__rmguiShowcase.rendererInfo()};
          })()`);
          const info=sample.info;
          check(info.replay===true&&info.frameFailures===0&&
            Number.isFinite(sample.fullRenderMs)&&sample.fullRenderMs>=0&&
            Number.isFinite(info.prepareMs)&&info.prepareMs>=0,
            `${labels[i]} ${skin}: invalid first-entry timing receipt`);
          const row={label:`${labels[i]}-default-${skin}-first-entry`,
            fullRenderMs:sample.fullRenderMs,prepareMs:info.prepareMs,
            poolPrepareMs:info.poolPrepareMs??null,consumeMs:info.consumeMs,
            poolGrows:info.poolGrows??null,replayCreates:info.replayCreates??null,
            beforePoolGrows:before.poolGrows??null,beforeReplayCreates:before.replayCreates??null,
            prepareMsIncludesPool:Number.isFinite(info.poolPrepareMs),
            imageUploadBytes:info.imageUploadBytes,residentHits:info.residentHits,
            poolBytes:info.poolBytes,timing:'SwiftShader software-only proxy; timing-only, not a parity gate'};
          fs.appendFileSync(path.join(work,'pool-first-entry.jsonl'),JSON.stringify(row)+'\n');
          console.log(`POOL-FIRST-ENTRY ${JSON.stringify(row)}`);
        }
      }
      check(!cpuBrowser.errors.length&&!gpuBrowser.errors.length,
        `browser JS/wasm/GL errors ${JSON.stringify([...cpuBrowser.errors,...gpuBrowser.errors])}`);
      console.log(`PASS first-entry timing-only probe; artifacts ${work}; no parity verdict`);
      return;
    }
    async function syncMeshOracle(info) {
      meshUnderlayOracle = null;
      if (!info.regions || !info.regions.length) return;
      const bits=await gpu.eval(`(()=>{const gl=document.getElementById('rmgui-canvas').getContext('webgl2');return gl.getParameter(gl.SUBPIXEL_BITS);})()`);
      check(Number.isInteger(bits)&&bits>=4&&bits<=16,`unsupported raster precision ${bits}`);
      const encoded = await cpu.eval(`__gate.meshUnderlays(${JSON.stringify(info.regions)},${bits})`);
      meshUnderlayOracle = encoded.map(item => ({...item,pixels:Buffer.from(item.pixels,'base64'),
        overlay:Buffer.from(item.overlay,'base64'),edges:item.edges?Buffer.from(item.edges,'base64'):null}));
      await gpu.eval(`(()=>{__gate.call('mesh_underlay_pixels',-1);__gate.call('repaint');__gate.call('repaint');})()`);
      await cpu.render(0); await gpu.render(0);
    }
    const snapshots={},replayLabels=[],replayCounters=new Map(),resizeEvidence=[];
    const receiptHash=state=>crypto.createHash('sha256').update(JSON.stringify(state.receipt)).digest('hex');
    // Counters and the oracle class map of the GPU page's last replayed frame.
    async function replayEvidence(label,mode=0) {
      const evidence=await gpu.eval('__gate.classes()'),info=evidence.info;
      check(info.replay===true,`${label}: GPU frame was not produced by rmgui_replay: ${info.frameError}`);
      check(info.frameFailures===0,`${label}: ${info.frameFailures} GPU replay frame failures: ${info.frameError}`);
      check(info.control&&info.control.mode===mode&&(mode===0||info.control.applied===true),
        `${label}: replay control ${JSON.stringify(info.control)} is not mode ${mode}`);
      // commands: root plus substreams; draws: every traced pass including meshes and the final copy.
      const counters={commands:info.commands,draws:info.draws,instances:info.instances,
        uploadBytes:info.uploadBytes,prepareMs:info.prepareMs,poolPrepareMs:info.poolPrepareMs,
        poolGrows:info.poolGrows,replayCreates:info.replayCreates,consumeMs:info.consumeMs,
        imageAllocationBytes:info.imageAllocationBytes,imagePeakBytes:info.imagePeakBytes,resourceSlots:info.resourceSlots};
      check(['commands','draws','instances'].every(key=>Number.isInteger(counters[key])&&counters[key]>0)&&
        ['uploadBytes','imageAllocationBytes','imagePeakBytes','resourceSlots','poolGrows','replayCreates'].every(key=>Number.isInteger(counters[key])&&counters[key]>=0)&&
        counters.imagePeakBytes>=counters.imageAllocationBytes&&
        [counters.prepareMs,counters.poolPrepareMs,counters.consumeMs].every(ms=>Number.isFinite(ms)&&ms>=0)&&
        counters.prepareMs>=counters.poolPrepareMs,
        `${label}: invalid replay counters ${JSON.stringify(counters)}`);
      const bytes=Buffer.from(evidence.index,'base64'),index=new Uint16Array(evidence.width*evidence.height);
      check(index.length>0&&bytes.length===index.length*2,`${label}: truncated replay class map`);
      check(Array.isArray(evidence.sets)&&evidence.sets.length>0&&evidence.sets.length<=65536&&
        evidence.sets.every(set=>set.length===2&&set.every(n=>Number.isInteger(n)&&n>=0&&n<=0xffffffff)),
        `${label}: malformed replay class table`);
      for(let i=0;i<index.length;++i)index[i]=bytes.readUInt16LE(i*2);
      fs.appendFileSync(path.join(work,'replay.jsonl'),JSON.stringify({label,mode,...counters,
        control:info.control,timing:'SwiftShader software-only proxy'})+'\n');
      return {counters,info,classes:{width:evidence.width,height:evidence.height,sets:evidence.sets,index}};
    }
    async function checkpoint(label,save=false,entries=null) {
      await syncMeshOracle(await gpu.eval('__rmguiShowcase.rendererInfo()'));
      const a=await cpu.snapshot(), b=await gpu.snapshot();
      // Receipts are kept only as failure evidence; hashes are printed on success.
      if(JSON.stringify(a.receipt)!==JSON.stringify(b.receipt)) {
        fs.writeFileSync(path.join(work,label+'-cpu.json'),JSON.stringify(a.receipt,null,2)+'\n');
        fs.writeFileSync(path.join(work,label+'-gpu.json'),JSON.stringify(b.receipt,null,2)+'\n');
      }
      same(a.receipt,b.receipt,`${label}: byte-identical core receipts`);
      const hash=receiptHash(a);
      same(receiptHash(b),hash,`${label}: CPU/GPU state receipt hashes`);
      const replay=await replayEvidence(label);
      check(replay.info.frames===b.info.frames,`${label}: class map and snapshot describe different GPU frames`);
      const cpuPNG=await cpu.png(),gpuPNG=await gpu.png();
      // Pixel comparisons use the actual canvas; visual evidence also includes
      // browser navigation and visible renderer/fallback disclosures.
      if(save){fs.writeFileSync(path.join(work,label+'-cpu.png'),await cpu.screenshot());fs.writeFileSync(path.join(work,label+'-gpu.png'),await gpu.screenshot());}
      const scale=+/percent=(\d+)/.exec(b.receipt.rmgui_showcase_scale_line)[1];
      let metrics;
      try {
        const shell=b.receipt.rmgui_showcase_desktop_line.find(line=>line.startsWith('shell='));
        metrics=compareImages(cpuPNG,gpuPNG,label,b.info,scale,replay.classes,true,shell);
      }
      catch(error) {
        fs.writeFileSync(path.join(work,label+'-cpu-canvas.png'),cpuPNG);
        fs.writeFileSync(path.join(work,label+'-gpu-canvas.png'),gpuPNG);
        throw error;
      }
      if (!metrics.parity.ok) {
        fs.writeFileSync(path.join(work,label+'-cpu-canvas.png'),cpuPNG);
        fs.writeFileSync(path.join(work,label+'-gpu-canvas.png'),gpuPNG);
        console.error(parityFailure(label,metrics.parity));
      }
      if(entries) {
        entries.push({label,kinds:'cpu|gpu|class-status',tiles:[thumbnail(metrics.cpu),thumbnail(metrics.gpu),
          statusThumbnail(metrics.parity.status,metrics.cpu.width,metrics.cpu.height)]});
        replayLabels.push(label);
      }
      replayCounters.set(label,replay.counters);
      snapshots[label]={a,b};
      const c=replay.counters;
      console.log(`${metrics.parity.ok ? 'PASS' : 'FAIL'} ${label}: receipts sha256=${hash} CPU=GPU; class sets=${metrics.parity.sets.length} max=${metrics.maximum} LSB; exceptions=${metrics.regions.length}`);
      console.log(`REPLAY ${label} commands=${c.commands} draws=${c.draws} instances=${c.instances} uploadBytes=${c.uploadBytes} imageAllocationBytes=${c.imageAllocationBytes} imagePeakBytes=${c.imagePeakBytes} resourceSlots=${c.resourceSlots} prepareMs=${c.prepareMs.toFixed(3)} poolPrepareMs=${c.poolPrepareMs.toFixed(3)} poolGrows=${c.poolGrows} replayCreates=${c.replayCreates} consumeMs=${c.consumeMs.toFixed(3)} timing=SwiftShader-software-only-proxy`);
      return {cpu:a,gpu:b};
    }
    async function deviceMetrics(width,height,scale) {
      await each(async page=>{
        await page.activate();
        await page.send('Emulation.setDeviceMetricsOverride',
          {width,height,deviceScaleFactor:scale/100,mobile:false});
        // CDP overrides resolution values but does not emit its change event.
        // Deliver that event on the real MQL the shared host registered.
        await page.eval(`__ratioQueries.slice().filter(query=>!query.matches).forEach(query=>
          query.dispatchEvent(new MediaQueryListEvent('change',{matches:query.matches,media:query.media})))`);
        for(let i=0;i<100;++i) {
          if(await page.call('width')===width*scale/100&&
             await page.call('height')===height*scale/100&&
             /percent=(\d+)/.exec(await page.textCall('scale_line'))[1]===String(scale))break;
          await delay(20);
        }
        same([await page.call('width'),await page.call('height')],[width*scale/100,height*scale/100],
          'device metrics did not reach the shared core: '+await page.eval('JSON.stringify({dpr:devicePixelRatio,width:innerWidth,height:innerHeight,oldMedia:matchMedia("(resolution: 1dppx)").matches,error:document.getElementById("rmgui-error").textContent,diagnostic:__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_diagnostic()),resizeCalls:__showcaseCalls.rmgui_showcase_resize})'));
        check(new RegExp(`percent=${scale}(?: |$)`).test(await page.textCall('scale_line')),'device metrics UI scale mismatch');
        await page.render();
      });
      // Resize may recreate fixed GPU storage; the following steady frame must not grow it.
      const memory=()=>gpu.eval(`(()=>{const i=__rmguiShowcase.rendererInfo();return {imageAllocationBytes:i.imageAllocationBytes,imagePeakBytes:i.imagePeakBytes,resourceSlots:i.resourceSlots,heapBytes:__rmguiShowcase.module.HEAPU8.buffer.byteLength};})()`);
      const resized=await memory();
      await each(page=>page.render(16));
      const steady=await memory();
      same([steady.imageAllocationBytes,steady.resourceSlots,steady.heapBytes],
        [resized.imageAllocationBytes,resized.resourceSlots,resized.heapBytes],
        `DPR ${scale}% ${width}x${height}: steady GPU frame changed image/resource/heap storage`);
      const row={width,height,scale,...steady};
      resizeEvidence.push(row);
      fs.appendFileSync(path.join(work,'resize-memory.jsonl'),JSON.stringify(row)+'\n');
      console.log(`MEMORY DPR=${scale}% css=${width}x${height} imageAllocationBytes=${steady.imageAllocationBytes} imagePeakBytes=${steady.imagePeakBytes} resourceSlots=${steady.resourceSlots} HEAPU8.buffer.byteLength=${steady.heapBytes}`);
    }
    async function globeGate() {
      const evidence={cpu:[],gpu:[]};
      for(const scale of [100,200])for(const size of [48,56,64]) {
        const label=`TASKBAR-vista-${size}-${scale}`,points={};
        await deviceMetrics(1180,760,scale);
        await each(async page=>{
          await page.click('taskbar-size-'+size);await page.click('taskbar-start');
          for(const id of ['gear','bug','bell']) {
            const summary=await page.textCall('desktop_line',0);
            if(!summary.includes(`active=${id} `))await page.click('desk-task-'+id);
            await page.click((id==='bug'?'desk-minimize-':'desk-close-')+id);
          }
          const rows=(await page.snapshot()).receipt.rmgui_showcase_desktop_line;
          const frame=desktopRect(rows.find(row=>row.startsWith('window=volume ')),'frame');
          const area=desktopRect(rows[0],'area'),bar=desktopRect(rows[0],'taskbar');
          const p=await page.hot('desk-title-volume'),target={x:p.x+area[0]-frame[0],y:p.y+bar[1]-frame[1]-frame[3]};
          await page.mouse('mouseMoved',p);await page.mouse('mousePressed',p,'left',1);
          await page.mouse('mouseMoved',target,'left',1);await page.render(160);
          points[page===cpu?'cpu':'gpu']=target;
        });
        const held=await checkpoint(label+'-drag',true);
        for(const name of ['cpu','gpu']) {
          const geometry=globeGeometry(held[name],size,scale,label+' '+name);
          const frame=desktopRect(geometry.rows.find(row=>row.startsWith('window=volume ')),'frame');
          const [x,y,d]=geometry.globe;
          check(insideRect([x+Math.floor(d*.12),y+Math.floor(d*.08),Math.ceil(d*.55),Math.ceil(d*.21)],frame),
            `${label} ${name} window does not cover the protruding test area`);
          check(/drag=volume:/.test(geometry.rows[0]),`${label} ${name} window drag not held`);
          const region=held.gpu.info.regions.find(r=>r.kind==='globe');
          const ink=protrusionInk(decodePNG(await pages[name].png()),region,label+' '+name);
          evidence[name].push({size,scale,globe:geometry.globe,ink});
        }
        await each(async(page,name)=>{
          await page.mouse('mouseReleased',points[name],'left',0);await page.render(1000);
          const summary=await page.textCall('desktop_line',0),[x,y,d]=desktopRect(summary,'start');
          const corner={x:x+Math.floor(d*.12),y:y+Math.floor(d*.08)};
          const cap={x:x+Math.floor(d*.5),y:y+Math.floor(d*.18)};
          for(const [point,reopens] of [[corner,false],[cap,true]]) {
            const nx=2*(point.x-x)+1-d,ny=2*(point.y-y)+1-d;
            same(nx*nx+ny*ny<=d*d,reopens,`${label} manufactured circle disagreement`);
            await page.mouse('mouseMoved',point);
            await page.mouse('mousePressed',point,'left',1);
            await page.mouse('mouseReleased',point,'left',0);
            const rows=(await page.snapshot()).receipt.rmgui_showcase_desktop_line;
            const gear=rows.find(row=>row.startsWith('window=gear '));
            check(gear.includes(`state=${reopens?'open':'closed'} `),
              `${label} ${name} ${reopens?'protruding circular hit lost to window':'rectangular globe hit stole window corner'}`);
            if(!reopens)check(/active=volume /.test(rows[0]),`${label} ${name} corner did not reach underlying window`);
          }
          const globe=desktopRect(await page.textCall('desktop_line',0),'start');
          await page.mouse('mouseMoved',{x:globe[0]+Math.floor(globe[2]/2),y:globe[1]+Math.floor(globe[3]*.18)});
          await page.render(383);
        });
        const hover=await checkpoint(label+'-hover',true);
        for(const name of ['cpu','gpu'])globeGeometry(hover[name],size,scale,label+' hover '+name);
        check(hover.gpu.info.regions.some(r=>r.kind==='globe'&&r.hovered),`${label} protruding hover did not activate GPU globe`);
        const rows=hover.gpu.receipt.rmgui_showcase_desktop_line;
        const volume=desktopRect(rows.find(row=>row.startsWith('window=volume ')),'frame');
        const [ox,oy,d]=desktopRect(rows[0],'start');
        const cap=[ox+Math.ceil(d*.35),oy+Math.ceil(d*.15),Math.floor(d*.3),Math.floor(d*.13)];
        check(insideRect(cap,volume),`${label} hover: volume window no longer covers the protruding cap`);
        const before=decodePNG(await gpu.png());
        await each(page=>page.render(137));
        const after=decodePNG(await gpu.png());
        let moved=0;
        for(let y=cap[1];y<cap[1]+cap[3];++y)for(let x=cap[0];x<cap[0]+cap[2];++x) {
          const p=(y*after.width+x)*4;
          if([0,1,2].some(c=>Math.abs(before.rgba[p+c]-after.rgba[p+c])>1))++moved;
        }
        check(moved>=8,`${label} GPU globe cap hidden under window or static: ${moved}/${cap[2]*cap[3]} cap pixels changed`);
        evidence.gpu[evidence.gpu.length-1].capMotion=moved;
      }
      record('taskbar:globe-geometry',evidence);
      record('taskbar:globe-priority',evidence);
      const contained={cpu:[],gpu:[]};
      for(const scale of [100,200,300,400])for(const size of [48,56,64]) {
        await deviceMetrics(720,520,scale);
        await each(async page=>{await page.click('taskbar-size-'+size);await page.call('pointer_leave');await page.render(1000);});
        const label=`TASKBAR-vista-minimum-${size}-${scale}`,state=await checkpoint(label);
        for(const name of ['cpu','gpu'])contained[name].push(globeGeometry(state[name],size,scale,label+' '+name));
      }
      record('taskbar:globe-containment',contained);
      record('taskbar:tray-geometry',contained);
      await deviceMetrics(1180,760,100);
      await each(async page=>{await page.click('taskbar-size-56');await page.call('pointer_leave');await page.render(1000);});
      fs.writeFileSync(path.join(work,'globe.json'),JSON.stringify({evidence,contained},null,2)+'\n');
    }
    async function trayActionsGate() {
      const evidence=[];
      for(const icon of ['volume','bell','bug','gear']) {
        await each(async page=>{
          await page.call('reset');await page.call('select_page',23);await page.render();
          await page.click('desk-task-volume');
          if(icon==='volume')await page.click('desk-task-volume');
          await page.click('taskbar-'+icon);
        });
        const raised=await checkpoint('TASKBAR-tray-'+icon+'-raise');
        for(const name of ['cpu','gpu'])
          check(raised[name].receipt.rmgui_showcase_desktop_line[0].includes(`active=${icon} `),
            `${name} ${icon} tray did not raise its window`);
        await each(page=>page.click('taskbar-'+icon));
        const minimized=await checkpoint('TASKBAR-tray-'+icon+'-minimize');
        for(const name of ['cpu','gpu'])
          check(minimized[name].receipt.rmgui_showcase_desktop_line.some(row=>row.startsWith(`window=${icon} state=minimized `)),
            `${name} ${icon} tray did not minimize active window`);
        await each(page=>page.click('taskbar-'+icon));
        const restored=await checkpoint('TASKBAR-tray-'+icon+'-restore');
        for(const name of ['cpu','gpu'])
          check(restored[name].receipt.rmgui_showcase_desktop_line.some(row=>row.startsWith(`window=${icon} state=open `)),
            `${name} ${icon} tray did not restore window`);
        if(icon!=='bug') {
          await each(async page=>{await page.click('desk-close-'+icon);await page.click('taskbar-'+icon);});
          const reopened=await checkpoint('TASKBAR-tray-'+icon+'-reopen');
          for(const name of ['cpu','gpu'])
            check(reopened[name].receipt.rmgui_showcase_desktop_line.some(row=>row.startsWith(`window=${icon} state=open `)),
              `${name} ${icon} persistent tray launcher did not reopen closed window`);
        }
        await each(async page=>{
          const title=await page.hot('desk-title-'+icon),tray=await page.hot('taskbar-'+icon);
          await page.mouse('mouseMoved',title);
          await page.mouse('mousePressed',title,'left',1);
          await page.mouse('mouseMoved',tray,'left',1);
          await page.render(160);
        });
        const captured=await checkpoint('TASKBAR-tray-'+icon+'-captured');
        for(const name of ['cpu','gpu'])
          check(captured[name].receipt.rmgui_showcase_desktop_line[0].includes(`drag=${icon}:`),
            `${name} ${icon} tray stole captured window drag`);
        await each(async page=>{
          await page.mouse('mouseReleased',await page.hot('taskbar-'+icon),'left',0);
          await page.render(1000);
        });
        evidence.push(icon);
      }
      record('taskbar:tray-actions',{cpu:evidence,gpu:evidence});
      record('taskbar:tray-priority',{cpu:evidence,gpu:evidence});
      await each(async page=>{
        await page.call('reset');await page.call('select_page',23);
        await page.call('pointer_leave');await page.render();
      });
      const withBadge={cpu:decodePNG(await cpu.png()),gpu:decodePNG(await gpu.png())};
      await each(async page=>{
        for(let n=0;n<12;++n)await page.click('taskbar-count-minus');
        await page.call('pointer_leave');await page.render();
      });
      const zero=await checkpoint('TASKBAR-tray-badge-zero');
      for(const name of ['cpu','gpu']) {
        const image=decodePNG(await pages[name].png());
        const slot=desktopRect(zero[name].receipt.rmgui_showcase_desktop_line[2],'tray');
        let changed=0;
        for(let y=slot[1];y<slot[1]+Math.floor(slot[3]/2);++y)
          for(let x=slot[0]+Math.floor(slot[2]/2);x<slot[0]+slot[2];++x) {
            const p=(y*image.width+x)*4;
            if([0,1,2].some(c=>image.rgba[p+c]!==withBadge[name].rgba[p+c]))++changed;
          }
        check(changed>40,`${name} tray bell count badge has no visible ink`);
      }
      record('taskbar:tray-badge',{cpu:'12 to 0 removes upper-right badge ink',gpu:'same'});
      await each(async page=>{await page.call('reset');await page.call('select_page',23);await page.render();});
    }
    async function taskbarSkinsGate() {
      const skins=['none','bevel-classic','flat-hairline','pixel-retro','experience','lion','remix'];
      const evidence={cpu:[],gpu:[]};
      for(const scheme of ['default','catppuccin-latte'])for(const skin of skins)for(const size of [48,56,64]) {
        await each(async page=>{
          await page.call('reset');
          await page.textCall('select_skin',skin);
          await page.textCall('select_scheme',scheme);
          await page.call('select_page',23);
          await page.click('taskbar-size-'+size);
          await page.call('pointer_leave');
          await page.render(2000);
        });
        await syncMeshOracle(await gpu.eval('__rmguiShowcase.rendererInfo()'));
        const label=`TASKBAR-${scheme}-${skin}-${size}`,state={cpu:await cpu.snapshot(),gpu:await gpu.snapshot()};
        if(JSON.stringify(state.cpu.receipt)!==JSON.stringify(state.gpu.receipt))
          for(const name of ['cpu','gpu'])fs.writeFileSync(path.join(work,label+'-'+name+'.json'),JSON.stringify(state[name].receipt,null,2)+'\n');
        same(state.cpu.receipt,state.gpu.receipt,`${label} byte-identical core receipts`);
        same(state.cpu.receipt.rmgui_showcase_skin_name,skins,`${label} structural skin choices`);
        const replay=await replayEvidence(label);
        check(replay.info.frames===state.gpu.info.frames,`${label}: class map and snapshot describe different GPU frames`);
        const shell=state.cpu.receipt.rmgui_showcase_desktop_line.find(line=>line.startsWith('shell='));
        if(!shell) {
          globeGeometry(state.cpu,size,100,label+' CPU');
          globeGeometry(state.gpu,size,100,label+' GPU');
          check(state.gpu.info.regions.filter(r=>r.kind==='mesh').length===4,`${label} missing legacy mesh slots`);
        } else if(skin==='lion') {
          check(shell.includes('shell=tiger ')&&shell.includes(' dock_progress_q16=0 '),
            `${label} hidden Tiger Dock did not settle`);
          check(state.gpu.info.regions.some(r=>r.kind==='mesh'&&r.icon===1),
            `${label} missing Track Info volume mesh insertion`);
        } else {
          check(shell.includes('shell=vista ')&&desktopRect(shell,'taskbar')[3]===24,
            `${label} Vista taskbar follows mesh specimen size`);
          check(state.gpu.info.regions.some(r=>r.kind==='mesh'&&r.icon===1)&&
            state.gpu.info.regions.some(r=>r.kind==='globe'&&r.icon===0),
            `${label} missing Controls mesh or Start globe insertion`);
        }
        compareImages(await cpu.png(),await gpu.png(),label,state.gpu.info,100,replay.classes,scheme==='default',shell);
        for(const name of ['cpu','gpu'])
          evidence[name].push({scheme,skin,size,shell:shell||'legacy',
            insertions:state[name].info.regions.map(region=>({icon:region.icon,pixels:region.w*region.h}))});
        console.log(`PASS ${label}: byte-identical receipts; class-aware non-mesh chrome${scheme==='default'?'; bounded tray/globe mesh parity':''}`);
      }
      await each(async page=>{
        await page.textCall('select_scheme','default');
        await page.textCall('select_skin','none');
        await page.render(2000);
      });
      record('taskbar:unplated-skins',{...evidence,native:'test-tray_icons independently checks every underlay pixel at all sizes and scales'});
    }
    async function idleGate(label) {
      await each(async page=>{await page.call('pointer_leave');await page.render(5000);await page.eval('__rmguiShowcase.freeze(false)');});
      await delay(1000);
      const counts={};
      for(const [name,page]of Object.entries(pages))counts[name]=await page.eval('__rmguiShowcase.presented()');
      await delay(250);
      for(const [name,page]of Object.entries(pages)) {
        same(await page.eval('__rmguiShowcase.presented()'),counts[name],`${name} ${label} idle repaints`);
        await page.eval('__rmguiShowcase.freeze(true)');
        check(await page.call('advance',0)===0,`${name} ${label} core is not idle`);
      }
      await checkpoint(label+'-idle');
      record(label==='TASKBAR'?'pacing:TASKBAR-idle':'pacing:idle',{cpu:true,gpu:true});
    }
    // Hover the open bell window's tray icon, then drag its title onto the taskbar.
    async function taskbarHoverDrag(prefix,entries=null,skin='none') {
      const period=skin==='lion'||skin==='experience';
      const origins=new Map(),heldPoints=new Map(),heldPixels=new Map(),heldFrames=new Map();
      await each(async page=>{
        const p=await page.hot(skin==='lion'?'shell-hit-10':skin==='experience'?'shell-hit-1':'taskbar-bell');
        await page.mouse('mouseMoved',p);await page.render(80);
      });
      await checkpoint(prefix+'-hover',true,entries);
      await each(async (page,name)=>{
        const rows=await page.eval('__rmguiShowcase.hotspots()');
        const line=rows.find(line=>/^hotspot=desk-title-/.test(line));
        check(line,`${prefix} opened bell has no draggable window`);
        const kind=/hotspot=([^ ]+)/.exec(line)[1];
        // Activation changes keyboard-focus chrome independently of translation.
        await page.click(kind);
        const p=await page.hot(kind);
        await page.mouse('mouseMoved',p);await page.mouse('mousePressed',p,'left',1);
        const desktop=await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_desktop_line(0))');
        const area=desktopRect(desktop,'area');
        const windows=await page.run(()=>{
          const m=__rmguiShowcase.module;
          return Array.from({length:m._rmgui_showcase_desktop_count()},
            (_,i)=>m.UTF8ToString(m._rmgui_showcase_desktop_line(i)));
        });
        const id=kind.slice('desk-title-'.length),row=windows.find(line=>line.startsWith(`window=${id} `));
        origins.set(name,{id,area,frame:desktopRect(row,'frame'),
          renders:+/client_renders=(\d+)/.exec(row)[1]});
        heldPoints.set(name,{x:area[0]+area[2]-1,y:area[1]+area[3]+20});
        await page.mouse('mouseMoved',{x:p.x+34,y:area[1]+area[3]+20},'left',1);
        await page.render(160);
      });
      const translated=await checkpoint(prefix+'-drag',true,entries);
      for(const name of ['cpu','gpu']) {
        const origin=origins.get(name),[x,y,w,h]=origin.frame,area=origin.area;
        const rows=translated[name].receipt.rmgui_showcase_desktop_line;
        const row=rows.find(line=>line.startsWith(`window=${origin.id} `));
        same(desktopRect(row,'frame'),[Math.max(area[0],Math.min(x+34,area[0]+area[2]-w)),
          area[1]+area[3]-h,w,h],`${prefix} ${name} 34px drag translation is not exact`);
        same(+/client_renders=(\d+)/.exec(row)[1],origin.renders,
          `${prefix} ${name} translated drag re-rendered its client`);
        same(await pages[name].call('desktop_line',0),rows[0],
          `${prefix} ${name} snapshot mutated the translated gesture`);
      }
      await each(async (page,name)=>{
        await page.mouse('mouseMoved',heldPoints.get(name),'left',1);await page.render(160);
      });
      const dragged=await checkpoint(prefix+'-drag-right',true,entries);
      for(const name of ['cpu','gpu']) {
        const rows=dragged[name].receipt.rmgui_showcase_desktop_line;
        const summary=rows[0],drag=/drag=([^: ]+):/.exec(summary);
        check(drag,`${prefix} ${name} taskbar drag not held`);
        const row=rows.find(line=>line.startsWith(`window=${drag[1]} `));
        same(await pages[name].call('desktop_line',0),summary,
          `${prefix} ${name} snapshot mutated the held gesture`);
        const frame=/frame=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(row).slice(1).map(Number);
        let bar=desktopRect(summary,'taskbar');
        const area=/area=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(summary).slice(1).map(Number);
        if(period&&!bar[3])bar=[area[0],area[1]+area[3],area[2],0];
        const origin=origins.get(name),[x,y,w,h]=origin.frame;
        same(drag[1],origin.id,`${prefix} ${name} dragged a different window`);
        check(summary.includes(`drag=${origin.id}:MOVE `),`${prefix} ${name} title drag is not MOVE`);
        same(frame,[area[0]+area[2]-w,area[1]+area[3]-h,w,h],
          `${prefix} ${name} drag must clamp exactly at both work-area edges and preserve dimensions`);
        same(+/client_renders=(\d+)/.exec(row)[1],origin.renders,
          `${prefix} ${name} drag re-rendered its client`);
        heldFrames.set(name,frame);
        heldPixels.set(name,decodePNG(await pages[name].png()));
        check(frame[1]+frame[3]===area[1]+area[3]&&frame[1]+frame[3]<=bar[1],
          `${prefix} ${name} taskbar-bottom drag did not clamp the retained frame above the bar`);
        fs.appendFileSync(path.join(work,'taskbar-overlap.jsonl'),
          JSON.stringify({prefix,name,frame,bar,area,translation:[frame[0]-x,frame[1]-y],clientRenders:origin.renders})+'\n');
      }
      await each(async (page,name)=>{
        await page.mouse('mouseReleased',heldPoints.get(name),'left',0);await page.render(1000);
        const state=(await page.eval('__rmguiShowcase.hotspots()'))
          .find(line=>line.startsWith('hotspot=taskbar-state '));
        check(state&&state.includes(' active=none '),
          `${prefix} ${name} neutral drop point activated an unrelated taskbar animation`);
      });
      const settled=await checkpoint(prefix+'-settled',true,entries);
      for(const name of ['cpu','gpu']) {
        const origin=origins.get(name),row=settled[name].receipt.rmgui_showcase_desktop_line
          .find(line=>line.startsWith(`window=${origin.id} `));
        const frame=heldFrames.get(name),before=heldPixels.get(name),after=decodePNG(await pages[name].png());
        same(desktopRect(row,'frame'),frame,`${prefix} ${name} release moved the retained window`);
        same(+/client_renders=(\d+)/.exec(row)[1],origin.renders,
          `${prefix} ${name} release re-rendered its unchanged client`);
        for(let y=frame[1];y<frame[1]+frame[3];++y) {
          const start=(y*before.width+frame[0])*4,end=start+frame[2]*4;
          same(after.rgba.subarray(start,end),before.rgba.subarray(start,end),
            `${prefix} ${name} held/settled window pixels differ at row ${y}`);
        }
      }
    }
    async function selectStyle(skin) {
      await each(async page=>{
        await page.call('reset');
        check(await page.textCall('select_skin',skin)===0,`${skin} skin refused`);
        check(await page.textCall('select_scheme','default')===0,'default scheme refused');
      });
    }
    // Every page, Settings and TASKBAR hover/drag under scheme default, per skin.
    async function replayMatrix() {
      for(const skin of ['none','experience','lion']) {
        const suffix=`default-${skin}`,entries=[];
        await selectStyle(skin);
        for(let i=0;i<labels.length;++i) {
          const before=await gpu.eval('__rmguiShowcase.rendererInfo()');
          await each(async page=>{
            check(await page.call('select_page',i)===0,`select ${labels[i]}`);
            await page.call('pointer_leave');await page.render(2000);
          });
          const first=await gpu.eval('__rmguiShowcase.rendererInfo()');
          check(Number.isFinite(first.poolPrepareMs)&&first.poolPrepareMs>=0&&
            first.prepareMs>=first.poolPrepareMs,`${labels[i]} ${suffix}: missing inclusive pool preparation timing`);
          check(first.poolBytes<=256*1024*1024,`${labels[i]} ${suffix}: steady pool budget exceeded`);
          const entry={label:`${labels[i]}-${suffix}-first-entry`,
            prepareMs:first.prepareMs,poolPrepareMs:first.poolPrepareMs,consumeMs:first.consumeMs,
            poolGrows:first.poolGrows,replayCreates:first.replayCreates,
            beforePoolGrows:before.poolGrows,beforeReplayCreates:before.replayCreates,
            imageUploadBytes:first.imageUploadBytes,residentHits:first.residentHits,
            poolBytes:first.poolBytes,timing:'SwiftShader software-only proxy'};
          fs.appendFileSync(path.join(work,'pool-first-entry.jsonl'),JSON.stringify(entry)+'\n');
          console.log(`POOL ${entry.label} prepareMs=${entry.prepareMs.toFixed(3)} poolPrepareMs=${entry.poolPrepareMs.toFixed(3)} poolGrows=${entry.poolGrows} replayCreates=${entry.replayCreates} poolBytes=${entry.poolBytes} timing=SwiftShader-software-only-proxy`);
          if(skin==='none'&&labels[i]==='BACKDROPS') {
            check(first.poolGrows>before.poolGrows,'BACKDROPS first same-viewport entry did not grow its pools');
            same(first.replayCreates,before.replayCreates,'BACKDROPS first entry rebuilt replay instead of growing');
            record('replay:BACKDROPS-in-place-grow',{
              cpu:'same-viewport BACKDROPS page rendered; shared parity checkpoint follows',
              gpu:entry});
          }
          await checkpoint(`${labels[i]}-${suffix}-page`,false,entries);
        }
        await each(async page=>{
          await page.call('select_page',0);await page.call('pointer_leave');await page.render(1000);
          await page.click('settings');await page.render(1000);
        });
        await checkpoint(`Settings-${suffix}`,true,entries);
        await each(page=>page.click('settings-close'));
        await each(async page=>{
          await page.call('select_page',23);await page.render(2000);
          if(skin!=='lion'&&skin!=='experience')await page.click('taskbar-bell');
          await page.render(80);
        });
        await taskbarHoverDrag(`TASKBAR-${suffix}`,entries,skin);
        writeSheet(`replay-${suffix}`,entries,2);
        record(`replay:${suffix}`,{cpu:`${entries.length} CPU canvases`,gpu:`${entries.length} class-aware replay checkpoints`});
      }
      record('replay:settings',{cpu:'Settings open per skin',gpu:'class-aware replay parity per skin'});
      record('replay:taskbar-hover-drag',{cpu:'bell hover and taskbar drag per skin',gpu:'class-aware replay parity plus tray/globe mesh bounds per skin'});
    }
    /* Negative controls mutate the actual recorded GPU stream only; the same
     * comparator that passes the unmutated frame must reject both. */
    async function controlGate() {
      const entries=[],evidence={drop:[],clip:[]};
      await selectStyle('none');
      for(let i=0;i<labels.length;++i) {
        const page=labels[i],tiles=[];
        await each(async view=>{
          check(await view.call('select_page',i)===0,`select ${page}`);
          await view.call('pointer_leave');await view.render(2000);
        });
        await checkpoint(`${page}-control-normal`);
        const cpuImage=decodePNG(await cpu.png());
        for(const [mode,name] of [[1,'drop'],[2,'clip-shift']]) {
          // gpu_control repaints the GPU core; the CPU page repaints in lockstep.
          await gpu.eval(`__rmguiShowcase.gpuControl(${mode})`);await cpu.call('repaint');
          await each(view=>view.render(0));
          same((await gpu.snapshot()).receipt,(await cpu.snapshot()).receipt,`${page} ${name}: control changed core state`);
          const {info,classes}=await replayEvidence(`${page}-control-${name}`,mode);
          const gpuImage=decodePNG(await gpu.png());
          const parity=classParity(cpuImage,gpuImage,classes,takeoverMask(gpuImage.width,gpuImage.height,info.regions||[]));
          const exceeding=parity.sets.reduce((n,s)=>n+s.exceeding,0);
          check(!parity.ok,`${page} ${name}: comparator accepted the recorded-stream negative control ${JSON.stringify(info.control)}`);
          if(mode===1) {
            const r=info.control.rect;
            check(r&&r.w>0&&r.h>0,`${page} drop: no visible dropped command rect ${JSON.stringify(info.control)}`);
            let inside=0;
            for(let y=Math.max(0,r.y);y<Math.min(gpuImage.height,r.y+r.h);++y)
              for(let x=Math.max(0,r.x);x<Math.min(gpuImage.width,r.x+r.w);++x)if(parity.status[y*gpuImage.width+x]===2)++inside;
            check(inside>0,`${page} drop: rejection lies outside dropped command ${info.control.command} rect ${JSON.stringify(r)}`);
          } else check(info.control.shifted>0,`${page} clip-shift: no recorded clip shifted ${JSON.stringify(info.control)}`);
          const failing=parity.sets.filter(s=>!s.ok).map(s=>s.name);
          evidence[mode===1?'drop':'clip'].push({page,control:info.control,exceeding,failing});
          tiles.push(thumbnail(gpuImage),statusThumbnail(parity.status,gpuImage.width,gpuImage.height));
          console.log(`PASS ${page} negative ${name}: comparator rejected ${exceeding} pixels; failing classes=${failing.join(',')}`);
        }
        await gpu.eval('__rmguiShowcase.gpuControl(0)');await cpu.call('repaint');
        await each(view=>view.render(0));
        await checkpoint(`${page}-control-restored`);
        entries.push({label:page,kinds:'gpu-drop|drop-status|gpu-clip-shift|clip-status',tiles});
      }
      writeSheet('replay-negative-controls',entries,2);
      record('replay:negative-drop',{cpu:'unchanged CPU oracle',gpu:evidence.drop});
      record('replay:negative-clip-shift',{cpu:'unchanged CPU oracle',gpu:evidence.clip});
    }
    await replayMatrix();
    await controlGate();
    await selectStyle('none');
    const actions=['live-specimen','live-specimen','live-specimen','live-specimen','live-specimen','panel-tab',
      'desk-experience','menu-action','run','dock-tab-console','images-narrower','pane-bottom','modal-open',
      'progress-value','skins-palette','settings','draw-resize','page-view','layout-grow','shake','stage','drift','settings','taskbar-bell'];
    for(let i=0;i<labels.length;++i) {
      const label=labels[i];
      await each(async page=>{check(await page.call('select_page',i)===0,`select ${label}`);await page.render();});
      const before=await checkpoint(label,captures.has(label));
      check(await cpu.textCall('page_label',i)===label,`page table entry ${i} is not ${label}`);
      await each(page=>page.click(actions[i]));
      await each(page=>page.render(80));
      const after=await checkpoint(label+'-interaction');
      for(const name of ['cpu','gpu'])check(JSON.stringify(before[name].receipt)!==JSON.stringify(after[name].receipt),`${label} ${name}: hotspot interaction did nothing`);
      for(const name of ['cpu','gpu'])check(after[name].counts.rmgui_showcase_pointer_button>=before[name].counts.rmgui_showcase_pointer_button+2,`${label} ${name}: unwired browser primary pointer pipeline`);
      record('page:'+label,{cpu:actions[i],gpu:actions[i]});
      if(label==='OVERLAY')await each(page=>page.key('Escape'));
      if(label==='KERNEL'||label==='ABOUT')await each(page=>page.click('settings-close'));
      if(label==='TASKBAR') {
        await taskbarHoverDrag('TASKBAR');
        record('taskbar:bell-hover-drag',{cpu:true,gpu:true});
        const globeFrames={cpu:[],gpu:[]};
        for(const dt of [137,246]) {
          await each(async page=>{const p=await page.hot('taskbar-start');await page.mouse('mouseMoved',p);await page.render(dt);});
          const state=await checkpoint('TASKBAR-globe-'+dt,true);
          check(state.gpu.info.regions.some(r=>r.kind==='globe'&&r.hovered),'globe hover did not activate embedded Hover');
          for(const name of ['cpu','gpu'])globeFrames[name].push(decodePNG(await pages[name].png()));
        }
        const globeRegion=(await gpu.snapshot()).info.regions.find(region=>region.kind==='globe');
        const changed={};
        for(const name of ['cpu','gpu']) {
          let pixels=0;
          const frames=globeFrames[name];
          for(let y=globeRegion.y;y<globeRegion.y+globeRegion.h;++y)for(let x=globeRegion.x;x<globeRegion.x+globeRegion.w;++x) {
            const p=(y*frames[0].width+x)*4;
            if([0,1,2].some(c=>Math.abs(frames[0].rgba[p+c]-frames[1].rgba[p+c])>1))++pixels;
          }
          check(pixels>16,`${name} globe Hover did not change visible textured pixels`);
          changed[name]=pixels;
        }
        record('taskbar:globe-ink-motion',changed);
        await globeGate();
        await idleGate('TASKBAR');
        await taskbarSkinsGate();
        await trayActionsGate();
      }
    }
    await each(async page=>{
      await page.call('select_page',0);await page.render();
      const target=await page.hot('page-tab',1),expected=+/page=(\d+)/.exec(target.line)[1];
      await page.click('page-tab',1);check(await page.call('page')===expected,'page-tab DOM navigation unwired');
      await page.click('bank-tab',1);check(await page.call('page')!==expected,'bank-tab DOM navigation unwired');
      await page.click('bank-tab',0);await page.click('page-tab',0);
    });
    await checkpoint('page-bank-tabs');record('navigation:page-bank-tabs',{cpu:true,gpu:true});
    await each(async page=>{
      const before=await page.eval('__rmguiShowcase.liveLine()'),p=await page.hot('live-specimen');
      const activations=+/activations=(\d+)/.exec(before)[1];
      await page.send('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:1});
      await page.send('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{id:1,x:p.x,y:p.y,radiusX:8,radiusY:8,force:1}]});
      await page.render();
      await page.send('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{id:1,x:p.x+2,y:p.y+2,radiusX:8,radiusY:8,force:1}]});
      await page.render();
      await page.send('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await page.render();
      check(+/activations=(\d+)/.exec(await page.eval('__rmguiShowcase.liveLine()'))[1]===activations+1,'touch PointerEvents did not activate exactly once');
      await page.send('Emulation.setTouchEmulationEnabled',{enabled:false});
    });
    await checkpoint('touch-pointer');record('pointer:touch',{cpu:true,gpu:true});
    await each(async page=>{await page.call('select_page',4);await page.render();await page.click('live-specimen');});
    await each(async page=>{await page.key('Z');await page.render();});
    let textState=await checkpoint('text-input');
    for(const name of ['cpu','gpu'])check(/text="[^"]*Z"/.test(textState[name].receipt.rmgui_showcase_entry_line),`${name} printable input unwired`);
    const copied={};
    await each(async(page,name)=>{
      await page.call('select_page',17);await page.render();await page.click('page-view',1);
      await page.click('doc-prose');await page.key('a',2);await page.key('c',2);
      copied[name]=await page.textCall('clipboard');
      check(copied[name].length>0&&await page.eval('navigator.clipboard.readText()')===copied[name],
        `${name} document Ctrl+A/C native clipboard bytes differ`);
      await page.call('select_page',4);await page.render();await page.click('live-specimen');
    });
    await each(async page=>{
      await page.activate();
      await page.eval("navigator.clipboard.writeText('Paste Ω')");
      await page.key('v',2);
      for(let i=0;i<100;++i){
        if(/Paste Ω/.test(await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_entry_line())')))break;
        await delay(10);
      }
      await page.render();
    });
    textState=await checkpoint('clipboard-paste');
    await each(async page=>{
      const before=await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_entry_line())');
      await page.eval(`(()=>{
        const canvas=document.getElementById('rmgui-canvas');
        canvas.dispatchEvent(new CompositionEvent('compositionstart',{bubbles:true,data:''}));
        canvas.dispatchEvent(new CompositionEvent('compositionupdate',{bubbles:true,data:'候'}));
        canvas.dispatchEvent(new InputEvent('beforeinput',{bubbles:true,cancelable:true,inputType:'insertCompositionText',data:'候',isComposing:true}));
        canvas.dispatchEvent(new CompositionEvent('compositionend',{bubbles:true,data:'候'}));
      })()`);
      await page.render();
      same(await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_entry_line())'),before,
        'composition/beforeinput changed the keydown-only host contract');
      await page.key('é');
      const after=await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_entry_line())');
      check((after.match(/é/g)||[]).length===1&&!after.includes('候'),'printable Unicode did not insert once after composition events');
    });
    await checkpoint('composition-contract');
    record('keyboard:composition-contract',{cpu:'composition/beforeinput ignored; printable Unicode keydown inserted once',gpu:'same existing keydown-only behavior; not an IME-support claim'});
    const clipboardEvidence={};
    for(const [name,page]of Object.entries(pages)) {
      const transports=await page.eval('__transports');
      check(transports.clipboard.includes(copied[name]),`${name} Ctrl+C never delivered copied document bytes`);
      check(/Paste Ω/.test(textState[name].receipt.rmgui_showcase_entry_line),`${name} paste bytes never reached field`);
      clipboardEvidence[name]='printable field input / document Ctrl+A+Ctrl+C clipboard write / field paste UTF-8';
      await page.key('Backspace');await page.key('ArrowLeft',8);await page.key('Tab',8);
    }
    record('keyboard:text-shortcuts-clipboard',clipboardEvidence);
    await each(async page=>{
      await page.call('select_page',11);await page.render();const p=await page.hot('scroll-both');
      await page.send('Input.dispatchMouseEvent',{type:'mouseWheel',x:p.x,y:p.y,deltaX:100,deltaY:100});await page.render();
      await page.mouse('mousePressed',p,'middle',4);
      await page.mouse('mouseMoved',{x:p.x-35,y:p.y-35},'middle',4);
      await page.mouse('mouseReleased',{x:p.x-35,y:p.y-35},'middle',0);
    });
    const scrolling=await checkpoint('wheel-middle-pan');
    for(const name of ['cpu','gpu'])check(scrolling[name].receipt.rmgui_showcase_hotspot_line.some(line=>/hotspot=scroll-both .*offset=[1-9]/.test(line)),`${name} wheel/middle pan no scroll`);
    record('pointer:wheel-middle-pan',{cpu:true,gpu:true});
    await each(async page=>{await page.call('select_page',17);await page.render();await page.click('page-view',1);});
    await each(async page=>{
      const p=await page.hot('doc-prose');await page.mouse('mouseMoved',p);
      await page.mouse('mousePressed',p,'right',2);await page.mouse('mouseReleased',p,'right',0);
    });
    const context=await checkpoint('context-menu');
    for(const name of ['cpu','gpu'])check(context[name].receipt.rmgui_showcase_doc_line.some(line=>/menu=prose/.test(line)),`${name} browser contextmenu unwired`);
    await each(page=>page.key('Escape'));
    record('pointer:context-click',{cpu:true,gpu:true});
    await each(async page=>{
      await page.call('select_page',20);await page.render();await page.click('page-view',2);
      await page.click('crosshair');
      check(await page.eval("document.getElementById('rmgui-canvas').style.cursor")==='none','target cursor not hidden');
      await page.key('Escape');
      check(await page.eval("document.getElementById('rmgui-canvas').style.cursor")!=='none','target cursor not restored');
    });
    await checkpoint('cursor-target');
    record('presentation:host-cursor',{cpu:true,gpu:true});
    await each(async page=>{
      await page.call('select_page',9);await page.render();
      const p=await page.hot('dock-title-project');
      await page.mouse('mouseMoved',p);await page.mouse('mousePressed',p,'left',1);
      await page.mouse('mouseMoved',{x:p.x+40,y:p.y+30},'left',1);
      await page.eval("window.dispatchEvent(new Event('blur'))");await page.render();
    });
    const canceled=await checkpoint('pointer-cancel');
    for(const name of ['cpu','gpu'])check(/drag=- /.test(canceled[name].receipt.rmgui_showcase_dock_line[0]),`${name} blur left dock drag held`);
    await each(page=>page.mouse('mouseReleased',{x:500,y:300},'left',0));
    record('pointer:capture-cancel',{cpu:true,gpu:true});
    await each(async page=>{await page.call('select_page',0);await page.render();await page.click('settings');await page.click('interface-tab');});
    for(const [kind,index,receipt,pattern]of [
      ['scheme',1,'style_line',/scheme=(?!default)/], ['skin',1,'style_line',/skin=/],
      ['font',2,'font_line',/interface=serif/], ['sans-serif-font',1,'font_line',/sans-serif=noto-serif/],
    ]) {
      await each(async page=>{
        await page.render(1000);await page.click(kind);await page.click(kind+'-option',index);
        await page.key('Escape');await page.render(1000);
      });
      const selected=await checkpoint('Settings-'+kind,kind==='skin');
      for(const name of ['cpu','gpu'])check(pattern.test(selected[name].receipt['rmgui_showcase_'+receipt]),`${name} Settings ${kind} did not select`);
      record('settings:'+kind,{cpu:true,gpu:true});
    }
    const selectedSkin=await checkpoint('Settings-selected-skin',true);
    check(selectedSkin.cpu.receipt.rmgui_showcase_style_line.includes('skin='),'selected skin disappeared');
    await each(async page=>{
      await page.send('Emulation.setDeviceMetricsOverride',{width:720,height:520,deviceScaleFactor:2,mobile:false});
      for(let i=0;i<100;++i){
        if(/percent=200/.test(await page.eval('__rmguiShowcase.scale()')))break;
        await delay(20);
      }
      await page.render();
    });
    const scaled=await checkpoint('Settings-scale');
    for(const name of ['cpu','gpu'])check(/percent=200/.test(scaled[name].receipt.rmgui_showcase_scale_line),`${name} scale not applied`);
    record('settings:scale',{cpu:true,gpu:true});
    await each(async page=>{
      await page.send('Emulation.setDeviceMetricsOverride',{width:1180,height:760,deviceScaleFactor:1,mobile:false});
      for(let i=0;i<100;++i){
        if(/percent=100/.test(await page.eval('__rmguiShowcase.scale()')))break;
        await delay(20);
      }
      await page.render();
    });
    await each(page=>page.click('export'));
    const exported=await checkpoint('export');
    const bytes=exported.cpu.receipt.rmgui_showcase_export_text;
    check(bytes&&exported.cpu.receipt.rmgui_showcase_export_ok===1,'export did not verify');
    const ioEvidence={};
    const importPath=path.join(work,'roundtrip.kdl');fs.writeFileSync(importPath,bytes);
    for(const [name,page]of Object.entries(pages)) {
      const transports=await page.eval('__transports');
      check(transports.downloads.some(download=>download.name.endsWith('.kdl'))&&transports.blobs.includes(bytes)&&transports.clipboard.includes(bytes),`${name} export bytes not delivered to named download Blob+clipboard`);
      const download=path.join(page.browser.downloads,transports.downloads[0].name);
      for(let i=0;i<500&&!fs.existsSync(download);++i)await delay(10);
      check(fs.existsSync(download)&&fs.readFileSync(download,'utf8')===bytes,`${name} native download bytes differ`);
      await page.activate();
      check(await page.eval('navigator.clipboard.readText()')===bytes,`${name} native export clipboard bytes differ`);
      await page.click('import');
      check((await page.eval('__transports.chooser'))>0,`${name} import chooser not requested`);
      const chooser=page.browser.fileChoosers.findLast(event=>event.session===page.session);
      check(chooser,`${name} native file chooser event unwired`);
      const generation=await page.call('style_generation');
      await page.send('DOM.setFileInputFiles',{files:[importPath],backendNodeId:chooser.backendNodeId});
      for(let i=0;i<500;++i){
        if(await page.call('style_generation')!==generation)break;
        await delay(10);
      }
      check(await page.call('style_generation')!==generation,`${name} FileReader import did not install bytes`);
      await page.render();
      check(await page.call('export')===0,`${name} re-export refused`);
      check(await page.textCall('export_text')===bytes,`${name} import/export bytes differ`);
      ioEvidence[name]='verified export -> download+clipboard -> chooser/FileReader -> verified identical export';
    }
    await checkpoint('import-roundtrip');record('transport:export-import-roundtrip',ioEvidence);
    await each(async page=>{
      // Exercise direct authoring/lifecycle entry points as API calls, separately from DOM wiring.
      await page.textCall('select_scheme','default');
      await page.textCall('select_skin','none');
      await page.textCall('select_interface_font','sans-serif');
      await page.textCall('assign_font','sans-serif','noto-sans');
      await page.click('group-tab',0);await page.render();
      check(await page.call('group')===0,'Settings group-tab DOM navigation unwired');
      check(await page.call('select_group',1)===0,'select_group API refused BUTTON');
      await page.render();
      check(await page.call('select_group',0)===0,'select_group API refused SHARED');
      await page.render();
      const first=await page.eval('__rmguiShowcase.variables()[0]');
      const value=/value=(-?\d+)/.exec(first)||/rgba=(\d+)/.exec(first);
      const range=/range=(-?\d+),(-?\d+)/.exec(first);
      check(value&&range,'first style variable has no value/range');
      const next=+value[1]<+range[2]?+value[1]+1:+value[1]-1;
      const generation=await page.call('style_generation'),edits=await page.call('edit_count');
      check(await page.call('variable_set',0,0,next)===0,'variable_set refused changed valid channel');
      await page.render();
      const changed=await page.eval('__rmguiShowcase.variables()[0]');
      const changedValue=/value=(-?\d+)/.exec(changed)||/rgba=(\d+)/.exec(changed);
      check(+changedValue[1]===next&&await page.call('edit_count')===edits+1&&await page.call('style_generation')!==generation,
        'schema mutation did not alter the installed value, generation and edit count');
    });
    await checkpoint('Settings-schema-edit');
    record('navigation:settings-group-tabs',{cpu:'DOM group-tab plus direct API selection',gpu:'same'});
    record('settings:schema-editing',{cpu:'changed schema value, generation and edit count',gpu:'same'});
    await each(async page=>{
      const linked='schema 3\ncolors { background base00; accent base08; }\n';
      check(await page.textCall('install_text',linked,Buffer.byteLength(linked))===0,'palette-linked declaration refused');
      const palette='palette {\n'+Array.from({length:16},(_,i)=>`base${i.toString(16).padStart(2,'0')} "#${(i+1).toString(16).padStart(2,'0')}0203ff"`).join('\n')+'\nroles { panel "#334455ff"; text "#ddeeffff"; }\n}\nschema 3\n';
      check(await page.textCall('install_palette_text',palette,Buffer.byteLength(palette))===0,'valid palette document refused');
      await page.render();
      check(/active=1/.test(await page.textCall('palette_line'))&&/rgba=1,2,3,255/.test(await page.textCall('role_line',0)),
        'valid palette did not update the active palette and linked background role');
    });
    await checkpoint('valid-palette');
    record('settings:palette',{cpu:'valid document installs linked background role; malformed document refused next',gpu:'same'});
    await each(async page=>{
      const result=await page.textCall('install_palette_text','not a palette',13);
      check(result===-1&&await page.textCall('diagnostic'),'palette invalid input not refused');
      check(await page.textCall('install_text',bytes,Buffer.byteLength(bytes))===0,'direct style install refused');
      await page.textCall('paste_text',bytes,Buffer.byteLength(bytes));
      await page.call('reset');await page.call('pointer_move',0,0);await page.call('pointer_leave');
      await page.render(2000);
    });
    await checkpoint('authoring-api');
    record('authoring:palette-schema-mutation',{cpu:true,gpu:true});
    await each(async page=>{await page.click('settings-close');await page.call('select_page',0);await page.render();});
    await idleGate('BUTTON');
    await gpu.eval(`(()=>{const m=__rmguiShowcase.module;if(m._rmgui_showcase_gpu_diagnostic)m._rmgui_showcase_gpu_diagnostic();if(m._rmgui_showcase_gpu_shutdown)m._rmgui_showcase_gpu_shutdown();})()`);
    const final={cpu:await cpu.snapshot(),gpu:await gpu.snapshot()};
    record('presentation:canvas-core-oracle',{cpu:'every canvas channel equals CPU core bytes',gpu:'every canvas PNG compared to CPU canvas under shared per-class replay tolerances; bounded TASKBAR tray/globe mesh exceptions only'});
    record('presentation:resize-DPR',{cpu:'CDP viewport/DPR and registered MQL change event; core scale/size asserted',gpu:'same at 100–400%'});
    record('host:hotspot-script',{cpu:'all 24 pages via native browser pointer events at core hotspots',gpu:'same interaction script'});
    const errors=[...cpuBrowser.errors,...gpuBrowser.errors];
    check(!errors.length,`browser JS/wasm/GL errors ${JSON.stringify(errors)}`);
    const unavailable=new Browser(['--disable-webgl'],'unavailable');
    const fallback=await unavailable.page(origin+'/gpu.html');
    const info=await fallback.eval('__rmguiShowcase.rendererInfo()');
    const visible=await fallback.eval(`(()=>{const e=document.getElementById('rmgui-error')||document.getElementById('rmgui-gpu-error');return e&&!e.hidden&&getComputedStyle(e).display!=='none'?e.textContent:''})()`);
    check(info.fallback&&info.renderer==='cpu'&&/WebGL2|GPU.*unavailable|fallback/i.test(visible),`WebGL2 unavailable has no visible CPU fallback: ${JSON.stringify({info,visible})}`);
    await fallback.eval('__rmguiShowcase.freeze(true)');
    const oldPage=await fallback.eval('__rmguiShowcase.page()');
    await fallback.key('ArrowRight');
    check(await fallback.eval('__rmguiShowcase.page()')!==oldPage,'fallback showcase cannot navigate');
    fs.writeFileSync(path.join(work,'WebGL2-unavailable.png'),await fallback.screenshot());
    check(!unavailable.errors.length,`fallback browser errors ${JSON.stringify(unavailable.errors)}`);
    record('renderer:WebGL2-unavailable-visible-fallback',{cpu:'live CPU fallback',gpu:'requested GPU unavailable'});
    console.log('\nREPLAY PER PAGE (prepareMs includes poolPrepareMs; SwiftShader software-only proxy, not hardware evidence)');
    console.log('checkpoint                                commands draws instances uploadBytes imageBytes imagePeak slots prepareMs poolPrepMs consumeMs');
    for(const label of replayLabels) {
      const c=replayCounters.get(label);
      console.log(`${label.padEnd(41)} ${String(c.commands).padStart(8)} ${String(c.draws).padStart(5)} ${String(c.instances).padStart(9)} ${String(c.uploadBytes).padStart(11)} ${String(c.imageAllocationBytes).padStart(10)} ${String(c.imagePeakBytes).padStart(9)} ${String(c.resourceSlots).padStart(5)} ${c.prepareMs.toFixed(3).padStart(9)} ${c.poolPrepareMs.toFixed(3).padStart(10)} ${c.consumeMs.toFixed(3).padStart(9)}`);
    }
    console.log('\nRESIZE MEMORY (imageAllocationBytes = live descriptor extents*channels, not physical residency)');
    for(const r of resizeEvidence)console.log(`DPR=${r.scale}% css=${r.width}x${r.height} imageAllocationBytes=${r.imageAllocationBytes} imagePeakBytes=${r.imagePeakBytes} resourceSlots=${r.resourceSlots} HEAPU8=${r.heapBytes}`);
    check([100,200,300,400].every(scale=>resizeEvidence.some(r=>r.scale===scale)),'resize memory evidence lacks a DPR case');
    console.log(`Contact sheets: ${sheets}`);
    console.log('\nSHOWCASE API                              CPU calls GPU calls role');
    for(const entry of declarations) {
      const a=final.cpu.counts[entry.name],b=final.gpu.counts[entry.name];
      console.log(`${entry.name.padEnd(44)} ${String(a).padStart(7)} ${String(b).padStart(9)} ${final.cpu.roles[entry.name]}`);
      if((!a||!b)&&final.cpu.roles[entry.name]!=='host-presenter')failures.push(`unwired API ${entry.name}: CPU=${a} GPU=${b}`);
    }
    for(const name of Object.keys(final.gpu.counts).filter(name=>!declarations.some(entry=>entry.name===name))) {
      const count=final.gpu.counts[name];
      console.log(`${name.padEnd(44)}     n/a ${String(count).padStart(9)} renderer-only`);
      if(!count)failures.push(`unwired GPU host API ${name}`);
    }
    console.log('\nJS FEATURE                                CPU      GPU');
    for(const [name,evidence]of features)console.log(`${name.padEnd(43)} exercised exercised ${JSON.stringify(evidence)}`);
    fs.writeFileSync(path.join(work,'coverage.json'),JSON.stringify({api:Object.keys(final.gpu.counts).map(name=>({name,cpu:final.cpu.counts[name]??null,gpu:final.gpu.counts[name],role:final.gpu.roles[name]})),features:Object.fromEntries(features)},null,2)+'\n');
    check(!failures.length,failures.join('\n'));
    for(const name of requiredFeatures)check(features.has(name),`unwired JS feature category ${name}`);
    fs.writeFileSync(path.join(work,'features.json'),JSON.stringify(Object.fromEntries(features),null,2)+'\n');
    console.log('PASS WebGL2 unavailable: visible message and interactive CPU fallback');
    console.log(`PASS differential showcase gate; scratch ${work}; contact sheets ${sheets}; SwiftShader (not hardware evidence)`);
  } finally {
    await Promise.all(browsers.map(browser=>browser.close()));
    await new Promise(resolve=>server.close(resolve));
  }
}
main().catch(error=>{console.error(`FAIL ${error.stack}\nArtifacts retained: ${work}`);process.exitCode=1;});
