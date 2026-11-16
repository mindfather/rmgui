#!/bin/sh
# modules.sh — the module registry (rmgui.mk) describes the code.
#
# Every library object belongs to one module. For each module, every global
# symbol its objects reference that some other library module defines must be
# defined by the module itself or by a module in its declared dependency
# closure. The declared dependencies must exist and form a DAG, and ckdl
# (kdl_*) may be referenced only by a module declaring it EXTERNAL.
#
# usage: modules.sh <nm> <object-dir> <table>
#   <table> has one line per module: name|deps|external|sources, as printed
#   by `make print-modules`; <object-dir> holds <source>.o for every source.
set -eu

[ "$#" -eq 3 ] || { echo "usage: modules.sh <nm> <object-dir> <table>" >&2; exit 2; }
nm=$1
objdir=$2
table=$3

work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-modules.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

# <module> <symbol> defined / <module> <symbol> undefined, one line per use.
: > "$work/def"
: > "$work/und"
: > "$work/mods"
while IFS='|' read -r name deps external sources; do
    [ -n "$name" ] || continue
    printf '%s\n' "$name" >> "$work/mods"
    printf '%s\n' "$deps" | tr ' ' '\n' | sed "/^\$/d; s/^/$name /" >> "$work/deps"
    printf '%s %s\n' "$name" "$external" >> "$work/external"
    for src in $sources; do
        obj="$objdir/${src%.c}.o"
        [ -f "$obj" ] || { echo "modules: FAIL $name: no object $obj" >&2; exit 1; }
        "$nm" -g --defined-only "$obj" | awk -v m="$name" 'NF >= 3 { print m, $NF }' >> "$work/def"
        "$nm" -u "$obj" | awk -v m="$name" 'NF >= 2 { print m, $NF }' >> "$work/und"
    done
done < "$table"
touch "$work/deps"

status=0

# Declared dependencies exist.
while read -r name dep; do
    grep -qx "$dep" "$work/mods" ||
        { echo "modules: FAIL $name depends on unknown module $dep" >&2; status=1; }
done < "$work/deps"

# The declared graph is a DAG: repeatedly drop modules nothing remains to
# depend on; anything left is on a cycle.
cp "$work/deps" "$work/rest"
cp "$work/mods" "$work/left"
while :; do
    : > "$work/next"
    while read -r m; do
        if ! awk -v m="$m" '$1 == m { found = 1 } END { exit !found }' "$work/rest"; then
            : # m has no remaining dependency: drop it
        else
            printf '%s\n' "$m" >> "$work/next"
        fi
    done < "$work/left"
    [ "$(wc -l < "$work/next")" -eq "$(wc -l < "$work/left")" ] && break
    # drop edges onto dropped modules
    awk 'NR == FNR { keep[$1] = 1; next } ($2 in keep)' "$work/next" "$work/rest" |
        awk 'NR == FNR { keep[$1] = 1; next } ($1 in keep)' "$work/next" - > "$work/rest2"
    mv "$work/rest2" "$work/rest"
    mv "$work/next" "$work/left"
done
if [ -s "$work/left" ]; then
    echo "modules: FAIL dependency cycle among: $(tr '\n' ' ' < "$work/left")" >&2
    status=1
fi

# Transitive closure of the declared dependencies, one "<module> <member>"
# line per member including the module itself.
awk '{ print $1, $1 }' "$work/mods" > "$work/clo"
cat "$work/deps" >> "$work/clo"
while :; do
    before=$(wc -l < "$work/clo")
    awk 'NR == FNR { d[$1] = d[$1] " " $2; next }
         { print; n = split(d[$2], a, " "); for (i = 1; i <= n; i++) print $1, a[i] }' \
        "$work/clo" "$work/clo" | sort -u > "$work/clo2"
    mv "$work/clo2" "$work/clo"
    [ "$(wc -l < "$work/clo")" -eq "$before" ] && break
done

# Owner of each defined symbol.
sort -u "$work/def" | awk '{ print $2, $1 }' | sort -u > "$work/owner"

# A use of a symbol another module owns, outside the closure, is a violation.
sort -u "$work/und" | awk '
    NR == FNR && FILENAME == ARGV[1] { owner[$1] = $2; next }
    FILENAME == ARGV[2] { inclo[$1 SUBSEP $2] = 1; next }
    {
        if (!($2 in owner)) next
        o = owner[$2]
        if (o == $1) next
        if (inclo[$1 SUBSEP o]) next
        printf "modules: FAIL %s uses %s, owned by %s, which %s does not declare\n", $1, $2, o, $1
        bad = 1
    }
    END { exit bad }' "$work/owner" "$work/clo" - || status=1

# ckdl only where declared.
sort -u "$work/und" | awk '$2 ~ /^kdl_/ { print $1 }' | sort -u | while read -r name; do
    awk -v m="$name" '$1 == m { for (i = 2; i <= NF; i++) if ($i == "ckdl") ok = 1 } END { exit !ok }' \
        "$work/external" ||
        { echo "modules: FAIL $name references ckdl without declaring it EXTERNAL" >&2; exit 1; }
done || status=1

if [ "$status" -ne 0 ]; then exit 1; fi
echo "modules: PASS $(wc -l < "$work/mods" | tr -d ' ') modules, $(wc -l < "$work/deps" | tr -d ' ') declared edges"
