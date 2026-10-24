#!/bin/sh
set -eu

cc=${1:-cc}
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-sokol-metadata.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
for variant in 430_300es 410_300es; do
    glsl=${variant%%_*}
    for target in native windows-x86_64 macos-arm64; do
        dir=$work/$variant/$target
        RMGUI_GPU_SHADER=$variant sh tools/stage-meta.sh "$dir" "$target" "$cc" \
            '-std=c11 -Wall -Wextra -Werror -pedantic'
        grep -qx "sokol_shader=glsl$variant" "$dir/rmgui.target"
        grep -qx "sokol_shader_languages=glsl$glsl,glsl300es,hlsl5,metal_macos" \
            "$dir/rmgui.target"
    done
done
echo 'PASS shader-language metadata: both header variants independent of archive OS'
