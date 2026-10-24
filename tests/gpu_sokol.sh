#!/bin/sh
set -eu

usage() {
    echo 'usage: gpu_sokol.sh <test-executable> <showcase-executable>' >&2
    echo '       gpu_sokol.sh --webgl2 <showcase-executable> <emcc> <chromium>' >&2
    exit 2
}

mode=native
if [ "${1-}" = --webgl2 ]; then
    [ "$#" -eq 4 ] || usage
    mode=webgl2
    showcase=$2
    emcc=$3
    browser=$4
else
    [ "$#" -eq 2 ] || usage
    executable=$1
    showcase=$2
fi

work=${TMPDIR:-/tmp}/gpu-sokol-leg
mkdir -p "$work"
out=$(mktemp -d "$work/test-${mode}.XXXXXX")
success=0
cleanup() {
    if [ "$success" -eq 1 ]; then
        rm -rf "$out"
    else
        echo "gpu-sokol: failure artifacts retained in $out" >&2
    fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
mkdir "$out/fixtures"

for page in 0 1 2 3 4 5 6 7 8 11 13; do
    if ! "$showcase" --size 1180x760 --page "$page" --receipt \
        --sheet "$out/fixtures/page-$page.raw" > "$out/page-$page.txt" 2>&1; then
        cat "$out/page-$page.txt"
        exit 1
    fi
done
printf '%s\n' 'INFO retained style-class page group=0,1,2,3,4,5,6,7,8 count=9; extra SCROLLBAR=11 PROGRESS=13'

if [ "$mode" = native ]; then
    if ! "$executable" --showcase-dir "$out/fixtures" > "$out/result.txt" 2>&1; then
        cat "$out/result.txt"
        exit 1
    fi
    cat "$out/result.txt"
else
    "$emcc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
        -Ibuild/wasm/include -isystem vendor/sokol tests/gpu_sokol.c \
        build/wasm/librmgui.a build/wasm/libckdl.a -lm \
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 \
        -sEXIT_RUNTIME=1 --embed-file "$out/fixtures@/gpu-fixtures" \
        -o "$out/gpu-sokol.js"
    cat > "$out/index.html" <<'HTML'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>gpu-sokol RUNNING</title></head>
<body><canvas id="canvas" width="16" height="16"></canvas><pre id="output"></pre>
<script>
function logLine(line) {
    document.getElementById('output').appendChild(document.createTextNode(line + '\n'));
}
var Module = {
    arguments: ['--showcase-dir', '/gpu-fixtures'],
    print: logLine,
    printErr: logLine,
    onExit: function(status) {
        document.title = status ? 'gpu-sokol FAIL' : 'gpu-sokol PASS';
        var p = document.createElement('pre'); p.id = 'gpu-sokol-result';
        p.textContent = document.title; document.body.appendChild(p);
    },
    onAbort: function(reason) { document.title = 'gpu-sokol FAIL'; logLine('ABORT ' + reason); }
};
window.addEventListener('error', function(event) {
    document.title = 'gpu-sokol FAIL'; logLine('ERROR ' + event.message);
});
</script><script src="gpu-sokol.js"></script></body></html>
HTML
    if ! timeout 180 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
        "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.txt"; then
        cat "$out/browser.txt" "$out/dom.html"
        exit 1
    fi
    cat "$out/browser.txt" "$out/dom.html"
    if ! grep -q '<pre id="gpu-sokol-result">gpu-sokol PASS</pre>' "$out/dom.html"; then
        echo 'FAIL WebGL2 completion marker absent or failed' >&2
        exit 1
    fi
    if ! grep -q 'GL version=OpenGL ES 3' "$out/dom.html" ||
        ! grep -q 'GL renderer=.' "$out/dom.html"; then
        echo 'FAIL WebGL2 GL identity evidence missing' >&2
        exit 1
    fi
    printf '%s\n' 'PASS browser-WebGL2-runtime (SwiftShader software rendering; not hardware evidence)'
fi
success=1
