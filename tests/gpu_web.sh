#!/bin/sh
# Differential browser gate; inputs must already be built by the caller.
# Each run writes one ${TMPDIR:-/tmp}/show-replay/run-* directory: compact logs, failure
# receipts/canvases, selected screenshots and <=4 contact sheets; Chromium
# profiles are removed at exit. GPU parity uses the shared per-class
# tolerance table also used by the native replay tests.
set -eu
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo 'usage: gpu_web.sh <built-web-directory> <chromium> [node]' >&2
    exit 2
fi
site=$(realpath "$1")
tests=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
for file in index.html gpu.html rmgui.js rmgui-showcase.js rmgui-showcase.wasm rmgui-gpu.js rmgui-gpu.wasm; do
    test -s "$site/$file" || { echo "FAIL missing $site/$file" >&2; exit 1; }
done
exec "${3:-${NODE:-node}}" "$tests/gpu_showcase.cjs" "$site" "$2" \
    "$tests/../showcase/rmgui_showcase.h" "$tests/gpu_replay_tolerances.h"
