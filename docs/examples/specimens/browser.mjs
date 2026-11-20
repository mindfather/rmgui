const specimens = new Map([
    ['button', { id: 0, faceCount: 1, keys: ['Enter', ' '], keyOffset: 6 }],
    ['slider', { id: 1, faceCount: 0, keyOffset: 8, keys: [
        'ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End', 'PageUp', 'PageDown',
    ] }],
    ['chart', { id: 2, faceCount: 1 }],
    ['rich-text', { id: 3, faceCount: 4 }],
]);
const faceNames = ['NotoSans-Regular.ttf', 'NotoSans-Bold.ttf',
    'NotoSans-Italic.ttf', 'NotoSansMono-Regular.ttf'];
const installed = [];
let library, regular;

async function fetchFont(name) {
    const response = await fetch(new URL(name, import.meta.url));
    if (!response.ok) throw new Error(`${name}: HTTP ${response.status}`);
    return response.arrayBuffer();
}

/** Return the shared, lazily fetched regular font bytes for this page. */
export function regularFont() {
    return regular ??= fetchFont(faceNames[0]);
}

function installFont(wasmReady, name, index) {
    return installed[index] ??= Promise.all([
        wasmReady, index === 0 ? regularFont() : fetchFont(name),
    ]).then(([wasm, bytes]) => {
        const len = bytes.byteLength;
        if (!len) throw new Error(`${name}: empty font`);
        const ptr = wasm._malloc(len);
        if (!ptr) throw new Error(`${name}: font allocation failed`);
        wasm.HEAPU8.set(new Uint8Array(bytes), ptr);
        if (wasm._specimen_web_font(index, ptr, len) !== 0) {
            wasm._free(ptr);
            throw new Error(`${name}: font initialization failed`);
        }
    });
}

function bindInput(canvas, wasm, {id, keys, keyOffset}, repaint) {
    const button = canvas.getAttribute('role') === 'button';
    const status = canvas.parentElement.querySelector('[role="status"]');
    let activations = 0;
    let tracking = null;
    let queued = false;
    let stopped = false;

    function send(action, x = 0, y = 0) {
        if (stopped) return false;
        const flags = wasm._specimen_web_input(id, action, x, y);
        if (flags < 0) {
            stopped = true;
            showFailure(canvas, new Error('Could not route specimen input'));
            return false;
        }
        if (flags & 2) status.textContent = `Activations: ${++activations}`;
        if ((flags & 1) && !queued) {
            queued = true;
            requestAnimationFrame(() => {
                queued = false;
                if (stopped) return;
                try {
                    repaint();
                    if (!button) canvas.setAttribute('aria-valuenow', wasm._specimen_web_slider_value());
                } catch (error) {
                    stopped = true;
                    showFailure(canvas, error);
                }
            });
        }
        return Boolean(flags & 4);
    }

    function pointer(action, event) {
        const box = canvas.getBoundingClientRect();
        return send(action, Math.floor((event.clientX - box.left) * canvas.width / box.width),
            Math.floor((event.clientY - box.top) * canvas.height / box.height));
    }

    canvas.addEventListener('pointerdown', event => {
        if (!event.isPrimary || event.button !== 0 || tracking !== null) return;
        if (pointer(1, event)) {
            canvas.focus({preventScroll: true});
            canvas.setPointerCapture(event.pointerId);
            tracking = event.pointerId;
        }
    });
    canvas.addEventListener('pointermove', event => {
        if (event.isPrimary) pointer(0, event);
    });
    canvas.addEventListener('pointerup', event => {
        if (tracking !== event.pointerId || event.button !== 0) return;
        tracking = null;
        pointer(2, event);
        if (event.pointerType !== 'mouse') send(3);
    });
    canvas.addEventListener('pointerleave', event => {
        if (event.isPrimary && tracking === null) send(3);
    });
    for (const type of ['pointercancel', 'lostpointercapture']) {
        canvas.addEventListener(type, event => {
            if (tracking !== event.pointerId) return;
            tracking = null;
            send(3);
        });
    }
    canvas.addEventListener('focus', () => send(4));
    canvas.addEventListener('blur', () => send(5));
    canvas.addEventListener('keydown', event => {
        const key = keys.indexOf(event.key);
        if (key < 0 || event.altKey || event.ctrlKey || event.metaKey) return;
        event.preventDefault();
        if (!button || !event.repeat) send(keyOffset + key);
    });
    if (button) canvas.addEventListener('click', event => {
        if (event.detail === 0) send(keyOffset);
    });
    canvas.tabIndex = 0;
}

async function paint(canvas) {
    const spec = specimens.get(canvas.dataset.specimen);
    const { id, faceCount } = spec;
    const context = canvas.getContext('2d', { alpha: false });
    if (!context) throw new Error('Canvas 2D is unavailable');
    library ??= import('./specimens.mjs').then(({ default: create }) => create());
    const [wasm] = await Promise.all([library, ...faceNames.slice(0, faceCount)
        .map((name, index) => installFont(library, name, index))]);
    const { width, height } = canvas;
    let image;
    function repaint() {
        const ptr = wasm._specimen_web_paint(id, width, height);
        if (!ptr) throw new Error(`Could not paint ${canvas.dataset.specimen}`);
        // Both canvas sizes use the same scratch buffer and a fixed Wasm heap.
        image ??= new ImageData(new Uint8ClampedArray(wasm.HEAPU8.buffer, ptr,
            width * height * 4), width, height);
        context.putImageData(image, 0, 0);
    }
    repaint();
    if (spec.keys) bindInput(canvas, wasm, spec, repaint);
}

function showFailure(canvas, error) {
    const message = document.createElement('p');
    const label = canvas.getAttribute('aria-label') || 'Specimen';
    message.textContent = `${label} (preview unavailable).`;
    canvas.replaceWith(message);
    console.error(error);
}

const canvases = document.querySelectorAll('canvas.specimen[data-specimen]');
if ('IntersectionObserver' in globalThis) {
    const observer = new IntersectionObserver((entries) => {
        for (const { target, isIntersecting } of entries) {
            if (!isIntersecting) continue;
            observer.unobserve(target);
            paint(target).catch((error) => showFailure(target, error));
        }
    });
    for (const canvas of canvases) observer.observe(canvas);
} else {
    for (const canvas of canvases) paint(canvas).catch(error => showFailure(canvas, error));
}
