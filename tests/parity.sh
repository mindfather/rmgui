#!/bin/sh
# parity.sh — a second target's conformance run must agree with the
# reference run byte for byte: both sheet rasters, and both receipts once the
# target token and output directory are normalised (conformance.sh writes
# those as receipt-<run>.logical).
#
# usage: parity.sh <reference out-dir> <candidate out-dir>
set -eu

[ "$#" -eq 2 ] || { echo "usage: parity.sh <reference-dir> <candidate-dir>" >&2; exit 2; }
for run in builtin fixture; do
    cmp "$1/sheet-$run.raw.gz" "$2/sheet-$run.raw.gz" || {
        echo "parity: FAIL the $run sheet of $2 differs from $1" >&2
        exit 1
    }
    diff -u "$1/receipt-$run.logical" "$2/receipt-$run.logical" || {
        echo "parity: FAIL the $run receipt of $2 differs from $1" >&2
        exit 1
    }
done
printf 'parity: %s matches %s on both sheets and receipts PASS\n' "$2" "$1"
