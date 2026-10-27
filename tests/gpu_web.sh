#!/bin/sh
# Native GPU browser gate; inputs must already be built by the caller.
# Each run retains logs, receipts, canvases and contact sheets under
# ${TMPDIR:-/tmp}/show-native/run-*; Chromium profiles are removed at exit.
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
    "$tests/../showcase/rmgui_showcase.h"
