# shellcheck shell=sh
# The MOTION page (page 16) at the UI scale; sourced by tests/showcase.sh
# with its helpers (show, fail, motion) in scope.

# motion_2x <v100> <v200> <tolerance>: v200 is 2 * v100 within tolerance
motion_2x() {
    awk -v a="$1" -v b="$2" -v t="$3" 'BEGIN {
        d = b - 2 * a; if (d < 0) d = -d; exit (a != "" && b != "" && d <= t) ? 0 : 1 }'
}
# motion_lifted <file>: of its 2nd MOTION line, the card's painted offset
# (Q16 x y) and its bounds relative to its arranged rect (x y w h)
motion_lifted() {
    # shellcheck disable=SC2046
    set -- $(motion "$1" 2 card rect | tr ',' ' ') $(motion "$1" 2 card offset | tr ',' ' ') \
        $(motion "$1" 2 bounds | tr ',' ' ')
    [ "$#" = 10 ] && echo "$5 $6 $(($7 - $1)) $(($8 - $2)) $9 ${10}"
}

# x-motion-scale: the same shake, refusal and lift, scripted at scale 100 and
# at scale 200 with the pointer moved twice as many device px, move the same
# physical distance: the shake and refusal offsets and the card's painted
# offset (its lift rise included) are 2x within their rounding, its bounds
# about its arranged rect (shadow drop and blur included) 2x within the
# pixel each edge rounds out to, and its scale, sway rotation and shadow
# alpha are equal. At 100, 200 and 300 the lifted card is painted where it
# was carried (a quarter down its face, that pixel differs from the resting
# sheet's). Catches a shake amplitude, lift rise, shadow drop or blur left
# in 1x px (half the motion at 200), a sway threshold left in 1x px/s
# (double the sway), a card layer allocated in 1x px (refused the scaled
# card, which is then not painted), and a shadow blur not clamped to
# RMGUI_LAYER_BLUR_MAX (18 px at 300: the layer refuses the card).
for motion_pct in 100 200 300; do
    motion_step=$((40 * motion_pct / 100))
    motion_w=$((1180 * motion_pct / 100))
    f=$out/x-motion-scale-$motion_pct.txt
    show "x-motion-scale-$motion_pct" --size "${motion_w}x$((760 * motion_pct / 100))" \
        --scale "$motion_pct" --page 16 --click shake --click locked --advance 20 --receipt \
        --sheet "$out/motion-rest.raw" --pointer card --press --advance 100 \
        --pointer "@$motion_step,0" --advance 16 --pointer "@$motion_step,0" --advance 16 \
        --receipt --sheet "$out/motion-lift.raw" ||
        fail "x-motion-scale did not run at scale $motion_pct"
    # shellcheck disable=SC2046
    set -- $(motion "$f" 2 card rect | tr ',' ' ') $(motion "$f" 2 card offset | tr ',' ' ')
    [ "$#" = 6 ] || fail "x-motion-scale: no card rect or offset at scale $motion_pct"
    motion_x=$(($1 + $3 / 2 + $5 / 65536))
    motion_y=$(($2 + $4 / 4 + $6 / 65536))
    [ "$(pixel "$out/motion-lift.raw" "$motion_w" "$motion_x" "$motion_y")" != \
        "$(pixel "$out/motion-rest.raw" "$motion_w" "$motion_x" "$motion_y")" ] ||
        fail "x-motion-scale: at scale $motion_pct the lifted card is not painted where it was carried ($motion_x,$motion_y)"
done
rm -f "$out"/motion-*.raw
f=$out/x-motion-scale-100.txt
f2=$out/x-motion-scale-200.txt
# shellcheck disable=SC2046
set -- $(motion_lifted "$f") $(motion_lifted "$f2")
[ "$#" = 12 ] || fail "x-motion-scale: no card rect, offset or bounds"
[ "$(motion "$f" 1 shake dx)" != 0 ] && [ "$(motion "$f" 1 refuse dx)" != 0 ] &&
    [ "$(motion "$f" 2 card held)" = 1 ] && [ "$2" -lt 0 ] &&
    motion_2x "$(motion "$f" 1 shake dx)" "$(motion "$f2" 1 shake dx)" 1 &&
    motion_2x "$(motion "$f" 1 refuse dx)" "$(motion "$f2" 1 refuse dx)" 1 &&
    motion_2x "$1" "$7" 2 && motion_2x "$2" "$8" 2 && motion_2x "$3" "$9" 4 &&
    motion_2x "$4" "${10}" 4 && motion_2x "$5" "${11}" 4 && motion_2x "$6" "${12}" 4 &&
    [ "$(motion "$f" 2 card scale)" = "$(motion "$f2" 2 card scale)" ] &&
    [ "$(motion "$f" 2 card rotation)" = "$(motion "$f2" 2 card rotation)" ] &&
    [ "$(motion "$f" 2 card shadow)" = "$(motion "$f2" 2 card shadow)" ] ||
    fail "x-motion-scale: at scale 200 the motion is not the scale-100 motion at 2x: $(grep ': MOTION ' "$f2" | tr '\n' '|') against $(grep ': MOTION ' "$f" | tr '\n' '|')"

# x-motion-rescaled: rescaled to 200 from 100 with the badge popped and the
# card thrown, then lifted, the page reads and paints as a fresh --scale 200
# run of the same clock: its MOTION line, and every sheet row the lifted
# card's bounds span. Catches page state that survives the rescale (the
# badge, the card's springs) and layers still sized for scale 100 (the
# lifted card is refused its surface and not painted).
motion_lift="--pointer card --press --advance 100 --pointer @80,0 --advance 16 --pointer @80,0 --advance 16"
# shellcheck disable=SC2086
show x-motion-fresh --size 2360x1520 --scale 200 --page 16 --advance 482 $motion_lift \
    --receipt --sheet "$out/motion-fresh.raw" || fail "x-motion-rescaled: the fresh run did not run"
# shellcheck disable=SC2086
show x-motion-rescaled --page 16 --click pop --advance 400 --pointer card --press --advance 50 \
    --pointer @20,0 --advance 16 --release --advance 16 --resize 2360x1520@200 $motion_lift \
    --receipt --sheet "$out/motion-rescaled.raw" || fail "x-motion-rescaled did not run"
a=$(grep '^rmgui-showcase: MOTION ' "$out/x-motion-fresh.txt")
b=$(grep '^rmgui-showcase: MOTION ' "$out/x-motion-rescaled.txt")
[ -n "$a" ] && [ "$a" = "$b" ] ||
    fail "x-motion-rescaled: rescaled from 100 the MOTION line reads '$b'; fresh at 200 it reads '$a'"
# shellcheck disable=SC2046
set -- $(motion "$out/x-motion-fresh.txt" 1 bounds | tr ',' ' ')
[ "$#" = 4 ] && [ "$4" -gt 0 ] || fail "x-motion-rescaled: no lifted card bounds"
dd if="$out/motion-fresh.raw" bs=$((2360 * 4)) skip="$2" count="$4" of="$out/motion-a.raw" 2>/dev/null &&
    dd if="$out/motion-rescaled.raw" bs=$((2360 * 4)) skip="$2" count="$4" of="$out/motion-b.raw" 2>/dev/null ||
    fail "x-motion-rescaled: the card rows could not be read"
cmp -s "$out/motion-a.raw" "$out/motion-b.raw" ||
    fail "x-motion-rescaled: rescaled from 100, the lifted card paints differently from a fresh scale-200 run (rows $2..$(($2 + $4)))"
rm -f "$out"/motion-*.raw
