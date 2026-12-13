#!/bin/sh
# Build each extracted provider without the other providers or the source tree.
set -eu
[ "$#" -eq 2 ] || {
    echo 'usage: sh tests/package-skins.sh <extracted-skins-root> <extracted-native-pkg>' >&2
    exit 2
}
exported=$(CDPATH= cd "$1" && pwd -P)
sdk=$(CDPATH= cd "$2" && pwd -P)
sources=$(CDPATH= cd "$(dirname "$0")" && pwd -P)
work=$(mktemp -d)
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM
work=$(CDPATH= cd "$work" && pwd -P)
TMPDIR=$work
export TMPDIR
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH

for id in remix experience lion; do
    consumer="$work/$id"
    mkdir -p "$consumer/skins/$id" "$consumer/baked"
    cp "$sources/skin_source.c" "$consumer/"
    (
        cd "$exported"
        cp LICENSE README.md skin_art.h skin_source.h bake.c "$consumer/skins/"
        cp "$id/artwork.c" "$id/recipes.kdl" "$id/light.kdl" "$id/dark.kdl" \
            "$id/pack.kdl" "$consumer/skins/$id/"
    )
    (
        cd "$consumer"
        compile() {
            ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
                -DRMGUI_SKIN_AUTHORING -Iskins -I"$sdk/include" -I"$sdk/include/rmgui" \
                "skins/$id/artwork.c" "$@" "$sdk/librmgui.a" "$sdk/libckdl.a" -lm
        }
        compile skin_source.c -o skin_source
        compile skins/bake.c -o bake
        # The ordinary author path must accept edited declarations separately
        # from the style, but reject nominal mappings for a replaced tier.
        mkdir nominal
        ./bake "skins/$id/light.kdl" 100 nominal "skins/$id/recipes.kdl" > nominal/sheets.kdl
        cmp "skins/$id/recipes.kdl" nominal/recipes.kdl
        scale=137
        if ./bake "skins/$id/light.kdl" "$scale" baked "skins/$id/recipes.kdl" 2>error; then
            echo "package-skins: $id accepted a mismatched tier" >&2
            exit 1
        fi
        test ! -e baked/recipes.kdl
        ./bake "skins/$id/dark.kdl" "$scale" baked
        set -- baked/*
        [ "$#" -eq 4 ] || {
            echo "package-skins: $id: expected recipes.kdl and three RGBA sheets" >&2
            exit 1
        }
        ./skin_source "$id" "$scale"
    )
done
