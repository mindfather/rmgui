#!/bin/sh
set -eu
rmgui_cppflags=$(make -s --no-print-directory print-include-flags)

[ "$#" -eq 2 ] || { echo 'usage: gpu_sokol_native.sh <d3d11|metal> <compiler>' >&2; exit 2; }
backend=$1
cc=$2
case $backend in
    d3d11) define=SOKOL_D3D11 ;;
    metal) define=SOKOL_METAL ;;
    *) echo "gpu-sokol-native: unsupported backend '$backend'" >&2; exit 2 ;;
esac
command -v "$cc" >/dev/null 2>&1 || {
    echo "gpu-sokol-native: required $backend compiler not found: $cc" >&2
    exit 1
}
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-sokol-$backend.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
cat > "$work/provider.c" <<'EOF'
#define SOKOL_IMPL
#include <sokol_gfx.h>
int main(void) { return (int)sg_query_backend(); }
EOF
for glsl in 430 410; do
    "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -D"$define" \
        -isystem vendor/sokol $rmgui_cppflags \
        "-DRMGUI_GPU_SHADER_HEADER=\"gpu_sokol_glsl${glsl}_300es.h\"" \
        "-DRMGUI_GPU_SHADER_DESC=rmgui_gpu${glsl}_quad_shader_desc" \
        -c rmgui/gpu/sokol/gpu_sokol.c -o "$work/gpu-$glsl.o"
done
"$cc" -std=c11 -Wall -Wextra -Werror -pedantic $rmgui_cppflags \
    -c rmgui/core/geom.c -o "$work/geom.o"
case $backend in
    d3d11)
        "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -D"$define" \
            -isystem vendor/sokol -c "$work/provider.c" -o "$work/provider.o"
        for glsl in 430 410; do
            "$cc" "$work/gpu-$glsl.o" "$work/provider.o" "$work/geom.o" \
                -ld3d11 -o "$work/native-$glsl.exe"
            echo "PASS D3D11 glsl${glsl}_300es: linked PE image; not executed"
        done
        ;;
    metal)
        "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -x objective-c -D"$define" \
            -isystem vendor/sokol -c "$work/provider.c" -o "$work/provider.o"
        echo 'PASS Metal glsl430_300es + glsl410_300es: compiled; Metal link needs the Darwin compiler-rt, not provided'
        ;;
esac
