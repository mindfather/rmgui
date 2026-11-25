'use strict';
const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const {spawn} = require('node:child_process');
const {guard, launch, scratch} = require('./chrome_reap.cjs');
const {benchmark} = require('./skin_perf.cjs');
const [directory, chromium, destination] = process.argv.slice(2);
if (!directory || !chromium || !destination) {
  console.error('usage: node tests/skin_perf_browser.cjs <built-web-dir> <chromium> <csv>');
  process.exit(2);
}
const root = path.resolve(directory);
fs.mkdirSync('/tmp/lion-lag', {recursive:true});
const work = scratch(fs.mkdtempSync('/tmp/lion-lag/browser-'));
guard('skin_perf_browser', 2400);
const pending = new Map();
let serial = 0, buffer = '', browser;
const server = http.createServer((request, response) => {
  const file = request.url === '/rmgui-showcase.js' ? 'rmgui-showcase.js' :
    request.url === '/rmgui-showcase.wasm' ? 'rmgui-showcase.wasm' : null;
  if (!file) {
    response.setHeader('Content-Type', 'text/html');
    response.end('<script src="/rmgui-showcase.js"></script><script>createRmguiShowcase().then(m=>window.bench=m).catch(e=>window.failure=String(e))</script>');
    return;
  }
  response.setHeader('Content-Type', file.endsWith('.wasm') ? 'application/wasm' : 'text/javascript');
  fs.createReadStream(path.join(root, file)).pipe(response);
});
function send(method, params = {}, sessionId) {
  const id = ++serial;
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => {pending.delete(id);reject(Error('CDP timeout '+method));}, 1800000);
    pending.set(id, {resolve, reject, timer});
    browser.stdio[3].write(JSON.stringify({id, method, params, sessionId})+'\0');
  });
}
async function main() {
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  browser = launch(spawn, chromium, ['--headless','--no-sandbox','--disable-dev-shm-usage',
    '--no-first-run','--no-default-browser-check','--remote-debugging-pipe',
    '--user-data-dir='+work,'about:blank'], {stdio:['ignore','ignore','inherit','pipe','pipe']});
  browser.on('error', error => {for(const p of pending.values())p.reject(error);});
  browser.stdio[4].setEncoding('utf8');
  browser.stdio[4].on('data', chunk => {
    buffer += chunk;
    for(let end; (end=buffer.indexOf('\0'))>=0;) {
      const message=JSON.parse(buffer.slice(0,end));buffer=buffer.slice(end+1);
      const p=pending.get(message.id);if(!p)continue;
      pending.delete(message.id);clearTimeout(p.timer);
      if(message.error)p.reject(Error(JSON.stringify(message.error)));else p.resolve(message.result);
    }
  });
  const {targetId}=await send('Target.createTarget',{url:'about:blank'});
  const {sessionId}=await send('Target.attachToTarget',{targetId,flatten:true});
  await send('Page.enable',{},sessionId);
  await send('Page.navigate',{url:'http://127.0.0.1:'+server.address().port+'/'},sessionId);
  const result=await send('Runtime.evaluate',{expression:`new Promise((resolve,reject)=>{
    const deadline=performance.now()+30000;
    function ready(){
      if(window.failure)return reject(Error(window.failure));
      if(window.bench)return resolve(window.bench);
      if(performance.now()>deadline)return reject(Error('module startup timed out'));
      setTimeout(ready,20);
    }ready();
  })`,awaitPromise:true},sessionId);
  if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));
  const rows=[];
  const sizes=process.env.SKIN_PERF_SIZES ? JSON.parse(process.env.SKIN_PERF_SIZES) :
    process.env.SKIN_PERF_MATRIX ?
      [[1920,1080,100],[1920,1080,200],[2560,1440,100],[2560,1440,200],[1180,760,200],[3840,2160,100]] : [[1180,760,100]];
  const skins=process.env.SKIN_PERF_MATRIX||process.env.SKIN_PERF_SIZES ?
    ['none','experience','lion'] :
    ['none','bevel-classic','flat-hairline','pixel-retro','experience','lion','remix'];
  for(const [w,h,s] of sizes) {
    const measured=await send('Runtime.evaluate',{expression:
      `(${benchmark.toString()})(window.bench,${JSON.stringify(skins)},Array.from({length:24},(_,i)=>i),${w},${h},${s},${!!process.env.SKIN_PERF_EVENTS_ONLY})`,
      returnByValue:true},sessionId);
    if(measured.exceptionDetails)throw Error(JSON.stringify(measured.exceptionDetails));
    if(!rows.length)rows.push('width,height,scale,'+measured.result.value.split('\n')[0]);
    rows.push(...measured.result.value.trim().split('\n').slice(1).map(row=>`${w},${h},${s},${row}`));
    fs.writeFileSync(destination,rows.join('\n')+'\n');
  }
  console.log('browser paint benchmark: '+destination);
}
main().catch(error=>{console.error(error);process.exitCode=1;}).finally(async()=>{
  if(browser){browser.kill();await new Promise(resolve=>browser.once('exit',resolve));}
  for(const p of pending.values())clearTimeout(p.timer);
  server.close();fs.rmSync(work,{recursive:true,force:true});
});
