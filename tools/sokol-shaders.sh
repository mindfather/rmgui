#!/bin/sh
set -eu

case ${1-} in
    '') check=0 ;;
    --check) check=1 ;;
    *) echo 'usage: sokol-shaders.sh [--check]' >&2; exit 2 ;;
esac
[ "$#" -le 1 ] || { echo 'usage: sokol-shaders.sh [--check]' >&2; exit 2; }
cd "$(dirname "$0")/.."
shdc=${SOKOL_SHDC:-build/tools/sokol-shdc}
expected=f227db5b282dcaa8085796ba83cda217d3114cf34913ca6ba4b0103f25ccc779
actual=$(sha256sum "$shdc")
actual=${actual%% *}
[ "$actual" = "$expected" ] || { echo "sokol-shaders: compiler SHA256 differs: $actual" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-sokol-shaders.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
for glsl in 430 410; do
    header=gpu_sokol_glsl${glsl}_300es.h
    "$shdc" -i rmgui/gpu/gpu_sokol.glsl -o "$work/$header" \
        -l "glsl${glsl}:glsl300es:hlsl5:metal_macos" -m "rmgui_gpu${glsl}" --no-log-cmdline
    if [ "$check" -eq 1 ]; then
        diff -u "rmgui/gpu/$header" "$work/$header"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
            -isystem vendor/sokol -I"$work" \
            "-DRMGUI_GPU_SHADER_HEADER=\"$header\"" \
            "-DRMGUI_GPU_SHADER_DESC=rmgui_gpu${glsl}_quad_shader_desc" \
            tests/gpu_sokol_shaders.c -o "$work/check-$glsl"
        "$work/check-$glsl"
    else
        cp "$work/$header" "rmgui/gpu/$header"
    fi
done
if cmp -s "$work/gpu_sokol_glsl430_300es.h" "$work/gpu_sokol_glsl410_300es.h"; then
    echo 'sokol-shaders: variants are identical' >&2
    exit 1
fi
if grep -q 'version 410' "$work/gpu_sokol_glsl430_300es.h" ||
   grep -q 'version 430' "$work/gpu_sokol_glsl410_300es.h"; then
    echo 'sokol-shaders: mixed desktop variants' >&2
    exit 1
fi
echo 'sokol-shaders: pinned compiler, distinct desktop variants, four language payloads, generated headers PASS'
