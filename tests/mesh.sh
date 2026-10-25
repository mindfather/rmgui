#!/bin/sh
# Run the mesh contracts and preserve PNGs, resource bytes and observed digests.
# Usage: mesh.sh TEST-BINARY [OUTPUT-DIRECTORY]
# Focused visual evidence: mesh.sh --fix TEST-BINARY [OUTPUT [BASELINE]]
set -eu
if [ "${1:-}" = --fix ]; then
    shift
    if [ "$#" -lt 1 ] || [ "$#" -gt 3 ]; then
        echo 'usage: mesh.sh --fix TEST-BINARY [OUTPUT [BASELINE]]' >&2
        exit 2
    fi
    runner=$1
    out=${2:-/tmp/Taskbar/fix}
    baseline=${3:-/tmp/CelMesh}
    mkdir -p "$out"
    "$runner" --fix-dump "$out" "$baseline" > "$out/measurements.csv"
    for icon in start bell; do
        for size in 48 64 256; do
            test -s "$out/before_${icon}_${size}_rest.png"
        done
    done
    for icon in bug gear; do
        for size in 48 64 256; do
            test -s "$out/before_${icon}_${size}_rest.png"
            test -s "$out/after_${icon}_${size}_rest.png"
        done
        for ss in 1 2 4; do
            test -s "$out/${icon}_48_ss${ss}_width1_animation.png"
        done
    done
    printf 'mesh: focused before/after PNGs and animation measurements in %s\n' "$out"
    exit 0
fi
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
for size in 48 64; do
    for count in 00 07 12 99; do
        test -s "$out/bell_${size}_badge_${count}.png"
    done
done
for icon in bug gear; do
    for time in 025 050; do
        test -s "$out/${icon}_64_t_${time}T.png"
    done
done
printf 'mesh: PNG evidence, observed pixel digests and resource bytes preserved in %s\n' "$out"
