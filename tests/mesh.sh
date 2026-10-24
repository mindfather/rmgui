#!/bin/sh
# Run the mesh contracts and preserve PNGs, resource bytes and observed digests.
# Usage from repository root: sh tests/mesh.sh TEST-BINARY [OUTPUT-DIRECTORY]
set -eu
if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo 'usage: mesh.sh TEST-BINARY [OUTPUT-DIRECTORY]' >&2
    exit 2
fi
runner=$1
out=${2:-/tmp/CelMesh}
mkdir -p "$out"
"$runner" --digest > "$out/analytical.digest"
cmp tests/mesh.digest "$out/analytical.digest"
"$runner" --dump "$out"
"$runner" --pixel-digest > "$out/pixels-first.digest"
"$runner" --pixel-digest > "$out/pixels-second.digest"
cmp "$out/pixels-first.digest" "$out/pixels-second.digest"
"$runner" --bytes > "$out/resources.txt"
for icon in volume bell bug gear start; do
    for size in 48 64 256; do
        test -s "$out/${icon}_${size}_rest.png"
    done
done
for count in 00 07 12 99; do
    test -s "$out/bell_64_badge_${count}.png"
done
for icon in bug gear; do
    for time in 025 050; do
        test -s "$out/${icon}_64_t_${time}T.png"
    done
done
printf 'mesh: PNG evidence, observed pixel digests and resource bytes preserved in %s\n' "$out"
