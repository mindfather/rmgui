#!/bin/sh
set -eu
rmgui_cppflags=$(make -s --no-print-directory print-include-flags)

[ "$#" -eq 2 ] || { echo 'usage: native_backends.sh <d3d11|metal> <compiler>' >&2; exit 2; }
backend=$1
cc=$2
case $backend in
    d3d11) define=SOKOL_D3D11 ;;
    metal) define=SOKOL_METAL ;;
    *) echo "native-backends: unsupported backend '$backend'" >&2; exit 2 ;;
esac
command -v "$cc" >/dev/null 2>&1 || {
    echo "native-backends: required $backend compiler not found: $cc" >&2
    exit 1
}
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-native-backends.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
units='native_resources native_atlas'
if [ "${RMGUI_NATIVE_GPU:-1}" -eq 1 ]; then
    units="$units native_gpu native_registry native_frame native_batch native_backend native_geometry"
    units="$units native_text native_gradient native_image native_sprites native_effects native_blur native_layer"
fi
for unit in $units; do
    "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -D"$define" \
        -isystem vendor/sokol $rmgui_cppflags \
        -c "rmgui/gpu/native/$unit.c" -o "$work/$unit.o"
done
echo "PASS native $backend: all enabled native units and generated shader descriptors compiled; not linked or executed"
