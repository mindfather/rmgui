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
    awk -v guide="$guide" '
         /^## / { section = $0 }
         /^```c$/ && (guide != "rendering" ||
             section == "## Rounded geometry and shadows") {
             if (found++) exit 1; reading = 1; next
         }
         reading && /^```$/ { reading = 0; next }
         reading { print }
         END { if (found != 1 || reading) exit 1 }' \
        "$root/docs/guides/$guide.md" > "$tmp/$guide.inc"
done
awk -v directory="$tmp" -f "$root/docs/examples/snippets.awk" \
    "$root/docs/guides/first-examples.md"
awk -v dir="$tmp" '
    /^```c$/ {
        if (reading || ++count > 2) exit 1
        path = dir (count == 1 ? "/mixer.inc" : "/telemetry.inc")
        reading = 1
        next
    }
    reading && /^```$/ { close(path); reading = 0; next }
    reading { if (length($0) > 80 || /\t/) exit 1; print > path }
    END { if (count != 2 || reading) exit 1 }
' "$root/README.md"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
    -I"$package/include" -I"$tmp" "$root/docs/examples/gallery.c" \
    "$root/docs/examples/specimens/paint.c" \
    "$package/librmgui.a" "$package/libckdl.a" -lm -o "$tmp/gallery"
(
    cd "$tmp"
    fonts=$root/assets/fonts
    ./gallery "$fonts/NotoSans-Regular.ttf" "$fonts/NotoSans-Bold.ttf" \
        "$fonts/NotoSans-Italic.ttf" "$fonts/NotoSansMono-Regular.ttf" \
        "$root/docs/examples/specimens/hamlet.md"
    for name in button slider chart rich-text dock-layout rounded-face palette; do
        case $name in
            button|slider|rounded-face|palette) size=420x104 ;;
            rich-text) size=420x236 ;;
            *) size=420x156 ;;
        esac
        magick -size "$size" -depth 8 "rgba:$name.rgba" -strip "$out/$name.png"
    done
    magick -size 480x172 -depth 8 -delay 11 rgba:mixer-*.rgba \
        -strip -colors 128 -loop 0 -layers Optimize "$out/mixer.gif"
    magick -size 480x220 -depth 8 -delay 11 rgba:telemetry-*.rgba \
        -strip -colors 128 -loop 0 -layers Optimize "$out/telemetry.gif"
)
