# shellcheck shell=sh
# The sway impulse on the MOTION page: Kick calls
# rmgui_element_sway_impulse on the card's sway (sourced by tests/showcase.sh
# with its helpers show, fail and motion in scope; the sheet is the default
# 1180x760).
#
sway_page=$(page_of MOTION)

# x-sway-kick: a kick at clock 0 rocks the resting card clockwise (rotation
# > 0 at 64 ms, the page moving and waking), swings it back past upright
# (rotation < 0 at 256 ms under BUTTON's builtin spring), and by 1756 ms has
# left it upright with the page asleep (moving 0, wake 0). Two kicks at one
# clock time rock it twice as far at 64 ms, within 2 Q16 turns of rounding.
# Four 16 ms advances give the MOTION line and the sheet one 64 ms advance
# gives. Catches Kick not reaching the sway, an impulse that never settles
# or leaves the host waking, a second impulse that replaces the first
# instead of adding to it, and a kick whose motion depends on the frame
# split.
f=$out/x-sway-kick.txt
show x-sway-kick --page "$sway_page" --click kick --leave --advance 64 --receipt \
    --sheet "$out/sway-kick-whole.raw" --advance 192 --receipt --advance 1500 --receipt ||
    fail "x-sway-kick did not run"
[ "$(motion "$f" 1 kicks)" = 1 ] && [ "$(motion "$f" 1 card rotation)" -gt 0 ] &&
    [ "$(motion "$f" 1 moving)" = 1 ] && [ "$(motion "$f" 1 wake)" = 1 ] &&
    [ "$(motion "$f" 2 card rotation)" -lt 0 ] &&
    [ "$(motion "$f" 3 card rotation)" = 0 ] && [ "$(motion "$f" 3 moving)" = 0 ] &&
    [ "$(motion "$f" 3 wake)" = 0 ] ||
    fail "x-sway-kick: a kick did not rock the card clockwise, swing it back and settle it upright asleep: $(grep '^rmgui-showcase: MOTION ' "$f" | sed 's/.*\(card=[^ ]*\).*\(kicks=[0-9]*\)/\1 \2/' | tr '\n' '|')"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_element_sway_impulse pages=([A-Z_]+,)*MOTION(,|$)' "$f" ||
    fail "x-sway-kick: Kick did not exhibit rmgui_element_sway_impulse on MOTION"
show x-sway-kick-twice --page "$sway_page" --click kick --click kick --leave --advance 64 --receipt ||
    fail "x-sway-kick-twice did not run"
awk -v a="$(motion "$f" 1 card rotation)" \
    -v b="$(motion "$out/x-sway-kick-twice.txt" 1 card rotation)" \
    -v k="$(motion "$out/x-sway-kick-twice.txt" 1 kicks)" 'BEGIN {
        d = b - 2 * a; if (d < 0) d = -d; exit (k == 2 && a > 0 && d <= 2) ? 0 : 1 }' ||
    fail "x-sway-kick: two kicks at one clock time rock the card $(motion "$out/x-sway-kick-twice.txt" 1 card rotation), not twice one kick's $(motion "$f" 1 card rotation)"
show x-sway-kick-split --page "$sway_page" --click kick --leave --advance 16 --advance 16 --advance 16 \
    --advance 16 --receipt --sheet "$out/sway-kick-split.raw" ||
    fail "x-sway-kick-split did not run"
[ "$(grep '^rmgui-showcase: MOTION ' "$out/x-sway-kick-split.txt")" = \
    "$(grep '^rmgui-showcase: MOTION ' "$f" | sed -n 1p)" ] &&
    cmp -s "$out/sway-kick-whole.raw" "$out/sway-kick-split.raw" ||
    fail "x-sway-kick: four 16 ms advances after a kick read or paint otherwise than one 64 ms advance"
rm -f "$out"/sway-kick-*.raw
echo "sway: Kick rocks the card, swings it back and settles it asleep; kicks add; the frame split changes nothing PASS"

# Fractional DPI preserves the four real corners while the card rotates;
# equal corners change the geometry, not the sway's deterministic angle.
show x-sway-rounded-250 --size 2950x1900 --scale 250 --page "$sway_page" \
    --click corners --click kick --leave --advance 64 --receipt ||
    fail "sway rounded card did not run at 250%"
show x-sway-equal-250 --size 2950x1900 --scale 250 --page "$sway_page" \
    --click kick --leave --advance 64 --receipt ||
    fail "sway equal-corner card did not run at 250%"
[ "$(motion "$out/x-sway-rounded-250.txt" 1 radii)" = 45,5,30,0 ] &&
    [ "$(motion "$out/x-sway-equal-250.txt" 1 radii)" = 45,45,45,45 ] &&
    [ "$(motion "$out/x-sway-rounded-250.txt" 1 card rotation)" -gt 0 ] &&
    [ "$(motion "$out/x-sway-rounded-250.txt" 1 card rotation)" = \
      "$(motion "$out/x-sway-equal-250.txt" 1 card rotation)" ] ||
    fail "sway rounded geometry changed the angle or lost fractional-DPI corners"
echo "sway: mixed/equal real corners retain identical rotation at 250% PASS"
