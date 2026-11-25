'use strict';
const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const os = require('node:os');
const {spawn} = require('node:child_process');
const {guard, launch, scratch} = require('./chrome_reap.cjs');
const assert = require('node:assert/strict');
const [directory, chromium = 'chromium'] = process.argv.slice(2);
assert(directory, 'usage: sheet_resize_web.cjs built-web-directory [chromium]');
guard('sheet_resize_web', 300);
const site = path.resolve(directory);
const profile = scratch(fs.mkdtempSync(path.join(os.tmpdir(), 'rmgui-sheet-resize-')));
const server = http.createServer((request, response) => {
  const pathname = new URL(request.url, 'http://localhost').pathname;
  if (pathname === '/') {
    response.writeHead(200, {'Content-Type': 'text/html'});
    response.end('<script src="/rmgui-showcase.js"></script><script>window.ready=createRmguiShowcase().then(m=>window.core=m)</script>');
    return;
  }
  const file = path.resolve(site, '.' + pathname);
  if (!file.startsWith(site + path.sep)) { response.writeHead(403).end(); return; }
  fs.readFile(file, (error, bytes) => {
    if (error) { response.writeHead(404).end(); return; }
    response.writeHead(200, {'Content-Type': file.endsWith('.wasm') ? 'application/wasm' :
      file.endsWith('.html') ? 'text/html' : 'text/javascript'});
    response.end(bytes);
  });
});
let browser, serial = 0, buffer = '';
const pending = new Map();
function send(method, params = {}, sessionId) {
  const id = ++serial;
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => { pending.delete(id); reject(new Error(`CDP timeout ${method}`)); }, 120000);
    pending.set(id, {resolve, reject, timer});
    browser.stdio[3].write(JSON.stringify({id, method, params, sessionId}) + '\0');
  });
}
(async () => {
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  browser = launch(spawn, chromium, ['--headless', '--no-sandbox', '--disable-dev-shm-usage',
    '--no-first-run', '--no-default-browser-check', '--remote-debugging-pipe',
    '--force-device-scale-factor=1', '--window-size=1920,1080',
    `--user-data-dir=${profile}`, 'about:blank'], {stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe']});
  browser.stdio[4].setEncoding('utf8');
  browser.stdio[4].on('data', chunk => {
    buffer += chunk;
    for (let end; (end = buffer.indexOf('\0')) >= 0;) {
      const message = JSON.parse(buffer.slice(0, end)); buffer = buffer.slice(end + 1);
      const waiter = pending.get(message.id);
      if (!waiter) continue;
      pending.delete(message.id); clearTimeout(waiter.timer);
      if (message.error) waiter.reject(new Error(JSON.stringify(message.error)));
      else waiter.resolve(message.result);
    }
  });
  const {targetId} = await send('Target.createTarget', {url: 'about:blank'});
  const {sessionId} = await send('Target.attachToTarget', {targetId, flatten: true});
  await send('Page.enable', {}, sessionId);
  await send('Page.navigate', {url: `http://127.0.0.1:${server.address().port}/`}, sessionId);
  for (let attempt = 0; attempt < 300; ++attempt) {
    const state = await send('Runtime.evaluate', {expression: '!!window.core', returnByValue: true}, sessionId);
    if (state.result.value) break;
    assert(attempt < 299, 'wasm bootstrap timed out');
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  const result = await send('Runtime.evaluate', {returnByValue: true, expression: `(() => {
    const m=window.core, rows=[];
    const require=value=>{if(value!==0)throw Error(m.UTF8ToString(m._rmgui_showcase_diagnostic()));};
    for(const [width,height,scale] of [[1920,1080,100],[3840,2160,200]])
     for(const skinName of ['none','bevel-classic','flat-hairline','pixel-retro','experience','lion','remix'])
      for(const page of [6,23]) for(const mode of ['resize','drag']) {
      require(m._rmgui_showcase_init(width,height,scale));
      const skin=m._malloc(skinName.length+1);m.stringToUTF8(skinName,skin,skinName.length+1);
      require(m._rmgui_showcase_select_skin(skin));m._free(skin);
      require(m._rmgui_showcase_select_page(page));m._rmgui_showcase_pointer_leave();
      m._rmgui_showcase_advance(2000);require(m._rmgui_showcase_frame());
      let focused=false,x=0,y=0;
      for(let i=0;i<m._rmgui_showcase_hotspot_count();++i) {
        const line=m.UTF8ToString(m._rmgui_showcase_hotspot_line(i));
        if(!line.startsWith('hotspot=desk-title-'+(page===6?'notes':'volume')+' '))continue;
        [,x,y]=/ center=(\\d+),(\\d+)/.exec(line).map(Number);
        m._rmgui_showcase_pointer_button(x,y,1);m._rmgui_showcase_pointer_button(x,y,0);
        require(m._rmgui_showcase_frame());focused=true;break;
      }
      if(!focused)throw Error('missing desktop title hotspot');
      const samples=[];
      if(mode==='drag') {
        m._rmgui_showcase_pointer_move(x,y);m._rmgui_showcase_pointer_button(x,y,1);
        require(m._rmgui_showcase_frame());
      }
      for(let i=-21;i<21;++i) {
        const step=(i+21)%21*scale/50;
        m._rmgui_showcase_damage(0,0,0,0);
        const start=performance.now();
        if(mode==='resize')
          require(m._rmgui_showcase_resize(width+step,height+Math.floor(step/2),scale));
        else {
          m._rmgui_showcase_pointer_move(x+step,y+Math.floor(step/2));
          m._rmgui_showcase_advance(16);require(m._rmgui_showcase_frame());
        }
        if(i>=0)samples.push(performance.now()-start);
      }
      samples.sort((a,b)=>a-b);rows.push({width,height,scale,skin:skinName,page,mode,median_ms:samples[10],p95_ms:samples[19],samples:21,warmup:21});
      m._rmgui_showcase_shutdown();
    }
    return rows;
  })()`}, sessionId);
  assert(!result.exceptionDetails, JSON.stringify(result.exceptionDetails));
  console.log(JSON.stringify({renderer: 'wasm-cpu',
    timing: 'resize/drag core; excludes canvas presentation', rows: result.result.value}));
  await send('Page.navigate', {url: `http://127.0.0.1:${server.address().port}/index.html`}, sessionId);
  for (let attempt = 0; attempt < 300; ++attempt) {
    const state = await send('Runtime.evaluate', {
      expression: '!!window.__rmguiShowcase', returnByValue: true}, sessionId);
    if (state.result.value) break;
    assert(attempt < 299, 'host bootstrap timed out');
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  const coalesced = await send('Runtime.evaluate', {returnByValue: true, awaitPromise: true,
    expression: `(async () => {
      const h=window.__rmguiShowcase,m=h.module,resize=m._rmgui_showcase_resize;
      h.freeze(true);
      let calls=0,width=1180,ratio=1;
      m._rmgui_showcase_resize=(...args)=>{++calls;return resize(...args);};
      Object.defineProperty(window,'innerWidth',{configurable:true,get:()=>width});
      Object.defineProperty(window,'devicePixelRatio',{configurable:true,get:()=>ratio});
      try {
        for(let i=0;i<20;++i) {
          width=1180+i;ratio=i%2 ? 1.5 : 1;
          window.dispatchEvent(new Event('resize'));
        }
        await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
        return {events:20,repaints:calls,width:m._rmgui_showcase_width(),
          height:m._rmgui_showcase_height(),scale:h.scale()};
      } finally {
        m._rmgui_showcase_resize=resize;
        delete window.innerWidth;delete window.devicePixelRatio;
      }
    })()`}, sessionId);
  assert(!coalesced.exceptionDetails, JSON.stringify(coalesced.exceptionDetails));
  console.log(JSON.stringify({renderer:'wasm-cpu',coalesced:coalesced.result.value}));
  assert.equal(coalesced.result.value.repaints, 1, 'one resize repaint per host frame, including DPR storms');
  assert.equal(coalesced.result.value.width, 1799, 'the final pending sheet size wins');
  assert.match(coalesced.result.value.scale, /percent=150 /, 'the final pending DPR wins');
})().catch(error => { console.error(error); process.exitCode = 1; }).finally(async () => {
  if (browser && browser.exitCode === null && browser.signalCode === null) {
    const exited = new Promise(resolve => browser.once('exit', resolve));
    browser.kill('SIGTERM'); await exited;
  }
  server.close(); fs.rmSync(profile, {recursive: true, force: true});
});
