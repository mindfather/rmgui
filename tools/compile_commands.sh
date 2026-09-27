#!/bin/sh
# compile_commands.sh — emit compile_commands.json for clangd (and any
# compile database consumer): one entry per source, compiled with the
# given cc, cflags and cppflags and no dependency or output flags. The
# cppflags name every include root any listed source uses; the directories
# they name must exist when the database is read.
#
# The database is a convenience for editors and agents; the build itself
# never reads it. Regenerate after adding sources or changing rmgui.mk
# flags (make compile-commands).
#
# usage: compile_commands.sh <cc> <cflags> <cppflags> <source>...
set -eu

[ "$#" -ge 4 ] || {
    echo "usage: compile_commands.sh <cc> <cflags> <cppflags> <source>..." >&2
    exit 2
}
cc=$1
cflags=$2
cppflags=$3
shift 3

dir=$(pwd)
out=compile_commands.json
n=0
printf '[\n' > "$out"
for src in "$@"; do
    n=$((n + 1))
    if [ "$n" -gt 1 ]; then printf ',\n' >> "$out"; fi
    printf '  {"directory": "%s", "command": "%s %s %s -c %s", "file": "%s"}' \
        "$dir" "$cc" "$cflags" "$cppflags" "$src" "$src" >> "$out"
done
printf '\n]\n' >> "$out"
echo "compile_commands.json: $n sources ($cc)"
