#!/bin/sh
# Fail when the docs, README, guides or site pages pin a release other than the
# one in docs/site/release.env, when release.sums does not describe that
# release, or when the pinned release is newer than the library header.
# tools/pin-release.sh rewrites everything this checks.
set -eu

root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
. docs/site/release.env
version=$RMGUI_RELEASE_VERSION
short=$RMGUI_RELEASE_SHORT
abi=$RMGUI_RELEASE_ABI
status=0

for f in $RMGUI_RELEASE_FILES; do
    if [ ! -f "$f" ]; then
        printf 'release pins: %s is listed in docs/site/release.env but missing\n' "$f" >&2
        status=1
    fi
done

awk -v version="$version" -v short="$short" -v abi="$abi" '
function err(msg) { printf "release pins: %s:%d %s\n", FILENAME, FNR, msg > "/dev/stderr"; bad = 1 }
function scan(re,   rest, tok, v, tail) {
    rest = $0
    while (match(rest, re)) {
        tok = substr(rest, RSTART, RLENGTH)
        rest = substr(rest, RSTART + RLENGTH)
        if (match(tok, /[0-9]+\.[0-9]+\.[0-9]+/)) {
            v = substr(tok, RSTART, RLENGTH)
            if (v != version) err("pins " v ", not " version)
        }
        if (tok ~ /^rmgui-/) {
            tail = tok; sub(/^.*-/, "", tail)
            if (tail != short) err("names commit " tail ", not " short)
        }
    }
}
{
    if ($0 !~ /captured with/) scan("v[0-9]+\\.[0-9]+\\.[0-9]+")
    scan("rmgui-[0-9]+\\.[0-9]+\\.[0-9]+-[a-z0-9_-]+-[0-9a-f]+")
    if ($0 ~ /(Latest public release: |Download )v[0-9]/ && match($0, /\(ABI [0-9]+\)/)) {
        found = substr($0, RSTART + 5, RLENGTH - 6)
        if (found != abi) err("names ABI " found ", not " abi)
    }
}
END { exit bad }
' $RMGUI_RELEASE_FILES || status=1

for kind in native native-san wasm wasm-eh windows-x86_64 macos-arm64 \
    showcase-web showcase-linux-x86_64 showcase-macos-arm64 \
    showcase-windows-x86_64 showcase-src; do
    if ! awk -v f="rmgui-$version-$kind-$short.tar.gz" '$2 == f { found = 1 } END { exit !found }' \
        docs/site/release.sums; then
        printf 'release pins: release.sums has no rmgui-%s-%s-%s.tar.gz\n' "$version" "$kind" "$short" >&2
        status=1
    fi
done

header=$(sed -n 's/^#define RMGUI_VERSION_STRING "\(.*\)"$/\1/p' rmgui/rmgui.h)
newest=$(printf '%s\n%s\n' "$version" "$header" | sort -V | tail -n 1)
if [ "$newest" != "$header" ]; then
    printf 'release pins: release.env pins %s, newer than the header version %s\n' "$version" "$header" >&2
    status=1
fi

[ "$status" -eq 0 ] && printf 'release pins: docs and site follow v%s (ABI %s)\n' "$version" "$abi"
exit "$status"
