#!/bin/sh
set -eu

usage() {
    echo 'usage: gpu_replay.sh [--native | --gles3 | --webgl2 [emcc [chromium]]]' >&2
    echo 'Native modes compile and run strict optimized and ASan/UBSan binaries.' >&2
    echo 'CC, EMCC, CHROMIUM, ASAN_OPTIONS and UBSAN_OPTIONS may override defaults.' >&2
    exit 2
}

mode=${1:---native}
[ "$#" -eq 0 ] || shift
case "$mode" in
    --native|--gles3) [ "$#" -eq 0 ] || usage ;;
    --webgl2) [ "$#" -le 2 ] || usage ;;
    *) usage ;;
esac
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
mkdir -p /tmp/gpu-core
out=$(mktemp -d "/tmp/gpu-core/gates.${mode#--}.XXXXXX")
printf 'gpu-replay artifacts=%s\n' "$out"
trap 'echo "gpu-replay artifacts retained: $out"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
flags='-std=c11 -Wall -Wextra -Werror -pedantic -O2'
includes='-I. -Irmgui -Irmgui/core -Irmgui/effects -Irmgui/elements -Irmgui/gpu -Irmgui/mesh -isystem vendor/stb -isystem vendor/sokol -isystem vendor/ckdl/include'
sources=$(make --no-print-directory -s -f - <<'MAKE'
include rmgui.mk
.PHONY: replay-sources
replay-sources:
	@printf '%s\n' '$(filter-out rmgui/gpu/gpu_sokol.c rmgui/gpu/gpu_mesh.c rmgui/gpu/gpu_cloud_orb.c,$(RMGUI_SRCS)) $(CKDL_SRCS)'
MAKE
)
shader='-DRMGUI_GPU_REPLAY_SHADER_HEADER="gpu_replay_glsl430_300es.h" -DRMGUI_GPU_REPLAY_SHADER_DESC=rmgui_replay430_replay_shader_desc'
font=assets/fonts/NotoSans-Regular.ttf
[ -r "$font" ] || { echo "FAIL: painter font unavailable: $font" >&2; exit 1; }
printf '%s\n' "$flags" "$includes" "$sources" "$font" > "$out/source-manifest.txt"

run_logged() {
    log=$1
    shift
    printf 'argv:' > "$log.argv"
    printf ' %s' "$@" >> "$log.argv"
    printf '\n' >> "$log.argv"
    if "$@" > "$log" 2>&1; then
        cat "$log"
    else
        status=$?
        cat "$log" >&2
        return "$status"
    fi
}

if [ "$mode" != --webgl2 ]; then
    cc=${CC:-cc}
    case "$mode" in
        --native) backend=-DSOKOL_GLCORE; libs='-lEGL -lGL -ldl -lm' ;;
        --gles3) backend=-DSOKOL_GLES3; libs='-lEGL -lGLESv2 -ldl -lm' ;;
    esac
    wrap='-DREPLAY_WRAP_ALLOC -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc'
    run_logged "$out/build.log" "$cc" $flags $backend $shader $includes \
        tests/gpu_replay.c $sources $wrap $libs -o "$out/replay"
    run_logged "$out/result.log" "$out/replay"
    run_logged "$out/build-san.log" "$cc" $flags -g -fsanitize=address,undefined \
        -fno-omit-frame-pointer $backend $shader $includes tests/gpu_replay.c $sources \
        $wrap $libs -o "$out/replay-san"
    run_logged "$out/result-san.log" env \
        ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}" \
        UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1}" "$out/replay-san"
    exit 0
fi

emcc=${1:-${EMCC:-emcc}}
browser=${2:-${CHROMIUM:-}}
if [ -z "$browser" ]; then
    browser=$(command -v chromium || command -v chromium-browser || command -v google-chrome || true)
fi
if ! command -v "$emcc" > /dev/null 2>&1 || [ -z "$browser" ] ||
    ! command -v "$browser" > /dev/null 2>&1; then
    echo 'FAIL: WebGL2 requires emcc and chromium (arguments or EMCC/CHROMIUM)' >&2
    exit 1
fi
run_logged "$out/build.log" "$emcc" $flags -DSOKOL_GLES3 $shader $includes \
    tests/gpu_replay.c $sources -lm \
    --embed-file "$font@$font" \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 \
    -o "$out/gpu-replay.js"
cat > "$out/index.html" <<'HTML'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>gpu-replay RUNNING</title></head>
<body><canvas id="canvas" width="64" height="56"></canvas><pre id="output"></pre>
<script>
function logLine(line) {
    document.getElementById('output').appendChild(document.createTextNode(line + '\n'));
}
var Module = {
    print: logLine,
    printErr: logLine,
    onExit: function(status) {
        document.title = status ? 'gpu-replay FAIL' : 'gpu-replay PASS';
        var p = document.createElement('pre'); p.id = 'gpu-replay-result';
        p.textContent = document.title; document.body.appendChild(p);
    },
    onAbort: function(reason) { document.title = 'gpu-replay FAIL'; logLine('ABORT ' + reason); }
};
window.addEventListener('error', function(event) {
    document.title = 'gpu-replay FAIL'; logLine('ERROR ' + event.message);
});
</script><script src="gpu-replay.js"></script></body></html>
HTML
printf 'argv: timeout 1800 %s [headless WebGL2 flags] file://%s/index.html\n' "$browser" "$out" > "$out/browser.argv"
if ! timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
    --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
    --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
    --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
    "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.log"; then
    cat "$out/browser.log" "$out/dom.html" >&2
    exit 1
fi
cat "$out/browser.log" "$out/dom.html"
if ! grep -q '<pre id="gpu-replay-result">gpu-replay PASS</pre>' "$out/dom.html"; then
    echo 'FAIL: WebGL2 completion marker absent or failed' >&2
    exit 1
fi
if ! grep -q 'GL version=OpenGL ES 3' "$out/dom.html" ||
    ! grep -q 'GL renderer=.' "$out/dom.html"; then
    echo 'FAIL: WebGL2 backend identity absent' >&2
    exit 1
fi
printf '%s\n' 'PASS browser-WebGL2-runtime (SwiftShader software rendering; not hardware evidence)'
