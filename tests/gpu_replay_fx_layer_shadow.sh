#!/bin/sh
set -eu
usage() {
    echo 'usage: gpu_replay_fx_layer_shadow.sh --gl|--gles <cc> <library-dir>' >&2
    echo '       gpu_replay_fx_layer_shadow.sh --webgl2 <emcc> <chromium> <library-dir>' >&2
    echo '       prefix any backend with --integrated- (e.g. --integrated-gl) to link the package registry' >&2
    exit 2
}
[ "$#" -ge 3 ] || usage
mode=$1
compiler=$2
integrated=0
case "$mode" in
    --integrated-gl) integrated=1; mode=--gl ;;
    --integrated-gles) integrated=1; mode=--gles ;;
    --integrated-webgl2) integrated=1; mode=--webgl2 ;;
esac
case "$mode" in
    --gl|--gles) [ "$#" -eq 3 ] || usage; libraries=$3 ;;
    --webgl2) [ "$#" -eq 4 ] || usage; browser=$3; libraries=$4 ;;
    *) usage ;;
esac
[ -f "$libraries/librmgui.a" ] && [ -f "$libraries/libckdl.a" ] || {
    echo 'layer-shadow: revision-matched RMGui libraries required' >&2; exit 2;
}
[ -f rmgui/gpu/gpu_replay.c ] && [ -f rmgui/gpu/gpu_replay_backend.c ] || {
    echo 'layer-shadow: integrate GPU replay core sources before running' >&2; exit 2;
}
mkdir -p /tmp/gpu-integ
out=$(mktemp -d /tmp/gpu-integ/layer-shadow.XXXXXX)
printf 'layer-shadow: retained artifacts %s\n' "$out"
trap 'echo "layer-shadow: retained artifacts $out" >&2' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
set -- -std=c11 -Wall -Wextra -Werror -pedantic -O2 \
    -DRMGUI_LAYER_SHADOW_WRAP_ALLOC \
    "-I$libraries/include" "-I$libraries/include/rmgui" -isystem vendor/sokol \
    tests/gpu_replay_fx_layer_shadow.c
if [ "$integrated" -eq 1 ]; then
    set -- "$@" -DRMGUI_FX_INTEGRATED
else
    set -- "$@" -DRMGUI_LAYER_SHADOW_STANDALONE \
        rmgui/gpu/gpu_replay_fx_layer_shadow.c \
        rmgui/gpu/gpu_replay.c rmgui/gpu/gpu_replay_encode.c \
        rmgui/gpu/gpu_replay_backend.c rmgui/gpu/native_resources.c rmgui/gpu/native_atlas.c
fi
set -- "$@" "$libraries/librmgui.a" "$libraries/libckdl.a" -lm \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,--wrap=rmgui_target_submit,--wrap=rmgui_layer_composite
case "$mode" in
    --gl)
        "$compiler" -DSOKOL_GLCORE "$@" -lEGL -lGL -o "$out/test"
        LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$out/test" --output "$out" > "$out/result.txt" 2>&1
        cat "$out/result.txt" ;;
    --gles)
        "$compiler" -DSOKOL_GLES3 "$@" -lEGL -lGLESv2 -o "$out/test"
        LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$out/test" --output "$out" > "$out/result.txt" 2>&1
        cat "$out/result.txt" ;;
    --webgl2)
        "$compiler" -DSOKOL_GLES3 "$@" -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
            -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 \
            -sSINGLE_FILE=1 -sEXIT_RUNTIME=1 -sFORCE_FILESYSTEM=1 \
            '-sEXPORTED_RUNTIME_METHODS=["FS"]' -o "$out/test.js"
        cat > "$out/index.html" <<'HTML'
<!doctype html><html><head><meta charset="utf-8"><title>layer-shadow RUNNING</title></head>
<body><canvas id="canvas" width="96" height="88"></canvas><pre id="output"></pre><script>
function logLine(line) { document.getElementById('output').appendChild(document.createTextNode(line+'\n')); }
var Module={arguments:['--output','/gpu-output'],
preRun:[function(){Module.FS.mkdir('/gpu-output');}],print:logLine,printErr:logLine,
onExit:function(status){
try { Module.FS.readdir('/gpu-output').filter(function(n){return n!=='.'&&n!=='..';}).sort().forEach(function(n){
var bytes=Module.FS.readFile('/gpu-output/'+n),s='';
for(var p=0;p<bytes.length;p+=8192)s+=String.fromCharCode.apply(null,bytes.subarray(p,p+8192));
var node=document.createElement('pre');node.className='artifact';node.textContent=n+'\t'+btoa(s);document.body.appendChild(node);
}); } catch(e) {status=1;logLine('ARTIFACT ERROR '+e);}
document.title=status?'layer-shadow FAIL':'layer-shadow PASS';
var result=document.createElement('pre');result.id='result';result.textContent=document.title;document.body.appendChild(result);
},onAbort:function(e){document.title='layer-shadow FAIL';logLine('ABORT '+e);}};
window.addEventListener('error',function(e){document.title='layer-shadow FAIL';logLine('ERROR '+e.message);});
</script><script src="test.js"></script></body></html>
HTML
        timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
            --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
            --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
            --allow-file-access-from-files --virtual-time-budget=180000 --dump-dom \
            "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.txt"
        cat "$out/browser.txt"
        awk 'BEGIN{RS="</pre>"} /<pre id="output">/{sub(/^.*<pre id="output">/,"");print}' "$out/dom.html" > "$out/result.txt"
        cat "$out/result.txt"
        awk 'BEGIN{RS="</pre>"} /<pre class="artifact">/{sub(/^.*<pre class="artifact">/,"");print}' "$out/dom.html" > "$out/artifacts.tsv"
        tab=$(printf '\t')
        while IFS="$tab" read -r name bytes; do
            case "$name" in
                metrics.tsv|case-[0-9][0-9]-cpu.raw|case-[0-9][0-9]-gpu.raw)
                    printf '%s' "$bytes" | base64 -d > "$out/$name" ;;
                *) echo 'FAIL unexpected browser artifact' >&2; exit 1 ;;
            esac
        done < "$out/artifacts.tsv"
        grep -q '<pre id="result">layer-shadow PASS</pre>' "$out/dom.html"
        grep -q 'GL version=OpenGL ES 3' "$out/result.txt"
        echo 'INFO WebGL2 SwiftShader is software evidence, not hardware evidence' ;;
esac
[ -s "$out/metrics.tsv" ]
[ "$(wc -l < "$out/metrics.tsv")" -eq 17 ]
grep -q 'GL renderer=.' "$out/result.txt"
grep -q '^PASS layer-shadow errors=0 allocations=0$' "$out/result.txt"
printf 'PASS layer-shadow %s; max/mean measurements: %s/metrics.tsv\n' "$mode" "$out"
