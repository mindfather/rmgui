#!/bin/sh
set -eu
case ${1-} in
    --native|--gles3|--webgl2) mode=$1 ;;
    *) echo 'usage: gpu_replay_fx_backdrop.sh --native|--gles3|--webgl2 <library-directory>' >&2; exit 2 ;;
esac
[ "$#" -eq 2 ] || exit 2
sources='rmgui/gpu/gpu_replay.c rmgui/gpu/gpu_replay_backend.c rmgui/gpu/gpu_replay_encode.c rmgui/gpu/native_resources.c rmgui/gpu/native_atlas.c rmgui/gpu/gpu_replay_fx_destread.c rmgui/gpu/gpu_replay_fx_destread_hooks.c'
mkdir -p /tmp/gpu-integ
work=$(mktemp -d /tmp/gpu-integ/backdrop.XXXXXX)
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM
shdc=${SOKOL_SHDC:-/workspace/rmgui/build/tools/sokol-shdc}
hash=$(sha256sum "$shdc"); hash=${hash%% *}
[ "$hash" = f227db5b282dcaa8085796ba83cda217d3114cf34913ca6ba4b0103f25ccc779 ]
for version in 430 410; do
    "$shdc" -i rmgui/gpu/gpu_replay_fx_backdrop.glsl \
        -o "$work/gpu_replay_fx_backdrop_glsl${version}_300es.h" \
        -l "glsl${version}:glsl300es:hlsl5:metal_macos" -m "rmgui__backdrop${version}" --no-log-cmdline
    cmp "rmgui/gpu/gpu_replay_fx_backdrop_glsl${version}_300es.h" \
        "$work/gpu_replay_fx_backdrop_glsl${version}_300es.h"
done
if [ "$mode" != --webgl2 ]; then
    if [ "$mode" = --gles3 ]; then backend='-DSOKOL_GLES3'; gl=-lGLESv2
    else backend='-DSOKOL_GLCORE'; gl=-lGL; fi
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -O2 $backend -DRMGUI_BACKDROP_ALLOC_GUARD \
        -Irmgui -Irmgui/core -Irmgui/effects -Irmgui/gpu -isystem vendor/sokol \
        tests/gpu_replay_fx_backdrop.c $sources "$2/librmgui.a" "$2/libckdl.a" \
        -lm -lEGL "$gl" -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -o "$work/backdrop"
    LIBGL_ALWAYS_SOFTWARE=1 "$work/backdrop"
    exit 0
fi
"${EMCC:-emcc}" -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
    -Irmgui -Irmgui/core -Irmgui/effects -Irmgui/gpu -isystem vendor/sokol \
    tests/gpu_replay_fx_backdrop.c $sources "$2/librmgui.a" "$2/libckdl.a" -lm \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
    -sSTACK_SIZE=1048576 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 -o "$work/backdrop.js"
cat > "$work/index.html" <<'HTML'
<!doctype html><html lang="en"><meta charset="utf-8"><title>RUNNING</title>
<canvas id="canvas" width="16" height="16"></canvas><pre id="output"></pre>
<script>
function log(line) { document.getElementById('output').appendChild(document.createTextNode(line+'\n')); }
var Module={print:log,printErr:log,onExit:function(status){
var result=document.createElement('pre');result.id='result';result.textContent=status?'FAIL':'PASS';document.body.appendChild(result);
},onAbort:function(reason){log('ABORT '+reason);}};
</script><script src="backdrop.js"></script></html>
HTML
timeout 1800 "${CHROMIUM:-chromium}" --headless --no-sandbox --disable-dev-shm-usage \
    --user-data-dir="$work/browser" --no-first-run --no-default-browser-check \
    --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
    --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
    "file://$work/index.html" > "$work/dom.html" 2> "$work/browser.txt"
cat "$work/dom.html"
grep -q '<pre id="result">PASS</pre>' "$work/dom.html"
grep -q 'GL version=OpenGL ES 3' "$work/dom.html"
grep -q 'GL unmasked renderer=.*SwiftShader' "$work/dom.html"
printf '%s\n' 'PASS WebGL2 SwiftShader backdrop parity (software rendering)'
