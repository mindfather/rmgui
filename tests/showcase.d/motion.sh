# shellcheck shell=sh
# The MOTION page at the UI scale; sourced by tests/showcase.sh
# with its helpers (show, fail, motion) in scope.

motion_page=$(page_of MOTION)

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
# card, which is then not painted), or a shadow blur allowance left in 1x px.
for motion_pct in 100 200 300; do
    motion_step=$((40 * motion_pct / 100))
    motion_w=$((1180 * motion_pct / 100))
    f=$out/x-motion-scale-$motion_pct.txt
    show "x-motion-scale-$motion_pct" --size "${motion_w}x$((760 * motion_pct / 100))" \
        --scale "$motion_pct" --page "$motion_page" --click shake --click locked --advance 20 --receipt \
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
show x-motion-fresh --size 2360x1520 --scale 200 --page "$motion_page" --advance 482 $motion_lift \
    --receipt --sheet "$out/motion-fresh.raw" || fail "x-motion-rescaled: the fresh run did not run"
# shellcheck disable=SC2086
show x-motion-rescaled --page "$motion_page" --click pop --advance 400 --pointer card --press --advance 50 \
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

# A declaration loaded while the page is live changes the same in-flight
# shake without restarting its phase; a separately loaded declaration changes
# the refusal, hover, pop, and lifted card in the real painted page. A fixed
# exhibit magnitude would give identical receipts/sheets on both styles.
show x-motion-style-export --page "$motion_page" --export --export-text "$out/motion-style-base.kdl" ||
    fail "x-motion-style: could not export the starting declaration"
awk '
    /^button \{$/ { button = 1 }
    button && /^}$/ { button = 0 }
    button && $1 == "press-shake-amplitude" { $0 = "    press-shake-amplitude 20"; ++changed }
    button && $1 == "press-shake-duration-ms" { $0 = "    press-shake-duration-ms 900"; ++changed }
    button && $1 == "refusal-shake-amplitude" { $0 = "    refusal-shake-amplitude 22"; ++changed }
    button && $1 == "refusal-shake-duration-ms" { $0 = "    refusal-shake-duration-ms 1000"; ++changed }
    button && $1 == "press-pop-scale-pct" { $0 = "    press-pop-scale-pct 125"; ++changed }
    button && $1 == "hover-glow-blur" { $0 = "    hover-glow-blur 1"; ++changed }
    button && $1 == "lift-scale-pct" { $0 = "    lift-scale-pct 125"; ++changed }
    button && $1 == "lift-shadow-blur" { $0 = "    lift-shadow-blur 12"; ++changed }
    button && $1 == "spring-preset" { $0 = "    spring-preset springy"; ++changed }
    button && $1 == "hover-glow" { $0 = "    hover-glow 255 0 0 255"; ++changed }
    button && $1 == "lift-shadow" { $0 = "    lift-shadow 0 255 0 255"; ++changed }
    { print }
    END { if (changed != 11) exit 1 }
' "$out/motion-style-base.kdl" > "$out/motion-style-custom.kdl" ||
    fail "x-motion-style: could not change all eleven BUTTON motion declarations"
show x-motion-style-before --page "$motion_page" --click shake --advance 60 --receipt \
    --style "$out/motion-style-custom.kdl" --receipt ||
    fail "x-motion-style: in-flight edit did not run"
before=$out/x-motion-style-before.txt
[ "$(motion "$before" 1 shake dx)" != 0 ] &&
    [ "$(motion "$before" 2 clock)" = "$(motion "$before" 1 clock)" ] &&
    [ "$(motion "$before" 2 shake dx)" != "$(motion "$before" 1 shake dx)" ] &&
    [ "$(( $(motion "$before" 1 shake dx) * $(motion "$before" 2 shake dx) ))" -gt 0 ] &&
    [ "$(motion "$before" 2 moving)" = 1 ] ||
    fail "x-motion-style: active shake did not change at the same explicit clock"
show x-motion-style-base --page "$motion_page" --click shake --pointer locked --press --receipt \
    --release --advance 60 --receipt --pointer pulse --advance 280 --receipt \
    --click pop --advance 500 --receipt --pointer card --press --advance 120 \
    --receipt --sheet "$out/motion-style-base.raw" ||
    fail "x-motion-style: builtin animation did not run"
show x-motion-style-custom --style "$out/motion-style-custom.kdl" --page "$motion_page" \
    --click shake --pointer locked --press --receipt --release --advance 60 --receipt \
    --pointer pulse --advance 280 --receipt --click pop --advance 500 --receipt \
    --pointer card --press --advance 120 --receipt \
    --sheet "$out/motion-style-custom.raw" ||
    fail "x-motion-style: authored animation did not run"
