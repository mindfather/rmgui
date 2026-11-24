#!/bin/sh
set -eu

case $#:${1-} in
    2:--preview) out=$2 ;;
    3:*) out=$3 ;;
    *)
        printf 'Usage: sh %s WEB_SHOWCASE_ARCHIVE WASM_ARCHIVE NEW_OUTPUT_DIR\n' "$0" >&2
        printf '   or: sh %s --preview NEW_OUTPUT_DIR\n' "$0" >&2
        exit 2 ;;
esac
if [ -e "$out" ] || [ -L "$out" ]; then
    printf 'Output path already exists: %s\n' "$out" >&2
    exit 2
fi

verify() {
    sum=$(sha256sum < "$1")
    if [ "${sum%% *}" != "$2" ]; then
        printf 'SHA-256 mismatch: %s\n' "$1" >&2
        exit 1
    fi
}

root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

if [ "$1" = --preview ]; then
    showcase=$root/build/showcase-web
    wasm_package=$root/build/wasm
    for path in "$showcase/index.html" "$wasm_package/rmgui.target"; do
        if [ ! -s "$path" ]; then
            printf 'Missing %s; run make wasm showcase-web first\n' "$path" >&2
            exit 1
        fi
    done
else
    # The pinned release is release.env and release.sums; tools/pin-release.sh updates both.
    . "$root/docs/site/release.env"
    web_name=rmgui-$RMGUI_RELEASE_VERSION-showcase-web-$RMGUI_RELEASE_SHORT
    wasm_name=rmgui-$RMGUI_RELEASE_VERSION-wasm-$RMGUI_RELEASE_SHORT
    for name in "$web_name" "$wasm_name"; do
        if ! awk -v f="$name.tar.gz" '$2 == f { found = 1 } END { exit !found }' \
            "$root/docs/site/release.sums"; then
            printf 'release.sums has no %s.tar.gz\n' "$name" >&2
            exit 1
        fi
    done
    verify "$1" "$(awk -v f="$web_name.tar.gz" '$2 == f { print $1 }' "$root/docs/site/release.sums")"
    verify "$2" "$(awk -v f="$wasm_name.tar.gz" '$2 == f { print $1 }' "$root/docs/site/release.sums")"
    tar -xzf "$1" -C "$tmp"
    tar -xzf "$2" -C "$tmp"
    showcase=$tmp/$web_name
    wasm_package=$tmp/$wasm_name
fi
hud=$root/docs/examples/reward-hud
fonts=$root/assets/fonts
verify "$fonts/NotoSans-Regular.ttf" 7e04d18cdfae32a3e95748ee292f0227fb23260ef583954204e83eb3f7512ba9

sh "$hud/build-web.sh" "$wasm_package" "$tmp/reward-hud"
sh "$root/docs/examples/specimens/build-web.sh" "$wasm_package" "$tmp/specimens"
cp "$root/docs/site/reward-hud.html" "$tmp/reward-hud/index.html"
cp "$fonts/NotoSans-Regular.ttf" "$tmp/reward-hud/"
cp -R "$wasm_package/licenses" "$tmp/reward-hud/"
cp "$fonts/OFL.txt" "$tmp/reward-hud/licenses/noto-OFL.txt"

# Bound the complete homepage demo payload; neither the showcase nor the
# full standalone HUD font is loaded by the homepage.
demo_bytes=$(LC_ALL=C wc -c "$root/docs/site/hud-preview.mjs" \
    "$tmp/specimens/"*.mjs "$tmp/specimens/"*.wasm "$tmp/specimens/"*.ttf \
    "$tmp/specimens/hamlet.md" \
    "$tmp/reward-hud/"*.mjs "$tmp/reward-hud/reward.wasm" |
    awk '$2 == "total" { print $1 }')
if [ "$demo_bytes" -gt 524288 ]; then
    printf 'Homepage demos: %s bytes (512 KiB limit)\n' "$demo_bytes" >&2
    exit 1
fi
printf 'Homepage demos: %s bytes (lazy, uncompressed)\n' "$demo_bytes"

make -C "$root" docs DOCS_OUT="$tmp/reference"

mkdir -- "$out"
cp "$root/docs/site/site.css" "$root/docs/site/hud-preview.mjs" "$out/"
awk -f "$root/docs/examples/snippets.awk" \
    "$root/docs/guides/first-examples.md" "$root/docs/site/index.html" \
    > "$out/index.html"
cp "$root/docs/examples/meters.c" "$out/"
mkdir -- "$out/assets"
cp "$hud/reward.gif" "$out/assets/"
tar -czf "$out/reward-hud.tar.gz" -C "$root" LICENSE \
    -C "$root/docs/examples" reward-hud/README.md reward-hud/reward.trace \
    reward-hud/build.sh reward-hud/capture.sh reward-hud/hud.h \
    reward-hud/main.c reward-hud/hud.c reward-hud/paint.c reward-hud/faces.c \
    reward-hud/replay.c reward-hud/window.c reward-hud/browser.c \
    reward-hud/browser.mjs reward-hud/build-web.sh
cp -R "$tmp/reference/html" "$out/docs"
cp -R "$tmp/specimens" "$out/specimens"
cp -R "$showcase" "$out/showcase"
cp -R "$tmp/reward-hud" "$out/reward-hud"
printf 'Site assembled at %s\n' "$out"
