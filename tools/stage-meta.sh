#!/bin/sh
# stage-meta.sh — writes what travels with one target's archives besides the
# archives and headers: the license notices of everything compiled into them
# and a plain-text label naming the target, the toolchain and the flags a
# consumer must use.
#
#   <dir>/licenses/LICENSE                  RMGui (BSD-3-Clause), verbatim
#   <dir>/licenses/ckdl-COPYING             ckdl (MIT), in libckdl.a, verbatim
#   <dir>/licenses/stb_truetype-LICENSE     stb_truetype (MIT or public
#                                           domain), in librmgui.a; the
#                                           license block of the header
#   <dir>/licenses/stb_image-LICENSE        stb_image (MIT or public domain),
#                                           in librmgui.a; the license block
#                                           of the header
#   <dir>/licenses/unicode-LICENSE.txt     Unicode data (Unicode License V3),
#                                           in bidi, verbatim
#   <dir>/rmgui.target                      key=value lines, see below
#
# usage: stage-meta.sh <dir> <target> <cc> <compile flags> [<link flags>]
set -eu

[ "$#" -ge 4 ] || {
    echo "usage: stage-meta.sh <dir> <target> <cc> <cflags> [<link flags>]" >&2
    exit 2
}
dir=$1
target=$2
cc=$3
cflags=$4
link_flags=${5:-}
sokol_shader=${RMGUI_GPU_SHADER:-}
if [ -z "$sokol_shader" ]; then
    case $target in
        macos-arm64) sokol_shader=410_300es ;;
        *) sokol_shader=430_300es ;;
    esac
fi
case $sokol_shader in
    430_300es|410_300es) ;;
    *) echo "stage-meta: unsupported Sokol shader '$sokol_shader'" >&2; exit 1 ;;
esac
sokol_header=rmgui/gpu/sokol/gpu_sokol_glsl$sokol_shader.h
sokol_shader_languages=$(sed -n \
    's/^static const uint8_t .*_vs_source_\([a-z0-9_]*\)\[.*/\1/p' \
    "$sokol_header" | paste -sd, -)
[ -n "$sokol_shader_languages" ] ||
    { echo "stage-meta: no shader languages in $sokol_header" >&2; exit 1; }
sokol_gfx_sha256=$(sha256sum vendor/sokol/sokol_gfx.h | cut -d ' ' -f 1)
native_gpu=${RMGUI_NATIVE_GPU:-1}
case $native_gpu in
    0|1) ;;
    *) echo 'stage-meta: RMGUI_NATIVE_GPU must be 0 or 1' >&2; exit 1 ;;
esac
native_shader_programs=0
native_shader_languages=none
if [ "$native_gpu" -eq 1 ]; then
    native_shader_programs=$(awk '$1 == "@program" { count++ } END { print count+0 }' \
        rmgui/gpu/native/native_programs.glsl)
    if [ "$native_shader_programs" -gt 0 ]; then
        native_shader_languages=glsl330,glsl300es,hlsl5,metal_macos
    fi
fi

field() {
    value=$(sed -n "s/^#define $1 *\\(.*\\)\$/\\1/p" rmgui/rmgui.h | tr -d '"')
    [ -n "$value" ] || { echo "stage-meta: rmgui/rmgui.h defines no $1" >&2; exit 1; }
    printf '%s\n' "$value"
}
version=$(field RMGUI_VERSION_STRING)
abi=$(field RMGUI_ABI_VERSION)
# shellcheck disable=SC2086
toolchain=$($cc --version | sed -n 1p)
[ -n "$toolchain" ] || { echo "stage-meta: $cc --version printed nothing" >&2; exit 1; }

mkdir -p "$dir/licenses"
cp LICENSE "$dir/licenses/LICENSE"
cp vendor/ckdl/COPYING "$dir/licenses/ckdl-COPYING"
cp assets/unicode/UNICODE-LICENSE.txt "$dir/licenses/unicode-LICENSE.txt"
sed -n '/^This software is available under 2 licenses/,$p' \
    vendor/stb/stb_truetype.h | sed '$d' > "$dir/licenses/stb_truetype-LICENSE"
[ -s "$dir/licenses/stb_truetype-LICENSE" ] ||
    { echo "stage-meta: no license block found in vendor/stb/stb_truetype.h" >&2; exit 1; }
sed -n '/^This software is available under 2 licenses/,$p' \
    vendor/stb/stb_image.h | sed '$d' > "$dir/licenses/stb_image-LICENSE"
[ -s "$dir/licenses/stb_image-LICENSE" ] ||
    { echo "stage-meta: no license block found in vendor/stb/stb_image.h" >&2; exit 1; }
sed -n '/^    zlib\/libpng license$/,/^\*\//p' vendor/sokol/sokol_gfx.h |
    sed '$d; s/^    //' > "$dir/licenses/sokol_gfx-LICENSE"
[ -s "$dir/licenses/sokol_gfx-LICENSE" ] ||
    { echo "stage-meta: no license block found in vendor/sokol/sokol_gfx.h" >&2; exit 1; }

cat > "$dir/rmgui.target" <<EOF
name=rmgui
version=$version
abi=$abi
target=$target
toolchain=$toolchain
language=C11
compile_flags=$cflags
include=include
headers=include/rmgui/rmgui.h
libraries=librmgui.a libckdl.a -lm
consumer_link_flags=$link_flags
licenses=licenses/LICENSE licenses/ckdl-COPYING licenses/stb_truetype-LICENSE licenses/stb_image-LICENSE licenses/sokol_gfx-LICENSE licenses/unicode-LICENSE.txt
sokol_gfx_commit=8c2732dc1d9cfbe98d52fd647c75938c5e226bbe
sokol_gfx_sha256=$sokol_gfx_sha256
sokol_shader=glsl$sokol_shader
sokol_shader_languages=$sokol_shader_languages
native_gpu=$native_gpu
native_shader_programs=$native_shader_programs
native_shader_languages=$native_shader_languages
EOF
