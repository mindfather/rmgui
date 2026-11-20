import {regularFont} from './specimens/browser.mjs';

const canvas = document.getElementById('reward-preview');

async function paint() {
    const context = canvas.getContext('2d', {alpha: false});
    if (!context) throw new Error('Canvas 2D is unavailable');
    const [{default: load}, font] = await Promise.all([
        import('./reward-hud/reward.mjs'), regularFont(),
    ]);
    const wasm = await load();
    const ttf = wasm._malloc(font.byteLength);
    if (!ttf) throw new Error('Font allocation refused');
    wasm.HEAPU8.set(new Uint8Array(font), ttf);
    if (wasm._hud_web_init(ttf, font.byteLength, 1) || !wasm._hud_web_paint(1))
        throw new Error('The HUD refused its preview frame');
    const {width, height} = canvas;
    const rgba = new Uint8ClampedArray(wasm.HEAPU8.buffer,
        wasm._hud_web_pixels(), width * height * 4);
    context.putImageData(new ImageData(rgba, width, height), 0, 0);
}

function unavailable(error) {
    canvas.closest('a').textContent = 'Play the Reward HUD';
    console.error('Reward HUD preview:', error);
}

if ('IntersectionObserver' in globalThis) {
    const observer = new IntersectionObserver(([entry]) => {
        if (!entry.isIntersecting) return;
        observer.disconnect();
        paint().catch(unavailable);
    });
    observer.observe(canvas);
} else {
    unavailable(new Error('IntersectionObserver is unavailable'));
}
