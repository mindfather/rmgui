#!/bin/sh
# stage-meta.sh — writes what travels with one target's archives besides the
# archives and headers: the license notices of everything compiled into them
# and a plain-text label naming the target, the toolchain and the flags a
# consumer must use.
#
#   <dir>/licenses/LICENSE                  RMGui (MIT), verbatim
#   <dir>/licenses/ckdl-COPYING             ckdl (MIT), in libckdl.a, verbatim
#   <dir>/licenses/stb_truetype-LICENSE     stb_truetype (MIT or public
#                                           domain), in librmgui.a; the
#                                           license block of the header
#   <dir>/licenses/stb_image-LICENSE        stb_image (MIT or public domain),
#                                           in librmgui.a; the license block
#                                           of the header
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
sed -n '/^This software is available under 2 licenses/,$p' \
    vendor/stb/stb_truetype.h | sed '$d' > "$dir/licenses/stb_truetype-LICENSE"
[ -s "$dir/licenses/stb_truetype-LICENSE" ] ||
    { echo "stage-meta: no license block found in vendor/stb/stb_truetype.h" >&2; exit 1; }
sed -n '/^This software is available under 2 licenses/,$p' \
    vendor/stb/stb_image.h | sed '$d' > "$dir/licenses/stb_image-LICENSE"
[ -s "$dir/licenses/stb_image-LICENSE" ] ||
    { echo "stage-meta: no license block found in vendor/stb/stb_image.h" >&2; exit 1; }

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
licenses=licenses/LICENSE licenses/ckdl-COPYING licenses/stb_truetype-LICENSE licenses/stb_image-LICENSE
EOF
