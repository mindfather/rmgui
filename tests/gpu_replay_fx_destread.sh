#!/bin/sh
set -eu
mode=${1-native}
work=/tmp/FxDestRead
mkdir -p "$work"
sources='rmgui/gpu/gpu_replay.c rmgui/gpu/gpu_replay_backend.c rmgui/gpu/gpu_replay_encode.c rmgui/gpu/gpu_replay_atlas.c rmgui/gpu/gpu_replay_fx_destread_hooks.c'
case $mode in
native|gles)
    make -j1 native N="$work/native" SOKOL_SHDC=/workspace/rmgui/build/tools/sokol-shdc MACOS_CC=/srv/repodev-toolchains/osxcross-darwin27-llvm22-20261024/bin/aarch64-apple-darwin27-clang
    define=SOKOL_GLCORE; libs='-lEGL -lGL'
    if [ "$mode" = gles ]; then define=SOKOL_GLES3; libs='-lEGL -lGLESv2'; fi
    cc -std=c11 -Wall -Wextra -Werror -pedantic -O2 -D"$define" \
        -isystem vendor/sokol -Irmgui/gpu -Irmgui/core -Irmgui/effects -Irmgui/elements \
        tests/gpu_replay_fx_destread.c rmgui/gpu/gpu_replay_fx_destread.c \
        $sources \
        "$work/native/librmgui.a" $libs -lm -o "$work/test-$mode"
    env LIBGL_ALWAYS_SOFTWARE=1 "$work/test-$mode"
    ;;
web)
    make -j1 wasm W="$work/wasm" SOKOL_SHDC=/workspace/rmgui/build/tools/sokol-shdc MACOS_CC=/srv/repodev-toolchains/osxcross-darwin27-llvm22-20261024/bin/aarch64-apple-darwin27-clang
    emcc -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
        -isystem vendor/sokol -Irmgui/gpu -Irmgui/core -Irmgui/effects -Irmgui/elements \
        tests/gpu_replay_fx_destread.c rmgui/gpu/gpu_replay_fx_destread.c \
        $sources \
        "$work/wasm/librmgui.a" -lm -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
        -sENVIRONMENT=web -sSTACK_SIZE=1048576 -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 -o "$work/test.js"
    cat > "$work/index.html" <<'HTML'
<!doctype html><html><head><meta charset="utf-8"><title>RUNNING</title></head><body><canvas id="canvas"></canvas><pre id="out"></pre><script>
var Module={print:function(s){document.getElementById('out').textContent+=s+'\n';},printErr:function(s){document.getElementById('out').textContent+=s+'\n';},onExit:function(s){document.title=s?'FAIL':'PASS';},onAbort:function(s){document.title='FAIL';document.getElementById('out').textContent+=s;}};
</script><script src="test.js"></script></body></html>
HTML
    timeout 1800 chromium --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$work/browser" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --allow-file-access-from-files --virtual-time-budget=120000 --dump-dom \
        "file://$work/index.html" > "$work/dom.html" 2> "$work/browser.log"
    node -e 'const s=require("fs").readFileSync(process.argv[1],"utf8"); const m=s.match(/<pre id="out">([\s\S]*?)<\/pre>/); console.log(m?m[1]:s); if(!s.includes("<title>PASS</title>")||!s.includes("DESTREAD PASS failures=0")||!s.includes("SwiftShader"))process.exit(1)' "$work/dom.html"
    ;;
*) echo 'usage: gpu_replay_fx_destread.sh native|gles|web' >&2; exit 2 ;;
esac
