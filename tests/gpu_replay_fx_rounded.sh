#!/bin/sh
set -eu
[ "$#" -ge 2 ] || { echo 'usage: gpu_replay_fx_rounded.sh <gl|gles|webgl2> <package-dir> [compiler] [chromium]' >&2; exit 2; }
mode=$1
package=$2
compiler=${3:-cc}
browser=${4:-chromium}
mkdir -p /tmp/gpu-integ
out=$(mktemp -d /tmp/gpu-integ/rounded.XXXXXX)
trap 'status=$?; if [ "$status" -eq 0 ]; then rm -rf "$out"; else echo "rounded failure artifacts: $out" >&2; fi' EXIT
trap 'exit 130' INT
trap 'exit 143' HUP TERM
case "$mode" in
    gl) define=SOKOL_GLCORE; libs='-lEGL -lGL' ;;
    gles) define=SOKOL_GLES3; libs='-lEGL -lGLESv2' ;;
    webgl2) define=SOKOL_GLES3; libs='' ;;
    *) echo "unknown backend: $mode" >&2; exit 2 ;;
esac
set -- -std=c11 -Wall -Wextra -Werror -pedantic -O2 -D"$define" \
    -isystem vendor/sokol -Irmgui/core -Irmgui/effects -Irmgui/gpu \
    tests/gpu_replay_fx_rounded.c "$package/librmgui.a" "$package/libckdl.a" -lm
if [ "${RMGUI_FX_INTEGRATED:-0}" = 1 ]; then
    set -- -DRMGUI_FX_INTEGRATED "$@"
fi
if [ "$mode" != webgl2 ]; then
    # Backend library flags are a fixed list, not caller-provided shell input.
    "$compiler" "$@" $libs -o "$out/test"
    LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$out/test"
else
    "$compiler" "$@" -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 \
        -o "$out/test.js"
    cat > "$out/index.html" <<'HTML'
<!doctype html><html><head><meta charset="utf-8"><title>RUNNING</title></head><body><canvas id="canvas" width="83" height="79"></canvas><pre id="log"></pre>
<script>
function log(s) { document.getElementById('log').appendChild(document.createTextNode(s+'\n')); }
var Module={print:log,printErr:log,onExit:function(status){document.title=status?'FAIL':'PASS';var p=document.createElement('pre');p.id='result';p.textContent=document.title;document.body.appendChild(p);},onAbort:function(s){log(s);document.title='FAIL';}};
</script><script src="test.js"></script></body></html>
HTML
    timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$out/browser" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --allow-file-access-from-files --virtual-time-budget=180000 --dump-dom \
        "file://$out/index.html" > "$out/dom" 2> "$out/browser-log"
    cat "$out/dom"
    grep -q '<pre id="result">PASS</pre>' "$out/dom"
    grep -q 'GL version=OpenGL ES 3' "$out/dom"
    grep -q 'GL renderer=.' "$out/dom"
fi
