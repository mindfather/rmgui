#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
root=$PWD
cc=${CC:-cc}
mode=${MODE:-native}
case "$mode" in
    native) sanitize= ;;
    san) sanitize='-g -fsanitize=address,undefined -fno-omit-frame-pointer' ;;
    *) echo 'MODE must be native or san' >&2; exit 2 ;;
esac
mkdir -p /tmp/target-record-leg
if [ -n "${OUT:-}" ]; then
    out=$OUT
    mkdir "$out"
else
    out=$(mktemp -d /tmp/target-record-leg/showcase.XXXXXX)
fi
mkdir "$out/include" "$out/include/rmgui" "$out/objects" "$out/pages" "$out/mismatch"
for header in rmgui/rmgui.h rmgui/core/*.h rmgui/elements/*.h rmgui/effects/*.h rmgui/gpu/*.h; do
    ln -s "$root/$header" "$out/include/rmgui/${header##*/}"
done
flags="-std=c11 -Wall -Wextra -Werror -pedantic -O2 $sanitize"
includes="-I$out/include -Ishowcase -Irmgui -Irmgui/core -Irmgui/elements -Irmgui/effects -Irmgui/gpu -isystem vendor/stb -isystem vendor/ckdl/include"
"$cc" -std=c11 -Wall -Wextra -Werror -pedantic -O2 tools/bin2c.c -o "$out/bin2c"
"$out/bin2c" assets/fonts/NotoSans-Regular.ttf assets/fonts/NotoSans-Bold.ttf \
    assets/fonts/NotoSans-Italic.ttf assets/fonts/NotoSerif-Regular.ttf \
    assets/fonts/NotoSerif-Italic.ttf assets/fonts/NotoSansMono-Regular.ttf \
    assets/fonts/NotoSansMono-Bold.ttf > "$out/faces.c"
objects=
for source in rmgui/core/*.c rmgui/elements/*.c rmgui/effects/*.c \
    rmgui/gpu/draw_target*.c rmgui/gpu/target_*.c vendor/ckdl/src/*.c \
    showcase/rmgui_showcase*.c "$out/faces.c"; do
    object="$out/objects/$(printf '%s' "$source" | tr / _).o"
    printf '%s\n' "$source" >> "$out/sources.txt"
    # All inputs are repository-controlled paths without whitespace.
    # shellcheck disable=SC2086
    "$cc" $flags $includes -c "$source" -o "$object"
    objects="$objects $object"
done
wrap='-Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc'
# shellcheck disable=SC2086
"$cc" $flags $includes tests/target_record_showcase.c $objects $wrap -lm -o "$out/oracle"
# shellcheck disable=SC2086
"$cc" $flags $includes showcase/rmgui_host_cli.c $objects -lm -o "$out/cli"
if ! ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
    TARGET_RECORD_ARTIFACTS="$out/mismatch" \
    "$out/oracle" > "$out/oracle.log" 2> "$out/oracle.stderr"; then
    cat "$out/oracle.log"
    cat "$out/oracle.stderr" >&2
    printf 'ARTIFACT mode=%s path=%s mismatch=%s/mismatch\n' "$mode" "$out" "$out" >&2
    exit 1
fi
cat "$out/oracle.log"
page=0
while [ "$page" -lt 23 ]; do
    ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
        "$out/cli" --size 1180x760 --page "$page" --receipt \
        --sheet "$out/pages/$page.rgba" > "$out/pages/$page.receipt"
    page=$((page + 1))
done
printf 'ARTIFACT mode=%s path=%s driver=%s/oracle cli=%s/cli\n' "$mode" "$out" "$out" "$out"
