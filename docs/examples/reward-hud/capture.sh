#!/bin/sh
set -eu

if [ "$#" -ne 3 ]; then
    printf 'Usage: sh %s NATIVE_PACKAGE FONT OUTPUT.gif\n' "$0" >&2
    exit 2
fi
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
mkdir "$tmp/frames"
sh "$here/build.sh" "$1" "$tmp/reward-hud"
"$tmp/reward-hud" "$2" "$here/reward.trace" 1 7 "$tmp/frames"
# The trace narrows the window after switching to Relay. Pad the movie's
# right edge with that face's background so the GIF stays 600 x 300.
magick -delay 4 "$tmp"/frames/*.ppm -background '#211713' \
    -gravity West -extent 600x300 -strip -colors 128 -loop 1 \
    -layers Optimize "$3"
