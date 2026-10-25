'use strict';
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const zlib = require('node:zlib');
const {spawnSync} = require('node:child_process');
const [mode, location, destination] = process.argv.slice(2);
const skins = ['none','bevel-classic','flat-hairline','pixel-retro','experience','lion'];
const schemes = ['default','gruvbox-dark','solarized-light','catppuccin-latte'];
const pages = [0,4,6,9,14,15,21,23];
function benchmark(m, selectedSkins, selectedPages, width=1180, height=760, scale=100, eventsOnly=false) {
  const requireZero = n => { if (n !== 0) throw Error('showcase call failed: '+n); };
  const name = s => { const p=m._malloc(s.length+1);m.stringToUTF8(s,p,s.length+1);return p; };
  const callName = (fn,s) => {const p=name(s);try {requireZero(m[fn](p));} finally {m._free(p);} };
  const rows=['kind,skin,page,mode,median_ms,p95_ms,damage_pixels,full_frames'];
  const damage=m._malloc(16);
  if(!damage)throw Error('damage scratch allocation failed');
  function measure(skin,page,kind) {
    const times=[];
    let damagePixels=0,fullFrames=0;
    m._rmgui_showcase_damage(0,0,0,0);
    let x=600,y=400;
    for(let i=0;i<m._rmgui_showcase_hotspot_count();i++) {
      const line=m.UTF8ToString(m._rmgui_showcase_hotspot_line(i));
      if(line.startsWith('hotspot=live-specimen ')) {
        const center=line.match(/center=(\d+),(\d+)/);
        x=Number(center[1]);y=Number(center[2]);break;
      }
    }
    for(let i=-3;i<21;i++) {
      if(kind==='hover') m._rmgui_showcase_pointer_move((i&1)?x:1,(i&1)?y:1);
      const start=performance.now();
      if(kind==='animation') m._rmgui_showcase_advance(16);
      if(kind==='scroll') m._rmgui_showcase_wheel(x,y,0,(i&1)?1:-1);
      requireZero(m[kind==='repaint'||kind==='settings'?'_rmgui_showcase_repaint':'_rmgui_showcase_frame']());
      if(i>=0) times.push(performance.now()-start);
      const dirty=m._rmgui_showcase_damage(damage,damage+4,damage+8,damage+12);
      if(i>=0&&dirty) {
        const view=new DataView(m.HEAPU8.buffer),w=view.getInt32(damage+8,true),h=view.getInt32(damage+12,true);
        damagePixels+=w*h;fullFrames+=Number(w===width&&h===height);
      }
    }
    times.sort((a,b)=>a-b);
    rows.push(`frame,${skin},${page},${kind},${times[10].toFixed(6)},${times[19].toFixed(6)},${Math.round(damagePixels/21)},${fullFrames}`);
  }
  for(const skin of selectedSkins) {
    requireZero(m._rmgui_showcase_init(width,height,scale));
    const start=performance.now();callName('_rmgui_showcase_select_skin',skin);
    rows.push(`switch,${skin},-1,first,${(performance.now()-start).toFixed(6)},0,0,0`);
    for(const page of selectedPages) {
      const pageStart=performance.now();
      requireZero(m._rmgui_showcase_select_page(page));
      rows.push(`switch,${skin},${page},page,${(performance.now()-pageStart).toFixed(6)},0,0,0`);
      if(!eventsOnly)for(const kind of ['repaint','idle','hover','scroll','animation']) measure(skin,page,kind);
      if(!eventsOnly)continue;
      let eventStart=performance.now();
      callName('_rmgui_showcase_select_scheme','gruvbox-dark');
      rows.push(`switch,${skin},${page},scheme,${(performance.now()-eventStart).toFixed(6)},0,0,0`);
      callName('_rmgui_showcase_select_scheme','default');
      eventStart=performance.now();requireZero(m._rmgui_showcase_resize(width+8,height,scale));
      rows.push(`switch,${skin},${page},resize,${(performance.now()-eventStart).toFixed(6)},0,0,0`);
      requireZero(m._rmgui_showcase_resize(width,height,scale));
      eventStart=performance.now();openSettings();
      rows.push(`switch,${skin},${page},settings-open,${(performance.now()-eventStart).toFixed(6)},0,0,0`);
      m._rmgui_showcase_key(10,0);requireZero(m._rmgui_showcase_frame());
    }
    requireZero(m._rmgui_showcase_select_page(0));
    openSettings();
    if(!eventsOnly)measure(skin,0,'settings');
    m._rmgui_showcase_shutdown();
  }
  m._free(damage);
  return rows.join('\n')+'\n';
  function openSettings() {
    let opened=false;
    for(let i=0;i<m._rmgui_showcase_hotspot_count();i++) {
      const line=m.UTF8ToString(m._rmgui_showcase_hotspot_line(i));
      if(!line.startsWith('hotspot=settings '))continue;
      const [,x,y]=line.match(/center=(\d+),(\d+)/).map(Number);
      m._rmgui_showcase_pointer_button(x,y,1);requireZero(m._rmgui_showcase_frame());
      m._rmgui_showcase_pointer_button(x,y,0);requireZero(m._rmgui_showcase_frame());opened=true;break;
    }
    if(!opened)throw Error('Settings hotspot missing');
  }
}
async function wasm() {
  const root = path.resolve(location);
  const context = vm.createContext({console, WebAssembly, TextDecoder, TextEncoder,
    Uint8Array, Int8Array, Uint16Array, Int16Array, Uint32Array, Int32Array,
    Float32Array, Float64Array, BigInt64Array, BigUint64Array, ArrayBuffer,
    setTimeout, clearTimeout, performance, window: {}, document: {currentScript: {src: 'file://'+root+'/rmgui-showcase.js'}}});
  vm.runInContext(fs.readFileSync(path.join(root,'rmgui-showcase.js'),'utf8'), context);
  const bytes = fs.readFileSync(path.join(root,'rmgui-showcase.wasm'));
  const m = await context.createRmguiShowcase({instantiateWasm(imports, receive) {
    const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes), imports);
    receive(instance); return instance.exports;
  }});
  if(process.env.SKIN_PERF_MATRIX||process.env.SKIN_PERF_SIZES) {
    const rows=['width,height,scale,kind,skin,page,mode,median_ms,p95_ms,damage_pixels,full_frames'];
    const sizes=process.env.SKIN_PERF_SIZES ? JSON.parse(process.env.SKIN_PERF_SIZES) :
      [[1920,1080,100],[1920,1080,200],[2560,1440,100],[2560,1440,200],[1180,760,200],[3840,2160,100]];
    for(const [w,h,s] of sizes) {
      rows.push(...benchmark(m,['none','experience','lion'],Array.from({length:24},(_,i)=>i),w,h,s,!!process.env.SKIN_PERF_EVENTS_ONLY)
        .trim().split('\n').slice(1).map(row=>`${w},${h},${s},${row}`));
      fs.writeFileSync(destination,rows.join('\n')+'\n');
    }
  } else fs.writeFileSync(destination, benchmark(m, skins, Array.from({length:24},(_,i)=>i)));
}
function capture() {
  fs.mkdirSync(destination,{recursive:true});
  if(mode.startsWith('lion-')) {
    let count=0;
    for(const [w,h,s] of [[1180,760,100],[1920,1080,100],[1920,1080,200],[2560,1440,100],[1180,760,200],[3840,2160,100]])
      for(const scheme of schemes)for(const page of pages) {
        const stem=`lion-${w}-${h}-${s}-${scheme}-${page}`;
        const raw=path.join(destination,'frame.rgba');
        for(const sequence of [false,true]) {
          const args=['--size',`${w}x${h}`,'--scale',String(s),'--page',String(page),'--skin','lion','--scheme',scheme];
          if(sequence)args.push('--damage-check','--pointer',`${w/2|0},${h/2|0}`,'--wheel','1','--pointer','1,1','--pointer',`${w/2|0},${h/2|0}`,'--wheel','-1');
          args.push('--sheet',raw);
          const result=spawnSync(location,args,{encoding:'utf8'});
          if(result.status!==0)throw Error(result.stderr||result.stdout);
          const bytes=fs.readFileSync(raw);fs.unlinkSync(raw);
          const file=path.join(destination,stem+(sequence?'-sequence':'')+'.rgba.gz');
          if(mode==='lion-capture')fs.writeFileSync(file,zlib.gzipSync(bytes));
          else if(!bytes.equals(zlib.gunzipSync(fs.readFileSync(file))))throw Error('pixel difference '+file);
          ++count;
        }
      }
    console.log(`${mode}: ${count/2} initial and ${count/2} hover/scroll RGBA frames ${mode==='lion-capture'?'saved':'byte-identical'}`);
    return;
  }
  for(const skin of skins)for(const scheme of schemes)for(const page of pages) {
    const file=path.join(destination,`${skin}-${scheme}-${page}.rgba.gz`);
    const raw=path.join(destination,'frame.rgba');
    const result=spawnSync(location,['--page',String(page),'--skin',skin,'--scheme',scheme,'--sheet',raw],{encoding:'utf8'});
    if(result.status!==0)throw Error(result.stderr||result.stdout);
    const bytes=fs.readFileSync(raw);fs.unlinkSync(raw);
    if(mode==='capture')fs.writeFileSync(file,zlib.gzipSync(bytes));
    else if(!bytes.equals(zlib.gunzipSync(fs.readFileSync(file))))throw Error('pixel difference '+file);
  }
  console.log(mode+': 192 full RGBA frames '+(mode==='capture'?'saved':'byte-identical'));
}
function damage() {
  let count=0;
  for(const [w,h,s] of [[1920,1080,100],[1920,1080,200],[2560,1440,100],[2560,1440,200],[1180,760,200],[3840,2160,100]])
    for(const skin of ['none','experience','lion'])for(let page=0;page<24;++page) {
      const args=['--size',`${w}x${h}`,'--scale',String(s),'--skin',skin,'--page',String(page),
        '--damage-check','--quiet-check','--pointer','1,1','--pointer','1,1','--advance','0',
        '--advance','16','--pointer',`${w/2|0},${h/2|0}`,'--wheel','1','--pointer','1,1',
        '--advance','0','--advance','16','--resize',`${w+8}x${h}@${s}`,
        '--click','settings','--key','escape','--scheme','gruvbox-dark','--pointer','1,1',
        '--scheme','default','--damage-counts'];
      const result=spawnSync(location,args,{encoding:'utf8'});
      if(result.status!==0)throw Error(`${skin}/${page}/${w}x${h}@${s}: ${result.stderr||result.stdout}`);
      ++count;
    }
  console.log(`damage: ${count} page/skin/size sequences match whole repaint after idle, clock, hover, wheel, resize, Settings and scheme changes`);
}
function lionSequence() {
  let count=0;
  const scratch=process.env.TMPDIR||'/tmp/lion-lag';
  fs.mkdirSync(scratch,{recursive:true});
  const work=fs.mkdtempSync(path.join(scratch,'sequence-')),raw=path.join(work,'frame.rgba');
  try {
  const steps=[[],['--pointer','scroll-pane'],['--wheel','1'],['--wheel','1'],
    ['--pointer','1,1'],['--pointer','scroll-pane'],['--wheel','-1'],['--wheel','-1']];
  for(const [w,h,s] of [[1920,1080,100],[1920,1080,200],[2560,1440,100],[2560,1440,200],[1180,760,200],[3840,2160,100]])
    for(const scheme of schemes) {
      const args=['--size',`${w}x${h}`,'--scale',String(s),'--page','11','--skin','lion','--scheme',scheme];
      for(const step of steps) {
        args.push(...step);
        const render=exe=>{
          const result=spawnSync(exe,[...args,'--sheet',raw],{encoding:'utf8'});
          if(result.status!==0)throw Error(result.stderr||result.stdout);
          const bytes=fs.readFileSync(raw);fs.unlinkSync(raw);return bytes;
        };
        if(!render(location).equals(render(destination)))
          throw Error(`Lion scrolling pixel difference ${w}x${h}@${s}/${scheme}/frame${count}`);
        ++count;
      }
    }
  } finally {fs.rmSync(work,{recursive:true,force:true});}
  console.log(`lion-sequence: ${count} complete RGBA hover/wheel frames byte-identical, including intermediate scroll offsets`);
}
module.exports = {benchmark};
if (require.main === module) {
  if (!['wasm','capture','compare','lion-capture','lion-compare','damage','lion-sequence'].includes(mode)) {
    console.error('usage: node tests/skin_perf.cjs wasm <built-web-dir> <csv> | capture|compare|lion-capture|lion-compare <native-cli> <capture-dir> | damage <native-cli> | lion-sequence <baseline-cli> <candidate-cli>');
    process.exitCode=2;
  } else {
    (mode==='wasm'?wasm():Promise.resolve().then(mode==='damage'?damage:mode==='lion-sequence'?lionSequence:capture)).catch(e=>{console.error(e);process.exitCode=1;});
  }
}