base=$out/x-motion-style-base.txt custom=$out/x-motion-style-custom.txt
receipt_has "$custom" 1 '^rmgui-showcase: INPUT event=POINTER_PRESS .*target=locked result=REFUSED ' &&
    [ "$(motion "$custom" 2 shake dx)" != "$(motion "$base" 2 shake dx)" ] &&
    [ "$(motion "$custom" 2 refuse dx)" != "$(motion "$base" 2 refuse dx)" ] &&
    [ "$(motion "$custom" 2 shake dx)" != "$(motion "$custom" 2 refuse dx)" ] &&
    [ "$(motion "$custom" 3 pulse face)" != "$(motion "$base" 3 pulse face)" ] &&
    [ "$(motion "$custom" 4 pop scale)" = 81920 ] &&
    [ "$(motion "$custom" 5 card scale)" -gt "$(motion "$base" 5 card scale)" ] &&
    [ "$(motion "$custom" 5 card shadow)" -gt "$(motion "$base" 5 card shadow)" ] &&
    [ "$(motion "$custom" 5 bounds)" != "$(motion "$base" 5 bounds)" ] &&
    [ "$(motion "$custom" 5 identity_equal)" = 1 ] &&
    ! cmp -s "$out/motion-style-base.raw" "$out/motion-style-custom.raw" ||
    fail "x-motion-style: the BUTTON motion declarations did not change animation pixels and receipts"
rm -f "$out"/motion-style-*.raw
show x-motion-style-duration --style "$out/motion-style-custom.kdl" --page "$motion_page" \
    --click shake --advance 600 --receipt --click locked --advance 600 --receipt ||
    fail "x-motion-style: long authored shakes did not run"
show x-motion-style-duration-base --page "$motion_page" --click shake --advance 600 \
    --receipt --click locked --advance 600 --receipt ||
    fail "x-motion-style: short builtin shakes did not run"
[ "$(motion "$out/x-motion-style-duration.txt" 1 shake dx)" != 0 ] &&
    [ "$(motion "$out/x-motion-style-duration-base.txt" 1 shake dx)" = 0 ] &&
    [ "$(motion "$out/x-motion-style-duration.txt" 2 moving)" = 1 ] &&
    [ "$(motion "$out/x-motion-style-duration-base.txt" 2 moving)" = 0 ] ||
    fail "x-motion-style: authored shake/refusal durations did not govern the active effect"
sed 's/^    spring-preset springy$/    spring-preset balanced/' \
    "$out/motion-style-custom.kdl" > "$out/motion-style-balanced.kdl"
show x-motion-style-spring --style "$out/motion-style-balanced.kdl" --page "$motion_page" \
    --pointer card --press --advance 120 --receipt ||
    fail "x-motion-style: balanced spring did not run"
show x-motion-style-springy --style "$out/motion-style-custom.kdl" --page "$motion_page" \
    --pointer card --press --advance 120 --receipt ||
    fail "x-motion-style: springy spring did not run"
[ "$(motion "$out/x-motion-style-spring.txt" 1 card scale)" != \
    "$(motion "$out/x-motion-style-springy.txt" 1 card scale)" ] ||
    fail "x-motion-style: changing the BUTTON spring preset did not change lift"

# Hold every other declaration, clock and input fixed: a glow blur left as
# a constant would yield identical pulse sheets; a fixed shadow blur would
# leave the card bounds unchanged.
sed 's/^    hover-glow-blur 1$/    hover-glow-blur 0/' \
    "$out/motion-style-custom.kdl" > "$out/motion-style-no-glow-blur.kdl"
show x-motion-style-glow --style "$out/motion-style-custom.kdl" --page "$motion_page" \
    --pointer pulse --advance 300 --sheet "$out/motion-style-glow.raw" ||
    fail "x-motion-style: authored hover glow did not render"
show x-motion-style-no-glow --style "$out/motion-style-no-glow-blur.kdl" --page "$motion_page" \
    --pointer pulse --advance 300 --sheet "$out/motion-style-no-glow.raw" ||
    fail "x-motion-style: unblurred hover glow did not render"
! cmp -s "$out/motion-style-glow.raw" "$out/motion-style-no-glow.raw" ||
    fail "x-motion-style: changing only the hover blur did not change pixels"
sed 's/^    lift-shadow-blur 12$/    lift-shadow-blur 0/' \
    "$out/motion-style-custom.kdl" > "$out/motion-style-no-shadow-blur.kdl"
