#!/bin/sh
set -eu
if [ "$#" -ne 2 ]; then
    echo 'usage: target_record_showcase.sh native|san <prebuilt-driver>' >&2
    exit 2
fi
mode=$1
driver=$2
case "$mode" in
    native|san) ;;
    *) echo 'mode must be native or san' >&2; exit 2 ;;
esac
out=$(mktemp -d "${TMPDIR:-/tmp}/record-showcase.XXXXXX")
trap 'rm -rf "$out"' EXIT HUP INT TERM
status=0
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
    TARGET_RECORD_ARTIFACTS="$out" "$driver" > "$out/stdout" 2> "$out/stderr" || status=$?
cat "$out/stdout"
cat "$out/stderr" >&2
if [ "$status" -ne 0 ]; then
    printf 'showcase target mode=%s verdict=FAIL exit=%d\n' "$mode" "$status" >&2
    exit "$status"
fi
printf 'showcase target mode=%s verdict=PASS\n' "$mode"
