#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    printf 'Usage: sh %s EXTRACTED_WASM_PACKAGE OUTPUT_DIR\n' "$0" >&2
    exit 2
fi
package=$1
out=$2
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
mkdir -p -- "$out"
"${EMCC:-emcc}" -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
    -I"$package/include" "$here/browser.c" "$here/hud.c" \
    "$here/paint.c" "$here/faces.c" "$package/librmgui.a" \
    "$package/libckdl.a" -lm --no-entry -sMODULARIZE -sEXPORT_ES6 \
    -sENVIRONMENT=web -sFILESYSTEM=0 -sEXPORTED_FUNCTIONS=_malloc \
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP32 -o "$out/reward.mjs"
cp "$here/browser.mjs" "$out/"
