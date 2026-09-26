#!/bin/sh
# headers.sh — the installed header set is exactly the public one, and each
# public header is usable on its own.
#
#   1. <include-dir>/rmgui holds exactly the declared public headers: a
#      private implementation header staged by mistake is a failure.
#   2. every staged header compiles as the only include of a translation unit,
#      under the library's strict flags, with nothing but <include-dir> on the
#      include path: a public header that leans on an unstaged private header
#      or on an include it forgot is a failure.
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
    # shellcheck disable=SC2086
    if ! $cc $cflags -fsyntax-only -I "$include_dir" "$work/probe.c"; then
        echo "headers: FAIL <rmgui/$header> does not compile on its own" >&2
        exit 1
    fi
    count=$((count + 1))
done < "$work/declared"

printf 'headers: %s public header(s) staged, none private, each self-contained PASS\n' "$count"
