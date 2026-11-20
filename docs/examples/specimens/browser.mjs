const specimens = new Map([
    ['button', { id: 0, faceCount: 1 }],
    ['slider', { id: 1, faceCount: 0 }],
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

async function paint(canvas) {
    const { id, faceCount } = specimens.get(canvas.dataset.specimen);
    const context = canvas.getContext('2d', { alpha: false });
    if (!context) throw new Error('Canvas 2D is unavailable');
    library ??= import('./specimens.mjs').then(({ default: create }) => create());
    const [wasm] = await Promise.all([library, ...faceNames.slice(0, faceCount)
        .map((name, index) => installFont(library, name, index))]);
    const { width, height } = canvas;
    const ptr = wasm._specimen_web_paint(id, width, height);
    if (!ptr) throw new Error(`Could not paint ${canvas.dataset.specimen}`);
    const rgba = new Uint8ClampedArray(wasm.HEAPU8.buffer, ptr, width * height * 4);
    context.putImageData(new ImageData(rgba, width, height), 0, 0);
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
    const error = new Error('IntersectionObserver is unavailable');
    for (const canvas of canvases) showFailure(canvas, error);
}
