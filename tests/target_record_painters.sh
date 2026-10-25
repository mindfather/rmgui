#!/bin/sh
# usage: target_record_painters.sh <painter-driver> <font-path>
set -eu

if [ "$#" -ne 2 ]; then
    echo 'usage: target_record_painters.sh <painter-driver> <font-path>' >&2
    exit 2
fi
case $1 in /*) driver=$1 ;; *) driver=$PWD/$1 ;; esac
case $2 in /*) font=$2 ;; *) font=$PWD/$2 ;; esac
work=$(mktemp -d "${TMPDIR:-/tmp}/rmgui-record-painters.XXXXXX")
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM
ulimit -c 0
ulimit -f 65536
# The driver compares all nine CPU scenes to replay in memory; its nine
# 256x192 RGBA exports occupy 1,769,472 bytes and are removed on every exit.
"$driver" --direct "$work" "$font"
