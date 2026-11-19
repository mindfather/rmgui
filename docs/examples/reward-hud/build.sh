#!/bin/sh
set -eu

case $#:${3:-} in
    3:--window|2:) ;;
    *) printf 'Usage: sh %s NATIVE_PACKAGE OUTPUT [--window]\n' "$0" >&2; exit 2 ;;
esac
package=$1
out=$2
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
if [ "${3:-}" = --window ]; then
    flags=$(pkg-config --cflags sdl2)
    libs=$(pkg-config --libs sdl2)
    # pkg-config produces several separate compiler arguments.
    set -- -DHUD_WINDOW $flags "$here/window.c" $libs
else
    set --
fi
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
    -I"$package/include" "$here/main.c" "$here/hud.c" "$here/paint.c" \
    "$here/faces.c" "$here/replay.c" "$@" "$package/librmgui.a" \
    "$package/libckdl.a" -lm -o "$out"
