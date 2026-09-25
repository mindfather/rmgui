#!/bin/sh
# showcase.sh — the showcase host (showcase/), driven through its CLI receipts.
#
#   1. every page renders under RMGUI_LAYOUT_MAX_NODES, every sampled specimen pixel is
#      the colour the installed declaration assigns (face and stroke), no text
#      leaves the box that bounds it, no control name or specimen content box
#      is cut, every style class is on exactly one page with exactly one live
#      element, and every node kind is demonstrated;
#   2. on every class page the live element's state SET follows hover, press,
#      focus, selection and the DISABLED toggle, its pixels follow each set,
#      and Tab alone reaches it.
#
# The class, state-flag and node-kind vocabularies and the node cap are read
# from the library sources at run time, never listed here: a class, flag or
# kind added without a specimen is red by construction.
#
# Run from the repository root: the host reads its font from
# assets/fonts/mononoki-Regular.ttf relative to the working directory.
#
# usage: showcase.sh <out-dir> <runner>...
set -eu

[ "$#" -ge 2 ] || {
    echo "usage: showcase.sh <out-dir> <runner>..." >&2
    exit 2
}
out=$1
shift
runner=$*

fail() {
    echo "showcase: FAIL ($*)" >&2
    exit 1
}

rm -rf "$out"
mkdir -p "$out"

# show <name> <host arguments>...: the host's stdout in <out>/<name>.txt
show() {
    name=$1
    shift
    # shellcheck disable=SC2086
    if ! $runner "$@" > "$out/$name.txt"; then
        cat "$out/$name.txt"
        return 1
    fi
}

# ------------------------------------------------------ the vocabularies
CLASSES=$(sed -n 's/^ *RMGUI_STYLE_CLASS_\([A-Z_0-9]*\),$/\1/p' rmgui/core/style.h |
    grep -v '^COUNT$')
# The flag names every receipt's `names=` field is spelled from.
STATES=$(sed -n '/const char \*const FLAGS\[RMGUI_STYLE_STATE_FLAG_COUNT\]/,/};/p' \
    rmgui/core/style_resolve.c | grep -o '"[A-Z_]*"' | tr -d '"')
KINDS=$(sed -n '/typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED/,/RMGUI_LAYOUT_NODE_KIND_COUNT/p' \
    rmgui/core/layout.h | grep -o 'RMGUI_LAYOUT_NODE_KIND_[A-Z_]*' |
    sed 's/^RMGUI_LAYOUT_NODE_KIND_//' | grep -v '^COUNT$')
NODE_CAP=$(sed -n 's/^#define RMGUI_LAYOUT_MAX_NODES \([0-9]*\).*/\1/p' rmgui/core/layout.h)
class_count=$(printf '%s\n' "$CLASSES" | wc -l | tr -d ' ')
state_count=$(printf '%s\n' "$STATES" | wc -l | tr -d ' ')
kind_count=$(printf '%s\n' "$KINDS" | wc -l | tr -d ' ')
[ "$class_count" -gt 0 ] && [ "$state_count" -gt 0 ] && [ "$kind_count" -gt 0 ] &&
    [ -n "$NODE_CAP" ] ||
    fail "could not extract the style/kernel vocabularies from rmgui/"

# ------------------------------------------------------- 1. the receipts
show receipt-boot --page 0 --receipt || fail "the surface did not render page 0"
pages=$(sed -n 's/^rmgui-showcase: target=[a-z]* .*pages=\([0-9]*\) .*/\1/p' \
    "$out/receipt-boot.txt")
[ -n "$pages" ] && [ "$pages" -gt 0 ] || fail "the surface published no page count"
max_nodes=0
for page in $(seq 0 $((pages - 1))); do
    show "receipt-$page" --page "$page" --receipt || fail "page $page did not render"
    nodes=$(sed -n 's/^rmgui-showcase: target=[a-z]* .*nodes=\([0-9]*\) .*/\1/p' \
        "$out/receipt-$page.txt")
    [ -n "$nodes" ] || fail "page $page emitted no node count"
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "page $page arranged $nodes nodes, at or over RMGUI_LAYOUT_MAX_NODES=$NODE_CAP"
    [ "$nodes" -le "$max_nodes" ] || max_nodes=$nodes
    # `rgb`/`edge_rgb` are declaration-derived, `painted`/`edge_painted` are
    # what the painters left there. `sampled=0` means the kernel clipped the
    # specimen out of its viewport: reported, never compared.
    awk -v page="$page" '
        /^rmgui-showcase: SPEC / {
            rgb = ""; painted = ""; edge = ""; edge_painted = ""; sampled = "";
            for (i = 1; i <= NF; ++i) {
                if ($i ~ /^rgb=/) rgb = substr($i, 5);
                if ($i ~ /^painted=/) painted = substr($i, 9);
                if ($i ~ /^edge_rgb=/) edge = substr($i, 10);
                if ($i ~ /^edge_painted=/) edge_painted = substr($i, 14);
                if ($i ~ /^sampled=/) sampled = substr($i, 9);
            }
            if (rgb == "" || painted == "" || edge == "" ||
                edge_painted == "" || sampled == "") {
                printf("page %s: a specimen row is missing its sample pair\n",
                       page);
                bad = 1;
            } else if (sampled == "1" &&
                       (rgb != painted || edge != edge_painted)) {
                printf("page %s: %s\n", page, $0);
                bad = 1;
            }
            rows++;
            if (sampled == "1") sampled_rows++;
        }
        END {
            if (rows == 0) { printf("page %s painted no specimen\n", page); bad = 1 }
            if (sampled_rows == 0) {
                printf("page %s clipped every specimen it has\n", page);
                bad = 1;
            }
            exit bad ? 1 : 0
        }' "$out/receipt-$page.txt" ||
        fail "a specimen's painted pixel disagrees with the installed declaration (page $page)"
    # `boxed=1`: the specimen's content box is non-empty, inside the
    # element's rect, and the box its face insets to.
    awk '
        /^rmgui-showcase: TEXT / && !/inside=1/ { print; bad = 1 }
        /^rmgui-showcase: TEXT / && /truncated=1/ { print; bad = 1 }
        /^rmgui-showcase: VAR / && !/truncated=0/ { print; bad = 1 }
        /^rmgui-showcase: SPEC / && !/boxed=1/ { print; bad = 1 }
        END { exit bad ? 1 : 0 }' "$out/receipt-$page.txt" ||
        fail "page $page paints text or specimen content outside its box, or truncates a name"
