#!/bin/sh
# longjmp.sh — which setjmp/longjmp lowering a linked emscripten module got.
#
# The library's one setjmp site is rmgui_font_owner_next. Under emscripten's
# default lowering every call there that may longjmp goes through a JS
# invoke_* stub, which a JSPI (stack-switching) host cannot suspend across;
# the wasm-eh profile lowers it to wasm exception handling and the glue
# carries no invoke_* stub at all. The module inspected must be one that
# links and runs that site — the check targets use test-owner, whose run
# proves the longjmp is taken — or an absent stub proves nothing. So the
# label on each wasm archive is checked on a module actually linked from it:
#   js    the glue defines invoke_* stubs (default wasm archive)
#   wasm  the glue defines none (wasm-eh archive; JSPI-compatible)
#
# usage: longjmp.sh <module.js> js|wasm
set -eu

[ "$#" -eq 2 ] || { echo "usage: longjmp.sh <module.js> js|wasm" >&2; exit 2; }
stubs=$(grep -c 'function invoke_[a-z]' "$1" || true)
case $2 in
    js)
        [ "$stubs" -gt 0 ] || {
            echo "longjmp: FAIL $1 has no invoke_* stub; the default wasm archive is labelled JS-lowered" >&2
            exit 1
        } ;;
    wasm)
        [ "$stubs" -eq 0 ] || {
            echo "longjmp: FAIL $1 still carries $stubs line(s) of invoke_* JS stubs; not JSPI-compatible" >&2
            exit 1
        } ;;
    *) echo "usage: longjmp.sh <module.js> js|wasm" >&2; exit 2 ;;
esac
printf 'longjmp: %s lowers setjmp/longjmp through %s (%s invoke_* stub line(s)) PASS\n' \
    "$1" "$2" "$stubs"
