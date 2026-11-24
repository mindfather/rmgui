'use strict';
const assert = require('node:assert/strict');
const {spawn} = require('node:child_process');
const {once} = require('node:events');
const {mkdtemp, readFile, rm} = require('node:fs/promises');
const {createServer} = require('node:http');
const {tmpdir} = require('node:os');
const {extname, join, resolve, sep} = require('node:path');
const {setTimeout: delay} = require('node:timers/promises');

const [directory, chromium = process.env.CHROMIUM || 'chromium'] = process.argv.slice(2);
assert(directory, 'usage: node tests/site_codeblock.cjs built-site-directory [chromium]');
const site = resolve(directory);
const mime = {'.html': 'text/html', '.css': 'text/css', '.mjs': 'text/javascript',
  '.wasm': 'application/wasm', '.ttf': 'font/ttf'};
let fontReady;
const server = createServer(async (req, res) => {
  const pathname = new URL(req.url, 'http://localhost').pathname;
  const file = resolve(site, '.' + (pathname === '/' ? '/index.html' : pathname));
  if (!file.startsWith(site + sep)) return res.writeHead(403).end();
  try {
    if (pathname === '/specimens/NotoSansMono-Regular.ttf') await fontReady;
    const bytes = await readFile(file);
    res.writeHead(200, {'Content-Type': mime[extname(file)] ?? 'application/octet-stream',
      'Cache-Control': 'no-store'}).end(bytes);
  } catch {
    res.writeHead(404).end();
  }
});

async function until(label, check) {
  for (let i = 0; i < 200; i++) {
    const result = await check();
    if (result) return result;
    await delay(50);
  }
  assert.fail(label);
}
// Chrome runs in its own process group so every exit path, including an
// uncaught error, a signal or the wall-clock bound, reaps the whole tree.
let browserGroup, scratchProfile;
function reap() {
  if (browserGroup) try { process.kill(-browserGroup, 'SIGKILL'); } catch {}
  browserGroup = undefined;
  if (scratchProfile) require('node:fs').rmSync(scratchProfile, {recursive: true, force: true});
  scratchProfile = undefined;
}
process.on('exit', reap);
for (const [signal, code] of [['SIGINT', 130], ['SIGTERM', 143], ['SIGHUP', 129]]) process.on(signal, () => process.exit(code));
process.on('uncaughtException', error => { console.error(error); process.exit(1); });
setTimeout(() => { console.error('site-codeblock: exceeded 150 s'); process.exit(1); }, 150000).unref();

