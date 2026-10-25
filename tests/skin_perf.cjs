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
function benchmark(m, selectedSkins, selectedPages) {
  const requireZero = n => { if (n !== 0) throw Error('showcase call failed: '+n); };
  const name = s => { const p=m._malloc(s.length+1);m.stringToUTF8(s,p,s.length+1);return p; };
  const callName = (fn,s) => {const p=name(s);try {requireZero(m[fn](p));} finally {m._free(p);} };
  const rows=['kind,skin,page,mode,median_ms,p95_ms'];
  function measure(skin,page,kind) {
    const times=[];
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
      requireZero(m[kind==='repaint'||kind==='settings'?'_rmgui_showcase_repaint':'_rmgui_showcase_frame']());
      if(i>=0) times.push(performance.now()-start);
    }
    times.sort((a,b)=>a-b);
    rows.push(`frame,${skin},${page},${kind},${times[10].toFixed(6)},${times[19].toFixed(6)}`);
  }
  for(const skin of selectedSkins) {
    requireZero(m._rmgui_showcase_init(1180,760,100));
    const start=performance.now();callName('_rmgui_showcase_select_skin',skin);
    rows.push(`switch,${skin},-1,first,${(performance.now()-start).toFixed(6)},0`);
    for(const page of selectedPages) {
      requireZero(m._rmgui_showcase_select_page(page));
      for(const kind of ['repaint','idle','hover']) measure(skin,page,kind);
    }
    requireZero(m._rmgui_showcase_select_page(0));
    let opened=false;
    for(let i=0;i<m._rmgui_showcase_hotspot_count();i++) {
      const line=m.UTF8ToString(m._rmgui_showcase_hotspot_line(i));
      if(!line.startsWith('hotspot=settings '))continue;
      const [,x,y]=line.match(/center=(\d+),(\d+)/).map(Number);
      m._rmgui_showcase_pointer_button(x,y,1);requireZero(m._rmgui_showcase_frame());
      m._rmgui_showcase_pointer_button(x,y,0);requireZero(m._rmgui_showcase_frame());opened=true;break;
    }
    if(!opened)throw Error('Settings hotspot missing');
    measure(skin,0,'settings');m._rmgui_showcase_shutdown();
  }
  return rows.join('\n')+'\n';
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
  fs.writeFileSync(destination, benchmark(m, skins, Array.from({length:24},(_,i)=>i)));
}
function capture() {
  fs.mkdirSync(destination,{recursive:true});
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
module.exports = {benchmark};
if (require.main === module) {
  if (!['wasm','capture','compare'].includes(mode)) {
    console.error('usage: node tests/skin_perf.cjs wasm <built-web-dir> <csv> | capture|compare <native-cli> <capture-dir>');
    process.exitCode=2;
  } else {
    (mode==='wasm'?wasm():Promise.resolve().then(capture)).catch(e=>{console.error(e);process.exitCode=1;});
  }
}
