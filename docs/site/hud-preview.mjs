import {regularFont} from './specimens/browser.mjs';

const canvas = document.getElementById('reward-preview');

async function start() {
    const {mountRewardHud} = await import('./reward-hud/browser.mjs');
    await mountRewardHud(canvas, regularFont(), unavailable);
}

function unavailable(error) {
    canvas.hidden = true;
    const status = document.getElementById('reward-status');
    status.hidden = false;
    status.textContent = 'The HUD could not start. You can still download the C example below.';
    console.error('Reward HUD preview:', error);
}

if ('IntersectionObserver' in globalThis) {
    const observer = new IntersectionObserver(([entry]) => {
        if (!entry.isIntersecting) return;
        observer.disconnect();
        start().catch(unavailable);
    });
    observer.observe(canvas);
} else {
    start().catch(unavailable);
}
