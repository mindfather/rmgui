#!/bin/sh
# usage: target_record_package.sh <cc> <cflags> <include-dir> <librmgui.a> <libckdl.a> <ldflags>
set -eu

if [ "$#" -ne 6 ]; then
    echo 'usage: target_record_package.sh <cc> <cflags> <include-dir> <librmgui.a> <libckdl.a> <ldflags>' >&2
    exit 2
fi
cc=$1
cflags=$2
include_dir=$3
archive=$4
ckdl=$5
ldflags=$6
source_dir=$(CDPATH= cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-record-package.XXXXXX")
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM
ulimit -c 0
ulimit -f 65536
TMPDIR=$work
export TMPDIR

# Only installed headers are visible; each additive header must stand alone.
for header in draw_target target_font target_composite target_layer target_scroll target_effects rmgui; do
    printf '#include <rmgui/%s.h>\nint rmgui_record_header_probe;\n' "$header" >"$work/header.c"
    # Compiler and flag strings follow tests/headers.sh's consumer convention.
    # shellcheck disable=SC2086
    $cc $cflags -I"$include_dir" -fsyntax-only "$work/header.c"
done
# Link one consumer, never rebuild the library or export an older source tree.
# shellcheck disable=SC2086
$cc $cflags -I"$include_dir" "$source_dir/target_record_package.c" \
    "$archive" "$ckdl" $ldflags -o "$work/consumer"
"$work/consumer"
printf '%s\n' 'installed record headers self-contained PASS'
