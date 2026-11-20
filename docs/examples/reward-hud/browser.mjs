import load from './reward.mjs';

const preference = matchMedia('(prefers-reduced-motion: reduce)');
const keys = new Map([
    ['ArrowLeft', 'L'], ['ArrowRight', 'R'], ['Enter', 'E'],
    [' ', 'E'], ['t', 't'], ['m', 'm'],
]);

// The standalone page and homepage use the same input and damage scheduler.
export async function mountRewardHud(canvas, fontBytes, onError, controls) {
    const {width, height} = canvas;
    const context = canvas.getContext('2d', {alpha: false});
    if (!context) throw new Error('Canvas 2D is unavailable');
    const [wasm, response] = await Promise.all([load(), fontBytes]);
    const font = new Uint8Array(response);
    // The font remains borrowed for the lifetime of this small Wasm module.
    const ttf = wasm._malloc(font.length);
    if (!ttf) throw new Error('Font allocation refused');
    wasm.HEAPU8.set(font, ttf);
    function check(result) {
        if (result !== 0) throw new Error('The HUD refused an update');
    }
    check(wasm._hud_web_init(ttf, font.length, preference.matches));
    const data = new Uint8ClampedArray(wasm.HEAPU8.buffer,
        wasm._hud_web_pixels(), width * height * 4);
    const image = new ImageData(data, width, height);
    let last = performance.now();
    let pending = false, stopped = false, tracking = null;
    let frameCount = 0, pixelCount = 0;

    function advance() {
        const ms = Math.floor(performance.now() - last);
        last += ms;
        check(wasm._hud_web_advance(ms));
    }

    function queue() {
        if (!pending) {
            pending = true;
            requestAnimationFrame(draw);
        }
    }

    function stop(error) {
        stopped = true;
        canvas.tabIndex = -1;
        if (controls) controls.face.disabled = controls.reduced.disabled = controls.full.disabled = true;
        onError(error);
    }

    function draw() {
        pending = false;
        if (stopped) return;
        try {
            advance();
            const rect = wasm._hud_web_paint(controls?.full.checked ?? false);
            if (!rect) throw new Error('The HUD refused a repaint');
            const offset = rect / Int32Array.BYTES_PER_ELEMENT;
            const x = wasm.HEAP32[offset], y = wasm.HEAP32[offset + 1];
            const w = wasm.HEAP32[offset + 2], h = wasm.HEAP32[offset + 3];
            if (w > 0 && h > 0) {
                context.putImageData(image, 0, 0, x, y, w, h);
                if (controls) {
                    controls.frames.textContent = ++frameCount;
                    pixelCount += w * h;
                    controls.pixels.textContent = pixelCount.toLocaleString();
                    controls.damage.textContent = `${w} × ${h}`;
                }
            }
            const state = wasm._hud_web_state();
            if (controls) {
                controls.face.textContent = state & 2 ? 'Face: Relay' : 'Face: Orbital';
                controls.reduced.checked = Boolean(state & 1);
                controls.status.textContent = state & 4 ? 'Animating' : 'Idle';
            }
            if (state & 4) queue();
        } catch (error) { stop(error); }
    }

    function dispatch(action) {
        if (stopped) return;
        try {
            advance();
            check(action());
            queue();
        } catch (error) { stop(error); }
    }

    function pointer(kind, event) {
        const box = canvas.getBoundingClientRect();
        dispatch(() => wasm._hud_web_pointer(kind,
            Math.floor((event.clientX - box.left) * width / box.width),
            Math.floor((event.clientY - box.top) * height / box.height)));
    }

    canvas.addEventListener('pointerdown', event => {
        if (!event.isPrimary || event.button !== 0 || tracking !== null) return;
        canvas.focus({ preventScroll: true });
        canvas.setPointerCapture(event.pointerId);
        tracking = event.pointerId;
        pointer(1, event);
    });
    canvas.addEventListener('pointermove', event => {
        if (event.isPrimary) pointer(0, event);
    });
    canvas.addEventListener('pointerup', event => {
        if (tracking !== event.pointerId || event.button !== 0) return;
        tracking = null;
        pointer(2, event);
        if (event.pointerType !== 'mouse') pointer(3, event);
    });
    canvas.addEventListener('pointerleave', event => {
        if (event.isPrimary && tracking === null) pointer(3, event);
    });
    for (const type of ['pointercancel', 'lostpointercapture']) {
        canvas.addEventListener(type, event => {
            if (tracking !== event.pointerId) return;
            tracking = null;
            pointer(3, event);
        });
    }
    canvas.addEventListener('focus', () => dispatch(() => wasm._hud_web_focus(1)));
    canvas.addEventListener('blur', () => dispatch(() => wasm._hud_web_focus(0)));
    canvas.addEventListener('keydown', event => {
        const key = keys.get(event.key);
        if (!key || event.altKey || event.ctrlKey || event.metaKey) return;
        event.preventDefault();
        if (!event.repeat) dispatch(() => wasm._hud_web_key(key.charCodeAt(0)));
    });
    if (controls) {
        controls.face.addEventListener('click', () => dispatch(() => {
            const state = wasm._hud_web_state();
            return wasm._hud_web_options(!(state & 2), state & 1);
        }));
        controls.reduced.addEventListener('change', () => setReduced(controls.reduced.checked));
        controls.face.disabled = controls.reduced.disabled = controls.full.disabled = false;
    }
    function setReduced(value) {
        dispatch(() => wasm._hud_web_options(wasm._hud_web_state() & 2, value));
    }
    preference.addEventListener('change', event => setReduced(event.matches));
    canvas.tabIndex = 0;
    queue();
}

const standalone = document.querySelector('[data-reward-standalone]');
if (standalone) {
    const controls = Object.fromEntries(['face', 'reduced', 'full', 'frames', 'pixels', 'damage', 'status']
        .map(id => [id, document.getElementById(id)]));
    function failure(error) {
        controls.status.textContent = 'The interactive HUD could not run. The example source is still available.';
        console.error(error);
    }
    const font = fetch(new URL('./NotoSans-Regular.ttf', import.meta.url)).then(response => {
        if (!response.ok) throw new Error(`Font: HTTP ${response.status}`);
        return response.arrayBuffer();
    });
    mountRewardHud(standalone, font, failure, controls).catch(failure);
}
