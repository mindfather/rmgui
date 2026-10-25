#!/bin/sh
# usage: target_record_core.sh <core-driver> [<asan-core-driver>]
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo 'usage: target_record_core.sh <core-driver> [<asan-core-driver>]' >&2
    exit 2
fi
case $1 in /*) core=$1 ;; *) core=$PWD/$1 ;; esac
san=
if [ "$#" -eq 2 ]; then
    case $2 in /*) san=$2 ;; *) san=$PWD/$2 ;; esac
fi
# The core driver reads the repository's trusted font fixture.
cd "$(dirname "$0")/.."
ulimit -c 0
"$core"
[ -n "$san" ] || exit 0
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$san"

work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-record-core.XXXXXX")
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM
# Bound the sole diagnostic file; no core dump or frame images are retained.
ulimit -f 65536
if ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
    "$san" borrowed-uaf >"$work/borrowed-uaf.log" 2>&1; then
    echo 'FAIL: borrowed UAF negative control unexpectedly succeeded' >&2
    exit 1
fi
if ! grep -q 'ERROR: AddressSanitizer: heap-use-after-free' "$work/borrowed-uaf.log"; then
    cat "$work/borrowed-uaf.log" >&2
    echo 'FAIL: negative control did not diagnose heap-use-after-free' >&2
    exit 1
fi
printf '%s\n' 'borrowed-scratch ASan negative control PASS (expected heap-use-after-free)'
