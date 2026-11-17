#!/bin/sh
# Usage: skin_styles.sh baseline|matrix OUT SHOWCASE [PROBE [BASELINE]]
# Raw sheets are tightly packed RGBA8. PPM evidence requires no image package.
set -eu
[ "$#" -ge 3 ] || { echo "usage: $0 baseline|matrix OUT SHOWCASE [PROBE [BASELINE]]" >&2; exit 2; }
mode=$1 out=$2 host=$3 probe=${4-} baseline=${5-}
case "$mode" in baseline) styles=none;; matrix) styles='none bevel-classic flat-hairline pixel-retro experience lion remix';;
*) echo "unknown mode: $mode" >&2; exit 2;; esac
schemes='default gruvbox-dark solarized-light catppuccin-latte'
mkdir -p "$out"
"$host" --receipt > "$out/pages.txt"
pages=$(awk '/^rmgui-showcase: target=/ { for(i=1;i<=NF;i++) if($i ~ /^pages=/) { sub(/^pages=/,"",$i); print $i; exit } }' "$out/pages.txt")
[ "$pages" = 36 ] || { echo "skin-styles: expected 36 pages, got $pages" >&2; exit 1; }
for style in $styles; do
    for scheme in $schemes; do
        page=0
        while [ "$page" -lt "$pages" ]; do
            for view in closed settings; do
                stem=$out/$style-$scheme-p$page-$view
                set -- --size 1180x760 --page "$page" --skin "$style" --scheme "$scheme"
                if [ "$view" = settings ]; then set -- "$@" --click settings --click interface-tab; fi
                "$host" "$@" --leave --advance 2000 --receipt --sheet "$stem.raw" > "$stem.txt"
                cksum "$stem.raw" > "$stem.cksum"
                if [ "$mode" = matrix ]; then
                    [ -n "$probe" ] || { echo 'matrix requires a probe executable' >&2; exit 2; }
                    if [ -n "$baseline" ] && [ "$style" = none ]; then
                        if ! cmp -s "$baseline/none-$scheme-p$page-$view.raw" "$stem.raw"; then
                            "$probe" baseline "$baseline/none-$scheme-p$page-$view.raw" "$stem.raw" \
                                "$baseline/none-$scheme-p$page-$view.txt" "$stem.txt"
                        fi
                    fi
                fi
            done
            page=$((page + 1))
        done
    done
done
if [ "$mode" = matrix ]; then
    "$probe" roles > "$out/surface-role-gates.txt"
    "$probe" art "$out" > "$out/art-gates.txt"
    "$probe" pairing > "$out/pairing-gates.txt"
    "$probe" coverage - > "$out/element-coverage.txt"
    "$probe" caption-raster "$out" > "$out/caption-raster.txt"
    "$probe" discriminate > "$out/discrimination.txt"
fi
printf 'skin-styles: %s complete: %s\n' "$mode" "$out"
