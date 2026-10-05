# shellcheck shell=sh
# Middle-button panning (rmgui_showcase_pointer_middle), sourced by
# tests/showcase.sh with its helpers (show, fail, receipt_has) in scope.
# Offsets are read from the HOT labels of SCROLL, TEXT's DOCUMENT view
# and the Settings list: `offset=Y` or `offset=X,Y`.

# pan_y <file> <n> <hotspot>: the Y offset in the n-th receipt's label of
# the first HOT line named <hotspot>
pan_y() {
    awk -v n="$2" -v hot="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=" hot {
            if (match($0, /offset=[0-9]+(,[0-9]+)?/)) {
                v = substr($0, RSTART + 7, RLENGTH - 7)
                sub(/.*,/, "", v)
                print v
            }
            exit
        }' "$1"
}
# pan_thumb_y <file> <n>: the top edge of the n-th receipt's first
# scroll-thumb-y (the Y pane's)
pan_thumb_y() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=scroll-thumb-y" {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) { split(substr($i, 6), a, ","); print a[2]; exit }
        }' "$1"
}

# pan-1 kernel SCROLL: the Y pane wheeled to 90, then held with the middle
# button: +40 px down shows content above (offset 50) and lifts the thumb;
# far up clamps to the maximum and far down to 0; after the release a move
# pans nothing. Catches content that moves against the hand (130), offsets
# that escape [0, max], a pan the release does not end, and bars that do not
# follow.
f=$out/pan-kernel.txt
show pan-kernel --page "$(page_of SCROLL)" --pointer scroll-y --wheel 3 --receipt --press-middle \
    --pointer @0,40 --receipt --pointer @0,-1000 --receipt --pointer @0,5000 --receipt \
    --release-middle --pointer @0,-4000 --receipt || fail "pan-kernel did not run"
pan_max=$(sed -n 's/^rmgui-showcase: HOT hotspot=scroll-y .* max=0,\([0-9]*\) .*/\1/p' "$f" | head -n 1)
[ "$(pan_y "$f" 1 scroll-y)" = 90 ] && [ "$(pan_y "$f" 2 scroll-y)" = 50 ] &&
    [ "$(pan_thumb_y "$f" 2)" -lt "$(pan_thumb_y "$f" 1)" ] &&
    [ -n "$pan_max" ] && [ "$pan_max" -gt 90 ] &&
    [ "$(pan_y "$f" 3 scroll-y)" = "$pan_max" ] &&
    [ "$(pan_y "$f" 4 scroll-y)" = 0 ] && [ "$(pan_y "$f" 5 scroll-y)" = 0 ] ||
    fail "pan-kernel: the middle drag did not move the Y pane with the hand, clamped, thumb following, until the release: $(grep -E 'hotspot=scroll-(y|thumb-y) ' "$f" | tr '\n' '|')"

# pan-2 host panes and the Settings list: 100 px up under a held middle
# button scrolls the SCROLL page's host-painted pane, the DOCUMENT page's
# code pane and the Settings window's list by 100 (the list to its maximum
# when that is less). Catches a pan that only knows kernel SCROLL nodes (the
# panes a page paints itself are not offered) and one the Settings window's
# chrome swallows.
show pan-panes --page "$(page_of SCROLL)" --pointer scroll-pane --press-middle --pointer @0,-100 \
    --receipt --release-middle --page "$(page_of TEXT)" --click page-view:1 --pointer doc-code --press-middle \
    --pointer @0,-100 --receipt --release-middle --click settings \
    --pointer settings-list --press-middle --pointer @0,-100 --receipt ||
    fail "pan-panes did not run"
f=$out/pan-panes.txt
pan_list_max=$(sed -n 's/^rmgui-showcase: HOT hotspot=settings-list .* max=\([0-9]*\)".*/\1/p' "$f" | head -n 1)
[ -n "$pan_list_max" ] && [ "$pan_list_max" -gt 0 ] || fail "pan-panes: the Settings list has nothing to scroll"
[ "$pan_list_max" -lt 100 ] || pan_list_max=100
[ "$(pan_y "$f" 1 scroll-pane)" = 100 ] && [ "$(pan_y "$f" 2 doc-code)" = 100 ] &&
    [ "$(pan_y "$f" 3 settings-list)" = "$pan_list_max" ] ||
    fail "pan-panes: a middle drag did not pan the host pane, the code pane and the Settings list: $(grep -E 'hotspot=(scroll-pane|doc-code|settings-list) ' "$f" | tr '\n' '|')"

# pan-3 buttons: at the same place on the code pane, a primary drag of +40
# px selects and leaves the offset where the wheel put it, and a middle drag
# of +40 px pans it by 40. Catches a middle button routed as the primary
# (a selection, no pan) and a primary drag that pans.
f=$out/pan-buttons.txt
show pan-buttons --page "$(page_of TEXT)" --click page-view:1 --pointer doc-code --wheel 3 --receipt --drag doc-code @0,40 \
    --receipt --pointer doc-code --press-middle --pointer @0,40 --receipt ||
    fail "pan-buttons did not run"
[ "$(pan_y "$f" 1 doc-code)" = 90 ] && [ "$(pan_y "$f" 2 doc-code)" = 90 ] &&
    [ "$(pan_y "$f" 3 doc-code)" = 50 ] ||
    fail "pan-buttons: the primary drag panned, or the middle drag did not: $(grep -E 'hotspot=doc-code ' "$f" | tr '\n' '|')"

# pan-4 inert: a middle press and release on the live BUTTON leave it
# HOVER alone and activate nothing. Catches a middle press that reaches the
# element (PRESSED, then ACTIVATE, FOCUSED and SELECTED).
f=$out/pan-inert.txt
show pan-inert --page 0 --pointer live --press-middle --receipt --release-middle --receipt ||
    fail "pan-inert did not run"
receipt_has "$f" 1 '^rmgui-showcase: LIVE .* names=HOVER .* activations=0$' &&
    receipt_has "$f" 2 '^rmgui-showcase: LIVE .* names=HOVER .* activations=0$' &&
    ! grep -q '^rmgui-showcase: EMIT .* event=activate ' "$f" ||
    fail "pan-inert: a middle click pressed, focused or activated the live button: $(grep -E ': (LIVE|INPUT|EMIT) ' "$f" | tr '\n' '|')"
printf 'pan: middle drag of kernel SCROLL panes, host-painted panes and the Settings list, with the hand, clamped, bars following, never an element event PASS\n'
