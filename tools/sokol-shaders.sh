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
for module in sokol mesh replay cloud_orb; do
    case $module in
        sokol) namespace=rmgui_gpu; program=quad ;;
        mesh) namespace=rmgui_gpu_mesh; program=mesh ;;
        replay) namespace=rmgui_replay; program=replay ;;
        cloud_orb) namespace=rmgui_gpu_cloud_orb; program=orb ;;
    esac
    for glsl in 430 410; do
        header=gpu_${module}_glsl${glsl}_300es.h
        "$shdc" -i "rmgui/gpu/gpu_${module}.glsl" -o "$work/$header" \
            -l "glsl${glsl}:glsl300es:hlsl5:metal_macos" \
            -m "${namespace}${glsl}" --no-log-cmdline
        if [ "$check" -eq 1 ]; then
            diff -u "rmgui/gpu/$header" "$work/$header"
            "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
                -isystem vendor/sokol -I"$work" \
                "-DRMGUI_GPU_SHADER_HEADER=\"$header\"" \
                "-DRMGUI_GPU_SHADER_DESC=${namespace}${glsl}_${program}_shader_desc" \
                tests/gpu_sokol_shaders.c -o "$work/check-${module}-${glsl}"
            "$work/check-${module}-${glsl}"
        else
            cp "$work/$header" "rmgui/gpu/$header"
        fi
    done
    if cmp -s "$work/gpu_${module}_glsl430_300es.h" "$work/gpu_${module}_glsl410_300es.h"; then
        echo "sokol-shaders: $module variants are identical" >&2
        exit 1
    fi
    if grep -q 'version 410' "$work/gpu_${module}_glsl430_300es.h" ||
       grep -q 'version 430' "$work/gpu_${module}_glsl410_300es.h"; then
        echo "sokol-shaders: $module mixed desktop variants" >&2
        exit 1
    fi
done

# Only declared native programs produce payloads; the refusing skeleton has none.
native_input=rmgui/gpu/native_programs.glsl
native_programs=$(awk '$1 == "@program" { print $2 }' "$native_input")
if [ -n "$native_programs" ]; then
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
        tools/native_shader330.c -o "$work/native-shader330"
    for glsl in 430 410; do
        header=native_programs_glsl${glsl}_300es.h
        "$shdc" -i "$native_input" -o "$work/$header" \
            -l "glsl${glsl}:glsl300es:hlsl5:metal_macos" \
            -m "rmgui_native${glsl}" --no-log-cmdline
        if [ "$check" -eq 1 ]; then
            diff -u "rmgui/gpu/$header" "$work/$header"
            for program in $native_programs; do
                "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
                    -isystem vendor/sokol -I"$work" \
                    "-DRMGUI_GPU_SHADER_HEADER=\"$header\"" \
                    "-DRMGUI_GPU_SHADER_DESC=rmgui_native${glsl}_${program}_shader_desc" \
                    tests/gpu_sokol_shaders.c -o "$work/check-native-${program}-${glsl}"
                "$work/check-native-${program}-${glsl}"
            done
        else
            cp "$work/$header" "rmgui/gpu/$header"
        fi
    done
    "$work/native-shader330" "$work/native_programs_glsl410_300es.h" \
        "$work/native_programs_glsl330.h"
    if [ "$check" -eq 1 ]; then
        diff -u rmgui/gpu/native_programs_glsl330.h "$work/native_programs_glsl330.h"
    else
        cp "$work/native_programs_glsl330.h" rmgui/gpu/native_programs_glsl330.h
    fi
else
    echo 'sokol-shaders: native inventory has zero active programs; no shader payloads'
fi
echo 'sokol-shaders: pinned compiler, distinct desktop variants, four language payloads, generated headers PASS'
