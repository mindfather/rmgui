# shellcheck shell=sh
# The EFFECTS/TARGET view, sourced by tests/showcase.sh with its helpers
# (show, fail, field_of, center_of, pixel in scope; the runner carries
# --quiet-check and --damage-check, so every run below also holds each
# quiet pointer move to an unchanged sheet and every frame to the whole
# repaint). Rows count from 0: ban-row:3 is the fourth user.
tg_page=$(page_of EFFECTS)
[ -n "$tg_page" ] || fail "target: no EFFECTS page"
# tg <file> <n> <key>: <key>= of the n-th TARGET line of <file>
tg() {
    field_of "$1" TARGET "$2" "$3"
}

# x-target-arm: a click on the crosshair icon arms targeting and asks the
# host to hide the system cursor (TARGET armed=1 cursor=1, CURSOR hidden=1);
# the pointer over row 2 highlights row 2; Escape disarms and gives the
# cursor back; a secondary click disarms too; a click beside the rows keeps
# targeting armed and bans nobody. Catches an icon that does not arm, a
# cursor request the hosts never see, a hover that misses the crosshair's
# row, and a cancel that leaves the cursor hidden.
f=$out/x-target-arm.txt
show x-target-arm --page "$tg_page" --click page-view:2 --click crosshair --receipt --pointer ban-row:2 --receipt \
    --key escape --receipt || fail "x-target-arm did not run"
[ "$(tg "$f" 1 armed)" = 1 ] && [ "$(tg "$f" 1 cursor)" = 1 ] &&
    [ "$(field_of "$f" CURSOR 1 hidden)" = 1 ] ||
    fail "x-target-arm: the crosshair did not arm targeting and hide the cursor: $(grep '^rmgui-showcase: TARGET ' "$f" | sed -n 1p)"
[ "$(tg "$f" 2 armed)" = 1 ] && [ "$(tg "$f" 2 hover)" = 2 ] ||
    fail "x-target-arm: the crosshair over row 2 highlights row $(tg "$f" 2 hover)"
[ "$(tg "$f" 3 armed)" = 0 ] && [ "$(field_of "$f" CURSOR 3 hidden)" = 0 ] &&
    [ "$(tg "$f" 3 last)" = cancel:-1 ] && [ "$(tg "$f" 3 bans)" = none ] ||
    fail "x-target-arm: Escape did not cancel targeting and show the cursor: $(grep '^rmgui-showcase: TARGET ' "$f" | sed -n 3p)"
g=$out/x-target-cancel.txt
show x-target-cancel --page "$tg_page" --click page-view:2 --click crosshair --click 700,600 --receipt \
    --context ban-row:1 --receipt || fail "x-target-cancel did not run"
[ "$(tg "$g" 1 armed)" = 1 ] && [ "$(tg "$g" 1 bans)" = none ] &&
    [ "$(tg "$g" 2 armed)" = 0 ] && [ "$(tg "$g" 2 bans)" = none ] &&
    [ "$(field_of "$g" CURSOR 2 hidden)" = 0 ] ||
    fail "x-target-cancel: a click beside the rows must keep targeting armed and a secondary click cancel it, banning nobody"

# x-target-ban: armed, a click on row 3 bans that user: the ban is kept, the
# Users window shakes (whole px) and rocks, the avatar shatters into pieces
# with a glitter burst, and the page wakes the host. 50 ms on the window is
# off its rest and rocked. 3000 ms on everything has settled (wake 0) and
# the ban persists: the avatar's lower-left sample, clear of the crack lines
# under the default seed, is redder than the unbanned avatar's and red over
# blue. A second ban of row 3 is refused (a row shake; targeting stays
# armed), and Reset lifts every ban and repaints the avatar unbanned.
# Catches a ban that is not kept, a ban without shake, rock, shatter or
# glitter, effects that never settle or leave the host waking, an after-state
# that vanishes with the effect, a double ban, and a Reset that keeps a ban.
f=$out/x-target-ban.txt
show x-target-ban --page "$tg_page" --click page-view:2 --receipt --sheet "$out/target-unbanned.raw" --click crosshair \
    --click ban-row:3 --receipt --advance 50 --receipt --advance 2950 --receipt \
    --sheet "$out/target-banned.raw" --click crosshair --click ban-row:3 --receipt \
    --key escape --click reset --advance 3000 --receipt --sheet "$out/target-reset.raw" ||
    fail "x-target-ban did not run"
