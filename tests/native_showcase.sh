#!/bin/sh
# Native browser gate: CPU page against gpu.html?mode=native, every declared
# page at 100% and 200% DPR, frozen J comparator (native_metrics.cjs) over
# host reference provenance, recorded-stream controls 1/3/4, and declared
# EXPECTED-REFUSED frames reported separately. SwiftShader software only.
# Inputs must already be built by the caller.
set -eu
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo 'usage: native_showcase.sh <built-web-directory> <chromium> [node]' >&2
    exit 2
fi
site=$(realpath "$1")
tests=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
for file in index.html gpu.html rmgui.js rmgui-showcase.js rmgui-showcase.wasm rmgui-gpu.js rmgui-gpu.wasm; do
    test -s "$site/$file" || { echo "FAIL missing $site/$file" >&2; exit 1; }
done
exec "${3:-${NODE:-node}}" "$tests/gpu_showcase.cjs" "$site" "$2" \
    "$tests/../showcase/rmgui_showcase.h" "$tests/gpu_replay_tolerances.h" --native
