#!/bin/sh
set -eu

usage() {
    echo 'usage: gpu_mesh.sh <test-executable>' >&2
    echo '       gpu_mesh.sh --webgl2 <emcc> <chromium>' >&2
    exit 2
}
mode=native
if [ "${1-}" = --webgl2 ]; then
    [ "$#" -eq 3 ] || usage
    mode=webgl2
    emcc=$2
    browser=$3
else
    [ "$#" -eq 1 ] || usage
    executable=$1
fi
mkdir -p "${TMPDIR:-/tmp}/GpuMesh"
out=$(mktemp -d "${TMPDIR:-/tmp}/GpuMesh/${mode}.XXXXXX")
printf 'gpu-mesh: retained artifacts %s\n' "$out"
trap 'echo "gpu-mesh: retained artifacts $out" >&2' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
status=0
if [ "$mode" = native ]; then
    if LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$executable" --output "$out" > "$out/result.txt" 2>&1; then
        :
    else
        status=1
    fi
    cat "$out/result.txt"
else
    "$emcc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
        -DRMGUI_GPU_MESH_WRAP_ALLOC -Ibuild/wasm/include -isystem vendor/sokol \
        tests/gpu_mesh.c build/wasm/librmgui.a build/wasm/libckdl.a -lm \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 \
        -sEXIT_RUNTIME=1 -sFORCE_FILESYSTEM=1 '-sEXPORTED_RUNTIME_METHODS=["FS"]' \
        --embed-file assets/tycoon@assets/tycoon -o "$out/gpu-mesh.js"
    cat > "$out/index.html" <<'HTML'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>gpu-mesh RUNNING</title></head>
<body><canvas id="canvas" width="16" height="16"></canvas><pre id="output"></pre>
<script>
function logLine(line) {
    document.getElementById('output').appendChild(document.createTextNode(line + '\n'));
}
var Module = {
    arguments: ['--output', '/gpu-output'],
    preRun: [function() { Module.FS.mkdir('/gpu-output'); }],
    print: logLine,
    printErr: logLine,
    onExit: function(status) {
        try {
            Module.FS.readdir('/gpu-output').filter(function(name) { return name !== '.' && name !== '..'; }).sort().forEach(function(name) {
                var bytes = Module.FS.readFile('/gpu-output/' + name), text = '';
                for (var offset = 0; offset < bytes.length; offset += 8192)
                    text += String.fromCharCode.apply(null, bytes.subarray(offset, offset + 8192));
                var p = document.createElement('pre'); p.className = 'gpu-mesh-artifact';
                p.textContent = name + '\t' + btoa(text); document.body.appendChild(p);
            });
        } catch (error) { status = 1; logLine('ARTIFACT ERROR ' + error); }
        document.title = status ? 'gpu-mesh FAIL' : 'gpu-mesh PASS';
        var p = document.createElement('pre'); p.id = 'gpu-mesh-result';
        p.textContent = document.title; document.body.appendChild(p);
    },
    onAbort: function(reason) { document.title = 'gpu-mesh FAIL'; logLine('ABORT ' + reason); }
};
window.addEventListener('error', function(event) {
    document.title = 'gpu-mesh FAIL'; logLine('ERROR ' + event.message);
});
</script><script src="gpu-mesh.js"></script></body></html>
HTML
    if timeout 240 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --allow-file-access-from-files --virtual-time-budget=180000 --dump-dom \
        "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.txt"; then
        :
    else
        status=1
    fi
    cat "$out/browser.txt"
    awk 'BEGIN { RS="</pre>" }
        /<pre id="output">/ { sub(/^.*<pre id="output">/, ""); print }
    ' "$out/dom.html" > "$out/result.txt"
    cat "$out/result.txt"
    awk 'BEGIN { RS="</pre>" }
        /<pre class="gpu-mesh-artifact">/ {
            sub(/^.*<pre class="gpu-mesh-artifact">/, ""); print
        }
    ' "$out/dom.html" > "$out/artifacts.base64.tsv"
    tab=$(printf '\t')
    while IFS="$tab" read -r name encoded; do
        case "$name" in
            metrics.tsv|raster.tsv|*-cpu.raw|*-gpu.raw|*-gpu-hardware.raw|*.cpu.rgba|*.gpu.rgba)
                printf '%s' "$encoded" | base64 -d > "$out/$name" ;;
            *) echo "FAIL unexpected browser artifact name: $name" >&2; status=1 ;;
        esac
    done < "$out/artifacts.base64.tsv"
    if ! grep -q '<pre id="gpu-mesh-result">gpu-mesh PASS</pre>' "$out/dom.html"; then
        echo 'FAIL WebGL2 completion marker absent or failed' >&2
        status=1
    fi
    if ! grep -q 'GL version=OpenGL ES 3' "$out/result.txt" ||
        ! grep -q 'GL renderer=.' "$out/result.txt"; then
        echo 'FAIL WebGL2 GL identity missing' >&2
        status=1
    fi
    echo 'INFO WebGL2 uses SwiftShader software rendering; not hardware evidence'
fi
if [ ! -s "$out/metrics.tsv" ]; then
    echo 'FAIL numeric table missing' >&2
    exit 1
fi
if ! grep -q 'GL renderer=.' "$out/result.txt"; then
    echo 'FAIL GL identity missing' >&2
    status=1
fi
# Keep each CPU/GPU pair beside a three-size sheet; all raw inputs survive.
tab=$(printf '\t')
while IFS="$tab" read -r name size rest; do
    [ "$name" != case ] || continue
    case "$size" in 48|64|256) ;; *) echo 'FAIL invalid metric dimensions' >&2; status=1; continue ;; esac
    if [ ! -s "$out/$name-cpu.raw" ] || [ ! -s "$out/$name-gpu.raw" ]; then
        echo "FAIL raw pair missing: $name" >&2
        status=1
        continue
    fi
    convert -size "${size}x${size}" -depth 8 "rgba:$out/$name-cpu.raw" "$out/$name-cpu.png"
    convert -size "${size}x${size}" -depth 8 "rgba:$out/$name-gpu.raw" "$out/$name-gpu.png"
    convert -size "${size}x${size}" -depth 8 "rgba:$out/$name-gpu-hardware.raw" "$out/$name-gpu-hardware.png"
    convert "$out/$name-cpu.png" "$out/$name-gpu.png" +append "$out/$name-pair.png"
done < "$out/metrics.tsv"
for size in 48 64 256; do
    set -- "$out"/*_"$size"_*-pair.png
    [ -f "$1" ] || { echo "FAIL no size-$size image pairs" >&2; status=1; continue; }
    convert "$@" -background '#505050' -alpha remove -append "$out/size-$size-sheet.png"
done
rows=$(awk 'END { print NR-1 }' "$out/metrics.tsv")
if [ "$rows" -ne 43 ]; then
    echo "FAIL expected 42 icon cases plus one transparent-order fixture, got $rows" >&2
    status=1
fi
if [ "$status" -eq 0 ]; then
    echo "PASS gpu-mesh-$mode (42 icon cases + transparent-order fixture; CPU left/presentation-normalized GPU right; software GPU evidence)"
fi
exit "$status"
