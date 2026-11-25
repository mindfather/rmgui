'use strict';
// Shared by the harnesses that drive Chrome over a CDP pipe. Chrome runs in
// its own process group, so every exit path (a normal exit, an uncaught
// error, a signal or the wall-clock bound) kills the whole tree, including
// the GPU and renderer children that outlive a plain child.kill().
const groups = new Set();
const scratchDirs = new Set();
let armed = false;

function reap() {
  for (const group of groups) try { process.kill(-group, 'SIGKILL'); } catch {}
  groups.clear();
  for (const dir of scratchDirs) require('node:fs').rmSync(dir, {recursive: true, force: true});
  scratchDirs.clear();
}

// A scratch directory (a Chrome profile, a work tree) removed on every exit
// path after the browser tree is killed.
function scratch(dir) { scratchDirs.add(dir); return dir; }

// Call once, first: exit handlers, signal exits and a wall-clock bound.
function guard(label, seconds) {
  if (armed) throw new Error('chrome_reap.guard called twice');
  armed = true;
  process.on('exit', reap);
  for (const [signal, code] of [['SIGINT', 130], ['SIGTERM', 143], ['SIGHUP', 129]]) {
    process.on(signal, () => process.exit(code));
  }
  process.on('uncaughtException', error => { console.error(error); process.exit(1); });
  setTimeout(() => { console.error(`${label}: exceeded ${seconds} s`); process.exit(1); },
    seconds * 1000).unref();
}

// spawn() options for Chrome: a new process group, tracked for reaping.
function launch(spawn, command, args, options) {
  const child = spawn(command, args, {...options, detached: true});
  if (child.pid) groups.add(child.pid);
  return child;
}

module.exports = {guard, launch, scratch, reap};
