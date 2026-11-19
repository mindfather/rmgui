#!/bin/sh
set -eu

if [ "$#" -ne 4 ]; then
    printf 'Usage: sh %s NATIVE_ARCHIVE WEB_SHOWCASE_ARCHIVE WASM_ARCHIVE NEW_OUTPUT_DIR\n' "$0" >&2
    exit 2
fi

native=$1
web=$2
wasm=$3
out=$4
if [ -e "$out" ] || [ -L "$out" ]; then
    printf 'Output path already exists: %s\n' "$out" >&2
    exit 2
fi

verify() {
    sum=$(sha256sum < "$1")
    if [ "${sum%% *}" != "$2" ]; then
        printf 'Not the expected v0.11.2 archive: %s\n' "$1" >&2
        exit 1
    fi
}

verify "$native" 29f520d205aff2983b8cbfbb9501fefecab280561ae0919a1718bd5a6779876e
verify "$web" 4a0c623f7d53b79bd272398c5b9bbfbad40657e781164acfb3f6e8cbd0ab2a1a
verify "$wasm" 4e8e0885bf0b6c94ed5cd3205a16395a3a2ae2072c0d1f44ea063559aabc8b36
root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

tar -xzf "$native" -C "$tmp"
tar -xzf "$web" -C "$tmp"
tar -xzf "$wasm" -C "$tmp"
headers=$tmp/rmgui-0.11.2-native-b23c290a0694/include/rmgui
showcase=$tmp/rmgui-0.11.2-showcase-web-b23c290a0694
wasm_package=$tmp/rmgui-0.11.2-wasm-b23c290a0694
hud=$root/docs/examples/reward-hud
fonts=$root/assets/fonts
verify "$fonts/NotoSans-Regular.ttf" 7e04d18cdfae32a3e95748ee292f0227fb23260ef583954204e83eb3f7512ba9

sh "$hud/build-web.sh" "$wasm_package" "$tmp/reward-hud"
cp "$root/docs/site/reward-hud.html" "$tmp/reward-hud/index.html"
cp "$fonts/NotoSans-Regular.ttf" "$tmp/reward-hud/"
cp -R "$wasm_package/licenses" "$tmp/reward-hud/"
cp "$fonts/OFL.txt" "$tmp/reward-hud/licenses/noto-OFL.txt"

(
    cd "$root"
    RMGUI_VERSION_STRING=0.11.2
    RMGUI_PUBLIC_HEADERS=$(printf '"%s" ' "$headers"/*.h)
    export RMGUI_VERSION_STRING RMGUI_PUBLIC_HEADERS
    {
        cat Doxyfile
        printf '\nOUTPUT_DIRECTORY = "%s"\nWARN_AS_ERROR = YES\n' "$tmp/reference"
    } | doxygen -
)

mkdir -- "$out"
cp "$root/docs/site/examples.html" "$root/docs/site/site.css" "$out/"
awk -f "$root/docs/examples/snippets.awk" \
    "$root/docs/guides/first-examples.md" "$root/docs/site/index.html" \
    > "$out/index.html"
cp "$root/docs/examples/meters.c" "$out/"
mkdir -- "$out/assets"
for name in button slider chart rich-text; do
    cp "$root/docs/guides/images/$name.png" "$out/assets/"
done
cp "$hud/reward.gif" "$out/assets/"
cp "$hud/poster.png" "$out/assets/reward-poster.png"
tar -czf "$out/reward-hud.tar.gz" -C "$root" LICENSE \
    -C "$root/docs/examples" reward-hud/README.md reward-hud/reward.trace \
    reward-hud/build.sh reward-hud/capture.sh reward-hud/hud.h \
    reward-hud/main.c reward-hud/hud.c reward-hud/paint.c reward-hud/faces.c \
    reward-hud/replay.c reward-hud/window.c reward-hud/browser.c \
    reward-hud/browser.mjs reward-hud/build-web.sh
cp -R "$tmp/reference/html" "$out/docs"
cp -R "$showcase" "$out/showcase"
cp -R "$tmp/reward-hud" "$out/reward-hud"
printf 'Site assembled at %s\n' "$out"
