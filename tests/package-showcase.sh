#!/bin/sh
# Build and run the standalone CLI and each skin from the two extracted packages.
set -eu
[ "$#" -eq 2 ] || { echo 'usage: package-showcase.sh <showcase-src.tar.gz> <native.tar.gz>' >&2; exit 2; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
src=$(basename "$1" .tar.gz)
native=$(basename "$2" .tar.gz)
tar -xzf "$1" -C "$work"
tar -xzf "$2" -C "$work"
(cd "$work/$native" && sha256sum -c --quiet SHA256SUMS)
commit=$(sed -n 's/^commit=//p' "$work/$native/rmgui.source")
version=$(sed -n 's/^version=//p' "$work/$native/rmgui.target")
abi=$(sed -n 's/^abi=//p' "$work/$native/rmgui.target")
grep -Fxq "commit=$commit" "$work/$src/rmgui.source"
(cd "$work/$src" && sha256sum -c --quiet SHA256SUMS)
python3 tests/skin-pack.py "$work/$src/skins" "$version" "$commit" "$abi"
sh tests/package-skins.sh "$work/$src/skins" "$work/$native"
(
    cd "$work/$src"
    sh build.sh "../$native"
    build/rmgui-showcase --page 0 --receipt > receipt
    grep -q '^rmgui-showcase: PAGE ' receipt
)
echo "package: $src built and ran against $native PASS"
