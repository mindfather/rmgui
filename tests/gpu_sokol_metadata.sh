#!/bin/sh
set -eu

cc=${1:-cc}
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-sokol-metadata.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
for variant in 430_300es 410_300es; do
    glsl=${variant%%_*}
    for target in native wasm wasm-eh windows-x86_64 macos-arm64 native-san; do
        for native_gpu in 0 1; do
            dir=$work/$variant/$target/$native_gpu
            RMGUI_GPU_SHADER=$variant RMGUI_NATIVE_GPU=$native_gpu \
                sh tools/stage-meta.sh "$dir" "$target" "$cc" \
                '-std=c11 -Wall -Wextra -Werror -pedantic'
            grep -qx "sokol_shader=glsl$variant" "$dir/rmgui.target"
            grep -qx "sokol_shader_languages=glsl$glsl,glsl300es,hlsl5,metal_macos" \
                "$dir/rmgui.target"
            grep -qx "native_gpu=$native_gpu" "$dir/rmgui.target"
            programs=0
            languages=none
            if [ "$native_gpu" -eq 1 ]; then
                programs=$(awk '$1 == "@program" { count++ } END { print count+0 }' \
                    rmgui/gpu/native/native_programs.glsl)
                if [ "$programs" -gt 0 ]; then
                    languages=glsl330,glsl300es,hlsl5,metal_macos
                fi
            fi
            grep -qx "native_shader_programs=$programs" "$dir/rmgui.target"
            grep -qx "native_shader_languages=$languages" "$dir/rmgui.target"
        done
    done
done
echo 'PASS shader-language metadata: both header variants, six targets, native on/off'
