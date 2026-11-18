#!/bin/sh
set -eu
rmgui_cppflags=$(make -s --no-print-directory print-include-flags)

usage() {
    echo 'usage: gpu_cloud_orb.sh <test-executable>' >&2
    echo '       gpu_cloud_orb.sh --webgl2 <emcc> <chromium>' >&2
    exit 2
}

mkdir -p "${TMPDIR:-/tmp}/GpuMesh"
out=$(mktemp -d "${TMPDIR:-/tmp}/GpuMesh/cloud-orb.XXXXXX")
echo "gpu-cloud-orb: artifacts retained in $out"
if [ "${1-}" != --webgl2 ]; then
    [ "$#" -eq 1 ] || usage
    if ! "$1" "$out" > "$out/result.txt" 2>&1; then
        cat "$out/result.txt"
        exit 1
    fi
    cat "$out/result.txt"
    command -v convert >/dev/null 2>&1 || {
        echo 'gpu-cloud-orb: ImageMagick convert is required for viewed PNG artifacts' >&2
        exit 1
    }
    for size in 64 256; do
        for activity in 0 1; do
            stem=$out/orb$size-phase070-activity$activity
            convert -size "${size}x${size}" -depth 8 "rgba:$stem.rgba" \
                -flip -set colorspace RGB -channel RGB \
                -fx 'a > 0 ? u / a : 0' +channel -colorspace sRGB \
                "PNG32:$stem.png"
            echo "ARTIFACT $stem.png ${size}x${size} straight sRGB RGBA"
        done
    done
    exit 0
fi
[ "$#" -eq 3 ] || usage
emcc=$2
browser=$3
"$emcc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
    -Ibuild/wasm/include -isystem vendor/sokol $rmgui_cppflags \
    tests/gpu_cloud_orb.c rmgui/gpu/sokol/gpu_cloud_orb.c rmgui/core/geom.c -lm \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 \
    -sEXIT_RUNTIME=1 -o "$out/gpu-cloud-orb.js"
cat > "$out/index.html" <<'HTML'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>gpu-cloud-orb RUNNING</title></head>
<body><canvas id="canvas" width="16" height="16"></canvas><pre id="output"></pre>
<script>
function logLine(line) {
    document.getElementById('output').appendChild(document.createTextNode(line + '\n'));
}
var Module = {
    print: logLine,
    printErr: logLine,
    onExit: function(status) {
        document.title = status ? 'gpu-cloud-orb FAIL' : 'gpu-cloud-orb PASS';
        var p = document.createElement('pre'); p.id = 'gpu-cloud-orb-result';
        p.textContent = document.title; document.body.appendChild(p);
    },
    onAbort: function(reason) { document.title = 'gpu-cloud-orb FAIL'; logLine('ABORT ' + reason); }
};
window.addEventListener('error', function(event) {
    document.title = 'gpu-cloud-orb FAIL'; logLine('ERROR ' + event.message);
});
</script><script src="gpu-cloud-orb.js"></script></body></html>
HTML
if ! timeout 180 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
    --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
    --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
    --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
    "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.txt"; then
    cat "$out/browser.txt"
    echo "gpu-cloud-orb: failed browser DOM retained in $out/dom.html" >&2
    exit 1
fi
cat "$out/browser.txt"
if ! grep -q '<pre id="gpu-cloud-orb-result">gpu-cloud-orb PASS</pre>' "$out/dom.html"; then
    echo "FAIL WebGL2 completion marker absent or failed; see $out/dom.html" >&2
    exit 1
fi
if ! grep -q 'GL version=OpenGL ES 3' "$out/dom.html" ||
    ! grep -q 'GL renderer=.' "$out/dom.html"; then
    echo 'FAIL WebGL2 GL identity evidence missing' >&2
    exit 1
fi
printf '%s\n' 'PASS browser-WebGL2-runtime (SwiftShader software rendering; not hardware evidence)'
echo "gpu-cloud-orb: raw RGBA base64 download links and test output retained in $out/dom.html"
