#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    printf 'Usage: sh %s EXTRACTED_NATIVE_PACKAGE OUTPUT_DIR\n' "$0" >&2
    exit 2
fi

package=$(CDPATH= cd "$1" && pwd)
root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
mkdir -p -- "$2"
out=$(CDPATH= cd "$2" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

for guide in layout rendering styling; do
    awk '/^```c$/ { if (found++) exit 1; reading = 1; next }
         reading && /^```$/ { reading = 0; next }
         reading { print }
         END { if (found != 1 || reading) exit 1 }' \
        "$root/docs/guides/$guide.md" > "$tmp/$guide.inc"
done
awk -v directory="$tmp" -f "$root/docs/examples/snippets.awk" \
    "$root/docs/guides/first-examples.md"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
    -I"$package/include" -I"$tmp" "$root/docs/examples/gallery.c" \
    "$package/librmgui.a" "$package/libckdl.a" -lm -o "$tmp/gallery"
(
    cd "$tmp"
    fonts=$root/assets/fonts
    ./gallery "$fonts/NotoSans-Regular.ttf" "$fonts/NotoSans-Bold.ttf" \
        "$fonts/NotoSans-Italic.ttf" "$fonts/NotoSansMono-Regular.ttf"
    for name in button slider chart rich-text dock-layout rounded-face palette; do
        case $name in
            button|slider|rounded-face|palette) size=420x104 ;;
            *) size=420x156 ;;
        esac
        magick -size "$size" -depth 8 "rgba:$name.rgba" -strip "$out/$name.png"
    done
)
