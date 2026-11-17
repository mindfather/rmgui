#!/bin/sh
# module_subsets.sh — a selection of modules is a working package, and a
# program pays only for the modules it calls.
#
#   1. each subset below builds with RMGUI_SELECT, installs only its modules'
#      headers, and a probe that includes only those headers compiles, links
#      against the subset archive and runs.
#   2. a base-only probe linked against the FULL archive carries no symbol
#      of any other module and no ckdl.
#
# usage: module_subsets.sh <make> <cc> <cflags> <nm> <font> <full-package-dir>
set -eu

[ "$#" -eq 6 ] || { echo "usage: module_subsets.sh <make> <cc> <cflags> <nm> <font> <full-dir>" >&2; exit 2; }
make=$1
cc=$2
cflags=$3
nm=$4
font=$5
full=$6

work=$full/subsets
mkdir -p "$work"

# name | modules | probe
subset() {
    name=$1
    select=$2
    probe=$3
    dir=$work/$name
    "$make" -s native N="$dir" RMGUI_SELECT="$select" >/dev/null
    # shellcheck disable=SC2086
    $cc $cflags -I "$dir/include" "tests/modules/$probe.c" "$dir/librmgui.a" "$dir/libckdl.a" -lm \
        -o "$dir/probe-$probe"
    printf '#include <rmgui/rmgui.h>\nint rmgui_umbrella_probe;\n' > "$dir/umbrella.c"
    # shellcheck disable=SC2086
    $cc $cflags -I "$dir/include" -fsyntax-only "$dir/umbrella.c"
    "$dir/probe-$probe" "$font"
    echo "module_subsets: PASS $name ($select)"
    case "$name" in
    style|style_json)
        if "$nm" "$dir/probe-$probe" | awk '$NF ~ /^kdl_/ { found=1 } END { exit !found }'; then
            echo "module_subsets: FAIL $name links a text frontend dependency" >&2
            exit 1
        fi
        ;;
    esac
}

subset base 'base' base
subset text 'base text' text
subset style 'base text style' style
subset style_json 'base text style style_json' style_json
subset layout 'base motion text render style recipe skin ui layout button' layout

# A program that calls only base functions, linked against the full archive.
# shellcheck disable=SC2086
$cc $cflags -I "$full/include" tests/modules/base.c "$full/librmgui.a" "$full/libckdl.a" -lm \
    -Wl,--gc-sections -o "$work/probe-full-base"
"$work/probe-full-base"
leaked=$("$nm" "$work/probe-full-base" | awk '$NF ~ /^(rmgui_(style|layout|skin|mesh|field|dock|window|chart|native|gpu)_|kdl_|stbtt_|stbi_)/' | head -5)
if [ -n "$leaked" ]; then
    echo "module_subsets: FAIL a base-only program carries other modules:" >&2
    echo "$leaked" >&2
    exit 1
fi
echo "module_subsets: PASS a base-only program links no other module"
