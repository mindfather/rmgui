#!/bin/sh
set -eu
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
shdc=${SOKOL_SHDC:-build/tools/sokol-shdc}
expected=f227db5b282dcaa8085796ba83cda217d3114cf34913ca6ba4b0103f25ccc779
actual=$(sha256sum "$shdc")
actual=${actual%% *}
[ "$actual" = "$expected" ] || { echo "FAIL shader compiler SHA256: $actual" >&2; exit 1; }
mkdir -p /tmp/FxGradShadow
out=$(mktemp -d /tmp/FxGradShadow/shaders.XXXXXX)
trap 'rm -rf "$out"' EXIT HUP INT TERM
for family in gradient rounded layer_shadow; do
    for glsl in 430 410; do
        case "$family" in
            gradient) module=rmgui_gradient; descriptor=rmgui_gradient_gradient_shader_desc ;;
            rounded) module=rmgui_fx_rounded; descriptor=rmgui_fx_rounded_rounded_shader_desc ;;
            layer_shadow) module=rmgui_layer_shadow${glsl}; descriptor=${module}_layer_shadow_shader_desc ;;
        esac
        header=gpu_replay_fx_${family}_glsl${glsl}_300es.h
        "$shdc" -i "rmgui/gpu/gpu_replay_fx_${family}.glsl" -o "$out/$header" \
            -l "glsl${glsl}:glsl300es:hlsl4:metal_macos" -m "$module" --no-log-cmdline
        diff -u "rmgui/gpu/$header" "$out/$header"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
            -isystem vendor/sokol -I"$out" \
            "-DRMGUI_GPU_SHADER_HEADER=\"$header\"" \
            "-DRMGUI_GPU_SHADER_DESC=$descriptor" \
            tests/gpu_sokol_shaders.c -o "$out/metadata"
        "$out/metadata"
    done
done
