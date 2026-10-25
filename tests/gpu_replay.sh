#!/bin/sh
set -eu

usage() {
    echo 'usage: gpu_replay.sh [--native | --gles3 | --webgl2 [emcc [chromium]]]' >&2
    echo 'Each mode exercises primitive/painter replay and all three real showcase pages.' >&2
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
mkdir -p /tmp/gpu-integ
out=$(mktemp -d "/tmp/gpu-integ/core.${mode#--}.XXXXXX")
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
showcase_sources=$(make --no-print-directory -s -f - showcase-replay-sources <<'MAKE'
include Makefile
.PHONY: showcase-replay-sources
showcase-replay-sources:
	@printf '%s\n' '$(SHOWCASE_SRCS)'
MAKE
)
showcase_assets=$(make --no-print-directory -s -f - showcase-replay-assets <<'MAKE'
include Makefile
.PHONY: showcase-replay-assets
showcase-replay-assets:
	@printf '%s\n' '$(SHOWCASE_FACES) $(SHOWCASE_GLBS)'
MAKE
)
public_headers=$(make --no-print-directory -s -f - replay-public-headers <<'MAKE'
include rmgui.mk
.PHONY: replay-public-headers
replay-public-headers:
	@printf '%s\n' '$(RMGUI_PUBLIC_HEADERS)'
MAKE
)
mkdir -p "$out/include/rmgui"
for header in $public_headers; do
    ln -s "$root/$header" "$out/include/rmgui/${header##*/}"
done
includes="$includes -Ishowcase -I$out/include"
printf '%s\n' "$showcase_sources" "$showcase_assets" "$public_headers" >> "$out/source-manifest.txt"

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
run_logged "$out/build-bin2c.log" "${CC:-cc}" $flags tools/bin2c.c -o "$out/bin2c"
"$out/bin2c" $showcase_assets > "$out/showcase-assets.c"
rm "$out/bin2c"

if [ "$mode" != --webgl2 ]; then
    cc=${CC:-cc}
    case "$mode" in
        --native) backend=-DSOKOL_GLCORE; libs='-lEGL -lGL -ldl -lm' ;;
        --gles3) backend=-DSOKOL_GLES3; libs='-lEGL -lGLESv2 -ldl -lm' ;;
    esac
    wrap='-DREPLAY_WRAP_ALLOC -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc'
    for harness in replay showcase; do
        case "$harness" in
            replay) driver=tests/gpu_replay.c; extra_sources= ;;
            showcase) driver=tests/gpu_replay_showcase.c
                extra_sources="$showcase_sources $out/showcase-assets.c" ;;
        esac
        run_logged "$out/build-$harness.log" "$cc" $flags $backend $shader $includes \
            "$driver" $sources $extra_sources $wrap $libs -o "$out/$harness"
        run_logged "$out/result-$harness.log" "$out/$harness"
        rm "$out/$harness"
        run_logged "$out/build-$harness-san.log" "$cc" $flags -g -fsanitize=address,undefined \
            -fno-omit-frame-pointer -fno-inline $backend $shader $includes "$driver" $sources \
            $extra_sources $wrap $libs -o "$out/$harness-san"
        run_logged "$out/result-$harness-san.log" env \
            ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}" \
            UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1}" "$out/$harness-san"
        rm "$out/$harness-san"
    done
    rm "$out/showcase-assets.c"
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
for harness in replay showcase; do
    case "$harness" in
        replay) driver=tests/gpu_replay.c; extra_sources= ;;
        showcase) driver=tests/gpu_replay_showcase.c
            extra_sources="$showcase_sources $out/showcase-assets.c" ;;
    esac
    web="$out/$harness"
    mkdir "$web"
    run_logged "$web/build.log" "$emcc" $flags -DSOKOL_GLES3 $shader $includes \
        "$driver" $sources $extra_sources -lm \
        --embed-file "$font@$font" \
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 \
        -o "$web/gpu-replay.js"
    cat > "$web/index.html" <<'HTML'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>gpu-replay RUNNING</title></head>
<body><canvas id="canvas" width="1180" height="760"></canvas><pre id="output"></pre>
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
    printf 'argv: timeout 1800 %s [headless WebGL2 flags] file://%s/index.html\n' "$browser" "$web" > "$web/browser.argv"
    if ! timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$web/browser-profile" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
        "file://$web/index.html" > "$web/dom.html" 2> "$web/browser.log"; then
        cat "$web/browser.log" "$web/dom.html" >&2
        exit 1
    fi
    cat "$web/browser.log" "$web/dom.html"
    if ! grep -q '<pre id="gpu-replay-result">gpu-replay PASS</pre>' "$web/dom.html"; then
        echo "FAIL: $harness WebGL2 completion marker absent or failed" >&2
        exit 1
    fi
    if ! grep -q 'GL version=OpenGL ES 3' "$web/dom.html" ||
        ! grep -q 'GL renderer=.' "$web/dom.html"; then
        echo "FAIL: $harness WebGL2 backend identity absent" >&2
        exit 1
    fi
    if [ "$harness" = showcase ]; then
        for page in BUTTON TEXT_FIELD TEXT; do
            if ! grep -q "PASS page=$page mode=FAST control=none applicable=yes" "$web/dom.html"; then
                echo "FAIL: WebGL2 showcase page $page not exercised" >&2
                exit 1
            fi
        done
    fi
    rm "$web/gpu-replay.js"
    printf 'PASS %s browser-WebGL2-runtime (SwiftShader software rendering; not hardware evidence)\n' "$harness"
done
rm "$out/showcase-assets.c"
