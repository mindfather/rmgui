# shellcheck shell=sh
# Pointer-anchored overlays (RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER), sourced
# by tests/showcase.sh with its helpers (show, fail) in scope. The layer
# every overlay is placed in is the page's root LAYER, which is the surface
# (the LAYOUT line's size=). An overlay W x H opened at pointer (px, py)
# must have a corner at the pointer and lie inside the layer, and per axis
# it extends right of (below) the pointer when that fits, else left of
# (above) it when that fits, else it is clamped into the layer.

# ov_expect <p> <size> <layer-extent>: where that rule starts the overlay on
# one axis of a layer starting at 0
ov_expect() {
    if [ $(($1 + $2)) -le "$3" ]; then
        echo "$1"
    elif [ $(($1 - $2)) -ge 0 ]; then
        echo $(($1 - $2))
    elif [ $(($3 - $2)) -lt 0 ]; then
        echo 0
    else
        echo $(($3 - $2))
    fi
}

# ov_check <what> <px> <py> <x,y,w,h>: the overlay published at <x,y,w,h>
# for a pointer at (px, py) obeys the rule above in the ov_w x ov_h layer
ov_check() {
    IFS=, read -r ox oy ow oh <<EOF
$4
EOF
    [ -n "$oh" ] || fail "$1: no overlay rect published for the pointer at $2,$3"
    { [ "$ox" = "$2" ] || [ $((ox + ow)) = "$2" ]; } &&
        { [ "$oy" = "$3" ] || [ $((oy + oh)) = "$3" ]; } ||
        fail "$1: no corner of $4 is at the pointer $2,$3"
    [ "$ox" -ge 0 ] && [ "$oy" -ge 0 ] && [ $((ox + ow)) -le "$ov_w" ] &&
        [ $((oy + oh)) -le "$ov_h" ] ||
        fail "$1: $4 at the pointer $2,$3 leaves the ${ov_w}x$ov_h layer"
    [ "$ox,$oy" = "$(ov_expect "$2" "$ow" "$ov_w"),$(ov_expect "$3" "$oh" "$ov_h")" ] ||
        fail "$1: $4 at the pointer $2,$3 is not the corner that fits (top-left first, flipping per axis)"
}

# ov_spec <file> <n> <page>: the rect of the n-th receipt's SPEC line of <page>
ov_spec() {
    awk -v n="$2" -v page="page=$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "SPEC" && $3 == page {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) { print substr($i, 6); exit }
        }' "$1"
}

# ov_hot <file> <n> <hotspot> [<label>]: the rect of the n-th receipt's
# first HOT line named <hotspot> (and labelled <label>)
ov_hot() {
    awk -v n="$2" -v hot="hotspot=$3" -v label="${4:+label=\"$4\"}" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == hot && (label == "" || $5 == label) {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) { print substr($i, 6); exit }
        }' "$1"
}

# ov_placed <file> <n>: "asked placed x,y,w,h" of the n-th EMIT placed line
ov_placed() {
    sed -n 's/^rmgui-showcase: EMIT n=0 event=placed value=asked=\([A-Z_]*\) placed=\([A-Z_-]*\) rect=\([0-9,]*\).*/\1 \2 \3/p' \
        "$1" | sed -n "$2p"
}

ov_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=CONTEXT_MENU .*/\1/p' \
    "$out/receipt-boot.txt")
[ -n "$ov_page" ] || fail "overlay: no CONTEXT_MENU page"
f=$out/overlay-probe.txt
show overlay-probe --page "$ov_page" --receipt || fail "overlay-probe did not run"
IFS=, read -r bx by bw bh <<EOF
$(sed -n 's/^rmgui-showcase: LAYOUT .* sheet=\([0-9,]*\) .*/\1/p' "$f")
EOF
IFS=x read -r ov_w ov_h <<EOF
$(sed -n 's/^rmgui-showcase: LAYOUT size=\([0-9x]*\) .*/\1/p' "$f")
EOF
[ -n "$bh" ] && [ -n "$ov_h" ] || fail "overlay-probe: no LAYOUT sheet= or size="

# overlay-menu: a right click one pixel inside each corner of the page body,
# which is as near the sheet's corners as a right click opens the menu, then
# at its centre; Escape closes the menu between them. Near the right and
# bottom edges the menu has no room right of or below the pointer, so a
# corner other than its top-left must be at the pointer. Catches a menu
# kept top-left at the pointer and shifted into the sheet (no corner at the
# pointer), a flip on an axis that had room, and a menu left partly off the
# sheet.
ov_points="$((bx + 1)),$((by + 1)) $((bx + bw - 2)),$((by + 1))
$((bx + 1)),$((by + bh - 2)) $((bx + bw - 2)),$((by + bh - 2))
$((bx + bw / 2)),$((by + bh / 2))"
set --
for p in $ov_points; do
    set -- "$@" --context "$p" --receipt --key escape
