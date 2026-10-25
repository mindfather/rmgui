'use strict';

const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const zlib = require('node:zlib');
const {spawn} = require('node:child_process');
const assert = require('node:assert/strict');
const [site, chromium, header] = process.argv.slice(2);
const root = '/tmp/GpuShowcase';
fs.mkdirSync(root, {recursive: true});
const work = fs.mkdtempSync(path.join(root, 'parity-'));
const declarations = [...fs.readFileSync(header, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '').matchAll(
  /(?:^|\n)\s*([\w\s*]+?)\s*\b(rmgui_showcase_\w+)\s*\(([^)]*)\)\s*;/g
)].map(([, result, name, args]) => ({result: result.trim(), name, args: args.trim()}));
assert(declarations.length > 100, 'cannot enumerate showcase header exports');
const labels = 'BUTTON DROPDOWN SLIDER CHOICE TEXT_FIELD TAB WINDOW CONTEXT_MENU CHARTS DOCKING IMAGES SCROLL OVERLAY PROGRESS SKINS KERNEL DRAW TEXT LAYOUT MOTION EFFECTS BACKDROPS ABOUT TASKBAR'.split(' ');
const captures = new Set('BUTTON TEXT_FIELD WINDOW CHARTS DOCKING IMAGES TEXT ABOUT TASKBAR'.split(' '));
const failures = [];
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
  'taskbar:orb-ink-motion',
  'taskbar:vista-orb-geometry','taskbar:vista-orb-priority','taskbar:vista-orb-containment',
  'taskbar:unplated-skins',
  'taskbar:tray-geometry','taskbar:tray-actions','taskbar:tray-badge',
  'taskbar:tray-priority',
  'pacing:idle','pacing:TASKBAR-idle','renderer:WebGL2-unavailable-visible-fallback'];
