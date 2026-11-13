#!/bin/sh
# headers.sh — the installed header set is exactly the public one, and each
# public header is usable on its own.
#
#   1. <include-dir>/rmgui holds exactly the declared public headers: a
#      private implementation header staged by mistake is a failure.
#   2. every staged header compiles as the only include of a translation unit,
#      under the library's strict flags, with only <include-dir> on the
#      include path except optional gpu_*.h, which also require vendor/sokol:
#      dependencies on private or missing headers are failures.
#
# usage: headers.sh <cc> <cflags> <include-dir> <public header>...
set -eu

[ "$#" -ge 4 ] || { echo "usage: headers.sh <cc> <cflags> <include-dir> <header>..." >&2; exit 2; }
cc=$1
cflags=$2
include_dir=$3
shift 3

work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-headers.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

for header; do printf '%s\n' "${header##*/}"; done | sort > "$work/declared"
(cd "$include_dir/rmgui" && ls) | sort > "$work/staged"
if ! diff -u "$work/declared" "$work/staged"; then
    echo "headers: FAIL $include_dir/rmgui differs from RMGUI_PUBLIC_HEADERS" >&2
    exit 1
fi

count=0
while read -r header; do
    printf '#include <rmgui/%s>\nint rmgui_header_probe;\n' "$header" > "$work/probe.c"
    header_cflags=
    case $header in gpu_sokol.h|gpu_mesh.h|gpu_cloud_orb.h|native_gpu.h) header_cflags='-isystem vendor/sokol' ;; esac
    # shellcheck disable=SC2086
    if ! $cc $cflags $header_cflags -fsyntax-only -I "$include_dir" "$work/probe.c"; then
        echo "headers: FAIL <rmgui/$header> does not compile on its own" >&2
        exit 1
    fi
    count=$((count + 1))
done < "$work/declared"

printf '#include <sokol_gfx.h>\n#include <rmgui/rmgui.h>\n' > "$work/probe.c"
if [ "${RMGUI_NATIVE_GPU:-1}" -eq 1 ]; then
    printf 'rmgui_native_t *rmgui_native_header_probe;\nstatic rmgui_native_result_t (*const rmgui_native_size_probe)(const rmgui_native_desc_t *, size_t, size_t *) = rmgui_native_storage_bytes;\nint rmgui_native_size_header_probe(void) { return rmgui_native_size_probe != 0; }\n' >> "$work/probe.c"
fi
# shellcheck disable=SC2086
$cc $cflags -DRMGUI_NATIVE_GPU="${RMGUI_NATIVE_GPU:-1}" -isystem vendor/sokol \
    -fsyntax-only -I "$include_dir" "$work/probe.c"

printf 'headers: %s public header(s) staged, none private, each self-contained PASS\n' "$count"
