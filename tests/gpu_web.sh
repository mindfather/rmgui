#!/bin/sh
# Serve the built standalone page, capture three deterministic states, and reject
# JS/wasm/sokol errors recorded by the page. SwiftShader is software evidence.
set -eu

if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo 'usage: gpu_web.sh <built-web-directory> <chromium> [node]' >&2
    exit 2
fi
site=$(realpath "$1")
browser=$2
node=${3:-${NODE:-node}}
for file in gpu.html rmgui-gpu.js rmgui-gpu.wasm; do
    test -s "$site/$file" || { echo "FAIL missing $site/$file" >&2; exit 1; }
done
root=/tmp/GpuMesh
mkdir -p "$root"
work=$(mktemp -d "$root/web.XXXXXX")
server=
cleanup() {
    if [ -n "$server" ]; then
        kill "$server" 2>/dev/null || :
        wait "$server" 2>/dev/null || :
    fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP

"$node" -e '
const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
const root = process.argv[1];
const types = {".html":"text/html", ".js":"text/javascript", ".wasm":"application/wasm", ".data":"application/octet-stream"};
const server = http.createServer((request, response) => {
  const pathname = decodeURIComponent(new URL(request.url, "http://localhost").pathname);
  const file = path.resolve(root, "." + pathname);
  if (!file.startsWith(root + path.sep)) { response.writeHead(403).end(); return; }
  fs.readFile(file, (error, bytes) => {
    if (error) { response.writeHead(404).end(); return; }
    response.writeHead(200, {"Content-Type": types[path.extname(file)] || "application/octet-stream"});
    response.end(bytes);
  });
});
server.listen(0, "127.0.0.1", () => fs.writeFileSync(process.argv[2], String(server.address().port)));
' "$site" "$work/port" > "$work/server.txt" 2>&1 &
server=$!
attempt=0
while [ ! -s "$work/port" ]; do
    attempt=$((attempt + 1))
    if [ "$attempt" -ge 100 ] || ! kill -0 "$server" 2>/dev/null; then
        cat "$work/server.txt"
        echo 'FAIL screenshot HTTP server did not start' >&2
        exit 1
    fi
    sleep 0.1
done
port=$(cat "$work/port")

for scenario in default bell orb; do
    if ! timeout 180 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
        --user-data-dir="$work/profile-$scenario" --no-first-run --no-default-browser-check \
        --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader \
        --hide-scrollbars --force-device-scale-factor=1 --window-size=1000,760 \
        --run-all-compositor-stages-before-draw --virtual-time-budget=15000 \
        --screenshot="$root/web-$scenario.png" --dump-dom \
        "http://127.0.0.1:$port/gpu.html?capture=$scenario" \
        > "$work/$scenario.html" 2> "$work/$scenario.txt"; then
        cat "$work/$scenario.txt"
        echo "FAIL Chromium capture $scenario; artifacts $work" >&2
        exit 1
    fi
    receipt=$(grep 'id="rmgui-gpu-receipt"' "$work/$scenario.html" || :)
    for expected in 'data-state="ready"' 'data-errors="0"' 'data-frame="180"' 'data-count="12"'; do
        if ! printf '%s\n' "$receipt" | grep -q "$expected"; then
            cat "$work/$scenario.html" "$work/$scenario.txt"
            echo "FAIL $scenario lacks $expected; artifacts $work" >&2
            exit 1
        fi
    done
    case $scenario in
        default) expected='data-hover="-1"'; activity='data-activity="0.000000"' ;;
        bell) expected='data-hover="2"'; activity='data-activity="0.000000"' ;;
        orb) expected='data-hover="0"'; activity='data-activity="1.000000"' ;;
    esac
    if ! printf '%s\n' "$receipt" | grep -q "$expected" ||
        ! printf '%s\n' "$receipt" | grep -q "$activity"; then
        cat "$work/$scenario.html"
        echo "FAIL $scenario hover/motion receipt; artifacts $work" >&2
        exit 1
    fi
    test -s "$root/web-$scenario.png"
    printf 'PASS %s: no console errors; screenshot %s/web-%s.png\n' "$scenario" "$root" "$scenario"
done

if ! timeout 60 "$browser" --headless --no-sandbox --disable-dev-shm-usage \
    --user-data-dir="$work/profile-unavailable" --no-first-run --no-default-browser-check \
    --disable-webgl --virtual-time-budget=3000 --dump-dom \
    "http://127.0.0.1:$port/gpu.html" > "$work/unavailable.html" 2> "$work/unavailable.txt"; then
    cat "$work/unavailable.txt"
    exit 1
fi
fallback=$(grep '<div id="rmgui-gpu-error"' "$work/unavailable.html")
receipt=$(grep '<output id="rmgui-gpu-receipt"' "$work/unavailable.html")
if ! printf '%s\n' "$fallback" | grep -q 'WebGL2 is unavailable. Enable WebGL2' ||
    printf '%s\n' "$fallback" | grep -Eq 'hidden|WebAssembly stopped:' ||
    ! printf '%s\n' "$receipt" | grep -q 'data-state="failed"' ||
    ! printf '%s\n' "$receipt" | grep -q 'data-errors="1"'; then
    cat "$work/unavailable.html" "$work/unavailable.txt"
    echo "FAIL WebGL2 unavailable message; artifacts $work" >&2
    exit 1
fi
printf 'PASS WebGL2 unavailable: visible message, no wasm abort\n'
printf 'GPU browser evidence: %s (SwiftShader, not hardware)\n' "$work"
