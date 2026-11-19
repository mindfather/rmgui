#!/bin/sh
set -eu

if [ "$#" -ne 3 ]; then
    printf 'Usage: sh %s NATIVE_ARCHIVE WEB_SHOWCASE_ARCHIVE NEW_OUTPUT_DIR\n' "$0" >&2
    exit 2
fi

native=$1
web=$2
out=$3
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
root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

tar -xzf "$native" -C "$tmp"
tar -xzf "$web" -C "$tmp"
headers=$tmp/rmgui-0.11.2-native-b23c290a0694/include/rmgui
showcase=$tmp/rmgui-0.11.2-showcase-web-b23c290a0694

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
hud=$root/docs/examples/reward-hud
cp "$hud/reward.gif" "$out/assets/"
tar -czf "$out/reward-hud.tar.gz" -C "$root" LICENSE \
    -C "$root/docs/examples" reward-hud/README.md reward-hud/reward.trace \
    reward-hud/build.sh reward-hud/capture.sh reward-hud/hud.h \
    reward-hud/main.c reward-hud/hud.c reward-hud/paint.c reward-hud/faces.c \
    reward-hud/replay.c reward-hud/window.c
cp -R "$tmp/reference/html" "$out/docs"
cp -R "$showcase" "$out/showcase"
printf 'Site assembled at %s\n' "$out"
