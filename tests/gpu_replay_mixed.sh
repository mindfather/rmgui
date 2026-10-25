#!/bin/sh
set -eu
usage() {
    echo 'usage: gpu_replay_mixed.sh --native|--gles3|--webgl2' >&2
    echo 'CC, EMCC and CHROMIUM override tools. Software backends only; no hardware claims.' >&2
    exit 2
}
[ "$#" -eq 1 ] || usage
mode=$1
case "$mode" in
    --native) compiler=${CC:-cc}; backend=-DSOKOL_GLCORE; libs='-lEGL -lGL -ldl -lm' ;;
    --gles3) compiler=${CC:-cc}; backend=-DSOKOL_GLES3; libs='-lEGL -lGLESv2 -ldl -lm' ;;
    --webgl2) compiler=${EMCC:-emcc}; backend=-DSOKOL_GLES3; libs=-lm ;;
    *) usage ;;
esac
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
mkdir -p /tmp/gpu-integ
out=$(mktemp -d "/tmp/gpu-integ/mixed.${mode#--}.XXXXXX")
export TMPDIR="$out"
trap 'status=$?; echo "gpu-replay-mixed artifacts: $out"; exit "$status"' EXIT
trap 'exit 130' INT
trap 'exit 143' HUP TERM
sources=$(make --no-print-directory -s -f - <<'MAKE'
include rmgui.mk
.PHONY: mixed-sources
mixed-sources:
	@printf '%s\n' '$(filter-out rmgui/gpu/gpu_sokol.c rmgui/gpu/gpu_mesh.c rmgui/gpu/gpu_cloud_orb.c,$(RMGUI_SRCS)) $(CKDL_SRCS)'
MAKE
)
flags='-std=c11 -Wall -Wextra -Werror -pedantic -O2'
includes='-I. -Irmgui -Irmgui/core -Irmgui/effects -Irmgui/elements -Irmgui/gpu -Irmgui/mesh -isystem vendor/stb -isystem vendor/sokol -isystem vendor/ckdl/include'
shader='-DRMGUI_GPU_REPLAY_SHADER_HEADER="gpu_replay_glsl430_300es.h" -DRMGUI_GPU_REPLAY_SHADER_DESC=rmgui_replay430_replay_shader_desc'
wrap='-DREPLAY_WRAP_ALLOC -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc'
font=assets/fonts/NotoSans-Regular.ttf
[ -r "$font" ] || { echo "FAIL missing font: $font" >&2; exit 1; }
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
    run_logged "$out/build.log" "$compiler" $flags $backend $shader $includes \
        tests/gpu_replay_mixed.c $sources $wrap $libs -o "$out/mixed"
    run_logged "$out/result.log" env LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$out/mixed"
    grep -q 'GL renderer=.*llvmpipe' "$out/result.log"
    case "$mode" in
        --native) grep -q 'GL version=4\.5' "$out/result.log" ;;
        --gles3) grep -q 'GL version=OpenGL ES 3\.2' "$out/result.log" ;;
    esac
    rm "$out/mixed"
    exit 0
fi
browser=${CHROMIUM:-chromium}
run_logged "$out/build.log" "$compiler" $flags $backend $shader $includes \
    tests/gpu_replay_mixed.c $sources $wrap $libs --embed-file "$font@$font" \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=524288 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 \
    -o "$out/mixed.js"
cat > "$out/index.html" <<'HTML'
<!doctype html><html lang="en"><head><meta charset="utf-8"><title>RUNNING</title></head>
<body><canvas id="canvas" width="320" height="224"></canvas><pre id="output"></pre>
<script>
function log(s) { document.getElementById('output').appendChild(document.createTextNode(s+'\n')); }
var Module={print:log,printErr:log,onExit:function(code){
    document.title=code?'FAIL':'PASS';var p=document.createElement('pre');p.id='result';
    p.textContent=document.title;document.body.appendChild(p);
},onAbort:function(reason){log('ABORT '+reason);document.title='FAIL';}};
window.addEventListener('error',function(e){log('ERROR '+e.message);document.title='FAIL';});
</script><script src="mixed.js"></script></body></html>
HTML
printf 'argv: timeout 1800 %s [headless SwiftShader WebGL2 flags] file://%s/index.html\n' "$browser" "$out" > "$out/browser.argv"
if ! timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
    --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
    --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
    --allow-file-access-from-files --virtual-time-budget=1800000 --dump-dom \
    "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.log"; then
    cat "$out/browser.log" "$out/dom.html" >&2
    exit 1
fi
cat "$out/browser.log" "$out/dom.html"
grep -q '<pre id="result">PASS</pre>' "$out/dom.html"
grep -q 'GL version=OpenGL ES 3' "$out/dom.html"
grep -q 'GL unmasked renderer=.*SwiftShader' "$out/dom.html"
rm "$out/mixed.js"
echo 'PASS mixed WebGL2 SwiftShader software correctness; not hardware evidence'