show x-motion-style-no-shadow --style "$out/motion-style-no-shadow-blur.kdl" \
    --page "$motion_page" --pointer card --press --advance 120 --receipt ||
    fail "x-motion-style: unblurred lift shadow did not render"
solid=$out/x-motion-style-no-shadow.txt springy=$out/x-motion-style-springy.txt
[ "$(motion "$solid" 1 card scale)" = "$(motion "$springy" 1 card scale)" ] &&
    [ "$(motion "$solid" 1 card shadow)" = "$(motion "$springy" 1 card shadow)" ] &&
    [ "$(motion "$solid" 1 bounds)" != "$(motion "$springy" 1 bounds)" ] ||
    fail "x-motion-style: changing only the lift blur did not change bounds"
rm -f "$out"/motion-style-*.raw

# The caller-owned face and its cast share four device-pixel radii. Exercise
# the live radius, equal/mixed and cast toggles at fractional as well as integer DPI.
for rounded_pct in 100 200 250; do
    rounded_w=$((1280 * rounded_pct / 100))
    rounded_h=$((800 * rounded_pct / 100))
    rounded_r=$((18 * rounded_pct / 100))
    rounded_file=$out/x-rounded-motion-$rounded_pct.txt
    show "x-rounded-motion-$rounded_pct" --size "${rounded_w}x${rounded_h}" \
        --scale "$rounded_pct" --page "$motion_page" --click corners --receipt \
        --pointer card --press --advance 120 --pointer "@$((20 * rounded_pct / 100)),0" \
        --advance 16 --receipt --sheet "$out/rounded-motion-mixed.raw" --release \
        --advance 1200 --click corners --receipt --pointer card --press --advance 120 \
        --sheet "$out/rounded-motion-equal.raw" --release --advance 1200 \
        --click radius --receipt --click cast --pointer card --press --advance 120 --receipt ||
        fail "rounded Motion controls refused at $rounded_pct%"
    [ "$(motion "$rounded_file" 1 radii)" = "$rounded_r,$((rounded_r / 8)),$((rounded_r * 2 / 3)),0" ] &&
        [ "$(motion "$rounded_file" 2 card held)" = 1 ] &&
        [ "$(motion "$rounded_file" 2 card shadow)" -gt 0 ] &&
        [ "$(motion "$rounded_file" 3 radii)" = "$rounded_r,$rounded_r,$rounded_r,$rounded_r" ] &&
        [ "$(motion "$rounded_file" 4 radii)" != "$(motion "$rounded_file" 3 radii)" ] &&
        [ "$(motion "$rounded_file" 5 casts)" = 0 ] &&
        [ "$(motion "$rounded_file" 5 card shadow)" = 0 ] &&
        ! cmp -s "$out/rounded-motion-mixed.raw" "$out/rounded-motion-equal.raw" ||
        fail "rounded Motion face/cast geometry or toggle failed at $rounded_pct%"
done
rm -f "$out"/rounded-motion-*.raw

# DRAW > PATHS exposes rounded geometry as real controls, not receipts only.
show x-paths-rounded --page "$(page_of DRAW)" --click page-view:4 \
    --click path-cap --click path-join --click path-dash --click path-width \
    --click path-fill-rule --click path-radius --click path-corners --click path-glow \
    --pointer path-control --press --pointer @24,16 --release --receipt ||
    fail "PATHS rounded/stroke controls or curve handle refused"
grep -q 'event=paths-corners value=radius=0 corners=equal glow=0' "$out/x-paths-rounded.txt" &&
    receipt_has "$out/x-paths-rounded.txt" 1 \
        '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=path-control result=CHANGE ' ||
    fail "PATHS rounded controls or handle did not change"
for paths_pct in 100 200 250; do
    show "x-paths-round-dashes-$paths_pct" --size "$((1280 * paths_pct / 100))x$((800 * paths_pct / 100))" \
        --scale "$paths_pct" --page "$(page_of DRAW)" --click page-view:4 \
        --click path-cap --click path-join --click path-dash --click path-width \
        --click path-fill-rule --drag path-control @24,16 --receipt ||
        fail "PATHS round dashed geometry refused at $paths_pct%"
    receipt_has "$out/x-paths-round-dashes-$paths_pct.txt" 1 \
        '^rmgui-showcase: PLAY .*diagnostic=""$' ||
        fail "PATHS round dashes exhausted caller geometry at $paths_pct%"
done
printf 'showcase rounded Motion: matching four-corner casts, DPI, drag and toggles; PATHS controls PASS\n'
