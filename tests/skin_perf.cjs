'use strict';
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const zlib = require('node:zlib');
const {spawn, spawnSync} = require('node:child_process');
const http = require('node:http');
const os = require('node:os');
const {guard, launch, scratch} = require('./chrome_reap.cjs');
const [mode, location, destination] = process.argv.slice(2);
const skins = ['none','bevel-classic','flat-hairline','pixel-retro','experience','lion','remix'];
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
function taskbarBenchmark(m) {
  const samples=21,warmup=5,dt=16;
  const rows=['width,height,scale,kind,skin,page,mode,median_ms,p95_ms,samples,warmup,dt_ms,'+
    'expansions,allocations,cache_clears,cache_bytes,live_bytes,peak_bytes,'+
    'damage_pixels,full_frames,no_damage_frames,damage_union_x,damage_union_y,damage_union_w,damage_union_h'];
  const expect=(condition,message)=>{if(!condition)throw Error('taskbar: '+message);};
  const requireZero=n=>expect(n===0,'showcase call failed: '+n);
  function hotspot(kind) {
    for(let i=0;i<m._rmgui_showcase_hotspot_count();++i) {
      const line=m.UTF8ToString(m._rmgui_showcase_hotspot_line(i));
      if(line.startsWith(`hotspot=${kind} `))return line;
    }
    throw Error('taskbar: missing hotspot '+kind);
  }
  function center(kind) {
    const match=hotspot(kind).match(/ center=(-?\d+),(-?\d+)/);
    expect(match,'invalid hotspot center');
    return match.slice(1).map(Number);
  }
  function windowFrame() {
    for(let i=1;i<m._rmgui_showcase_desktop_count();++i) {
      const line=m.UTF8ToString(m._rmgui_showcase_desktop_line(i));
      if(!line.startsWith('window=volume '))continue;
      const match=line.match(/ frame=(-?\d+),(-?\d+),(\d+),(\d+)/);
      expect(match,'missing dragged window geometry');
      return match.slice(1).map(Number);
    }
    throw Error('taskbar: missing dragged window');
  }
  function elapsed() {
    const line=hotspot('taskbar-state'),match=line.match(/ elapsed=(\d+)/);
    expect(line.includes(' active=globe ')&&match,'start globe clip is not active');
    return Number(match[1]);
  }
  let page=-1;
  for(let i=0;i<m._rmgui_showcase_page_count();++i)
    if(m.UTF8ToString(m._rmgui_showcase_page_label(i))==='Desktop Environment')page=i;
  expect(page>=0,'page missing');
  const damage=m._malloc(16);
  expect(damage,'damage scratch allocation failed');
  try {
    for(const [width,height,scale] of [[1920,1080,100],[3840,2160,200]])
      for(const skin of ['none','lion','experience'])
        for(const kind of ['idle','hover-start','hover-elsewhere','drag']) {
          requireZero(m._rmgui_showcase_init(width,height,scale));
          try {
            const name=m._malloc(skin.length+1);
            expect(name,'skin name allocation failed');
            try {
              m.stringToUTF8(skin,name,skin.length+1);
              requireZero(m._rmgui_showcase_select_skin(name));
            } finally {m._free(name);}
            requireZero(m._rmgui_showcase_select_page(page));
            m._rmgui_showcase_pointer_leave();
            let settled=false;
            for(let frame=0;frame<128&&!settled;++frame) {
              const wake=m._rmgui_showcase_advance(dt);
              requireZero(m._rmgui_showcase_frame());
              settled=wake===0&&!m._rmgui_showcase_damage(0,0,0,0);
            }
            expect(settled,'previous desktop motion did not settle');
            const drag=kind==='drag',globe=kind==='hover-start',elsewhere=kind==='hover-elsewhere';
            const tiger=skin==='lion',vista=skin==='experience',period=tiger||vista;
            let x=0,y=0,otherX=0,otherY=0,previous,previousElapsed=0;
            if(globe)[x,y]=center(tiger?'shell-hit-10':vista?'shell-hit-1':'taskbar-start');
            if(elsewhere) {
              [x,y]=center(tiger?'shell-hit-14':vista?'shell-hit-30':'taskbar-volume');
              [otherX,otherY]=center('desk-title-volume');
            }
            if(drag)[x,y]=center('desk-title-volume');
            if(globe||elsewhere||drag)m._rmgui_showcase_pointer_move(x,y);
            m._rmgui_showcase_advance(dt);requireZero(m._rmgui_showcase_frame());
            if(drag) {
              m._rmgui_showcase_pointer_button(x,y,1);
              m._rmgui_showcase_advance(dt);requireZero(m._rmgui_showcase_frame());
              previous=windowFrame();
            }
            if(globe&&!period)previousElapsed=elapsed();
            m._rmgui_showcase_damage(0,0,0,0);
            const times=[],bounds=[0,0,0,0],step=8*scale/100;
            let damagePixels=0,fullFrames=0,noDamage=0;
            for(let i=-warmup;i<samples;++i) {
              const phase=(i+warmup)&1,offset=phase?0:step;
              const start=performance.now();
              if(elsewhere)m._rmgui_showcase_pointer_move(phase?x:otherX,phase?y:otherY);
              if(drag)m._rmgui_showcase_pointer_move(x+offset,y+offset/2);
              const wake=m._rmgui_showcase_advance(dt);
              requireZero(m._rmgui_showcase_frame());
              if(i>=0)times.push(performance.now()-start);
              if(globe&&!period) {
                const next=elapsed();
                expect(wake===1&&next===previousElapsed+dt,'start clip did not advance by one frame');
                previousElapsed=next;
              }
              if((!globe&&!drag)||period)
                expect(hotspot('taskbar-state').includes(!period&&elsewhere&&phase?' active=volume ':' active=none '),
                  'hover target violated shell mesh animation policy');
              if(drag) {
                const next=windowFrame(),line=m.UTF8ToString(m._rmgui_showcase_desktop_line(0));
                expect(line.includes(' drag=volume:')&&(next[0]!==previous[0]||next[1]!==previous[1]),
                  'held title drag did not move the actual window');
                previous=next;
              }
              const dirty=m._rmgui_showcase_damage(damage,damage+4,damage+8,damage+12);
              if(i<0)continue;
              if(!dirty){++noDamage;continue;}
              const view=new DataView(m.HEAPU8.buffer);
              const rect=Array.from({length:4},(_,j)=>view.getInt32(damage+4*j,true));
              damagePixels+=rect[2]*rect[3];
              fullFrames+=Number(rect[2]===width&&rect[3]===height);
              if(!bounds[2])bounds.splice(0,4,...rect);
              else {
                const right=Math.max(rect[0]+rect[2],bounds[0]+bounds[2]);
                const bottom=Math.max(rect[1]+rect[3],bounds[1]+bounds[3]);
                bounds[0]=Math.min(rect[0],bounds[0]);bounds[1]=Math.min(rect[1],bounds[1]);
                bounds[2]=right-bounds[0];bounds[3]=bottom-bounds[1];
              }
            }
            if(kind==='idle')expect(damagePixels===0,'settled shell damaged pixels');
            times.sort((a,b)=>a-b);
            rows.push([width,height,scale,'frame',skin,page,kind,
              times[Math.floor(samples/2)].toFixed(6),times[Math.floor(samples*95/100)].toFixed(6),
              samples,warmup,dt,'','','','','','',
              Math.floor(damagePixels/samples),fullFrames,noDamage,...bounds].join(','));
            if(drag) {
              m._rmgui_showcase_pointer_button(x,y,0);
              m._rmgui_showcase_advance(dt);requireZero(m._rmgui_showcase_frame());
            }
          } finally {m._rmgui_showcase_shutdown();}
        }
  } finally {m._free(damage);}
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
  if(mode==='taskbar-wasm') {
    fs.writeFileSync(destination,taskbarBenchmark(m));
    return;
  }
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
async function browserInteractions() {
  guard('skin_perf browser interactions', 600);
  const site=path.resolve(location),chromium=process.env.CHROMIUM||'chromium';
  const work=scratch(fs.mkdtempSync(path.join(os.tmpdir(),'rmgui-interactions-')));
  const server=http.createServer((request,response)=>{
    const file=path.resolve(site,'.'+new URL(request.url,'http://localhost').pathname);
    if(!file.startsWith(site+path.sep)){response.writeHead(403).end();return;}
    fs.readFile(file,(error,data)=>{
      if(error){response.writeHead(404).end();return;}
      response.setHeader('Content-Type',file.endsWith('.wasm')?'application/wasm':
        file.endsWith('.js')?'text/javascript':'text/html');
      response.end(data);
    });
  });
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const browser=launch(spawn,chromium,['--headless','--no-sandbox','--disable-dev-shm-usage',
    '--no-first-run','--no-default-browser-check','--remote-debugging-pipe',
    '--disable-gpu','--user-data-dir='+work],{stdio:['ignore','ignore','inherit','pipe','pipe']});
  let serial=0,buffer='';
  const pending=new Map();
  browser.stdio[4].on('data',chunk=>{
    buffer+=chunk.toString();
    for(let end;(end=buffer.indexOf('\0'))>=0;) {
      const message=JSON.parse(buffer.slice(0,end));buffer=buffer.slice(end+1);
      const waiter=pending.get(message.id);
      if(waiter){pending.delete(message.id);message.error?waiter.reject(Error(JSON.stringify(message.error))):waiter.resolve(message.result);}
    }
  });
  const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{
    const id=++serial;pending.set(id,{resolve,reject});
    browser.stdio[3].write(JSON.stringify({id,method,params,sessionId})+'\0');
  });
  const deadline=setTimeout(()=>{browser.kill();},240000);
  try {
    const {targetId}=await call('Target.createTarget',{url:'about:blank'});
    const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
    const evaluate=async expression=>{
      const result=await call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true},sessionId);
      if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));
      return result.result.value;
    };
    await call('Page.navigate',{url:`http://127.0.0.1:${server.address().port}/index.html`},sessionId);
    for(let attempt=0;attempt<200;++attempt) {
      if(await evaluate('!!window.__rmguiShowcase'))break;
      await new Promise(resolve=>setTimeout(resolve,25));
    }
    if(!await evaluate('!!window.__rmguiShowcase'))throw Error('showcase boot timeout');
    const bridge=await evaluate(`(${function() {
      const host=window.__rmguiShowcase,m=host.module;
      host.freeze(true);
      if(m._rmgui_showcase_select_page(23)!==0)throw Error('desktop selection failed');
      if(!m.UTF8ToString(m._rmgui_showcase_desktop_line(1)).includes(' client_renders='))return 'legacy bridge baseline';
      const resize=m._rmgui_showcase_resize,frame=m._rmgui_showcase_frame;
      const descriptor=Object.getOwnPropertyDescriptor(window,'innerWidth'),width=window.innerWidth;
      let resizes=0,frames=0;
      m._rmgui_showcase_resize=(...args)=>{++resizes;return resize(...args);};
      m._rmgui_showcase_frame=()=>{++frames;return frame();};
      try {
        Object.defineProperty(window,'innerWidth',{configurable:true,value:width+8});
        for(let i=0;i<4;++i)window.dispatchEvent(new Event('resize'));
        host.render(16);
        if(resizes!==1||frames!==0)throw Error('resize burst painted more than once: '+resizes+'/'+frames);
        if(m._rmgui_showcase_width()!==Math.round((width+8)*devicePixelRatio))throw Error('resize did not adopt final viewport');
      } finally {
        Object.defineProperty(window,'innerWidth',descriptor);
        m._rmgui_showcase_resize=resize;m._rmgui_showcase_frame=frame;
        window.dispatchEvent(new Event('resize'));host.render(0);
      }
      return 'four browser resize events -> one core resize, no duplicate frame PASS';
    }.toString()})()`);
    console.log('browser bridge: '+bridge);
    const rows=['width,height,scale,skin,page,mode,median_ms,p95_ms,wasm_memory_growth,pointer_calls,client_renders'];
    for(const [width,height,scale] of [[1920,1080,100],[3840,2160,200]])
      for(const skin of ['none','lion','experience'])
        for(const page of [6,23])
          for(const kind of ['move','window-resize','sheet-resize']) {
            await call('Emulation.setDeviceMetricsOverride',{width:width*100/scale,height:height*100/scale,
              deviceScaleFactor:scale/100,mobile:false},sessionId);
            const row=await evaluate(`(${function(width,height,scale,skin,page,kind) {
              const host=window.__rmguiShowcase,m=host.module;
              host.freeze(true);
              const ok=n=>{if(n!==0)throw Error('showcase failed '+n);};
              ok(m._rmgui_showcase_init(width,height,scale));
              const p=m._malloc(skin.length+1);
              try {m.stringToUTF8(skin,p,skin.length+1);ok(m._rmgui_showcase_select_skin(p));}
              finally {m._free(p);}
              ok(m._rmgui_showcase_select_page(page));
              ok(m._rmgui_showcase_resize(width,height,scale));
              m._rmgui_showcase_pointer_leave();host.render(2000);
              const title=page===6?'notes':'volume';
              const line=host.hotspots().find(line=>line.startsWith('hotspot=desk-title-'+title+' '));
              if(!line)throw Error('missing title');
              let [x,y]=line.match(/ center=(-?\d+),(-?\d+)/).slice(1).map(Number);
              m._rmgui_showcase_pointer_button(x,y,1);
              m._rmgui_showcase_pointer_button(x,y,0);host.render(0);
              function frame() {
                for(let i=1;i<m._rmgui_showcase_desktop_count();++i) {
                  const line=m.UTF8ToString(m._rmgui_showcase_desktop_line(i));
                  if(line.startsWith('window='+title+' '))
                    return line.match(/ frame=(-?\d+),(-?\d+),(\d+),(\d+)/).slice(1).map(Number);
                }
                throw Error('missing frame');
              }
              if(kind==='window-resize') {
                const r=frame();x=r[0]+r[2]-1;y=r[1]+r[3]-1;
              }
              if(kind!=='sheet-resize')m._rmgui_showcase_pointer_button(x,y,1);
              const times=[];
              const move=m._rmgui_showcase_pointer_move_repaints;
              let moves=0,renderStart=null;
              m._rmgui_showcase_pointer_move_repaints=(...args)=>{++moves;return move(...args);};
              const clientRenders=()=>{
                const match=m.UTF8ToString(m._rmgui_showcase_desktop_line(1)).match(/ client_renders=(\d+)/);
                return match?Number(match[1]):null;
              };
              const canvas=document.getElementById('rmgui-canvas'),box=canvas.getBoundingClientRect();
              let heap=0;
              for(let i=-21;i<21;++i) {
                if(i===0){heap=m.HEAPU8.buffer.byteLength;moves=0;renderStart=clientRenders();}
                const offset=(i+21)%21*scale/50,before=frame(),start=performance.now();
                if(kind==='sheet-resize')ok(m._rmgui_showcase_resize(width+offset,height+(offset/2|0),scale));
                else for(let part=0;part<4;++part)
                  canvas.dispatchEvent(new PointerEvent('pointermove',{pointerId:1,buttons:1,
                    clientX:box.left+(x+offset+(part-3)*scale/100)/devicePixelRatio,
                    clientY:box.top+(y+(offset/2|0))/devicePixelRatio}));
                host.render(16);
                if(i>=0)times.push(performance.now()-start);
                const after=frame(),at=kind==='move'?0:2;
                if(kind!=='sheet-resize'&&i!==-21&&after[at]===before[at]&&after[at+1]===before[at+1])
                  throw Error('gesture missed window '+kind);
              }
              if(kind!=='sheet-resize')m._rmgui_showcase_pointer_button(x,y,0);
              times.sort((a,b)=>a-b);
              m._rmgui_showcase_pointer_move_repaints=move;
              const rendered=renderStart===null?'':clientRenders()-renderStart;
              if(kind==='move'&&rendered!==''&&rendered!==0)throw Error('drag re-rendered client');
              if(rendered!==''&&kind!=='sheet-resize'&&moves!==21)throw Error('pointer events were not coalesced per frame');
              if(rendered!==''&&kind==='window-resize'&&rendered>21)throw Error('client rendered twice per frame');
              return [width,height,scale,skin,page,kind,times[10],times[19],
                m.HEAPU8.buffer.byteLength-heap,moves,rendered];
            }.toString()})(${width},${height},${scale},${JSON.stringify(skin)},${page},${JSON.stringify(kind)})`);
            rows.push(row.join(','));
            fs.writeFileSync(destination,rows.join('\n')+'\n');
          }
  } finally {
    clearTimeout(deadline);
    const closed=new Promise(resolve=>browser.once('close',resolve));
    browser.kill();
    await closed;
    await new Promise(resolve=>server.close(resolve));
    fs.rmSync(work,{recursive:true,force:true});
  }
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
  console.log(`${mode}: ${skins.length*schemes.length*pages.length} full RGBA frames ${mode==='capture'?'saved':'byte-identical'}`);
}
function damage() {
  let count=0;
  for(const [w,h,s] of [[1920,1080,100],[1920,1080,200],[2560,1440,100],[2560,1440,200],[1180,760,200],[3840,2160,100],[3840,2160,200]])
    for(const skin of ['none','experience','lion'])for(let page=0;page<24;++page) {
      const args=['--size',`${w}x${h}`,'--scale',String(s),'--skin',skin,'--page',String(page),
        '--damage-check','--quiet-check','--pointer','1,1','--pointer','1,1','--advance','0',
        '--advance','16','--pointer',`${w/2|0},${h/2|0}`,'--wheel','1','--pointer','1,1',
        '--advance','0','--advance','16','--resize',`${w+8}x${h}@${s}`,
        '--click','settings','--key','escape','--scheme','gruvbox-dark','--pointer','1,1',
        '--scheme','default','--damage-counts'];
      if((page===6||page===23)&&((w===1920&&h===1080&&s===100)||(w===3840&&h===2160&&s===200))) {
        const window=page===6?'notes':'volume',step=s/5;
        args.push('--click','desk-title-'+window,'--pointer','desk-title-'+window,'--press');
        for(let frame=0;frame<6;++frame)args.push('--pointer',`@${step},${step/2}`,'--advance','16');
        args.push('--release','--pointer','desk-resize-'+window,'--press');
        for(let frame=0;frame<6;++frame)args.push('--pointer',`@${step/2},${step/2}`,'--advance','16');
        args.push('--release','--pointer','desk-resize-'+window,'--press');
        for(let frame=0;frame<6;++frame)args.push('--pointer',`@-${step/2},-${step/2}`,'--advance','16');
        args.push('--release','--resize',`${w+40}x${h+20}@${s}`,'--resize',`${w}x${h}@${s}`,'--damage-counts');
      }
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
module.exports = {benchmark,taskbarBenchmark};
if (require.main === module) {
  if (!['wasm','taskbar-wasm','interactions-browser','capture','compare','lion-capture','lion-compare','damage','lion-sequence'].includes(mode)) {
    console.error('usage: node tests/skin_perf.cjs wasm|taskbar-wasm|interactions-browser <built-web-dir> <csv> | capture|compare|lion-capture|lion-compare <native-cli> <capture-dir> | damage <native-cli> | lion-sequence <baseline-cli> <candidate-cli>');
    process.exitCode=2;
  } else {
    (mode==='interactions-browser'?browserInteractions():mode==='wasm'||mode==='taskbar-wasm'?wasm():Promise.resolve().then(mode==='damage'?damage:mode==='lion-sequence'?lionSequence:capture)).catch(e=>{console.error(e);process.exitCode=1;});
  }
}