const browsers = [];
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
function check(condition, message) { assert(condition, message); }
function same(a, b, message) { assert.deepEqual(a, b, message); }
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
    this.process = spawn(chromium, ['--headless', '--no-sandbox', '--disable-dev-shm-usage',
      '--no-first-run', '--no-default-browser-check', '--remote-debugging-pipe',
      '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
      '--force-device-scale-factor=1', '--hide-scrollbars', '--window-size=1180,760',
      `--user-data-dir=${path.join(work, name)}`, ...extra, 'about:blank'],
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
  async page(url) {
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
               const observed=function(...args){++window.__showcaseCalls[key];return fn(...args);};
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
  close() { if (this.process.exitCode === null) this.process.kill('SIGTERM'); fs.closeSync(this.log); }
}
class Page {
  constructor(browser, session,target) { this.browser = browser; this.session = session;this.target=target; }
  activate(){return this.browser.send('Target.activateTarget',{targetId:this.target});}
  send(method, params) { return this.browser.send(method, params, this.session); }
  async eval(expression) {
    const value = await this.send('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
    if (value.exceptionDetails) throw new Error(JSON.stringify(value.exceptionDetails));
    return value.result.value;
  }
  run(fn, ...args) { return this.eval(`(${fn.toString()})(...${JSON.stringify(args)})`); }
  async render(dt = 0) { return this.eval(`__rmguiShowcase.render(${dt})`); }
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
    roles[entry.name] = /_(init|shutdown|resize|frame|repaint|reset|export|select_\w+|assign_font|install_\w+|paste_text|variable_set|advance|seed|pointer_\w+|context_click|command|wheel|key|text|mesh_presenter|damage)$/.test(entry.name)
      ? 'driver' : 'observer';
  }
  for(const name of Object.keys(counts))if(!api.some(entry=>entry.name===name)) {
    if(!/^rmgui_showcase_gpu_(init|shutdown|present|info|diagnostic)$/.test(name))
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
    !['shutdown', 'frame', 'repaint', 'reset', 'export'].some(name => entry.name === full(name)));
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
    const info=host.rendererInfo();
    if(info.renderer==='cpu') {
      const canvas=document.getElementById('rmgui-canvas'),base=call('pixels');
      const image=canvas.getContext('2d').getImageData(0,0,canvas.width,canvas.height).data;
      for(let i=0;i<image.length;++i)if(image[i]!==module.HEAPU8[base+i])
        throw new Error(`unwired CPU canvas presentation: channel ${i}, canvas=${image[i]}, core=${module.HEAPU8[base+i]}`);
    }
    for(const region of info.regions||[]) {
      function encodeTile(base,stride,x,y,w,h) {
        let bytes='';
        for(let row=0;row<h;++row)for(let column=0;column<w*4;++column)
          bytes+=String.fromCharCode(module.HEAPU8[base+((y+row)*stride+x)*4+column]);
        return btoa(bytes);
      }
      region.overlay=encodeTile(call('pixels'),call('width'),region.x,region.y,region.w,region.h);
      region.underlay=encodeTile(region.underlayPixels,region.underlayWidth,
        region.x-region.rect.x,region.y-region.rect.y,region.w,region.h);
    }
    return {receipt, info, counts: {...counts}, roles};
  }
  window.__gate = {call, textCall, snapshot};
  call('shutdown');
  if (call('init', 1180, 760, 100) !== 0) throw new Error('test init failed');
  call('mesh_presenter', host.rendererInfo().renderer === 'gpu' ? 1 : 0);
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
function boundedMesh(cpu, gpu, region, label) {
  const {x,y,w,h} = region, max = [0,0,0], contrast = [0,0,0];
  let sum = 0, interiorSum = 0, interiors = 0;
  const underlay=Buffer.from(region.underlay,'base64'),overlay=Buffer.from(region.overlay,'base64');
  check(underlay.length===w*h*4,'missing taskbar underlay evidence');
  let intersection=0,union=0,occluded=0;
  for (let yy = y; yy < y+h; ++yy) for (let xx = x; xx < x+w; ++xx) {
    const p = (yy*cpu.width+xx)*4;
    const local=((yy-y)*w+xx-x)*4;
    const unoccluded=overlay[local+3]===0;
    if(!unoccluded)++occluded;
    const cpuInk=unoccluded&&[0,1,2].some(c=>Math.abs(cpu.rgba[p+c]-underlay[local+c])>8);
    const gpuInk=unoccluded&&[0,1,2].some(c=>Math.abs(gpu.rgba[p+c]-underlay[local+c])>8);
    if(cpuInk||gpuInk)++union;if(cpuInk&&gpuInk)++intersection;
    let flat = cpuInk && xx >= x+2 && yy >= y+2 && xx < x+w-2 && yy < y+h-2;
    for (let dy=-2; flat && dy<=2; ++dy) for (let dx=-2; flat && dx<=2; ++dx) {
      const q = ((yy+dy)*cpu.width+xx+dx)*4;
      if(overlay[(((yy+dy-y)*w)+(xx+dx-x))*4+3]!==0)flat=false;
      for (let c=0;c<3;++c) if (Math.abs(cpu.rgba[q+c]-cpu.rgba[p+c])>2) flat=false;
    }
    if (flat) ++interiors;
    for (let c=0;c<3;++c) {
      const delta=Math.abs(cpu.rgba[p+c]-gpu.rgba[p+c]);
      if(cpuInk)contrast[c]=Math.max(contrast[c],Math.abs(cpu.rgba[p+c]-underlay[local+c]));
      max[c]=Math.max(max[c],delta); sum+=delta; if(flat)interiorSum+=delta;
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
  // Occlusion can remove all agreeing interior pixels while leaving an edge:
  // bound remaining disagreement against the full slot, not that tiny remnant.
  const supportOK=occluded?supportLoss<=1-minimumIoU:iou>=minimumIoU;
  const maxLimit=[205,200,215];
  const skinCase=/^TASKBAR-default-(none|bevel-classic|flat-hairline|pixel-retro|experience|lion)-\d+$/.exec(label);
  const contrastKey=`${region.icon}:${size}`;
  if(skinCase && skinCase[1]==='none')defaultMeshContrast.set(contrastKey,contrast);
  if(skinCase && skinCase[1]!=='none') {
    const reference=defaultMeshContrast.get(contrastKey);
    check(reference && reference.every(n=>n>0),`${label} missing none/default contrast oracle`);
    for(let c=0;c<3;++c)maxLimit[c]=Math.min(255,Math.ceil(maxLimit[c]*Math.max(1,contrast[c]/reference[c])));
  }
  check(max.every((n,c)=>n<=maxLimit[c]) && mae<=limit && interiorMae<=0.1 && supportOK,
    `TASKBAR mesh ${region.icon} bounds: max=${max}/${maxLimit}, contrast=${contrast}, mae=${mae}/${limit}, interior=${interiorMae}/0.1, silhouette IoU=${iou}/${minimumIoU}, occluded=${occluded}, support loss=${supportLoss}`);
  return {max, maxLimit, contrast, mae, interiorMae, interiors, limit,iou,minimumIoU,occluded,supportLoss};
}
function compareImages(cpuPNG, gpuPNG, label, info, scale) {
  const cpu=decodePNG(cpuPNG), gpu=decodePNG(gpuPNG);
  same([cpu.width,cpu.height],[gpu.width,gpu.height],`${label} browser canvas size`);
  const regions=info.regions || [];
  check(label.startsWith('TASKBAR') || regions.length===0, `${label} unexpected GPU exceptions`);
  const mask=Buffer.alloc(cpu.width*cpu.height);
  check(Number.isInteger(scale)&&scale>=100&&scale<=400,`${label} missing renderer UI scale`);
  for(const r of regions) {
    const bound=Math.ceil((r.kind==='orb'?96:64)*scale/100);
    check(['mesh','orb'].includes(r.kind) && [r.x,r.y,r.w,r.h].every(Number.isInteger) &&
      r.w>0 && r.h>0 && r.w<=bound && r.h<=bound && r.x>=0 && r.y>=0 &&
      r.x+r.w<=cpu.width && r.y+r.h<=cpu.height, `${label} invalid takeover region ${JSON.stringify(r)}`);
    for(let y=r.y;y<r.y+r.h;++y)mask.fill(1,y*cpu.width+r.x,y*cpu.width+r.x+r.w);
    const overlay=Buffer.from(r.overlay,'base64');
    check(overlay.length===r.w*r.h*4,`${label} missing CPU overlay evidence`);
    let protectedPixels=0;
    for(let y=0;y<r.h;++y)for(let x=0;x<r.w;++x)if(overlay[(y*r.w+x)*4+3]===255) {
      ++protectedPixels;
      const p=((r.y+y)*cpu.width+r.x+x)*4;
      for(let c=0;c<4;++c)check(Math.abs(cpu.rgba[p+c]-gpu.rgba[p+c])<=1,
        `${label} CPU badge/window overlay obscured at ${r.x+x},${r.y+y}`);
    }
    r.protectedOverlayPixels=protectedPixels;
    if(r.kind==='mesh')r.metrics=boundedMesh(cpu,gpu,r,label);
    else {
      const underlay=Buffer.from(r.underlay,'base64');
      check(underlay.length===r.w*r.h*4,`${label} missing orb underlay`);
      function measureOrb(sample) {
        let eligible=0,ink=0,outside=0;
        for(let y=r.y;y<r.y+r.h;++y)for(let x=r.x;x<r.x+r.w;++x) {
          const local=((y-r.y)*r.w+x-r.x)*4,p=(y*gpu.width+x)*4;
          if(overlay[local+3]!==0||underlay[local+3]!==255||
             regions.some(other=>other!==r&&x>=other.x&&y>=other.y&&x<other.x+other.w&&y<other.y+other.h))continue;
          ++eligible;
          if(![0,1,2].some(c=>Math.abs(sample(p,local,c)-underlay[local+c])>3))continue;
          ++ink;
          const nx=2*(x+0.5-r.rect.x)/r.rect.w-1,ny=2*(y+0.5-r.rect.y)/r.rect.h-1;
          if(nx*nx+ny*ny>1.05*1.05)++outside;
        }
        return {eligible,ink,outside,coverage:eligible?ink/eligible:0};
      }
      const withinOrbBounds=m=>m.eligible>=32&&m.ink>=Math.max(16,m.eligible*0.05)&&m.coverage<=0.9&&m.outside<=Math.max(4,m.ink*0.01);
      const actual=measureOrb((p,local,c)=>gpu.rgba[p+c]);
      const blank=measureOrb((p,local,c)=>underlay[local+c]);
      check(blank.ink===0&&!withinOrbBounds(blank),`${label} orb bounds accept the missing-draw counterfactual`);
      check(withinOrbBounds(actual),`${label} GPU orb lacks bounded visible ink above its underlay: ${JSON.stringify(actual)}`);
      r.oracle='none (volumetric GPU orb); bounded underlay-relative ink, missing-draw counterfactual rejected';
      r.inkMetrics=actual;r.blankCounterfactual=blank;
    }
  }
  let maximum=0, changed=0, compared=0, first='';
  for(let i=0;i<cpu.width*cpu.height;++i)if(!mask[i])for(let c=0;c<4;++c) {
    const d=Math.abs(cpu.rgba[i*4+c]-gpu.rgba[i*4+c]);maximum=Math.max(maximum,d);++compared;
    if(d>1){++changed;if(!first)first=`${i%cpu.width},${Math.floor(i/cpu.width)} channel ${c} CPU=${cpu.rgba[i*4+c]} GPU=${gpu.rgba[i*4+c]}`;}
  }
  fs.appendFileSync(path.join(work,'pixels.jsonl'),JSON.stringify({label,maximum,changed,compared,regions})+'\n');
  check(!changed, `${label} browser CPU/GPU >1 LSB: ${changed} channels, max=${maximum}, first=${first}`);
  if(label.startsWith('TASKBAR'))check(regions.some(r=>r.kind==='mesh')&&regions.some(r=>r.kind==='orb'),`${label} missing mesh/orb takeover`);
  return {maximum, regions};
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
function vistaGeometry(state,size,scale,label) {
  const rows=state.receipt.rmgui_showcase_desktop_line,summary=rows[0];
  const desktop=desktopRect(summary,'desktop'),bar=desktopRect(summary,'taskbar'),orb=desktopRect(summary,'start');
  const h=Math.round(size*scale/100),diameter=Math.floor(3*h/2);
  same(bar[3],h,`${label} taskbar height`);
  same(orb.slice(1),[bar[1]+h-diameter,diameter,diameter],`${label} 1.5x bottom-aligned orb`);
  check(insideRect(bar,desktop)&&insideRect(orb,desktop),`${label} taskbar/orb escaped desktop`);
  const sheet=[0,0,state.receipt.rmgui_showcase_width,state.receipt.rmgui_showcase_height];
  check(insideRect(bar,sheet)&&insideRect(orb,sheet),`${label} taskbar/orb clipped by sheet`);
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
      check(insideRect(cell,bar)&&cell[0]>=orb[0]+diameter&&cell[0]+cell[2]<=tray[0],
        `${label} window cell overlaps orb/tray or escapes bar`);
    }
  }
  if(state.info.renderer==='gpu') {
    const region=state.info.regions.find(r=>r.kind==='orb');
    check(region,`${label} no declared GPU orb region`);
    same([region.rect.x,region.rect.y,region.rect.w,region.rect.h],orb,`${label} orb draw rect clipped or undersized`);
    same([region.x,region.y,region.w,region.h],orb,`${label} orb takeover clipped or undersized`);
    const meshes=state.info.regions.filter(r=>r.kind==='mesh');
    same(meshes.map(r=>r.icon),[1,2,3,4],`${label} missing or duplicate tray meshes`);
    for(const r of meshes) {
      same(r.slot,'tray',`${label} GPU host did not identify tray slot`);
      same([r.rect.x,r.rect.y,r.rect.w,r.rect.h],desktopRect(rows[r.icon],'tray'),
        `${label} GPU insertion does not match tray hit area`);
    }
  }
  return {bar,orb,rows};
}
function protrusionInk(image,region,label) {
  const underlay=Buffer.from(region.underlay,'base64'),overlay=Buffer.from(region.overlay,'base64');
  let eligible=0,ink=0;
  for(let y=Math.ceil(region.h*0.15);y<Math.floor(region.h*0.28);++y)
    for(let x=Math.ceil(region.w*0.35);x<Math.floor(region.w*0.65);++x) {
      const local=(y*region.w+x)*4,p=((region.y+y)*image.width+region.x+x)*4;
      check(underlay[local+3]===255,`${label} no opaque content beneath protruding cap`);
      check(overlay[local+3]===0,`${label} opaque window overlay occludes protruding orb`);
      ++eligible;
      if([0,1,2].some(c=>Math.abs(image.rgba[p+c]-underlay[local+c])>3))++ink;
    }
  check(eligible>16&&ink>=eligible*0.3,`${label} small/clipped/occluded orb cap: ${ink}/${eligible}`);
  return {eligible,ink};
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
    const cpuBrowser=new Browser([], 'cpu'),gpuBrowser=new Browser([], 'gpu');
    const cpu=await cpuBrowser.page(origin+'/index.html'), gpu=await gpuBrowser.page(origin+'/gpu.html');
    const pages={cpu,gpu};
    for(const [name,page]of Object.entries(pages)) {
      const boot=await page.run(installGate,declarations);
      check(boot.pageCount===24,`${name} expected same 24-page core`);
      check(boot.info.renderer===name&&!boot.info.fallback,`${name} wrong renderer ${JSON.stringify(boot.info)}`);
    }
    record('boot:shared-core-renderer',{cpu:'24-page CPU host',gpu:'24-page GPU host'});
    const each=async fn=>{for(const [name,page]of Object.entries(pages))await fn(page,name);};
    const snapshots={};
    async function checkpoint(label,save=false) {
      const a=await cpu.snapshot(), b=await gpu.snapshot();
      fs.writeFileSync(path.join(work,label+'-cpu.json'),JSON.stringify(a.receipt,null,2)+'\n');
      fs.writeFileSync(path.join(work,label+'-gpu.json'),JSON.stringify(b.receipt,null,2)+'\n');
      same(a.receipt,b.receipt,`${label}: byte-identical core receipts`);
      const cpuPNG=await cpu.png(),gpuPNG=await gpu.png();
      // Pixel comparisons use the actual canvas; visual evidence also includes
      // browser navigation and visible renderer/fallback disclosures.
      if(save){fs.writeFileSync(path.join(root,label+'-cpu.png'),await cpu.screenshot());fs.writeFileSync(path.join(root,label+'-gpu.png'),await gpu.screenshot());}
      const scale=+/percent=(\d+)/.exec(b.receipt.rmgui_showcase_scale_line)[1];
      const metrics=compareImages(cpuPNG,gpuPNG,label,b.info,scale);
      snapshots[label]={a,b};
      console.log(`PASS ${label}: core receipts byte-identical; browser pixels max=${metrics.maximum} LSB; exceptions=${metrics.regions.length}`);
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
    }
    async function vistaOrbGate() {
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
          const geometry=vistaGeometry(held[name],size,scale,label+' '+name);
          const frame=desktopRect(geometry.rows.find(row=>row.startsWith('window=volume ')),'frame');
          const [x,y,d]=geometry.orb;
          check(insideRect([x+Math.floor(d*.12),y+Math.floor(d*.08),Math.ceil(d*.55),Math.ceil(d*.21)],frame),
            `${label} ${name} window does not cover the protruding test area`);
          check(/drag=volume:/.test(geometry.rows[0]),`${label} ${name} window drag not held`);
          const region=held.gpu.info.regions.find(r=>r.kind==='orb');
          const ink=protrusionInk(decodePNG(await pages[name].png()),region,label+' '+name);
          evidence[name].push({size,scale,orb:geometry.orb,ink});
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
              `${label} ${name} ${reopens?'protruding circular hit lost to window':'rectangular orb hit stole window corner'}`);
            if(!reopens)check(/active=volume /.test(rows[0]),`${label} ${name} corner did not reach underlying window`);
          }
          const orb=desktopRect(await page.textCall('desktop_line',0),'start');
          await page.mouse('mouseMoved',{x:orb[0]+Math.floor(orb[2]/2),y:orb[1]+Math.floor(orb[3]*.18)});
          await page.render(383);
        });
        const hover=await checkpoint(label+'-hover',true);
        for(const name of ['cpu','gpu'])vistaGeometry(hover[name],size,scale,label+' hover '+name);
        check(hover.gpu.info.activity>0,`${label} protruding hover did not activate GPU orb`);
      }
      record('taskbar:vista-orb-geometry',evidence);
      record('taskbar:vista-orb-priority',evidence);
      const contained={cpu:[],gpu:[]};
      for(const scale of [100,200,300,400])for(const size of [48,56,64]) {
        await deviceMetrics(720,520,scale);
        await each(async page=>{await page.click('taskbar-size-'+size);await page.call('pointer_leave');await page.render(1000);});
        const label=`TASKBAR-vista-minimum-${size}-${scale}`,state=await checkpoint(label);
        for(const name of ['cpu','gpu'])contained[name].push(vistaGeometry(state[name],size,scale,label+' '+name));
      }
      record('taskbar:vista-orb-containment',contained);
      record('taskbar:tray-geometry',contained);
      await deviceMetrics(1180,760,100);
      await each(async page=>{await page.click('taskbar-size-56');await page.call('pointer_leave');await page.render(1000);});
      fs.writeFileSync(path.join(work,'vista-orb.json'),JSON.stringify({evidence,contained},null,2)+'\n');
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
      const skins=['none','bevel-classic','flat-hairline','pixel-retro','experience','lion'];
      const out='/tmp/TrayIcons';
      fs.mkdirSync(out,{recursive:true});
      const evidence={cpu:[],gpu:[]};
      for(const scheme of ['default','catppuccin-latte'])for(const skin of skins)for(const size of [48,56,64]) {
        await each(async page=>{
          await page.call('reset');
          await page.textCall('select_scheme',scheme);
          await page.textCall('select_skin',skin);
          await page.call('select_page',23);
          await page.click('taskbar-size-'+size);
          await page.call('pointer_leave');
          await page.render(2000);
        });
        const label=`TASKBAR-${scheme}-${skin}-${size}`,state={cpu:await cpu.snapshot(),gpu:await gpu.snapshot()};
        same(state.cpu.receipt,state.gpu.receipt,`${label} byte-identical core receipts`);
        same(state.cpu.receipt.rmgui_showcase_skin_name,skins,`${label} structural skin choices`);
        vistaGeometry(state.cpu,size,100,label+' CPU');
        vistaGeometry(state.gpu,size,100,label+' GPU');
        if(scheme==='default')compareImages(await cpu.png(),await gpu.png(),label,state.gpu.info,100);
        const images={cpu:decodePNG(await cpu.png()),gpu:decodePNG(await gpu.png())};
        same([images.cpu.width,images.cpu.height],[images.gpu.width,images.gpu.height],`${label} canvas size`);
        const mask=Buffer.alloc(images.cpu.width*images.cpu.height);
        for(const region of state.gpu.info.regions)
          for(let y=region.y;y<region.y+region.h;++y)
            mask.fill(1,y*images.cpu.width+region.x,y*images.cpu.width+region.x+region.w);
        for(let p=0;p<mask.length;++p)if(!mask[p])
          for(let c=0;c<4;++c)check(Math.abs(images.cpu.rgba[p*4+c]-images.gpu.rgba[p*4+c])<=1,
            `${label} non-mesh chrome differs at pixel ${p}`);
        check(state.gpu.info.regions.filter(r=>r.kind==='mesh').length===4,`${label} missing mesh slots`);
        for(const [name,page]of Object.entries(pages)) {
          fs.writeFileSync(path.join(out,label+'-'+name+'.png'),await page.screenshot());
          fs.writeFileSync(path.join(work,label+'-'+name+'.json'),JSON.stringify(state[name].receipt,null,2)+'\n');
          for(const region of state.gpu.info.regions.filter(r=>r.kind==='mesh'))
            evidence[name].push({scheme,skin,size,icon:region.icon,pixels:region.w*region.h});
        }
        console.log(`PASS ${label}: byte-identical receipts; exact non-mesh chrome${scheme==='default'?'; bounded mesh/orb parity':''}`);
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
    const actions=['live-specimen','live-specimen','live-specimen','live-specimen','live-specimen','panel-tab',
      'desk-experience','menu-action','run','dock-tab-console','images-narrower','pane-bottom','modal-open',
      'progress-value','skins-theme','settings','draw-resize','page-view','layout-grow','shake','stage','drift','settings','taskbar-bell'];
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
        await each(async page=>{const p=await page.hot('taskbar-bell');await page.mouse('mouseMoved',p);await page.render(80);});
        await checkpoint('TASKBAR-hover',true);
        await each(async page=>{
          const rows=await page.eval('__rmguiShowcase.hotspots()');
          const line=rows.find(line=>/^hotspot=desk-title-/.test(line));
          check(line,'TASKBAR opened bell has no draggable window');
          const kind=/hotspot=([^ ]+)/.exec(line)[1],p=await page.hot(kind);
          await page.mouse('mouseMoved',p);await page.mouse('mousePressed',p,'left',1);
          const desktop=await page.eval('__rmguiShowcase.module.UTF8ToString(__rmguiShowcase.module._rmgui_showcase_desktop_line(0))');
          const bar=/taskbar=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(desktop).slice(1).map(Number);
          await page.mouse('mouseMoved',{x:p.x+34,y:bar[1]+Math.floor(bar[3]/2)},'left',1);
          await page.render(160);
        });
        const dragged=await checkpoint('TASKBAR-drag',true);
        for(const name of ['cpu','gpu']) {
          const rows=dragged[name].receipt.rmgui_showcase_desktop_line;
          const summary=rows[0],drag=/drag=([^: ]+):/.exec(summary);
          check(drag,`${name} taskbar drag not held`);
          const row=rows.find(line=>line.startsWith(`window=${drag[1]} `));
          const frame=/frame=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(row).slice(1).map(Number);
          const bar=/taskbar=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(summary).slice(1).map(Number);
          const area=/area=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(summary).slice(1).map(Number);
          const scale=+/scale=(\d+)/.exec(row)[1],shadow=+/shadow=(\d+)/.exec(row)[1];
          check(frame[1]+frame[3]===area[1]+area[3]&&frame[1]+frame[3]<=bar[1],
            `${name} taskbar-bottom drag did not clamp the retained frame above the bar`);
          const visualBottom=frame[1]+frame[3]/2+frame[3]*scale/131072;
          check(scale>65536&&shadow>0&&visualBottom>bar[1],
            `${name} taskbar-bottom drag did not lift visual/shadow into the taskbar`);
          fs.appendFileSync(path.join(work,'taskbar-overlap.jsonl'),JSON.stringify({name,frame,bar,area,scale,shadow,visualBottom})+'\n');
        }
        await each(async page=>{await page.mouse('mouseReleased',{x:650,y:300},'left',0);await page.render(1000);});
        record('taskbar:bell-hover-drag',{cpu:true,gpu:true});
        const orbFrames=[];
        for(const dt of [137,246]) {
          await each(async page=>{const p=await page.hot('taskbar-start');await page.mouse('mouseMoved',p);await page.render(dt);});
          const state=await checkpoint('TASKBAR-orb-'+dt,true);
          check(state.gpu.info.activity>0,'orb hover did not activate GPU cloud motion');
          orbFrames.push(decodePNG(await gpu.png()));
        }
        const orbRegion=(await gpu.snapshot()).info.regions.find(region=>region.kind==='orb');
        let orbChanged=0;
        for(let y=orbRegion.y;y<orbRegion.y+orbRegion.h;++y)for(let x=orbRegion.x;x<orbRegion.x+orbRegion.w;++x) {
          const p=(y*orbFrames[0].width+x)*4;
          if([0,1,2].some(c=>Math.abs(orbFrames[0].rgba[p+c]-orbFrames[1].rgba[p+c])>1))++orbChanged;
        }
        check(orbChanged>16,'GPU orb hover activity did not change visible cloud pixels');
        record('taskbar:orb-ink-motion',{cpu:'no volumetric CPU oracle',gpu:'underlay-rejecting bounded ink plus hover pixel changes'});
        await vistaOrbGate();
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
    record('presentation:canvas-core-oracle',{cpu:'every canvas channel equals CPU core bytes',gpu:'every canvas PNG compared to CPU canvas, bounded TASKBAR exceptions only'});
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
    fs.writeFileSync(path.join(root,'WebGL2-unavailable.png'),await fallback.screenshot());
    check(!unavailable.errors.length,`fallback browser errors ${JSON.stringify(unavailable.errors)}`);
    record('renderer:WebGL2-unavailable-visible-fallback',{cpu:'live CPU fallback',gpu:'requested GPU unavailable'});
    console.log('\nSHOWCASE API                              CPU calls GPU calls role');
    for(const entry of declarations) {
      const a=final.cpu.counts[entry.name],b=final.gpu.counts[entry.name];
      console.log(`${entry.name.padEnd(44)} ${String(a).padStart(7)} ${String(b).padStart(9)} ${final.cpu.roles[entry.name]}`);
      if(!a||!b)failures.push(`unwired API ${entry.name}: CPU=${a} GPU=${b}`);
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
    console.log(`PASS differential showcase gate; artifacts ${work}; PNGs ${root}; SwiftShader (not hardware evidence)`);
  } finally {
    browsers.forEach(browser=>browser.close());
    await new Promise(resolve=>server.close(resolve));
  }
}
main().catch(error=>{console.error(`FAIL ${error.stack}\nArtifacts retained: ${work}`);process.exitCode=1;});