(async () => {
  const profile = await mkdtemp(join(tmpdir(), 'rmgui-site-code-'));
  scratchProfile = profile;
  let browser, socket, releaseFont;
  try {
    server.listen(0, '127.0.0.1');
    await once(server, 'listening');
    const origin = `http://127.0.0.1:${server.address().port}`;
    browser = spawn(chromium, ['--headless', '--no-sandbox', '--disable-dev-shm-usage',
      '--disable-gpu', '--no-first-run', '--remote-debugging-port=0',
      `--user-data-dir=${profile}`, 'about:blank'], {stdio: 'ignore', detached: true});
    browserGroup = browser.pid;
    const port = (await until('Chrome did not start', () =>
      readFile(join(profile, 'DevToolsActivePort'), 'utf8').catch(() => null))).split('\n')[0];
    const [page] = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    socket = new WebSocket(page.webSocketDebuggerUrl);
    await new Promise((ok, err) => { socket.onopen = ok; socket.onerror = err; });
    let serial = 0;
    const pending = new Map();
    socket.onmessage = event => {
      const {id, result, error} = JSON.parse(event.data);
      if (!pending.has(id)) return;
      const [ok, err] = pending.get(id);
      pending.delete(id);
      if (error) err(new Error(error.message));
      else ok(result);
    };
    function send(method, params = {}) {
      return new Promise((ok, err) => {
        pending.set(++serial, [ok, err]);
        socket.send(JSON.stringify({id: serial, method, params}));
      });
    }
    async function js(expression) {
      const {result, exceptionDetails} = await send('Runtime.evaluate', {
        expression, awaitPromise: true, returnByValue: true});
      assert(!exceptionDetails, exceptionDetails?.exception?.description ?? exceptionDetails?.text);
      return result.value;
    }
    const mouse = (type, x, y, args) => send('Input.dispatchMouseEvent', {type, x, y, ...args});
    async function click(x, y, button = 'left') {
      await mouse('mousePressed', x, y, {button, buttons: button === 'left' ? 1 : 2, clickCount: 1});
      await mouse('mouseReleased', x, y, {button, clickCount: 1});
    }
    const rect = selector => js(`document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect().toJSON()`);
    const clipboard = () => js('readTestClipboard()');
    await send('Browser.grantPermissions', {origin, permissions: ['clipboardReadWrite', 'clipboardSanitizedWrite']});
    await send('Page.enable');
    await send('Page.bringToFront');
    await send('Emulation.setFocusEmulationEnabled', {enabled: true});
    await send('Emulation.setDeviceMetricsOverride', {width: 1440, height: 2000, deviceScaleFactor: 2, mobile: false});
    for (const mode of ['unsupported', 'denied', 'normal']) {
      const {identifier} = await send('Page.addScriptToEvaluateOnNewDocument', {source: `{
        const read = navigator.clipboard.readText.bind(navigator.clipboard);
        window.readTestClipboard = read;
        window.writeTestClipboard = navigator.clipboard.writeText.bind(navigator.clipboard);
        if (${mode === 'unsupported'}) {
          delete HTMLElement.prototype.showPopover;
          Object.defineProperty(navigator, 'clipboard', {value: undefined});
        } else if (${mode === 'denied'}) {
          Object.defineProperty(navigator, 'clipboard', {value: {
            writeText: () => Promise.reject(new DOMException('Clipboard denied', 'NotAllowedError'))
          }});
        }
        window.testClipboardMode = ${JSON.stringify(mode)};
      }`});
      if (mode === 'unsupported') fontReady = new Promise(resolve => { releaseFont = resolve; });
      await send('Page.navigate', {url: origin + '/'});
      await until(`Browser did not initialize ${mode} mode`,
        () => js(`window.testClipboardMode === ${JSON.stringify(mode)}`));
      if (mode === 'unsupported') {
        await until('HTML source did not arrive', () => js(`document.querySelector('#button pre') !== null`));
        await js(`{
          document.querySelector('#button pre').focus();
          const range = document.createRange();
          range.selectNodeContents(document.querySelector('#slider pre code .c-line'));
          document.getSelection().removeAllRanges();
          document.getSelection().addRange(range);
        }`);
        releaseFont();
        await until('Unfocused code blocks did not upgrade without the Clipboard or Popover APIs',
          () => js(`document.querySelector('#chart canvas') && !!document.querySelector('#chart .c-canvas-view')`));
        assert(await js(`document.activeElement.matches('#button pre') && document.getSelection().toString().length > 0
          && !document.querySelector('#button .c-canvas-view, #slider .c-canvas-view')`));
        await js('document.activeElement.blur()');
        await until('Previously focused source was never upgraded', () => js(`!!document.querySelector('#button .c-canvas-view')`));
        assert.equal(await js(`document.querySelector('#slider .c-canvas-view') !== null`), false);
        await js('document.getSelection().removeAllRanges()');
      }
      await until(`All code blocks must mount in ${mode} mode`,
        () => js(`document.querySelectorAll('.c-canvas-view canvas').length === 5`));
      assert(await js(`Array.from(document.querySelectorAll('.c-canvas-view canvas')).every(c =>
        c.width === Math.round(c.getBoundingClientRect().width * 2) && getComputedStyle(c.parentElement).overflow === 'hidden')`));
      const code = '#button .c-canvas-view canvas';
      const expected = await js(`document.querySelector('#button pre code').textContent`);
      const {x, y} = await rect(code);
      const start = x + 39, end = x + 100, row = y + 13;
      await js('writeTestClipboard("before keyboard copy")');
      await mouse('mouseMoved', start, row, {buttons: 0});
      await until('Pointer did not reach the code text', () =>
        js(`document.querySelector('${code}').style.cursor === 'text'`));
      await mouse('mousePressed', start, row, {button: 'left', buttons: 1, clickCount: 1});
      await mouse('mouseMoved', end, row, {buttons: 1});
      await mouse('mouseReleased', end, row, {button: 'left', clickCount: 1});
      await js('new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve())))');
      assert(await js(`document.activeElement.matches('#button .c-canvas-view')`));
      for (const type of ['rawKeyDown', 'keyUp']) {
        await send('Input.dispatchKeyEvent', {type, key: 'c', code: 'KeyC', modifiers: 2, windowsVirtualKeyCode: 67});
      }
      const selected = await until(`Keyboard did not copy selected text in ${mode} mode`, async () => {
        const value = await clipboard();
        return value.length >= 4 && value.length < expected.length && expected.startsWith(value) && value;
      });
      async function menuCopy(value) {
        await js('writeTestClipboard("before context-menu copy")');
        await click(end, row, 'right');
        const menu = '#button .c-copy-menu:not([hidden])';
        await until('Missing plain-text context menu', () => js(`document.querySelector('${menu} button')?.textContent === 'Copy text'`));
        const r = await rect(`${menu} button`);
        await click(r.x + r.width / 2, r.y + r.height / 2);
        await until(`Copy menu did not write plain text in ${mode} mode`, async () =>
          await clipboard() === value && await js(`!document.querySelector('${menu}')`));
      }
      await menuCopy(selected);
      await click(start, row);
      await menuCopy(expected);
      await send('Page.removeScriptToEvaluateOnNewDocument', {identifier});
      console.log(`site-codeblock: ${mode}: RMGui canvas, drag selection, keyboard copy and context-menu copy passed`);
    }
  } finally {
    releaseFont?.();
    socket?.close();
    reap();
    server.close();
    await rm(profile, {recursive: true, force: true, maxRetries: 8, retryDelay: 80});
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
