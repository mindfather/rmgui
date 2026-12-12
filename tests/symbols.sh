#!/bin/sh
# symbols.sh — every global a static archive defines lands in its consumer's
# namespace, so every one carries the library prefix rmgui_ (private
# cross-unit symbols are rmgui__, which the same prefix covers). The vendored
# stb_truetype is private (internal linkage), so no stbtt_ symbol may appear.
#
# usage: symbols.sh <nm> <librmgui.a>
set -eu

[ "$#" -eq 2 ] || { echo "usage: symbols.sh <nm> <librmgui.a>" >&2; exit 2; }
nm=$1
archive=$2

# shellcheck disable=SC2086
listing=$($nm -g --defined-only "$archive")
defined=$(printf '%s\n' "$listing" | awk 'NF == 3 && $2 ~ /^[A-Z]$/ { print $3 }' | sort -u)
[ -n "$defined" ] || { echo "symbols: FAIL $archive defines no global symbol" >&2; exit 1; }
for symbol in rmgui_mesh_large_measure rmgui_mesh_large_load \
    rmgui_mesh_large_release rmgui_mesh_large_instance_init \
    rmgui_mesh_instance_size rmgui_mesh_large_instance_size \
    rmgui_mesh_large_node_find rmgui_mesh_clip_find rmgui_mesh_large_clip_find \
    rmgui_mesh_sample_clip rmgui_mesh_large_sample_clip \
    rmgui_mesh_large_visible rmgui_mesh_large_badge \
    rmgui_mesh_large_scratch_size rmgui_mesh_large_paint \
    rmgui_gpu_mesh_large_create rmgui_gpu_mesh_large_draw \
    rmgui_gpu_mesh_raster_query rmgui_gpu_mesh_raster_create \
    rmgui_gpu_mesh_raster_destroy rmgui_gpu_mesh_raster_prepare \
    rmgui_gpu_mesh_raster_tile; do
    if ! printf '%s\n' "$defined" | grep -Fx "$symbol" >/dev/null; then
        printf 'symbols: FAIL missing mesh export %s\n' "$symbol" >&2
        exit 1
    fi
done
if ! printf '%s\n' "$defined" | grep -Fx rmgui_tab_paint_segment_to >/dev/null; then
    echo 'symbols: FAIL missing segmented-tab export rmgui_tab_paint_segment_to' >&2
    exit 1
fi
sokol_defined=$(printf '%s\n' "$defined" | awk '/^(sg_|_sg_|sapp_|stm_)/')
if [ -n "$sokol_defined" ]; then
    printf 'symbols: FAIL host-owned Sokol global %s\n' $sokol_defined >&2
    exit 1
fi
unprefixed=$(printf '%s\n' "$defined" | awk '$1 !~ /^rmgui_/ { print $1 }')
if [ -n "$unprefixed" ]; then
    printf 'symbols: FAIL unprefixed library global %s\n' $unprefixed >&2
    exit 1
fi
case ${RMGUI_NATIVE_GPU:-1} in
    1) native_expected=$(printf '%s\n' rmgui_native_begin_and_consume rmgui_native_cancel \
        rmgui_native_consume rmgui_native_create rmgui_native_create_profile \
        rmgui_native_high_water rmgui_native_prepare rmgui_native_release \
        rmgui_native_stats rmgui_native_status rmgui_native_storage_bytes \
        rmgui_native_storage_bytes_profile) ;;
    0) native_expected= ;;
    *) echo 'symbols: RMGUI_NATIVE_GPU must be 0 or 1' >&2; exit 2 ;;
esac
native_defined=$(printf '%s\n' "$defined" | awk '/^rmgui_native_/')
if [ "$native_defined" != "$native_expected" ]; then
    printf 'symbols: FAIL public native symbol set differs; expected:\n%s\nactual:\n%s\n' \
        "$native_expected" "$native_defined" >&2
    exit 1
fi
printf 'symbols: %s global(s) defined by %s, all library-prefixed PASS\n' \
    "$(printf '%s\n' "$defined" | wc -l | tr -d ' ')" "$archive"

# shellcheck disable=SC2086
undefined_listing=$($nm -g --undefined-only "$archive")
undefined=$(printf '%s\n' "$undefined_listing" |
    awk 'NF >= 2 && $(NF - 1) == "U" { print $NF }' | sort -u)
printf 'symbols: undefined sg_* set for %s:\n' "$archive"
printf '%s\n' "$undefined" | awk '/^sg_/ { print "  " $0 }'
host_calls=$(printf '%s\n' "$undefined" |
    awk '/^(sg_(setup|shutdown|commit)$|sapp_|stm_|gl)/')
if [ -n "$host_calls" ]; then
    printf 'symbols: FAIL host lifecycle/platform call %s\n' $host_calls >&2
    exit 1
fi
pass_calls=$(printf '%s\n' "$undefined_listing" | awk '
    NF == 1 && /:$/ { member=$1 }
    NF >= 2 && $(NF-1) == "U" && $NF ~ /^sg_(begin_pass|end_pass)$/ {
        if (member !~ /(^|[\/(])(native_frame|gpu_mesh)\.o\)?:$/)
            print $NF " in " member
    }')
if [ -n "$pass_calls" ]; then
    printf 'symbols: FAIL offscreen pass import outside renderer scheduler or mesh raster unit %s\n' "$pass_calls" >&2
    exit 1
fi
printf 'symbols: offscreen pass imports restricted to native_frame.o and gpu_mesh.o PASS\n'
printf 'symbols: no Sokol definitions or host lifecycle/platform imports PASS\n'
