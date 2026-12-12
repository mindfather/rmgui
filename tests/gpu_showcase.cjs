'use strict';

const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const zlib = require('node:zlib');
const {spawn} = require('node:child_process');
const {guard, launch} = require('./chrome_reap.cjs');
const assert = require('node:assert/strict');
const [site, chromium, header, ...extra] = process.argv.slice(2);
const navigationOnly = extra.length === 1 && extra[0] === '--navigation-only';
assert(site && chromium && header && (!extra.length || navigationOnly),
  'usage: gpu_showcase.cjs site chromium header [--navigation-only]');
// Native globes with fewer than 32 reference-flat candidates use the unchanged
// whole-region bounds plus same-size omit/flip/shift/texture controls instead.
// One run directory holds all scratch: logs, failure receipts, selected
// screenshots and contact sheets. Chromium profiles are removed at exit.
const root = path.join(require('node:os').tmpdir(), 'show-native');
fs.mkdirSync(root, {recursive: true});
const work = fs.mkdtempSync(path.join(root, 'run-'));
const sheets = path.join(work, 'sheets');
fs.mkdirSync(sheets);
const declarations = [...fs.readFileSync(header, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '').matchAll(
  /(?:^|\n)\s*([\w\s*]+?)\s*\b(rmgui_showcase_\w+)\s*\(((?:[^()]|\([^()]*\))*)\)\s*;/g
)].map(([, result, name, args]) => ({result: result.trim(), name, args: args.trim()}));
assert(declarations.length > 100, 'cannot enumerate showcase header exports');
const pageSource = fs.readFileSync(path.join(path.dirname(header), 'rmgui_showcase.c'), 'utf8');
const pageTable = /const page_row_t PAGES\[\] = \{([\s\S]*?)\n\};/.exec(pageSource);
assert(pageTable, 'cannot enumerate showcase page table');
const labels = [...pageTable[1].matchAll(/\{\s*"([^"]+)"\s*,/g)].map(match => match[1]);
const declaredCount = /^\s*#define RMGUI_SHOWCASE_PAGE_COUNT\s+(\d+)/m.exec(fs.readFileSync(header, 'utf8'));
assert(declaredCount && labels.length === +declaredCount[1], 'showcase page table/header count disagree');
function check(condition, message) { assert(condition, message); }
function same(a, b, message) { assert.deepEqual(a, b, message); }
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
const browsers = [];
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

// Chromium's CDP pipe uses NUL-delimited JSON; no WebSocket package or port is needed.
class Browser {
  constructor(extra, name) {
    this.pending = new Map(); this.serial = 0; this.buffer = ''; this.errors = [];
    this.pages = new Map();
    this.downloads=path.join(work,name+'-downloads');fs.mkdirSync(this.downloads);
    this.log = fs.openSync(path.join(work, `${name}-chromium.log`), 'w');
    this.profile = path.join(work, name);
    this.process = launch(spawn, chromium, ['--headless', '--no-sandbox', '--disable-dev-shm-usage',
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
        } else if (message.method === 'Page.loadEventFired') {
          const page = this.pages.get(message.sessionId);
          if (page) ++page.loads;
        } else if (message.method === 'Runtime.exceptionThrown') {
          this.errors.push(message.params.exceptionDetails);
        } else if (message.method === 'Log.entryAdded' && message.params.entry.level === 'error') {
          this.errors.push(message.params.entry);
        } else if (message.method === 'Runtime.consoleAPICalled' &&
                   ['error', 'assert'].includes(message.params.type)) {
          this.errors.push(message.params);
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
      }, process.env.RMGUI_REPORT_ONLY==='1'?180000:30000);
      this.pending.set(id, {resolve, reject, timer});
      this.process.stdio[3].write(JSON.stringify({id, method, params, sessionId}) + '\0');
    });
  }
  async page(url, {forceNativeInitFailure = false} = {}) {
    const {targetId} = await this.send('Target.createTarget', {url: 'about:blank'});
    const {sessionId} = await this.send('Target.attachToTarget', {targetId, flatten: true});
    const page = new Page(this, sessionId,targetId);
    this.pages.set(sessionId, page);
    await page.send('Runtime.enable'); await page.send('Log.enable');
    await page.send('Page.enable');
    await this.send('Browser.grantPermissions',{origin:new URL(url).origin,permissions:['clipboardReadWrite','clipboardSanitizedWrite']});
    await this.send('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:this.downloads});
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
      `window.__ratioQueries=[];
       const nativeMatchMedia=window.matchMedia.bind(window);
       window.matchMedia=function(query){const result=nativeMatchMedia(query);
         if(query.includes("resolution:"))window.__ratioQueries.push(result);return result;};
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
    await page.waitForLoad(0);
    for (let i = 0; i < 300; ++i) {
      if (await page.eval('!!window.__rmguiShowcase')) return page;
      const error = await page.eval(`(()=>{const e=document.getElementById('rmgui-error');return e&&!e.hidden?e.textContent:''})()`);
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
  constructor(browser, session,target) { this.browser = browser; this.session = session;this.target=target;this.loads=0; }
  activate(){return this.browser.send('Target.activateTarget',{targetId:this.target});}
  send(method, params) { return this.browser.send(method, params, this.session); }
  async waitForLoad(previous) {
    for (let i = 0; i < 300 && this.loads === previous; ++i) await delay(100);
    same(this.loads, previous + 1, 'navigation must load exactly one destination document');
  }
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
        __rmguiShowcase.render(0);
        const m=__rmguiShowcase.module;
        return [m._rmgui_showcase_width(),m._rmgui_showcase_height(),
          m.UTF8ToString(m._rmgui_showcase_scale_line())];
      })()`);
      same(state.slice(0,2),[1180*scale/100,760*scale/100],
        `DPR-flush ${scale}% must reach the frozen core before rendered readback`);
      check(new RegExp(`percent=${scale}(?: |$)`).test(state[2]),`DPR-flush ${scale}% UI scale`);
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
    console.log('PASS DPR-flush 200/100: rendered frozen readback; viewport burst 4->1');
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
  async snapshot() { return this.eval('__gate.snapshot()'); }
  async png() {
    return Buffer.from(await this.eval(`document.getElementById('rmgui-canvas').toDataURL('image/png').split(',')[1]`), 'base64');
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
      /_(init|shutdown|resize|frame|repaint|reset|export|select_\w+|offer_renderer|assign_font|install_\w+|paste_text|variable_set|advance|seed|pointer_\w+|context_click|command|wheel|key|text|mesh_presenter|damage)$/.test(entry.name)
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
      if (!['pixels', 'framebuffer', 'mesh_item_count', 'renderer', 'renderer_serial'].some(name => entry.name === full(name))) receipt[entry.name] = result;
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
    // Allocation and sampled CPU pixels are renderer observations, not UI state.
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
  window.__gate = {call, textCall, snapshot, meshUnderlays};
  call('shutdown');
  if (call('init', 1180, 760, 100) !== 0) throw new Error('test init failed');
  call('mesh_underlay_pixels', -1);
  const gpu=host.rendererInfo().renderer === 'gpu';
  if(call('offer_renderer',gpu ? 1 : 0)!==0)throw new Error('test renderer configuration refused');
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
  // Interpolate the module's 48/64/256 px bounds. The taskbar zooms its camera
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
    `${label} taskbar mesh ${region.icon} bounds: max=${max}/${maxLimit}, contrast=${contrast}, mae=${mae}/${limit}, interior=${interiorMae}/0.1 over ${interiors} flat CPU pixels, silhouette IoU=${iou}/${minimumIoU}, occluded=${occluded}, support loss=${supportLoss}, interiorWorst=${JSON.stringify(interiorWorst)}`);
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

async function rendererNavigation(origin) {
  const browser=new Browser([],'renderer-navigation'),number=9;
  const page=await browser.page(`${origin}/index.html?page=${number}`);
  for(const [active,target] of [['cpu','gpu'],['gpu','cpu']]) {
    const state=await page.eval(`(()=>{
      const h=__rmguiShowcase,m=h.module;h.freeze(true);
      return {renderer:h.rendererInfo().renderer,choice:m._rmgui_showcase_renderer(),
        serial:m._rmgui_showcase_renderer_serial(),page:m._rmgui_showcase_page(),
        offers:__showcaseCalls.rmgui_showcase_offer_renderer};
    })()`);
    same([state.renderer,state.choice,state.page],[active,active==='gpu'?1:0,number],
      `${active} Settings navigation must retain the page and declare the active renderer`);
    check(state.offers>0,`${active} host did not offer its renderer in Settings`);
    if(active==='gpu') {
      const probe=await page.run(()=>{
        const host=__rmguiShowcase,m=host.module,canvas=document.getElementById('rmgui-canvas');
        const gl=canvas.getContext('webgl2');
        function paint(x,y,w,h) {
          m._rmgui_showcase_repaint();
          if(m._rmgui_showcase_gpu_present(x,y,w,h,0)<0)throw new Error('presentation failed');
          const info=host.rendererInfo();
          return [info.damagePixels,info.presentPixels];
        }
        const area=canvas.width*canvas.height;
        const direct=paint(0,0,canvas.width,canvas.height);
        const seed=paint(21,51,13,9);
        const before=canvas.toDataURL();
        const partial=paint(21,51,13,9);
        return {area,direct,seed,partial,preserved:gl.getContextAttributes().preserveDrawingBuffer,
          equal:before===canvas.toDataURL()};
      });
      same(probe.direct,[probe.area,0],'direct full sheet must not require a copy');
      same(probe.seed,[probe.area,probe.area],'first retained frame must initialize the sheet');
      same(probe.partial,[117,probe.preserved?117:probe.area],'only preserved pixels may skip presentation');
      check(probe.equal,'partial presentation changed frozen sheet pixels');
      console.log('PASS WebGL direct / retained seed / partial presentation',probe);
    }
    await page.click('settings');await page.render(1000);await page.click('interface-tab');
    for(let i=0;i<8;++i) {
      if(await page.eval("__rmguiShowcase.hotspots().some(line=>line.startsWith('hotspot=renderer '))"))break;
      const list=await page.hot('settings-list');
      await page.send('Input.dispatchMouseEvent',
        {type:'mouseWheel',x:list.x,y:list.y,deltaX:0,deltaY:1000});
      await page.render();
    }
    check((await page.hot('renderer')).line.includes(`label="${active}"`),
      `${active} Settings INTERFACE must display the active renderer`);
    await page.click('renderer');
    await page.click('renderer-option',active==='gpu'?1:0);
    same(await page.eval('__rmguiShowcase.module._rmgui_showcase_renderer_serial()'),state.serial,
      `${active} unchanged renderer choice must not issue navigation`);
    await page.click('renderer');
    await page.eval(`(()=>{
      const m=__rmguiShowcase.module,serial=m._rmgui_showcase_renderer_serial;
      Object.defineProperty(m,'_rmgui_showcase_renderer_serial',{configurable:true,
        enumerable:true,value:function(){
          const value=serial();
          if(value!==${state.serial})sessionStorage.setItem('renderer-navigation',JSON.stringify({
            serial:value,renderer:m._rmgui_showcase_renderer()}));
          return value;
        }});
    })()`);
    const loaded=page.loads;
    await page.click('renderer-option',target==='gpu'?1:0);
    await page.waitForLoad(loaded);
    const pathname=target==='gpu'?'/gpu.html':'/index.html';
    let arrived=false;
    for(let i=0;i<300;++i) {
      const ready=await page.eval(`location.pathname===${JSON.stringify(pathname)}&&
        !!window.__rmguiShowcase&&!!window.__rmguiShowcase.render`);
      if(ready){arrived=true;break;}
      await delay(100);
    }
    check(arrived,`${active}->${target}: renderer navigation did not reach ${pathname}`);
    same(await page.eval('location.pathname+location.search'),`${pathname}?page=${number}`,
      `${active}->${target}: renderer route must preserve only the selected page`);
    same(await page.eval("JSON.parse(sessionStorage.getItem('renderer-navigation'))"),
      {serial:state.serial+1,renderer:target==='gpu'?1:0},
      `${active}->${target}: Settings must issue one changed-renderer request`);
    same(await page.eval(`({renderer:__rmguiShowcase.rendererInfo().renderer,
      choice:__rmguiShowcase.module._rmgui_showcase_renderer(),
      page:__rmguiShowcase.module._rmgui_showcase_page()})`),
      {renderer:target,choice:target==='gpu'?1:0,page:number},
      `${active}->${target}: destination renderer and page`);
  }
  check(!browser.errors.length,`renderer navigation browser errors ${JSON.stringify(browser.errors)}`);
  console.log('PASS Settings INTERFACE renderer: cpu -> gpu.html?page=9 -> index.html?page=9; active choices and request serials agree');
}

async function diagnosticPassThrough(page,label) {
  const warning=await page.eval(`(()=>{const e=document.getElementById('rmgui-error');
    const style=getComputedStyle(e);
    return {visible:!e.hidden&&style.display!=='none',pointerEvents:style.pointerEvents,text:e.textContent};})()`);
  check(warning.visible&&warning.pointerEvents==='none'&&/native: unsupported/.test(warning.text),
    `${label}: diagnostic must stay visible without blocking canvas recovery ${JSON.stringify(warning)}`);
}

async function exerciseApi(page) {
  const traceSettings=async phase=>{
    if(process.env.RMGUI_API_ONLY!=='1')return;
    const state=await page.snapshot();
    const point=await page.hot('settings');
    const dom=await page.run(point=>{
      const canvas=document.getElementById('rmgui-canvas'),box=canvas.getBoundingClientRect();
      const x=box.left+point.x*box.width/canvas.width,y=box.top+point.y*box.height/canvas.height;
      const hit=document.elementFromPoint(x,y),warning=document.getElementById('rmgui-error');
      return {point:{x,y},hit:hit&&hit.id,warningHidden:warning.hidden,
        warning:warning.textContent,warningRect:warning.getBoundingClientRect().toJSON()};
    },point);
    console.log('API-SETTINGS '+JSON.stringify({phase,renderer:state.info.renderer,dom,
      heap:await page.eval('__rmguiShowcase.module.HEAPU8.buffer.byteLength'),
      style:state.receipt.rmgui_showcase_style_line,font:state.receipt.rmgui_showcase_font_line,
      settings:await page.textCall('settings_line'),
      input:state.receipt.rmgui_showcase_input_line,
      hotspots:state.receipt.rmgui_showcase_hotspot_line.filter(line=>/hotspot=settings/.test(line))}));
  };
  await page.call('select_page',0);
  await page.call('reset');
  check(await page.call('frame')===0,'direct showcase frame refused');
  await page.render(0);
  const settingsBefore=await page.textCall('settings_line');
  if(/^open=1 /.test(settingsBefore)) {
    if(/^open=1 minimized=1 /.test(settingsBefore))await page.click('settings');
    await page.click('settings-close');await page.render(1000);
  }
  check(/^open=0 /.test(await page.textCall('settings_line')),'API exercise must start with Settings closed');
  for(const [name,value] of [['select_scheme','default'],['select_skin','none'],
    ['select_interface_font','sans-serif']])
    check(await page.textCall(name,value)===0,`${name} refused valid input`);
  check(await page.textCall('assign_font','sans-serif','noto-sans')===0,'assign_font refused valid input');
  await page.render(0);
  await traceSettings('before-open');
  await page.click('settings');await page.render(1000);
  await traceSettings('after-open');
  check(/^open=1 minimized=0 /.test(await page.textCall('settings_line')),
    'API exercise did not open the fresh Settings window');
  check(await page.call('select_group',0)===0,'select_group refused SHARED');
  check(await page.textCall('group_label',0)==='SHARED','group_label did not name SHARED');
  await page.render();
  const first=await page.textCall('variable_line',0);
  const value=/value=(-?\d+)/.exec(first)||/rgba=(\d+)/.exec(first),range=/range=(-?\d+),(-?\d+)/.exec(first);
  check(value&&range,'first schema variable lacks value/range');
  const next=+value[1]<+range[2]?+value[1]+1:+value[1]-1;
  const edits=await page.call('edit_count');
  check(await page.call('variable_set',0,0,next)===0,'variable_set refused valid changed channel');
  same(await page.call('edit_count'),edits+1,'schema mutation did not increment edit count');
  check(await page.call('export')===0&&await page.call('export_ok')===1,'style export did not verify');
  const bytes=await page.textCall('export_text');
  check(bytes&&await page.textCall('install_text',bytes,Buffer.byteLength(bytes))===0,'style roundtrip refused');
  const linked='schema 3\ncolors { background base00; accent base08; }\n';
  check(await page.textCall('install_text',linked,Buffer.byteLength(linked))===0,'palette-linked style refused');
  const palette='palette {\n'+Array.from({length:16},(_,i)=>
    `base${i.toString(16).padStart(2,'0')} "#${(i+1).toString(16).padStart(2,'0')}0203ff"`).join('\n')+
    '\nroles { panel "#334455ff"; text "#ddeeffff"; }\n}\nschema 3\n';
  check(await page.textCall('install_palette_text',palette,Buffer.byteLength(palette))===0,'palette install refused');
  check(/active=1/.test(await page.textCall('palette_line')),'installed palette is not active');
  check(await page.textCall('install_palette_text','not a palette',13)===-1,'malformed palette accepted');
  check(await page.textCall('paste_text',bytes,Buffer.byteLength(bytes))===0,'style paste refused');
  await page.click('settings-close');
  await page.call('select_page',4);await page.render();await page.click('live-specimen');
  await page.textCall('text','Z');
  await page.call('command',0);
  await page.call('command',1);
  await page.call('key',10,0);
  await page.call('pointer_mods',0);
  await page.call('pointer_move',0,0);
  await page.call('pointer_move_repaints',1,1);
  await page.call('pointer_button',0,0,1);await page.call('pointer_button',0,0,0);
  await page.call('pointer_middle',0,0,1);await page.call('pointer_middle',0,0,0);
  await page.call('context_click',0,0);
  await page.call('wheel',0,0,1,1);
  await page.call('pointer_leave');
  await page.render();
  await page.call('set_clock',0);
  await page.textCall('set_host_info','x'.repeat(4096));
  await page.call('set_present_timings',0,0,-1);
  check(await page.textCall('report',0)===null,'report accepted oversized host facts');
  await page.textCall('set_host_info','host=api-coverage\n');
  await page.call('set_present_hook',0);
}

async function apiCoverage(cpu,gpu,failures) {
  for(const page of [cpu,gpu])await exerciseApi(page);
  const final={cpu:await cpu.snapshot(),gpu:await gpu.snapshot()},rows=[];
  console.log('\nSHOWCASE API                              CPU calls GPU calls role');
  for(const entry of declarations) {
    const a=final.cpu.counts[entry.name],b=final.gpu.counts[entry.name],role=final.cpu.roles[entry.name];
    rows.push({name:entry.name,cpu:a,gpu:b,role});
    console.log(`${entry.name.padEnd(44)} ${String(a).padStart(7)} ${String(b).padStart(9)} ${role}`);
    if((!a||!b)&&role!=='host-presenter')failures.push(`unwired API ${entry.name}: CPU=${a} GPU=${b}`);
  }
  fs.writeFileSync(path.join(work,'coverage.json'),JSON.stringify({api:rows},null,2)+'\n');
}

async function newCapabilityGate(page) {
  const observations = [];
  const emissions = state => state.receipt.rmgui_showcase_emit_line || [];
  const hotspots = state => state.receipt.rmgui_showcase_hotspot_line || [];
  async function select(label) {
    const index = labels.indexOf(label);
    check(index >= 0, `missing capability destination ${label}`);
    check(await page.call('select_page', index) === 0, `select capability ${label}`);
    await page.call('pointer_leave');
    await page.render(0);
  }
  async function clickLabel(kind, label) {
    const state = await page.snapshot();
    const rows = hotspots(state).filter(line => line.startsWith(`hotspot=${kind} `));
    const index = rows.findIndex(line => line.includes(` label="${label}"`));
    check(index >= 0, `missing ${kind} control ${label}`);
    await page.click(kind, index);
  }
  async function exercise(label, action, verify) {
    await select(label);
    const before = await page.snapshot(), image = await page.png();
    await action();
    await page.render(160);
    const after = await page.snapshot(), painted = await page.png();
    verify(before, after);
    check(!image.equals(painted), `${label}: interactive state painted no change`);
    const name = label.replace(/[^A-Za-z0-9_-]/g, '_');
    fs.writeFileSync(path.join(work, `web-${name}-interactive.png`), painted);
    observations.push({page: label, emissions: emissions(after), hotspots: hotspots(after)});
    console.log(`PASS web capability ${label}: live state and changed canvas`);
  }
  await exercise('INPUT', () => page.click('input-preedit'), (before, after) =>
    check(emissions(after).some(line => /event=input-state .*preedit=9 /.test(line)),
      'INPUT: composition simulator did not publish a real preedit span'));
  await exercise('Image formats', async () => {
    await page.click('image-decode-jpeg');
    await page.click('image-limits');
    await page.click('image-decode-webp-lossy');
    await page.click('image-generation');
    for (let orientation = 1; orientation <= 5; ++orientation)
      await page.click('image-jpeg-next');
  }, (before, after) => {
    check(hotspots(after).some(line =>
      /^hotspot=image-state .*selected=2 rc=-1 dimension=1 refused=4 generation=2 preserved=1/.test(line)),
      'Image formats: decoder refusal or retained source generation did not update');
    check(hotspots(after).some(line =>
      /^hotspot=image-jpeg-state .*orientation=5 dimensions=24x32/.test(line)),
      'Image formats: EXIF transpose did not change decoded image geometry');
  });
  await exercise('Layout storage / damage', async () => {
    await page.click('storage-append');
    await page.click('storage-collapse');
  }, (before, after) => check(hotspots(after).some(line =>
    /^hotspot=storage-state .*capacity=3 damage=1 collapsed=1 rc=0 /.test(line)),
    'Layout storage: separated mutations did not collapse the one-slot damage union'));
  await exercise('Style config', async () => {
    await page.click('style-accent');
    await page.click('style-apply-kdl');
  }, (before, after) => check(emissions(after).some(line => /event=style-config value=KDL applied:/.test(line)),
    'Style config: editable KDL did not install the shared snapshot'));
  await exercise('Accessibility', async () => {
    await page.click('a11y-perform');
    await page.click('a11y-snapshot');
  }, (before, after) => {
    const value = state => {
      const line = hotspots(state).find(line => line.startsWith('hotspot=a11y-readout '));
      const match = line && / slider=(\d+) /.exec(line);
      check(match, 'Accessibility: missing numeric value observer');
      return +match[1];
    };
    same(value(after), value(before) + 1, 'Accessibility: INCREMENT did not mutate the real slider');
    check(hotspots(after).some(line =>
      /^hotspot=a11y-snapshot-state .*inspect=1 captured=[1-9]\d* slider=36/.test(line)),
      'Accessibility: snapshot did not preserve the operated slider semantics');
  });
  await exercise('Motion tracks', () => clickLabel('tracks', 'Impact / -17 HP'), (before, after) =>
    check(emissions(after).some(line => /event=tracks value=hp=83 score=\d+ combo=1 .*rc=0$/.test(line)),
      'Motion tracks: impact did not change health and start real tracks'));
  await exercise('DRAW', async () => {
    await page.click('page-view', 4);
    await page.click('path-cap');
    await page.click('path-fill-rule');
  }, (before, after) => check(emissions(after).some(line =>
    /event=paths .*cap=RMGUI_PATH_CAP_ROUND .*fill=EVEN_ODD$/.test(line)),
    'DRAW PATHS: cap and winding controls did not change the path model'));
  for (const destination of ['INPUT', 'Image formats', 'Layout storage / damage', 'Style config',
    'Accessibility', 'Motion tracks', 'DRAW', 'MOTION', 'DOCKING', 'Desktop Environment']) {
    await select('ABOUT');
    await page.click(`about-page-${labels.indexOf(destination)}`);
    same(await page.call('page'), labels.indexOf(destination), `ABOUT destination ${destination}`);
  }
  fs.writeFileSync(path.join(work, 'web-capabilities.json'), JSON.stringify(observations, null, 2) + '\n');
}


/* Native GPU page against the CPU page, every declared
 * page at 100% and 200%, under the frozen J comparator with host reference
 * provenance. Expected refusals are labelled EXPECTED-REFUSED, never passes;
 * policy and the refusal table live in native_showcase.cjs. */
async function nativeGate(origin) {
  const policy=require('./native_showcase.cjs');
  policy.checkRegistry(fs.readFileSync(path.join(__dirname,'..','rmgui','gpu','native','native_registry.c'),'utf8'));
  const cpuBrowser=new Browser([],'cpu'),nativeBrowser=new Browser([],'native');
  const cpu=await cpuBrowser.page(origin+'/index.html'),nat=await nativeBrowser.page(origin+'/gpu.html');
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
  const desktopSource=fs.readFileSync(path.join(__dirname,'..','showcase','rmgui_showcase_desktop.c'),'utf8');
  check(/if \(prepare \|\| target->kind != RMGUI_TARGET_CPU \|\| clients_uncached \|\|/.test(desktopSource)&&
    /client_renders=%llu client_recreates=%llu/.test(desktopSource)&&
    /\(unsigned long long\)desk\.clients\[id\]\.renders/.test(desktopSource)&&
    /\(unsigned long long\)desk\.clients\[id\]\.recreates/.test(desktopSource)&&
    /\+\+client->renders;/.test(desktopSource)&&/\+\+client->recreates;/.test(desktopSource),
    'desktop client counters require direct retained-client observations and the native cache bypass');
  function sameCore(cpuReceipt,nativeReceipt,label) {
    const core=receipt=>{
      const rows=receipt.rmgui_showcase_hotspot_line;
      return {...receipt,rmgui_showcase_hotspot_line:rows.filter(line=>!/^hotspot=renderer(?:-option)? /.test(line)),
        rmgui_showcase_hotspot_count:rows.filter(line=>!/^hotspot=renderer(?:-option)? /.test(line)).length};
    };
    cpuReceipt=core(cpuReceipt);nativeReceipt=core(nativeReceipt);
    const desktopKey='rmgui_showcase_desktop_line',clients=/ client_renders=(\d+) client_recreates=(\d+)$/;
    for(const [native,receipt] of [[false,cpuReceipt],[true,nativeReceipt]]) {
      const rows=receipt[desktopKey];
      if(!rows)continue;
      receipt[desktopKey]=rows.map(line=>{
        if(!line.startsWith('window='))return line;
        const counters=clients.exec(line),values=counters&&counters.slice(1).map(Number);
        check(values&&values.every(Number.isSafeInteger)&&(!native||values.every(value=>value===0)),
          `${label}: ${native?'native':'CPU'} retained-client work ${line}`);
        return line.replace(clients,' client_renders=<renderer> client_recreates=<renderer>');
      });
      if(!native&&label==='WINDOW-native-100')
        check(rows.some(line=>{const m=clients.exec(line);return m&&+m[1]>0&&+m[2]>0;}),
          `${label}: CPU retained-client counter oracle was not exercised`);
    }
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
  // CPU-page insertion underlays and geometry edges for the native frame's regions.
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
  // Bounded insertion checks return the takeover mask.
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
        // Native refusal queues a full repaint. Animated CPU scenes already
        // paint on render(0); a resting reference needs one explicit paint.
        const paintBefore=BigInt(await cpu.call('paint_generation'));
        await each(page=>page.render(0));
        const cpuPaints=BigInt(await cpu.call('paint_generation'))-paintBefore;
        same(BigInt(await nat.call('paint_generation'))-paintBefore,1n,
          `${label}: refused native retry must record exactly once`);
        check(cpuPaints===0n||cpuPaints===1n,`${label}: CPU retry painted ${cpuPaints} times`);
        if(cpuPaints===0n)await cpu.call('repaint');
        const retried=await nativeFrame(label+' refusal-retry');
        nativeReceipt(retried.info,label+' refusal-retry');
        check(retried.info.refused&&retried.info.opcode===info.opcode&&retried.info.frames===attemptBefore,
          `${label}: refused repaint advanced native frames ${attemptBefore}->${retried.info.frames}`);
        same(retried.info.refusalKind,info.refusalKind,`${label}: refused repaint changed refusal kind`);
        same(retried.info.shadowRadii,info.shadowRadii,`${label}: refused repaint changed corner evidence`);
        check(!reference.rgba.equals(candidate.rgba),`${label}: refused native page presents the CPU raster`);
        check(diagnostic.includes(info.unsupported)||/unsupported/i.test(diagnostic),`${label}: refusal diagnostic ${diagnostic}`);
        const kind=verdict.entry.refusalKind||'registry';
        refused.push({label,slice:verdict.entry.slice,unsupported:info.unsupported,kind,command:info.command,meshItems});
        fs.appendFileSync(path.join(work,'native.jsonl'),JSON.stringify({label,verdict:'EXPECTED-REFUSED',...refused[refused.length-1],diagnostic})+'\n');
        console.log(`EXPECTED-REFUSED ${label}: slice=${verdict.entry.slice} unsupported=${info.unsupported} kind=${kind} command=${info.command} meshItems=${meshItems} (not a pass)`);
        return verdict;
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
      await checkScenario(label,before,scale,page==='Desktop Environment',applied,entries);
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
        await checkScenario(topicLabel,topicBefore,scale,page==='Desktop Environment',applied,entries);
      }
    }
    const asymmetricLabel=`Motion-tracks-asymmetric-layer-shadow-native-${scale}`;
    const asymmetricBefore=await nat.eval('__rmguiShowcase.rendererInfo().frames');
    await each(async view=>{
      check(await view.call('select_page',pageNames.indexOf('Motion tracks'))===0,'select asymmetric Motion tracks');
      await view.render(2000);await view.click('tracks-corners');await view.render(400);
      const card=await view.hot('tracks',0);
      await view.mouse('mouseMoved',card);
      await view.mouse('mousePressed',card,'left',1);await view.render(120);
    });
    const asymmetricVerdict=await checkScenario(asymmetricLabel,asymmetricBefore,scale,false,applied,entries);
    check(asymmetricVerdict&&asymmetricVerdict.entry.refusalKind==='asymmetric-layer-shadow',
      `${asymmetricLabel}: asymmetric cast was not explicitly refused`);
    await diagnosticPassThrough(nat,asymmetricLabel);
    scenarios.push({page:'Motion tracks',view:null,interaction:'asymmetric-layer-shadow',scale,label:asymmetricLabel});
    await each(async view=>{await view.mouse('mouseReleased',await view.hot('tracks',0),'left',0);});
    for(const topic of ['SHAPES','GRADIENTS','STROKES'])
      check(topics.has(topic),`declared-topic coverage missing ${topic} at ${scale}%`);
    for(const [control,name] of policy.controls)
      if(!applied.get(control))failures.push(`native control ${name} was never applied and rejected on a passing scenario at ${scale}%`);
    if(!meshControlScales.has(scale))
      failures.push(`six mesh/overlay source-image controls were never rejected on a passing scenario at ${scale}%`);
    if(entries.length)writeSheet(`native-${scale}`,entries,2);
  }
  fs.writeFileSync(path.join(work,'native-scenarios.json'),JSON.stringify(scenarios,null,2)+'\n');
  await newCapabilityGate(cpu);
  await apiCoverage(cpu,nat,failures);
  check(!cpuBrowser.errors.length&&!nativeBrowser.errors.length,
    `browser JS/wasm/GL errors ${JSON.stringify([...cpuBrowser.errors,...nativeBrowser.errors])}`);
  const unavailable=new Browser(['--disable-webgl'],'native-unavailable');
  const fallback=await unavailable.page(origin+'/gpu.html');
  const info=await fallback.eval('__rmguiShowcase.rendererInfo()');
  const visible=await fallback.eval(`(()=>{const e=document.getElementById('rmgui-error');return e&&!e.hidden&&getComputedStyle(e).display!=='none'?e.textContent:''})()`);
  check(info.fallback&&info.renderer==='cpu'&&/WebGL2|GPU.*unavailable|fallback/i.test(visible),
    `native route without WebGL2 has no visible pre-init CPU fallback: ${JSON.stringify({info,visible})}`);
  same(await fallback.eval('__rmguiShowcase.module._rmgui_showcase_renderer()'),0,
    'WebGL2-unavailable takeover must declare the CPU renderer in Settings');
  check(!unavailable.errors.length,`fallback browser errors ${JSON.stringify(unavailable.errors)}`);
  const failedStartBrowser=new Browser([],'native-failed-start');
  const failedStart=await failedStartBrowser.page(origin+'/gpu.html',{forceNativeInitFailure:true});
  const failedInfo=await failedStart.eval('__rmguiShowcase.rendererInfo()');
  const fault=await failedStart.eval('({fault:__nativeStartFault,calls:__showcaseCalls})');
  const failedVisible=await failedStart.eval(`(()=>{const e=document.getElementById('rmgui-error');return e&&!e.hidden&&getComputedStyle(e).display!=='none'?e.textContent:''})()`);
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

async function reportGate(origin) {
  for(const file of ['index.html','gpu.html']) {
    const browser=new Browser([],`report-${file.split('.')[0]}`);
    const page=await browser.page(`${origin}/${file}`);
    await page.eval('__rmguiShowcase.freeze(true)');
    await page.click('settings');
    await page.click('interface-tab');
    const list=await page.hot('settings-list');
    await page.run(point=>{const h=__rmguiShowcase;
      h.module._rmgui_showcase_wheel(point.x,point.y,0,12);h.render(0);},list);
    const before=await page.eval(`(()=>{const m=__rmguiShowcase.module;
      return {serial:m._rmgui_showcase_clipboard_serial(),page:m._rmgui_showcase_page(),
        group:m._rmgui_showcase_group()};})()`);
    await page.run(cpu=>Object.defineProperty(navigator,'clipboard',{configurable:true,
      value:cpu?undefined:{writeText:()=>Promise.reject(new Error('report gate refusal'))}}),
      file==='index.html');
    await page.click('report');
    const result=await page.eval(`(()=>{const h=__rmguiShowcase,m=h.module;
      return {report:h.report(),clipboard:m.UTF8ToString(m._rmgui_showcase_clipboard()),
        serial:m._rmgui_showcase_clipboard_serial(),page:m._rmgui_showcase_page(),
        group:m._rmgui_showcase_group()};})()`);
    if(!result.report||result.report!==result.clipboard)console.log(await page.eval(`(()=>{const h=__rmguiShowcase,m=h.module;
      return {diagnostic:m.UTF8ToString(m._rmgui_showcase_diagnostic()),hotspots:h.hotspots(),
        settings:m.UTF8ToString(m._rmgui_showcase_settings_line())};})()`));
    check(result.report&&result.report===result.clipboard,
      `${file}: report/clipboard mismatch serial=${result.serial}/${before.serial} clipboard=${result.clipboard.length} report=${result.report?.length}`);
    same([result.serial,result.page,result.group],[before.serial+1,before.page,before.group],
      `${file}: report changed navigation or copied more than once`);
    check(/^userAgent=.+$/m.test(result.report)&&/^webgl2\.renderer=.+$/m.test(result.report),
      `${file}: browser host facts missing`);
    check(result.report.includes(`renderer=${file==='gpu.html'?'gpu':'cpu'}\n`),
      `${file}: renderer missing`);
    check(result.report.match(/^page=/gm)?.length===24,`${file}: incomplete sweep`);
    check(file!=='gpu.html'||result.report.includes('measurement=record+gpu-finish\n'),
      `${file}: asynchronous GPU record-only timing`);
    const downloaded=path.join(browser.downloads,'rmgui-report.txt');
    for(let i=0;i<100&&!fs.existsSync(downloaded);++i)await delay(50);
    check(fs.existsSync(downloaded)&&fs.readFileSync(downloaded,'utf8')===result.report,
      `${file}: clipboard fallback download differs`);
    console.log(`PASS report ${file}: ${Buffer.byteLength(result.report)} bytes, host facts, clipboard, navigation`);
    fs.writeFileSync(path.join(site,`report-${file.split('.')[0]}.txt`),result.report);
  }
}

async function main() {
  guard('gpu_showcase', 3000);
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
    if(process.env.RMGUI_REPORT_ONLY==='1')
      await reportGate(`http://127.0.0.1:${server.address().port}`);
    else if(process.env.RMGUI_API_ONLY==='1') {
      for(const file of ['index.html','gpu.html']) {
        const browser=new Browser([],`api-${file}`);
        const page=await browser.page(`http://127.0.0.1:${server.address().port}/${file}`);
        await page.run(installGate,declarations);
        for(const scale of [200]) {
          await page.activate();
          await page.send('Emulation.setDeviceMetricsOverride',
            {width:1180,height:760,deviceScaleFactor:scale/100,mobile:false});
          await page.eval(`__ratioQueries.slice().filter(query=>!query.matches).forEach(query=>
            query.dispatchEvent(new MediaQueryListEvent('change',{matches:query.matches,media:query.media})))`);
          await page.render(0);
          console.log(`API-ONLY ${file} scale=${scale}`);
          if(file==='index.html')await newCapabilityGate(page);
          else {
            await page.call('select_page',labels.indexOf('Motion tracks'));await page.render(2000);
            await page.click('tracks-corners');await page.render(400);
            const card=await page.hot('tracks',0);
            await page.mouse('mouseMoved',card);await page.mouse('mousePressed',card,'left',1);
            await page.render(120);await page.mouse('mouseReleased',card,'left',0);
            await diagnosticPassThrough(page,'API-only native refusal');
          }
          await exerciseApi(page);
        }
      }
    }
    else {
      await rendererNavigation(`http://127.0.0.1:${server.address().port}`);
      if (!navigationOnly) await nativeGate(`http://127.0.0.1:${server.address().port}`);
    }
  } finally {
    await Promise.all(browsers.map(browser=>browser.close()));
    await new Promise(resolve=>server.close(resolve));
    if(process.env.RMGUI_REPORT_ONLY==='1')fs.rmSync(work,{recursive:true,force:true});
  }
}
main().catch(error=>{console.error(`FAIL ${error.stack}\n${process.env.RMGUI_REPORT_ONLY==='1'?'Report gate scratch removed':`Artifacts retained: ${work}`}`);process.exitCode=1;});