[ "$(tg "$f" 2 bans)" = 3 ] && [ "$(tg "$f" 2 last)" = ban:3 ] && [ "$(tg "$f" 2 armed)" = 0 ] &&
    [ "$(tg "$f" 2 shaking)" = 1 ] && [ "$(tg "$f" 2 rocking)" = 1 ] &&
    [ "$(tg "$f" 2 shatter)" = row:3,ms:0,pieces:9 ] && [ "$(tg "$f" 2 glitter)" -gt 0 ] &&
    [ "$(tg "$f" 2 moving)" = 1 ] && [ "$(tg "$f" 2 wake)" -gt 0 ] ||
    fail "x-target-ban: a click on row 3 did not ban with shake, rock, shatter, glitter and a wake: $(grep '^rmgui-showcase: TARGET ' "$f" | sed -n 2p)"
grep -q '^rmgui-showcase: EMIT n=0 event=ban value=row=3 user=mallory$' "$f" ||
    fail "x-target-ban: the ban emitted no ban event for row 3"
[ "$(tg "$f" 3 shake)" != 0 ] && [ "$(tg "$f" 3 rock)" != 0 ] ||
    fail "x-target-ban: 50 ms after the ban the window is at shake $(tg "$f" 3 shake) px, rock $(tg "$f" 3 rock)"
[ "$(tg "$f" 4 moving)" = 0 ] && [ "$(tg "$f" 4 wake)" = 0 ] && [ "$(tg "$f" 4 bans)" = 3 ] &&
    [ "$(tg "$f" 4 glitter)" = 0 ] && [ "$(tg "$f" 4 shake)" = 0 ] && [ "$(tg "$f" 4 rock)" = 0 ] ||
    fail "x-target-ban: 3000 ms after the ban the page has not settled with the ban kept: $(grep '^rmgui-showcase: TARGET ' "$f" | sed -n 4p)"
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=avatar page=$tg_page label=\"mallory\" rect=\\([0-9]*\\),\\([0-9]*\\),\\([0-9]*\\),\\([0-9]*\\) .*/\\1 \\2 \\3 \\4/p" "$f" | head -n 1)
[ "$#" = 4 ] || fail "x-target-ban: no avatar hotspot for mallory"
sx=$(($1 + $3 * 3 / 10))
sy=$(($2 + $4 * 3 / 4))
# shellcheck disable=SC2046
set -- $(pixel "$out/target-unbanned.raw" 1180 "$sx" "$sy") $(pixel "$out/target-banned.raw" 1180 "$sx" "$sy") \
    $(pixel "$out/target-reset.raw" 1180 "$sx" "$sy")
[ "$#" = 9 ] && [ "$4" -ge $(($1 + 24)) ] && [ "$4" -gt "$6" ] && [ "$4" -gt "$5" ] ||
    fail "x-target-ban: the settled banned avatar at $sx,$sy is $4 $5 $6, unbanned $1 $2 $3: no red tint kept"
[ "$(tg "$f" 5 bans)" = 3 ] && [ "$(tg "$f" 5 last)" = refused:3 ] &&
    [ "$(tg "$f" 5 armed)" = 1 ] && [ "$(tg "$f" 5 refusing)" = 1 ] ||
    fail "x-target-ban: a second ban of row 3 was not refused: $(grep '^rmgui-showcase: TARGET ' "$f" | sed -n 5p)"
