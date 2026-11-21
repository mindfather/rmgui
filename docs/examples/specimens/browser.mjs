const navigation = ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End'];
const specimens = new Map([
    ['button', { id: 0, faceCount: 1, keys: ['Enter', ' '], keyOffset: 6 }],
    ['slider', { id: 1, faceCount: 0, keyOffset: 8,
        keys: [...navigation, 'PageUp', 'PageDown'] }],
    ['chart', { id: 2, faceCount: 1, keyOffset: 8, keys: navigation }],
    ['rich-text', { id: 3, faceCount: 4, keyOffset: 6,
        keys: ['Enter', null, ...navigation, 'PageUp', 'PageDown'] }],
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
    const kind = canvas.dataset.specimen;
    const button = kind === 'button';
    const caption = canvas.parentElement.querySelector('output, [role="status"]');
    const notes = canvas.parentElement.querySelector('details');
    let activations = 0;
    let tracking = null;
    let queued = false;
    let stopped = false;

    function send(action, x = 0, y = 0, shift = false) {
        if (stopped) return false;
        const flags = wasm._specimen_web_input(id, action, x, y, shift);
        if (flags < 0) {
            stopped = true;
            showFailure(canvas, new Error('Could not route specimen input'));
            return false;
        }
        if (flags & 2) {
            if (button) caption.textContent = `Activations: ${++activations}`;
            else if (notes) notes.open = true;
        }
        if (notes && action <= 3) canvas.classList.toggle('link-hover', Boolean(flags & 8));
        if ((flags & 1) && !queued) {
            queued = true;
            requestAnimationFrame(() => {
                queued = false;
                if (stopped) return;
                try {
                    repaint();
                    if (kind === 'slider') {
                        canvas.setAttribute('aria-valuenow', wasm._specimen_web_slider_value());
                    } else if (kind === 'chart') {
                        const index = wasm._specimen_web_chart_index();
                        const sample = `${index} s: ${wasm._specimen_web_chart_value()}`;
                        caption.textContent = sample;
                        canvas.setAttribute('aria-valuenow', index);
                        canvas.setAttribute('aria-valuetext', sample);
                    }
                } catch (error) {
                    stopped = true;
                    showFailure(canvas, error);
                }
            });
        }
        return flags;
    }

    function pointer(action, event) {
        const box = canvas.getBoundingClientRect();
        return send(action, Math.floor((event.clientX - box.left) * canvas.width / box.width),
            Math.floor((event.clientY - box.top) * canvas.height / box.height), event.shiftKey);
    }

    canvas.addEventListener('pointerdown', event => {
        if (!event.isPrimary || event.button !== 0 || tracking !== null) return;
        if (pointer(1, event) & 4) {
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
        if (!(button || event.key === 'Enter') || !event.repeat)
            send(keyOffset + key, 0, 0, event.shiftKey);
    });
    if (notes) canvas.addEventListener('wheel', event => {
        if (!event.deltaY || event.ctrlKey) return;
        const scale = canvas.height / canvas.clientHeight;
        const units = event.deltaMode === 1 ? 30 : event.deltaMode === 2 ? 120 : scale;
        const delta = Math.sign(event.deltaY) *
            Math.min(1200, Math.max(1, Math.round(Math.abs(event.deltaY) * units)));
        if (send(16, delta) & 1) event.preventDefault();
    }, {passive: false});
    if (button) canvas.addEventListener('click', event => {
        if (event.detail === 0) send(keyOffset);
    });
    canvas.tabIndex = 0;
}

function loadLibrary() {
    return library ??= import('./specimens.mjs').then(({ default: create }) => create());
}

async function paintCode(source) {
    const ready = loadLibrary();
    const [wasm] = await Promise.all([ready, installFont(ready, faceNames[3], 3)]);
    const lines = [...source.querySelectorAll('.c-line')];
    const view = document.createElement('div');
    view.className = 'c-canvas-view';
    view.tabIndex = 0;
    view.setAttribute('role', 'region');
    view.setAttribute('aria-label', 'Rendered C code. Choose Selectable source for text.');
    const canvas = document.createElement('canvas');
    canvas.setAttribute('aria-hidden', 'true');
    const rowHeight = 22;
    const columns = Math.max(...lines.map(line => line.textContent.length));
    const width = canvas.width = 50 + 10 * columns;
    canvas.height = rowHeight * lines.length;
    const context = canvas.getContext('2d', {alpha: false});
    if (!context) return;
    const encoder = new TextEncoder();
    const scratch = wasm._malloc(Math.max(4, columns * 3));
    if (!scratch) return;
    const ink = {'c-keyword': 1, 'c-symbol': 2, 'c-literal': 3, 'c-comment': 4};
    try {
        const ptr = wasm._specimen_web_code_row(width);
        if (!ptr) return;
        const image = new ImageData(new Uint8ClampedArray(wasm.HEAPU8.buffer, ptr,
            width * rowHeight * 4), width, rowHeight);
        function span(text, x, color) {
            const bytes = encoder.encode(text);
            wasm.HEAPU8.set(bytes, scratch);
            return wasm._specimen_web_code_span(scratch, bytes.length, x, color);
        }
        lines.forEach((line, i) => {
            if (i) wasm._specimen_web_code_row(width);
            span(String(i + 1).padStart(2, ' '), 10, 4);
            let x = 38;
            for (const node of line.childNodes)
                x = span(node.textContent, x, ink[node.className] ?? 0);
            context.putImageData(image, 0, i * rowHeight);
        });
    } finally {
        wasm._free(scratch);
    }
    const toggle = document.createElement('button');
    toggle.type = 'button';
    toggle.className = 'c-view-toggle';
    toggle.textContent = 'Selectable source';
    const showSource = visible => {
        source.hidden = !visible;
        view.hidden = visible;
        toggle.setAttribute('aria-pressed', visible);
    };
    toggle.addEventListener('click', () => showSource(source.hidden));
    view.append(canvas);
    source.before(toggle, view);
    const selected = document.getSelection();
    showSource(document.activeElement === source || source.contains(selected?.anchorNode));
}

async function paint(canvas) {
    const spec = specimens.get(canvas.dataset.specimen);
    const { id, faceCount } = spec;
    const context = canvas.getContext('2d', { alpha: false });
    if (!context) throw new Error('Canvas 2D is unavailable');
    const ready = loadLibrary();
    const [wasm] = await Promise.all([ready, ...faceNames.slice(0, faceCount)
        .map((name, index) => installFont(ready, name, index))]);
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
    bindInput(canvas, wasm, spec, repaint);
}

function showFailure(canvas, error) {
    const message = document.createElement('p');
    const label = canvas.getAttribute('aria-label') || 'Specimen';
    message.textContent = `${label} (preview unavailable).`;
    canvas.replaceWith(message);
    console.error(error);
}

const targets = document.querySelectorAll('canvas.specimen[data-specimen], pre.c-source');
function mount(target) {
    if (target.tagName === 'PRE') paintCode(target).catch(console.error);
    else paint(target).catch(error => showFailure(target, error));
}
if ('IntersectionObserver' in globalThis) {
    const observer = new IntersectionObserver((entries) => {
        for (const { target, isIntersecting } of entries) {
            if (!isIntersecting) continue;
            observer.unobserve(target);
            mount(target);
        }
    });
    for (const target of targets) observer.observe(target);
} else {
    for (const target of targets) mount(target);
}
