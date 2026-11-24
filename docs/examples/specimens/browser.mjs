const navigation = ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End'];
const specimens = new Map([
    ['button', { id: 0, faceCount: 1, keys: ['Enter', ' '], keyOffset: 6 }],
    ['slider', { id: 1, faceCount: 0, keyOffset: 8,
        keys: [...navigation, 'PageUp', 'PageDown'] }],
    ['chart', { id: 2, faceCount: 1, keyOffset: 8, keys: navigation }],
    ['rich-text', { id: 3, faceCount: 4, keyOffset: 6,
        keys: ['Enter', null, ...navigation, 'PageUp', 'PageDown'], article: 'hamlet.md' }],
]);
const faceNames = ['NotoSans-Regular.ttf', 'NotoSans-Bold.ttf',
    'NotoSans-Italic.ttf', 'NotoSansMono-Regular.ttf'];
const installed = [];
let library, regular;

async function fetchAsset(name) {
    const response = await fetch(new URL(name, import.meta.url));
    if (!response.ok) throw new Error(`${name}: HTTP ${response.status}`);
    return response.arrayBuffer();
}

/** Return the shared, lazily fetched regular font bytes for this page. */
export function regularFont() {
    return regular ??= fetchAsset(faceNames[0]);
}

function installFont(wasmReady, name, index) {
    return installed[index] ??= Promise.all([
        wasmReady, index === 0 ? regularFont() : fetchAsset(name),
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
    const scene = canvas.parentElement.querySelector('[data-scene]');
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
            else if (scene) scene.click();
        }
        if (scene && action <= 3) canvas.classList.toggle('link-hover', Boolean(flags & 8));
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
    if (kind === 'rich-text') canvas.addEventListener('wheel', event => {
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

function bindCodeClipboard(view, wasm, code) {
    const menu = document.createElement('div');
    menu.className = 'c-copy-menu';
    menu.hidden = true;
    const copy = document.createElement('button');
    copy.type = 'button';
    copy.textContent = 'Copy text';
    menu.append(copy);
    view.append(menu);

    const decoder = new TextDecoder();
    function text(allIfEmpty) {
        const ptr = wasm._specimen_web_code_copy(code, allIfEmpty);
        if (!ptr) return null;
        const heap = wasm.HEAPU8;
        return decoder.decode(heap.subarray(ptr, heap.indexOf(0, ptr)));
    }
    view.addEventListener('copy', event => {
        if (!event.clipboardData) return;
        const selected = text(false);
        if (selected === null) return;
        event.clipboardData.setData('text/plain', selected);
        event.preventDefault();
    });
    function close(restoreFocus) {
        if (menu.hidden) return;
        menu.hidden = true;
        if (restoreFocus) view.focus({preventScroll: true});
    }
    function copySelectedText(value) {
        // The copy command needs a DOM selection on hosts without async clipboard.
        const field = document.createElement('textarea');
        field.className = 'c-copy-buffer';
        field.readOnly = true;
        field.tabIndex = -1;
        field.value = value;
        menu.append(field);
        field.focus({preventScroll: true});
        field.select();
        try {
            return document.execCommand('copy');
        } finally {
            copy.focus({preventScroll: true});
            field.remove();
        }
    }
    copy.addEventListener('click', async () => {
        const value = text(true);
        if (value === null) return;
        if (navigator.clipboard?.writeText) {
            try {
                await navigator.clipboard.writeText(value);
                close(document.activeElement === copy);
                return;
            } catch {
                // Embedded hosts may expose the API but deny the write.
            }
        }
        if (menu.hidden) return;
        if (copySelectedText(value)) close(true);
        else copy.textContent = 'Copy unavailable; use Ctrl/Cmd+C';
    });
    menu.addEventListener('focusout', event => {
        if (!menu.contains(event.relatedTarget)) close(false);
    });
    menu.addEventListener('keydown', event => {
        if (event.key !== 'Escape') return;
        event.preventDefault();
        close(true);
    });
    function open(x, y) {
        if (!menu.hidden) return;
        copy.textContent = 'Copy text';
        menu.hidden = false;
        menu.style.left = `${Math.max(0, Math.min(x, document.documentElement.clientWidth - menu.offsetWidth))}px`;
        menu.style.top = `${Math.max(0, Math.min(y, document.documentElement.clientHeight - menu.offsetHeight))}px`;
        copy.focus({preventScroll: true});
    }
    view.addEventListener('contextmenu', event => {
        event.preventDefault();
        if (!menu.contains(event.target)) open(event.clientX, event.clientY);
    });
    view.addEventListener('keydown', event => {
        if (event.target !== view || !(event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')))
            return;
        event.preventDefault();
        const rect = view.getBoundingClientRect();
        open(rect.left + 12, rect.top + 12);
    });
}

function bindCode(view, canvas, verticalBar, wasm, code, repaint) {
    let tracking = null, frame = 0;
    function send(action, x = 0, y = 0, mods = 0) {
        const flags = wasm._specimen_web_code_input(code, action, x, y, mods);
        if ((flags & 1) && !frame) frame = requestAnimationFrame(() => {
            frame = 0;
            repaint();
        });
        return flags;
    }
    function pointer(action, event) {
        const box = canvas.getBoundingClientRect();
        return send(action, Math.floor((event.clientX - box.left) * canvas.width / box.width),
            Math.floor((event.clientY - box.top) * canvas.height / box.height), Number(event.shiftKey));
    }
    view.addEventListener('pointerdown', event => {
        if (event.target !== canvas && event.target !== verticalBar) return;
        if (!event.isPrimary || event.button !== 0 || tracking !== null) return;
        if (!(pointer(1, event) & 4)) return;
        event.preventDefault();
        document.getSelection()?.removeAllRanges();
        view.focus({preventScroll: true});
        view.setPointerCapture(tracking = event.pointerId);
    });
    view.addEventListener('pointermove', event => {
        if (tracking === event.pointerId ||
            (tracking === null && (event.target === canvas || event.target === verticalBar)))
            canvas.style.cursor = pointer(0, event) & 8 ? 'text' : 'default';
    });
    view.addEventListener('pointerup', event => {
        if (tracking !== event.pointerId) return;
        tracking = null;
        pointer(2, event);
    });
    for (const type of ['lostpointercapture', 'pointercancel']) {
        view.addEventListener(type, event => {
            if (tracking !== event.pointerId) return;
            tracking = null;
            send(3);
        });
    }
    view.addEventListener('pointerleave', () => {
        if (tracking === null) send(3);
    });
    view.addEventListener('wheel', event => {
        if (event.ctrlKey || event.metaKey) return;
        const box = canvas.getBoundingClientRect();
        let {deltaX: x, deltaY: y} = event;
        if (event.shiftKey && !x) [x, y] = [y, 0];
        const unitX = event.deltaMode === 1 ? 22 : event.deltaMode === 2 ? box.width : 1;
        const unitY = event.deltaMode === 1 ? 22 : event.deltaMode === 2 ? box.height : 1;
        const pixels = (delta, unit, scale) => Math.max(-4096, Math.min(4096,
            Math.round(delta * unit * scale)));
        if (send(16, pixels(x, unitX, canvas.width / box.width),
            pixels(y, unitY, canvas.height / box.height)) & 2) event.preventDefault();
    }, {passive: false});
    view.addEventListener('focus', () => send(4));
    view.addEventListener('blur', () => {
        if (tracking !== null && view.hasPointerCapture(tracking))
            view.releasePointerCapture(tracking);
        tracking = null;
        send(5);
    });
    view.addEventListener('keydown', event => {
        if (event.target !== view || event.altKey || event.isComposing) return;
        const shortcut = event.ctrlKey || event.metaKey;
        const mods = Number(event.shiftKey) | (event.ctrlKey ? 2 : 0) | (event.metaKey ? 8 : 0);
        if (shortcut && event.key.toLowerCase() === 'a') {
            event.preventDefault();
            send(17, 0, 0, mods);
            return;
        }
        const key = codeNavigation.indexOf(event.key);
        if (key >= 0 && send(8 + key, 0, 0, mods) & 2) event.preventDefault();
    });
}

const codeNavigation = [...navigation, 'PageUp', 'PageDown'];

function codeSurface(view, canvas, verticalBar, wasm, code, context) {
    let image, previous, scale, width, limit;
    function repaint() {
        if (!width) return;
        const {height} = canvas;
        const ptr = wasm._specimen_web_code_paint(code);
        if (!ptr) throw new Error('Could not paint the code canvas');
        const buffer = wasm.HEAPU8.buffer;
        if (!image || image.data.buffer !== buffer || previous !== ptr) {
            image = new ImageData(new Uint8ClampedArray(buffer, ptr, width * height * 4), width, height);
            previous = ptr;
        }
        context.putImageData(image, 0, 0);
    }
    function measure() {
        const ratio = devicePixelRatio;
        const nextScale = Math.max(1, Math.min(1600, Math.round(ratio * 100)));
        const nextWidth = Math.round(canvas.getBoundingClientRect().width * ratio);
        const nextLimit = Math.round(parseFloat(getComputedStyle(canvas).maxHeight) * ratio);
        if (!nextWidth || (nextWidth === width && nextScale === scale && nextLimit === limit)) return;
        const height = wasm._specimen_web_code_size(code, nextWidth, nextLimit, nextScale);
        if (!height) throw new Error('Could not lay out the code canvas');
        [width, limit, scale] = [nextWidth, nextLimit, nextScale];
        canvas.width = width;
        canvas.height = height;
        canvas.style.height = `${height / ratio}px`;
        verticalBar.style.width = `${wasm._specimen_web_code_vertical_bar(code) / ratio}px`;
        image = null;
        repaint();
    }
    measure();
    function watchResolution() {
        matchMedia(`(resolution: ${devicePixelRatio}dppx)`).addEventListener?.('change', () => {
            measure();
            watchResolution();
        }, {once: true});
    }
    watchResolution();
    window.addEventListener('resize', measure);
    if (globalThis.ResizeObserver) new ResizeObserver(measure).observe(view);
    return repaint;
}

function waitForSourceIdle(source) {
    function busy() {
        const selection = document.getSelection();
        return source.contains(document.activeElement) ||
            (selection?.rangeCount && !selection.isCollapsed &&
                selection.getRangeAt(0).intersectsNode(source));
    }
    if (!busy()) return;
    return new Promise(resolve => {
        function check() {
            if (busy()) return;
            source.removeEventListener('focusout', afterFocus);
            document.removeEventListener('selectionchange', check);
            resolve();
        }
        const afterFocus = () => requestAnimationFrame(check);
        source.addEventListener('focusout', afterFocus);
        document.addEventListener('selectionchange', check);
    });
}

async function paintCode(source) {
    const ready = loadLibrary();
    const [wasm] = await Promise.all([ready, installFont(ready, faceNames[3], 3)]);
    await waitForSourceIdle(source);
    const lines = [...source.querySelectorAll('.c-line')];
    const canvas = document.createElement('canvas');
    canvas.setAttribute('aria-hidden', 'true');
    canvas.draggable = false;
    const context = canvas.getContext('2d', {alpha: false});
    if (!context) return;
    const encoder = new TextEncoder();
    const content = source.querySelector('code').textContent;
    const bytes = encoder.encode(content);
    const ascii = bytes.length === content.length;
    const text = wasm._malloc(bytes.length);
    const inks = wasm._malloc(bytes.length);
    let code = 0, view, mounted = false;
    try {
        if (!text || !inks) return;
        wasm.HEAPU8.set(bytes, text);
        const ink = {'c-keyword': 1, 'c-symbol': 2, 'c-literal': 3, 'c-comment': 4};
        let offset = inks;
        lines.forEach((line, i) => {
            if (i) wasm.HEAPU8[offset++] = 0;
            for (const node of line.childNodes) {
                const token = node.textContent;
                const length = ascii ? token.length : encoder.encode(token).length;
                wasm.HEAPU8.fill(ink[node.className] ?? 0, offset, offset + length);
                offset += length;
            }
        });
        if (offset !== inks + bytes.length) return;
        code = wasm._specimen_web_code_create(text, inks, bytes.length);
        if (!code) return;
        view = document.createElement('div');
        view.className = 'c-canvas-view';
        view.tabIndex = 0;
        view.setAttribute('role', 'region');
        view.setAttribute('aria-label', 'C source');
        view.setAttribute('aria-describedby', 'source-controls');
        const verticalBar = document.createElement('div');
        verticalBar.className = 'c-vertical-hit';
        verticalBar.setAttribute('aria-hidden', 'true');
        view.append(canvas, verticalBar);
        source.before(view);
        const repaint = codeSurface(view, canvas, verticalBar, wasm, code, context);
        bindCodeClipboard(view, wasm, code);
        bindCode(view, canvas, verticalBar, wasm, code, repaint);
        source.classList.add('c-canvas-source');
        source.removeAttribute('tabindex');
        view.append(source);
        mounted = true;
    } finally {
        wasm._free(inks);
        if (!mounted) {
            view?.remove();
            wasm._free(code);
            wasm._free(text);
        }
    }
}

async function paint(canvas) {
    const spec = specimens.get(canvas.dataset.specimen);
    const { id, faceCount, article } = spec;
    const context = canvas.getContext('2d', { alpha: false });
    if (!context) throw new Error('Canvas 2D is unavailable');
    const ready = loadLibrary();
    const markdown = article && fetchAsset(article);
    const [wasm, bytes] = await Promise.all([ready, markdown, ...faceNames.slice(0, faceCount)
        .map((name, index) => installFont(ready, name, index))]);
    if (bytes) {
        const ptr = bytes.byteLength && wasm._malloc(bytes.byteLength);
        if (!ptr) throw new Error(`${article}: empty asset or allocation failed`);
        wasm.HEAPU8.set(new Uint8Array(bytes), ptr);
        if (wasm._specimen_web_article(ptr, bytes.byteLength) !== 0) {
            wasm._free(ptr);
            throw new Error(`${article}: could not initialize the article`);
        }
    }
    const { width, height } = canvas;
    let image;
    function repaint() {
        const ptr = wasm._specimen_web_paint(id, width, height);
        if (!ptr) throw new Error(`Could not paint ${canvas.dataset.specimen}`);
        const buffer = wasm.HEAPU8.buffer;
        if (!image || image.data.buffer !== buffer)
            image = new ImageData(new Uint8ClampedArray(buffer, ptr, width * height * 4), width, height);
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
