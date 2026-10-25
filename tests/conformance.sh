#!/bin/sh
# conformance.sh — runs the conformance harness (tests/conformance/) for one
# target against two declarations, checks T1/T2/T3/T9/T10 inside the harness
# and T5 across processes here.
#
#   1. the builtin declaration must pass, and its sheet must cover every one of
#      the 2^N state sets of the N flags the installed style.h declares;
#   2. a second process rendering the same declaration must write the same
#      sheet bytes (T5); the digest is reported, never pinned;
#   3. the authored KDL fixture, decoded and installed through the library's
#      own codec, must pass too and must render different bytes than the
#      builtin, or passing twice proves nothing.
#
# Every receipt is also written with its target token and output directory
# normalised (receipt-<run>.logical), so two targets' runs can be compared.
#
# usage: conformance.sh <out-dir> <installed style.h> <font.ttf>
#                       <style.kdl> <runner>...
set -eu

[ "$#" -ge 5 ] || {
    echo "usage: conformance.sh <out-dir> <style.h> <font.ttf> <style.kdl> <runner>..." >&2
    exit 2
}
out=$1
style_header=$2
font=$3
fixture=$4
shift 4
runner=$*

fail() {
    echo "conformance: FAIL ($*)" >&2
    exit 1
}

[ -f "$fixture" ] || fail "missing declaration fixture: $fixture"
rm -rf "$out"
mkdir -p "$out"


# run <name> <harness arguments>...: receipt-<name>.txt and .logical
run() {
    name=$1
    shift
    # shellcheck disable=SC2086
    if ! $runner --font "$font" "$@" > "$out/receipt-$name.txt"; then
        cat "$out/receipt-$name.txt"
        return 1
    fi
    gzip -n "$out/sheet-$name.raw" || return 1
    sed -e 's/target=[a-z]*/target=<target>/' -e "s|$out/|<out>/|g" \
        "$out/receipt-$name.txt" > "$out/receipt-$name.logical"
}

run builtin --samples --sheet "$out/sheet-builtin.raw" ||
    fail "builtin declaration conformance"
grep '^rmgui-conformance: \(T[0-9]\|PASS\)' "$out/receipt-builtin.txt"

flag_count=$(sed -n 's/^#define RMGUI_STYLE_STATE_FLAG_COUNT *\([0-9]*\)u*$/\1/p' \
    "$style_header")
[ -n "$flag_count" ] ||
    fail "could not read RMGUI_STYLE_STATE_FLAG_COUNT out of $style_header"
state_sets=$((1 << flag_count))
grep -q "state_sets=$state_sets\$" "$out/receipt-builtin.txt" ||
    fail "the sheet does not cover all $state_sets sets of the $flag_count declared state flags"

run builtin-again --sheet "$out/sheet-builtin-again.raw" ||
    fail "second builtin run"
cmp -s "$out/sheet-builtin.raw.gz" "$out/sheet-builtin-again.raw.gz" ||
    fail "T5 two processes rendering the same declaration produced different sheets"

run fixture --style "$fixture" --sheet "$out/sheet-fixture.raw" ||
    fail "installed-declaration conformance (expectations must re-derive, not pin builtin values)"
grep '^rmgui-conformance: \(T[0-9]\|PASS\)' "$out/receipt-fixture.txt"
if cmp -s "$out/sheet-builtin.raw.gz" "$out/sheet-fixture.raw.gz"; then
    fail "the fixture declaration rendered the same bytes as the builtin one"
fi

printf 'conformance: PASS %s state sets; builtin sheet sha256 %s stable across two processes; fixture sheet sha256 %s distinct\n' \
    "$state_sets" \
    "$(gzip -cd "$out/sheet-builtin.raw.gz" | sha256sum | cut -d' ' -f1)" \
    "$(gzip -cd "$out/sheet-fixture.raw.gz" | sha256sum | cut -d' ' -f1)"
