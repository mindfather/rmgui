#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    printf 'Usage: sh %s EXTRACTED_WASM_PACKAGE OUTPUT_DIR\n' "$0" >&2
    exit 2
fi
package=$1
out=$2
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
root=$(CDPATH= cd "$here/../../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

awk -v directory="$tmp" -f "$root/docs/examples/snippets.awk" \
    "$root/docs/guides/first-examples.md"
mkdir -p -- "$out"
exports=_malloc,_free,_specimen_web_font,_specimen_web_paint,_specimen_web_input
exports=$exports,_specimen_web_article
exports=$exports,_specimen_web_slider_value,_specimen_web_chart_index,_specimen_web_chart_value
exports=$exports,_specimen_web_code_create,_specimen_web_code_size,_specimen_web_code_paint
exports=$exports,_specimen_web_code_input,_specimen_web_code_vertical_bar,_specimen_web_code_copy
"${EMCC:-emcc}" -std=c11 -Oz -Wall -Wextra -Werror -pedantic \
    -I"$package/include" -I"$tmp" "$here/browser.c" "$here/paint.c" \
    "$package/librmgui.a" "$package/libckdl.a" -lm --no-entry \
    -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web -sFILESYSTEM=0 \
    -sMALLOC=emmalloc -sALLOW_MEMORY_GROWTH=1 \
    -sEXPORTED_FUNCTIONS="$exports" \
    -sEXPORTED_RUNTIME_METHODS=HEAPU8 -o "$out/specimens.mjs"

fonts=$root/assets/fonts
for name in NotoSans-Regular.ttf NotoSans-Bold.ttf NotoSans-Italic.ttf \
            NotoSansMono-Regular.ttf; do
    unicodes=U+0020-007E
    if [ "$name" = NotoSans-Regular.ttf ]; then
        unicodes=$unicodes,U+00B7,U+2013-2014,U+2019,U+2022,U+2190-2193
    elif [ "$name" = NotoSans-Italic.ttf ]; then
        unicodes=$unicodes,U+00B7
    fi
    python3 -m fontTools.subset "$fonts/$name" --output-file="$out/$name" \
        --unicodes="$unicodes" --layout-features=kern --no-hinting
done
cp "$here/browser.mjs" "$here/hamlet.md" "$out/"
cp -R "$package/licenses" "$out/"
cp "$fonts/OFL.txt" "$out/licenses/noto-OFL.txt"