done

cat "$out"/receipt-[0-9]*.txt > "$out/receipts.txt"
for class in $CLASSES; do
    hosts=$(grep -c "^rmgui-showcase: PAGE .*class[0-9]*=$class\( \|$\)" \
        "$out/receipt-0.txt" || true)
    [ "$hosts" = "1" ] ||
        fail "RMGUI_STYLE_CLASS_$class appears on $hosts pages of the page table, expected exactly 1"
    grep -q "SPEC .*vocabulary=$class " "$out/receipts.txt" ||
        fail "no specimen for $class"
done
for kind in $KINDS; do
    grep -q "SPEC .*vocabulary=$kind states=0 names=- " "$out/receipts.txt" ||
        fail "no kernel-vocabulary specimen for RMGUI_LAYOUT_NODE_KIND_$kind"
done
live_pages=$(grep -c '^rmgui-showcase: SPEC .*live=1' "$out/receipts.txt" || true)
[ "$live_pages" = "$((pages - 1))" ] ||
    fail "$live_pages live elements across $pages pages: every class page must have exactly one"

# ------------------------------------------- 2. the live element's state SET
live_states_at() {
    sed -n 's/^rmgui-showcase: LIVE .*states=\([0-9]*\) names=.*/\1/p' "$1" |
        sed -n "$2p"
}

for page in $(seq 0 $((pages - 2))); do
    label=$(sed -n "s/^rmgui-showcase: target=[a-z]* .*page=$page label=\([A-Z_]*\) nodes.*/\1/p" \
        "$out/receipt-$page.txt")
    # Seven observations in one process: hover; hover+pressed;
    # hover+focused+selected; focused+selected (pointer left); focused
    # (clicked again, selection cleared); disabled+selected;
    # focused+disabled+selected.
    show "interact-$page" --page "$page" \
        --pointer live --receipt \
        --press --receipt \
        --release --receipt \
        --leave --receipt \
        --click live --leave --receipt \
        --click live --click toggle --leave --receipt \
        --click live --click live --leave --receipt ||
        fail "interaction script failed on page $page"
    # An activated DROPDOWN opens its popup, whose input scope owns the focus,
    # so FOCUSED is absent while it is open. A DISABLED dropdown never opens,
    # so the last observation keeps the focus the click gave it.
    if [ "$label" = "DROPDOWN" ]; then
        sequence='1 3 17 16 0 24 28'
    else
        sequence='1 3 21 20 4 24 28'
    fi
    n=1
    for expected in $sequence; do
        observed=$(live_states_at "$out/interact-$page.txt" "$n")
        [ "$observed" = "$expected" ] ||
            fail "page $page ($label) step $n reported live states $observed, expected $expected (1 hover, 2 pressed, 4 focused, 8 disabled, 16 selected)"
        n=$((n + 1))
    done
    awk '/^rmgui-showcase: SPEC / && /live=1/ && /sampled=1/ {
            rgb = ""; painted = ""; edge = ""; edge_painted = "";
            for (i = 1; i <= NF; ++i) {
                if ($i ~ /^rgb=/) rgb = substr($i, 5);
                if ($i ~ /^painted=/) painted = substr($i, 9);
                if ($i ~ /^edge_rgb=/) edge = substr($i, 10);
                if ($i ~ /^edge_painted=/) edge_painted = substr($i, 14);
            }
            if (rgb != painted || edge != edge_painted) { print; bad = 1 }
            rows++;
        }
        END { if (rows < 7) { printf("only %d live rows observed\n", rows); bad = 1 }
              exit bad ? 1 : 0 }' "$out/interact-$page.txt" ||
        fail "the live element's painted pixels did not follow its state set on page $page"

    # Tab alone reaches the live element within the page's focus order.
    set -- --page "$page"
    tab=0
    while [ "$tab" -lt 24 ]; do
        set -- "$@" --key tab --receipt
        tab=$((tab + 1))
    done
    show "keyboard-$page" "$@" || fail "keyboard script failed on page $page"
    grep -q '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' \
        "$out/keyboard-$page.txt" ||
        fail "page $page ($label): Tab never focused the live element"
done

printf 'showcase: PASS %s pages hosting %s classes, one live element each; %s node kinds demonstrated; %s state flags reachable by pointer and keyboard; busiest page %s of RMGUI_LAYOUT_MAX_NODES=%s nodes\n' \
    "$pages" "$class_count" "$kind_count" "$state_count" "$max_nodes" "$NODE_CAP"
