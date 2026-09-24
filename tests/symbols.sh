#!/bin/sh
# symbols.sh — every global a static archive defines lands in its consumer's
# namespace, so every one carries a library prefix (uk_ ui_ uifont_ draw_ fb_
# rmgui_). fill_rect and fill_vgrad are the public draw API and exempt. The
# vendored stb_truetype is private (internal linkage), so no stbtt_ symbol
# may appear.
#
# usage: symbols.sh <nm> <librmgui.a>
set -eu

[ "$#" -eq 2 ] || { echo "usage: symbols.sh <nm> <librmgui.a>" >&2; exit 2; }
nm=$1
archive=$2

# shellcheck disable=SC2086
listing=$($nm -g --defined-only "$archive")
defined=$(printf '%s\n' "$listing" | awk 'NF == 3 && $2 ~ /^[A-Z]$/ { print $3 }' | sort -u)
[ -n "$defined" ] || { echo "symbols: FAIL $archive defines no global symbol" >&2; exit 1; }
unprefixed=$(printf '%s\n' "$defined" | awk '
    $1 !~ /^(uk_|ui_|uifont_|draw_|fb_|rmgui_)/ &&
    $1 != "fill_rect" && $1 != "fill_vgrad" { print $1 }')
if [ -n "$unprefixed" ]; then
    printf 'symbols: FAIL unprefixed library global %s\n' $unprefixed >&2
    exit 1
fi
printf 'symbols: %s global(s) defined by %s, all library-prefixed PASS\n' \
    "$(printf '%s\n' "$defined" | wc -l | tr -d ' ')" "$archive"
