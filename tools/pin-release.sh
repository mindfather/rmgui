#!/bin/sh
# Pin the docs, README, guides and site pages to a published release.
#
#   sh tools/pin-release.sh vX.Y.Z [ABI]
#
# Downloads the release's SHA256SUMS (override the source with RMGUI_SUMS_FILE),
# rewrites every pinned version, ABI and archive name in the files listed in
# docs/site/release.env, and replaces docs/site/release.env and
# docs/site/release.sums. The ABI defaults to the minor version while the major
# version is 0. Run it after a release is published and merge the result; the
# docs and the site always follow the most recent release.
set -eu

usage() {
    printf 'Usage: sh %s vX.Y.Z [ABI]\n' "$0" >&2
    exit 2
}

[ $# -ge 1 ] && [ $# -le 2 ] || usage
tag=$1
case $tag in
    v[0-9]*.[0-9]*.[0-9]*) ;;
    *) usage ;;
esac
new_version=${tag#v}

root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
. docs/site/release.env
base=${RMGUI_FORGE:-https://github.com/mindfather/rmgui}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

if [ -n "${RMGUI_SUMS_FILE-}" ]; then
    cp "$RMGUI_SUMS_FILE" "$tmp/sums"
else
    curl -fsSL "$base/releases/download/$tag/SHA256SUMS" -o "$tmp/sums"
fi

prefix=rmgui-$new_version-native-
new_short=$(awk -v p="$prefix" 'index($2, p) == 1 {
    s = substr($2, length(p) + 1)
    if (s ~ /^[0-9a-f]+\.tar\.gz$/) { sub(/\.tar\.gz$/, "", s); print s } }' "$tmp/sums")
case $new_short in
    [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]) ;;
    *) printf 'SHA256SUMS has no single %s<12 hex>.tar.gz\n' "$prefix" >&2; exit 1 ;;
esac
for kind in native native-san wasm wasm-eh windows-x86_64 macos-arm64 \
    showcase-web showcase-linux-x86_64 showcase-macos-arm64 \
    showcase-windows-x86_64 showcase-src; do
    awk -v f="rmgui-$new_version-$kind-$new_short.tar.gz" '$2 == f { found = 1 }
        END { exit !found }' "$tmp/sums" ||
        { printf 'SHA256SUMS has no rmgui-%s-%s-%s.tar.gz\n' "$new_version" "$kind" "$new_short" >&2; exit 1; }
done

if [ $# -eq 2 ]; then
    new_abi=$2
else
    case $new_version in
        0.*) new_abi=${new_version#0.}; new_abi=${new_abi%%.*} ;;
        *) printf 'Pass the ABI for %s\n' "$tag" >&2; exit 2 ;;
    esac
fi

esc() { printf %s "$1" | sed 's/[.[\*^$/#]/\\&/g'; }
ov=$(esc "$RMGUI_RELEASE_VERSION")
os=$(esc "$RMGUI_RELEASE_SHORT")
oa=$RMGUI_RELEASE_ABI

for f in $RMGUI_RELEASE_FILES; do
    sed \
        -e "s#rmgui-$ov-\([a-z0-9_-]*\)-$os#rmgui-$new_version-\1-$new_short#g" \
        -e "s#Latest public release: v$ov (ABI $oa)#Latest public release: v$new_version (ABI $new_abi)#g" \
        -e "s#Download v$ov (ABI $oa)#Download v$new_version (ABI $new_abi)#g" \
        -e "s#Download v$ov <small>(ABI $oa)#Download v$new_version <small>(ABI $new_abi)#g" \
        -e "/captured with/!s#v$ov#v$new_version#g" \
        "$f" > "$tmp/file"
    cat "$tmp/file" > "$f"
done

{
    printf 'RMGUI_RELEASE_VERSION=%s\n' "$new_version"
    printf 'RMGUI_RELEASE_ABI=%s\n' "$new_abi"
    printf 'RMGUI_RELEASE_SHORT=%s\n' "$new_short"
    printf 'RMGUI_RELEASE_FILES="%s"\n' "$RMGUI_RELEASE_FILES"
} > "$tmp/env"
cat "$tmp/env" > docs/site/release.env
cat "$tmp/sums" > docs/site/release.sums
printf 'Pinned the docs and site to %s (ABI %s, %s)\n' "$tag" "$new_abi" "$new_short"
