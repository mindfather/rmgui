#!/bin/sh
set -eu
usage() {
    echo 'usage: sh tests/gpu_replay_fx_gradient.sh gl|gles3 <package-dir> [cc]' >&2
    echo '       sh tests/gpu_replay_fx_gradient.sh webgl2 <package-dir> <emcc> <chromium>' >&2
    echo '       set RMGUI_FX_INTEGRATED=1 to also exercise the package replay core and registry' >&2
    exit 2
}
[ "$#" -ge 2 ] || usage
mode=$1
package=$2
shift 2
integrated=${RMGUI_FX_INTEGRATED:-0}
case "$integrated" in 0|1) ;; *) usage ;; esac
mkdir -p /tmp/FxGradShadow
out=$(mktemp -d "/tmp/FxGradShadow/gradient-${mode}.XXXXXX")
printf 'gradient artifacts: %s\n' "$out"
case "$mode" in
    gl|gles3)
        [ "$#" -le 1 ] || usage
        cc=${1:-cc}
        backend=-DSOKOL_GLCORE
        lib=-lGL
        if [ "$mode" = gles3 ]; then backend=-DSOKOL_GLES3; lib=-lGLESv2; fi
        "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 "$backend" \
            "-DRMGUI_FX_INTEGRATED=$integrated" \
            -I"$package/include" -Irmgui/core -Irmgui/effects -Irmgui/gpu -isystem vendor/sokol \
            tests/gpu_replay_fx_gradient.c "$package/librmgui.a" "$package/libckdl.a" \
            -lm -lEGL "$lib" -o "$out/gradient"
        status=0
        LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless "$out/gradient" --output "$out" \
            > "$out/result.txt" 2>&1 || status=$?
        cat "$out/result.txt"
        exit "$status"
        ;;
    webgl2)
        [ "$#" -eq 2 ] || usage
        emcc=$1
        browser=$2
        "$emcc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 -DSOKOL_GLES3 \
            "-DRMGUI_FX_INTEGRATED=$integrated" \
            -I"$package/include" -Irmgui/core -Irmgui/effects -Irmgui/gpu -isystem vendor/sokol \
            tests/gpu_replay_fx_gradient.c "$package/librmgui.a" "$package/libckdl.a" -lm \
            -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web \
            -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sSINGLE_FILE=1 \
            -sEXIT_RUNTIME=1 -sFORCE_FILESYSTEM=1 '-sEXPORTED_RUNTIME_METHODS=["FS"]' \
            -o "$out/gradient.js"
        cat > "$out/index.html" <<'HTML'
<!doctype html><html><head><meta charset="utf-8"><title>gradient RUNNING</title></head>
<body><canvas id="canvas" width="73" height="61"></canvas><pre id="output"></pre>
<script>
function log(line) { document.getElementById('output').appendChild(document.createTextNode(line+'\n')); }
var Module = {
  arguments: ['--output','/gradient-output'],
  preRun: [function() { Module.FS.mkdir('/gradient-output'); }],
  print: log, printErr: log,
  onExit: function(status) {
    try {
      Module.FS.readdir('/gradient-output').filter(function(name) { return name !== '.' && name !== '..'; }).sort().forEach(function(name) {
        var data=Module.FS.readFile('/gradient-output/'+name), text='';
        for (var i=0;i<data.length;i+=8192) text+=String.fromCharCode.apply(null,data.subarray(i,i+8192));
        var p=document.createElement('pre'); p.className='gradient-artifact';
        p.textContent=name+'\t'+btoa(text); document.body.appendChild(p);
      });
    } catch(error) { status=1; log('artifact error '+error); }
    var p=document.createElement('pre'); p.id='gradient-result';
    p.textContent=status ? 'gradient FAIL' : 'gradient PASS'; document.body.appendChild(p);
    document.title=p.textContent;
  },
  onAbort: function(reason) { document.title='gradient FAIL'; log('ABORT '+reason); }
};
window.addEventListener('error',function(event) { document.title='gradient FAIL'; log('ERROR '+event.message); });
</script><script src="gradient.js"></script></body></html>
HTML
        timeout 1800 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
            --user-data-dir="$out/browser-profile" --no-first-run --no-default-browser-check \
            --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
            --allow-file-access-from-files --virtual-time-budget=180000 --dump-dom \
            "file://$out/index.html" > "$out/dom.html" 2> "$out/browser.txt"
        cat "$out/browser.txt"
        awk 'BEGIN { RS="</pre>" } /<pre id="output">/ { sub(/^.*<pre id="output">/, ""); print }' \
            "$out/dom.html" > "$out/result.txt"
        cat "$out/result.txt"
        awk 'BEGIN { RS="</pre>" } /<pre class="gradient-artifact">/ { sub(/^.*<pre class="gradient-artifact">/, ""); print }' \
            "$out/dom.html" > "$out/artifacts.tsv"
        tab=$(printf '\t')
        while IFS="$tab" read -r name data; do
            case "$name" in
                op24-*.raw|op25-*.raw) printf '%s' "$data" | base64 -d > "$out/$name" ;;
                *) echo 'invalid artifact filename' >&2; exit 1 ;;
            esac
        done < "$out/artifacts.tsv"
        grep -q '<pre id="gradient-result">gradient PASS</pre>' "$out/dom.html"
        grep -q 'GL version=OpenGL ES 3' "$out/result.txt"
        grep -q 'GL renderer=.' "$out/result.txt"
        echo 'WebGL2 SwiftShader results are software correctness evidence, not hardware performance.'
        ;;
    *) usage ;;
esac
