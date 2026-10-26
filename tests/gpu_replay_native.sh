#!/bin/sh
set -eu

[ "$#" -eq 2 ] || { echo 'usage: gpu_replay_native.sh <d3d11|metal> <compiler>' >&2; exit 2; }
backend=$1
cc=$2
case $backend in
    d3d11) define=SOKOL_D3D11 ;;
    metal) define=SOKOL_METAL ;;
    *) echo "gpu-replay-native: unsupported backend '$backend'" >&2; exit 2 ;;
esac
command -v "$cc" >/dev/null 2>&1 || {
    echo "gpu-replay-native: required $backend compiler not found: $cc" >&2
    exit 1
}
mkdir -p /tmp/gpu-integ
work=$(mktemp -d /tmp/gpu-integ/cross.XXXXXX)
trap 'rm -rf "$work"' EXIT HUP INT TERM
units='gpu_replay native_resources native_atlas gpu_replay_encode gpu_replay_registry'
if [ "${RMGUI_NATIVE_GPU:-1}" -eq 1 ]; then
    units="$units native_gpu native_registry native_frame native_batch native_backend native_geometry"
    units="$units native_text native_gradient native_image native_sprites"
fi
for unit in $units; do
    "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -D"$define" \
        -isystem vendor/sokol -Irmgui/gpu -Irmgui/core -Irmgui/effects \
        -c "rmgui/gpu/$unit.c" -o "$work/$unit.o"
done
for glsl in 430 410; do
    "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -D"$define" \
        -isystem vendor/sokol -Irmgui/gpu -Irmgui/core -Irmgui/effects \
        "-DRMGUI_GPU_REPLAY_SHADER_HEADER=\"gpu_replay_glsl${glsl}_300es.h\"" \
        "-DRMGUI_GPU_REPLAY_SHADER_DESC=rmgui_replay${glsl}_replay_shader_desc" \
        -c rmgui/gpu/gpu_replay_backend.c -o "$work/backend-$glsl.o"
    echo "PASS replay $backend glsl${glsl}_300es: all core units and generated shader descriptor compiled; not linked or executed"
done