done
f=$out/overlay-menu.txt
show overlay-menu --page "$ov_page" "$@" || fail "overlay-menu did not run"
n=1
for p in $ov_points; do
    ov_check "overlay-menu" "${p%,*}" "${p#*,}" "$(ov_spec "$f" "$n" "$ov_page")"
    n=$((n + 1))
done

# overlay-doc: the DOCUMENT page's menu at the code pane's far corner and
# its opposite one. Catches a second pointer-opened menu left on the old
# top-left placement.
f=$out/overlay-doc-probe.txt
show overlay-doc-probe --page 14 --receipt || fail "overlay-doc-probe did not run"
IFS=, read -r cx cy cw ch <<EOF
$(ov_hot "$f" 1 doc-code)
EOF
[ -n "$ch" ] || fail "overlay-doc-probe: no doc-code hotspot"
f=$out/overlay-doc.txt
show overlay-doc --page 14 --context "$((cx + cw - 2)),$((cy + ch - 2))" --receipt \
    --key escape --context "$((cx + 2)),$((cy + 2))" --receipt ||
    fail "overlay-doc did not run"
ov_check "overlay-doc" "$((cx + cw - 2))" "$((cy + ch - 2))" "$(ov_hot "$f" 1 doc-menu)"
ov_check "overlay-doc" "$((cx + 2))" "$((cy + 2))" "$(ov_hot "$f" 2 doc-menu)"

# overlay-popup: the OVERLAY page's CORNER_AT_POINTER canvas at its far
# corner (at the sheet's bottom-right: both flips) and its near one (room
# right and below: none), then the AT_POINTER canvas at its far corner,
# which keeps its top-left at the pointer clamped into the layer. Catches a
# pointer popup not routed through CORNER_AT_POINTER, and an AT_POINTER
# that changed with it.
f=$out/overlay-popup-probe.txt
show overlay-popup-probe --page 13 --receipt || fail "overlay-popup-probe did not run"
IFS=, read -r kx ky kw kh <<EOF
$(ov_hot "$f" 1 place corner-canvas)
EOF
IFS=, read -r ax ay aw ah <<EOF
$(ov_hot "$f" 1 place canvas)
EOF
[ -n "$kh" ] && [ -n "$ah" ] || fail "overlay-popup-probe: no canvas or corner-canvas hotspot"
f=$out/overlay-popup.txt
show overlay-popup --page 13 --click "$((kx + kw - 2)),$((ky + kh - 2))" --receipt --key escape \
    --click "$((kx + 2)),$((ky + 2))" --receipt --key escape \
    --click "$((ax + aw - 2)),$((ay + ah - 2))" --receipt ||
    fail "overlay-popup did not run"
# ov_popup <n> <asked>: the rect of the n-th popup, which asked <asked> and
# was read back as placed there
ov_popup() {
    ov_line=$(ov_placed "$f" "$1")
    case $ov_line in
    "$2 $2 "*) echo "${ov_line##* }" ;;
    *) fail "overlay-popup: popup $1 was not asked and placed $2: '$ov_line'" ;;
    esac
}
ov_rect=$(ov_popup 1 CORNER_AT_POINTER)
ov_check "overlay-popup" "$((kx + kw - 2))" "$((ky + kh - 2))" "$ov_rect"
ov_rect=$(ov_popup 2 CORNER_AT_POINTER)
ov_check "overlay-popup" "$((kx + 2))" "$((ky + 2))" "$ov_rect"
ov_rect=$(ov_popup 3 AT_POINTER)
IFS=, read -r ox oy ow oh <<EOF
$ov_rect
EOF
px=$((ax + aw - 2)) py=$((ay + ah - 2))
[ -n "$oh" ] &&
    [ "$ox" = "$([ $((px + ow)) -le "$ov_w" ] && echo "$px" || echo $((ov_w - ow)))" ] &&
    [ "$oy" = "$([ $((py + oh)) -le "$ov_h" ] && echo "$py" || echo $((ov_h - oh)))" ] ||
    fail "overlay-popup: the AT_POINTER canvas at $px,$py placed $ov_rect, not its top-left at the pointer clamped into the layer"
printf 'overlay: a pointer-opened menu or popup near every corner has the corner that fits at the pointer, inside the layer; AT_POINTER unchanged PASS\n'
