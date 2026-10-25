#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo 'usage: gpu_replay_external.sh --native|--gles3' >&2; exit 2; }
case "$1" in
    --native) backend=-DSOKOL_GLCORE; libs='-lEGL -lGL -ldl -lm' ;;
    --gles3) backend=-DSOKOL_GLES3; libs='-lEGL -lGLESv2 -ldl -lm' ;;
    *) echo 'usage: gpu_replay_external.sh --native|--gles3' >&2; exit 2 ;;
esac
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
scratch="${TMPDIR:-/tmp}/show-replay"
mkdir -p "$scratch"
out=$(mktemp -d "$scratch/external.${1#--}.XXXXXX")
trap 'echo "gpu-replay-external artifacts retained: $out"' EXIT
trap 'exit 130' INT
trap 'exit 143' HUP TERM
sources=$(make --no-print-directory -s -f - <<'MAKE'
include rmgui.mk
.PHONY: external-sources
external-sources:
	@printf '%s\n' '$(filter-out rmgui/gpu/gpu_sokol.c rmgui/gpu/gpu_mesh.c rmgui/gpu/gpu_cloud_orb.c,$(RMGUI_SRCS)) $(CKDL_SRCS)'
MAKE
)
flags='-std=c11 -Wall -Wextra -Werror -pedantic -O2'
includes='-I. -Irmgui -Irmgui/core -Irmgui/effects -Irmgui/elements -Irmgui/gpu -Irmgui/mesh -isystem vendor/stb -isystem vendor/sokol -isystem vendor/ckdl/include'
shader='-DRMGUI_GPU_REPLAY_SHADER_HEADER="gpu_replay_glsl430_300es.h" -DRMGUI_GPU_REPLAY_SHADER_DESC=rmgui_replay430_replay_shader_desc'
printf '%s\n' "$flags" "$includes" "$sources" > "$out/source-manifest.txt"
run_logged() {
    log=$1
    shift
    printf 'argv:' > "$log.argv"
    printf ' %s' "$@" >> "$log.argv"
    printf '\n' >> "$log.argv"
    if "$@" > "$log" 2>&1; then cat "$log"; else
        status=$?; cat "$log" >&2; return "$status"
    fi
}
for variant in optimized sanitized; do
    sanitize=
    [ "$variant" != sanitized ] || sanitize='-g -fsanitize=address,undefined -fno-omit-frame-pointer'
    run_logged "$out/build-$variant.log" "${CC:-cc}" $flags $sanitize $backend $shader $includes \
        tests/gpu_replay_external.c $sources $libs -o "$out/$variant"
    run_logged "$out/result-$variant.log" env LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless \
        ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}" \
        UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1}" "$out/$variant"
done