[ "$(tg "$f" 6 bans)" = none ] && [ "$(tg "$f" 6 last)" = reset:-1 ] &&
    [ "$(tg "$f" 6 wake)" = 0 ] && [ "$7 $8 $9" = "$1 $2 $3" ] ||
    fail "x-target-ban: Reset left bans $(tg "$f" 6 bans), or the avatar at $sx,$sy at $7 $8 $9, not the unbanned $1 $2 $3"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_element_sway_impulse pages=([A-Z_]+,)*EFFECTS(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_fb_blit_masked pages=([A-Z_]+,)*EFFECTS(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_draw_aa_line pages=([A-Z_]+,)*EFFECTS(,|$)' "$f" ||
    fail "x-target-ban: TARGET did not exhibit the sway impulse, the masked blit and the AA line"

# x-target-seed: the same script twice paints byte-identical sheets at
# every step; two seeds shatter the avatar into different frames (the
# pieces' flight and the glitter are drawn from rmgui_showcase_seed) yet
# keep the same ban. Catches a shatter that reads anything but the seed and
# the clock, and one that ignores the seed.
for run in a b; do
    show "x-target-seed-$run" --seed 7 --page "$tg_page" --click page-view:2 --click crosshair --pointer ban-row:2 \
        --sheet "$out/target-seed-$run-armed.raw" --click ban-row:3 --advance 100 \
        --sheet "$out/target-seed-$run-100.raw" --advance 3000 --receipt \
        --sheet "$out/target-seed-$run-end.raw" || fail "x-target-seed did not run"
done
show x-target-seed-c --seed 8 --page "$tg_page" --click page-view:2 --click crosshair --pointer ban-row:2 --click ban-row:3 \
    --advance 100 --receipt --sheet "$out/target-seed-c-100.raw" || fail "x-target-seed did not run"
for step in armed 100 end; do
    cmp -s "$out/target-seed-a-$step.raw" "$out/target-seed-b-$step.raw" ||
        fail "x-target-seed: two runs of one script paint different sheets ($step)"
done
[ "$(grep '^rmgui-showcase: TARGET ' "$out/x-target-seed-a.txt")" = \
    "$(grep '^rmgui-showcase: TARGET ' "$out/x-target-seed-b.txt")" ] ||
    fail "x-target-seed: two runs of one script read different TARGET lines"
! cmp -s "$out/target-seed-a-100.raw" "$out/target-seed-c-100.raw" &&
    [ "$(tg "$out/x-target-seed-c.txt" 1 bans)" = 3 ] ||
    fail "x-target-seed: seeds 7 and 8 shatter the avatar into the same frame"

# Leaving TARGET while armed releases its modal capture and cursor, while
# kept bans survive reentry and effects in flight do not.
f=$out/x-target-hidden.txt
show x-target-hidden --page "$tg_page" --click page-view:2 --click crosshair \
    --click ban-row:3 --click crosshair --page 0 --advance 100 --receipt ||
    fail "x-target-hidden did not run"
! grep -q '^rmgui-showcase: TARGET ' "$f" &&
    [ "$(field_of "$f" CURSOR 1 hidden)" = 0 ] &&
    [ "$(field_of "$f" CLOCK 1 wake)" = 0 ] ||
    fail "x-target-hidden: leaving armed TARGET kept its cursor, receipt or effects awake"
f=$out/x-target-reenter.txt
show x-target-reenter --page "$tg_page" --click page-view:2 --click crosshair \
    --click ban-row:3 --click page-view:0 --click page-view:2 --receipt ||
    fail "x-target-reenter did not run"
[ "$(tg "$f" 1 bans)" = 3 ] && [ "$(tg "$f" 1 armed)" = 0 ] &&
    [ "$(tg "$f" 1 shatter)" = none ] && [ "$(tg "$f" 1 glitter)" = 0 ] &&
    [ "$(tg "$f" 1 moving)" = 0 ] && [ "$(tg "$f" 1 wake)" = 0 ] ||
    fail "x-target-reenter: a topic switch lost a kept ban or retained targeting/effects"
rm -f "$out"/target-*.raw
echo "target: the crosshair arms and hides the cursor, the row under it highlights, Escape and a secondary click cancel; a ban shakes, rocks, shatters and settles with the ban kept red; a second ban is refused; Reset lifts it; one seed paints one film PASS"
