# effects.sh — the EFFECTS/PARTICLES view, sourced by tests/showcase.sh with
# its helpers in scope. Every click on the page body emits the active burst
# where it lands; the receipt's FX line reads the pools back.

fx_page=$(page_of EFFECTS)
[ -n "$fx_page" ] || fail "effects: no EFFECTS page"

# effects <file> <n> <group> [<key>]: record of the n-th FX line;
# live <file> <n> <pool>: that pool's live count.
effects() {
    record FX "$@"
}
live() {
    effects "$1" "$2" live "$3"
}
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=body .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' \
    "$out/receipt-$fx_page.txt")
[ "$#" = 4 ] || fail "x-fx: EFFECTS publishes no body hotspot"
body_x=$1 body_y=$2 body_w=$3 body_h=$4
# at <x%> <y%>: the sheet point that far into the page body
at() {
    echo "$((body_x + body_w * $1 / 100)),$((body_y + body_h * $2 / 100))"
}
# near <file> <n> <x,y> <r>: every live particle of the n-th FX line lies
# within r px of x,y on both axes
near() {
    b=$(effects "$1" "$2" box)
    [ "$b" != none ] || return 1
    echo "$b,$3,$4" | awk -F, '{ exit ($1 >= $5 - $7 && $3 <= $5 + $7 &&
                                      $2 >= $6 - $7 && $4 <= $6 + $7) ? 0 : 1 }'
}

# x-fx-select: each burst button selects its burst, and an arbitrary stage
# click emits that burst's count near the pointer, visibly changing pixels
# around the point; every particle then dies and the host idles. Catches
# bursts emitted at their button, a button that emits without selecting, a
# click the body ignores, a second emission that never dies and a wake
# stuck at 1.
set -- confetti:30,20 sparks:55,45 fireworks:25,70 embers:60,60 smoke:10,30 \
    shockwave:40,50 glitter:55,15 snow:50,10 coins:60,65
for pick in "$@"; do
    burst=${pick%%:*}
    xy=${pick#*:}
    point=$(at "${xy%,*}" "${xy#*,}")
    px=${point%,*} py=${point#*,}
    f=$out/x-fx-select-$burst.txt
    show "x-fx-select-$burst" --page "$fx_page" --click "$burst" --advance 8000 --pointer "$point" \
        --sheet "$out/fx-empty.raw" --click "$point" --advance 16 --receipt \
        --sheet "$out/fx-busy.raw" --advance 8000 --receipt || fail "x-fx-select did not run"
    spawned=$(effects "$f" 1 last spawned)
    [ "$(effects "$f" 1 burst)" = "$burst" ] && [ "$(effects "$f" 1 last burst)" = "$burst" ] &&
        [ "$(effects "$f" 1 last x),$(effects "$f" 1 last y)" = "$point" ] &&
        [ "$spawned" = "$(effects "$f" 1 knobs count)" ] && [ "$spawned" -gt 0 ] &&
        [ "$(live "$f" 1 "$burst")" = "$spawned" ] && near "$f" 1 "$point" 100 &&
        [ "$(effects "$f" 2 box)" = none ] && [ "$(effects "$f" 2 moving)" = 0 ] &&
        [ "$(effects "$f" 2 wake)" = 0 ] ||
        fail "x-fx-select: $burst clicked at $point read '$(sed -n 's/^rmgui-showcase: FX //p' "$f")'"
    { cmp -l "$out/fx-empty.raw" "$out/fx-busy.raw" || true; } |
        awk -v w=1180 -v cx="$px" -v cy="$py" '
            { p = int(($1 - 1) / 4); x = p % w; y = int(p / w)
              if (x >= cx - 100 && x <= cx + 100 && y >= cy - 100 && y <= cy + 100) ++changed }
            END { exit changed > 0 ? 0 : 1 }' ||
        fail "x-fx-select: $burst emitted no visible pixel near $point"
    rm -f "$out/fx-empty.raw" "$out/fx-busy.raw"
done

# x-fx-body: the readout and an otherwise empty margin in the body are
# click targets too. Catches a handler wired only to the stage's cell.
readout_point=$(at 80 30)
margin_point=$(at 1 1)
f=$out/x-fx-body.txt
show x-fx-body --page "$fx_page" --click sparks --advance 8000 --click "$readout_point" \
    --receipt --advance 8000 --click "$margin_point" --receipt ||
    fail "x-fx-body did not run"
[ "$(effects "$f" 1 last x),$(effects "$f" 1 last y)" = "$readout_point" ] &&
    [ "$(live "$f" 1 sparks)" = 48 ] &&
    [ "$(effects "$f" 2 last x),$(effects "$f" 2 last y)" = "$margin_point" ] &&
    [ "$(live "$f" 2 sparks)" = 48 ] ||
    fail "x-fx-body: clicks at $readout_point and $margin_point read '$(sed -n 's/^rmgui-showcase: FX //p' "$f")'"

# x-fx-knob: every knob cycles its parameter on the active burst AND
# emits at the knob with that parameter applied; another burst keeps its
# own knobs. Catches a knob that swallows the click, one that emits with
# the old value, and knobs shared by every burst.
f=$out/x-fx-knob.txt
set -- --page "$fx_page" --click sparks --advance 8000
for knob in count gravity drag spread shape blend; do
    set -- "$@" --click "$knob" --receipt --advance 8000
done
show x-fx-knob "$@" --click confetti --receipt || fail "x-fx-knob did not run"
i=0
for choice in count:96 gravity:-300 drag:1200 spread:10 shape:DOT blend:OVER; do
    i=$((i + 1))
    knob=${choice%%:*} want=${choice#*:}
    point=$(center_of "$out/receipt-$fx_page.txt" "hotspot=$knob page=$fx_page" | tr ' ' ',')
    [ -n "$point" ] && [ "$(effects "$f" "$i" burst)" = sparks ] &&
        [ "$(effects "$f" "$i" knobs "$knob")" = "$want" ] &&
        [ "$(effects "$f" "$i" last spawned)" = "$(effects "$f" "$i" knobs count)" ] &&
        [ "$(effects "$f" "$i" last x),$(effects "$f" "$i" last y)" = "$point" ] ||
        fail "x-fx-knob: $knob clicked at $point, FX reads $(effects "$f" "$i" knobs) / $(effects "$f" "$i" last)"
done
[ "$(effects "$f" 7 burst)" = confetti ] &&
    [ "$(effects "$f" 7 knobs count)" = 160 ] &&
    [ "$(effects "$f" 7 knobs shape)" = RECT ] &&
    [ "$(effects "$f" 7 knobs blend)" = OVER ] ||
    fail "x-fx-knob: confetti inherited Sparks' knobs: $(effects "$f" 7 knobs)"

# x-fx-param: a second activation of each knob by keyboard changes the
# next burst's particle state (or, for blend, its visible pixels) with the
# same seed, RNG draws, click and frame. Catches a knob that merely updates
# its label/readout while the emitter or painter ignores its value.
point=$(at 35 38)
px=${point%,*} py=${point#*,}
for knob in count gravity drag spread shape blend; do
    show "x-fx-param-$knob-a" --page "$fx_page" --seed 7 --click sparks --advance 8000 \
        --click "$knob" --advance 8000 --click "$point" --advance 40 --receipt \
        --sheet "$out/param-a.raw" &&
        show "x-fx-param-$knob-b" --page "$fx_page" --seed 7 --click sparks --advance 8000 \
            --click "$knob" --advance 8000 --key enter --click "$point" --advance 40 \
            --receipt --sheet "$out/param-b.raw" ||
        fail "x-fx-param: $knob did not run"
    da=$(effects "$out/x-fx-param-$knob-a.txt" 1 digest)
    db=$(effects "$out/x-fx-param-$knob-b.txt" 1 digest)
    if [ "$knob" = blend ]; then
        [ "$da" = "$db" ] || fail "x-fx-param: blend unexpectedly changed particle fields"
        { cmp -l "$out/param-a.raw" "$out/param-b.raw" || true; } |
            awk -v w=1180 -v cx="$px" -v cy="$py" '
                { p = int(($1 - 1) / 4); x = p % w; y = int(p / w)
                  if (x >= cx - 80 && x <= cx + 80 && y >= cy - 80 && y <= cy + 80) ++changed }
                END { exit changed > 0 ? 0 : 1 }' ||
            fail "x-fx-param: Blend changed its readout but not its painted burst"
    else
        [ "$da" != "$db" ] ||
            fail "x-fx-param: $knob changed its readout but not its particle state"
    fi
done
rm -f "$out"/param-*.raw

# x-fx-fireworks: a shell bursts into 32 stars the instant it dies, where
# it died, and the stars die too. Catches a second emission that never
# fires, fires per frame, or fires more than once per shell.
f=$out/x-fx-fireworks.txt
show x-fx-fireworks --page "$fx_page" --click fireworks --advance 8000 --click "$(at 50 70)" \
    --advance 600 --receipt --advance 300 --receipt --advance 3000 --receipt ||
    fail "x-fx-fireworks did not run"
[ "$(live "$f" 1 fireworks)" = 3 ] && [ "$(live "$f" 1 stars)" = 0 ] &&
    [ "$(live "$f" 2 fireworks)" = 0 ] && [ "$(live "$f" 2 stars)" = 96 ] &&
    [ "$(effects "$f" 3 box)" = none ] && [ "$(effects "$f" 3 wake)" = 0 ] ||
    fail "x-fx-fireworks: shells and stars read $(live "$f" 1 fireworks)/$(live "$f" 1 stars), $(live "$f" 2 fireworks)/$(live "$f" 2 stars), then box $(effects "$f" 3 box)"

# x-fx-pool: a burst takes its count, a full pool refuses the rest and
# counts them, and every particle dies, idling the host. Catches a pool
# written past its capacity and a refusal not counted.
point=$(at 40 40)
f=$out/x-fx-pool.txt
show x-fx-pool --page "$fx_page" --seed 7 --click "$point" --advance 16 --receipt \
    --click "$point" --click "$point" --advance 16 --receipt --advance 8000 --receipt ||
    fail "x-fx-pool did not run"
[ "$(live "$f" 1 confetti)" = 160 ] && [ "$(effects "$f" 1 refused)" = 0 ] &&
    [ "$(effects "$f" 1 wake)" = 1 ] &&
    [ "$(live "$f" 2 confetti)" = 256 ] && [ "$(effects "$f" 2 refused)" = 224 ] &&
    [ "$(effects "$f" 3 box)" = none ] && [ "$(effects "$f" 3 moving)" = 0 ] &&
    [ "$(effects "$f" 3 wake)" = 0 ] ||
    fail "x-fx-pool: bursts of 160 into 256 slots read $(live "$f" 1 confetti), $(live "$f" 2 confetti) refused $(effects "$f" 2 refused), then box $(effects "$f" 3 box) wake=$(effects "$f" 3 wake)"

# x-fx-seed: the same seed paints the same frame, in another process and
# after another seed ran in this one; another seed paints another. Catches
# hidden global or time-based randomness, a generator --seed does not
# reseed, and a seed the particles ignore.
point=$(at 50 50)
for run in a b; do
    show "x-fx-seed-$run" --page "$fx_page" --seed 7 --click glitter --click "$point" --advance 300 \
        --sheet "$out/seed-$run.raw" || fail "x-fx-seed did not run"
done
show x-fx-seed-c --page "$fx_page" --seed 8 --click glitter --click "$point" --advance 300 \
    --sheet "$out/seed-c.raw" || fail "x-fx-seed did not run"
cmp -s "$out/seed-a.raw" "$out/seed-b.raw" && ! cmp -s "$out/seed-a.raw" "$out/seed-c.raw" ||
    fail "x-fx-seed: seed 7 painted two different sheets, or seed 8 painted seed 7's"
rm -f "$out"/seed-*.raw
f=$out/x-fx-seed.txt
show x-fx-seed --page "$fx_page" --seed 7 --click "$point" --advance 300 --receipt --advance 8000 \
    --seed 8 --click "$point" --advance 300 --receipt --advance 8000 \
    --seed 7 --click "$point" --advance 300 --receipt || fail "x-fx-seed did not run"
d1=$(effects "$f" 1 digest)
[ "$(effects "$f" 1 seed)" = 7 ] && [ "$(effects "$f" 2 seed)" = 8 ] &&
    [ "$(effects "$f" 3 seed)" = 7 ] && [ "$(effects "$f" 3 digest)" = "$d1" ] &&
    [ "$(effects "$f" 2 digest)" != "$d1" ] ||
    fail "x-fx-seed: seeds 7, 8, 7 in one run gave digests $d1, $(effects "$f" 2 digest), $(effects "$f" 3 digest)"

# x-fx-scheme: after one burst was coloured under the old scheme and died,
# a scheme switched on the live page colours the next burst exactly as if
# entering under that scheme. Catches a colour cache keyed only on the
# page's first emission, leaving old colours on a new surface.
point=$(at 50 45)
show x-fx-scheme-entered --scheme solarized-light --page "$fx_page" --seed 7 --click sparks \
    --advance 8000 --click "$point" --advance 8000 --click "$point" --advance 40 \
    --sheet "$out/fx-scheme-entered.raw" &&
    show x-fx-scheme-switched --page "$fx_page" --seed 7 --click sparks --advance 8000 \
        --click "$point" --advance 8000 --scheme solarized-light --click "$point" --advance 40 \
        --sheet "$out/fx-scheme-switched.raw" ||
    fail "x-fx-scheme did not run"
cmp -s "$out/fx-scheme-entered.raw" "$out/fx-scheme-switched.raw" ||
    fail "x-fx-scheme: switching on the page painted different particles"
rm -f "$out"/fx-scheme-*.raw

# x-fx-drag: a press held on the body sprays a spray burst while it moves
# and the release bursts it once where it lands; moves after the release
# spray nothing (no spark dies within 250 ms), and a burst that is no spray
# (confetti) emits nothing while dragged. Catches a drag that emits nothing,
# a spray outliving the press, and every burst spraying.
f=$out/x-fx-drag.txt
show x-fx-drag --page "$fx_page" --click sparks --advance 8000 --pointer "$(at 30 40)" --press \
    --advance 16 --receipt --pointer @60,0 --advance 50 --receipt --release --receipt \
    --pointer @20,0 --advance 25 --pointer @20,0 --advance 25 --receipt --advance 3000 \
    --receipt --click confetti --advance 8000 --pointer "$(at 30 40)" --press \
    --pointer @60,0 --advance 50 --receipt || fail "x-fx-drag did not run"
[ "$(live "$f" 1 sparks)" = 0 ] && [ "$(live "$f" 2 sparks)" -gt 0 ] &&
    [ "$(live "$f" 3 sparks)" = $(($(live "$f" 2 sparks) + 48)) ] &&
    [ "$(live "$f" 4 sparks)" = "$(live "$f" 3 sparks)" ] &&
    [ "$(effects "$f" 5 box)" = none ] && [ "$(effects "$f" 5 wake)" = 0 ] &&
    [ "$(live "$f" 6 confetti)" = 0 ] ||
    fail "x-fx-drag: press, drag, release, rest and a confetti drag left $(live "$f" 1 sparks), $(live "$f" 2 sparks), $(live "$f" 3 sparks), $(live "$f" 4 sparks), box $(effects "$f" 5 box), confetti $(live "$f" 6 confetti)"

# x-fx-trail: with Trail on, pointer moves drop dots that fade; with it off
# they drop none. Catches a trail that ignores its toggle or never fades.
f=$out/x-fx-trail.txt
show x-fx-trail --page "$fx_page" --click trail --pointer stage --advance 16 --pointer @40,0 \
    --advance 16 --pointer @40,0 --advance 16 --receipt --advance 8000 --receipt \
    --click trail --pointer stage --advance 16 --pointer @40,0 --advance 16 --receipt ||
    fail "x-fx-trail did not run"
[ "$(live "$f" 1 trail)" -gt 0 ] && [ "$(live "$f" 2 trail)" = 0 ] &&
    [ "$(effects "$f" 2 wake)" = 0 ] && [ "$(live "$f" 3 trail)" = 0 ] ||
    fail "x-fx-trail: on, rested and off read $(live "$f" 1 trail), $(live "$f" 2 trail), $(live "$f" 3 trail) dots"

# x-fx-partition: one script (a trail, a held spray and a fireworks shell
# that bursts inside the last advance) with its last advance split several
# ways paints the same bytes, the splits inside the emitters' window and
# across the shells' deaths. Catches emission per frame or per call, a
# second emission at a frame boundary instead of the shell's death, and
# integrators without fixed substeps.
fx_script="--page $fx_page --click trail --click fireworks --click $(at 60 60) --click sparks
    --pointer $(at 30 40) --press --advance 10 --pointer @40,0 --advance 7 --pointer @40,10"
for split in "150:30 120" "900:733 1 166" "3000:1234 1766"; do
    whole=${split%%:*}
    parts=${split#*:}
    # shellcheck disable=SC2046
    set -- $(for ms in $parts; do printf -- '--advance %s ' "$ms"; done)
    # shellcheck disable=SC2086
    show x-fx-partition-a $fx_script --advance "$whole" --sheet "$out/fx-part-a.raw" &&
        show x-fx-partition-b $fx_script "$@" --sheet "$out/fx-part-b.raw" ||
        fail "x-fx-partition did not run"
    cmp -s "$out/fx-part-a.raw" "$out/fx-part-b.raw" ||
        fail "x-fx-partition: --advance $whole and --advance $parts paint different sheets"
done
rm -f "$out"/fx-part-*.raw

# x-fx-clip: mid-burst, particles have flown outside the page body, and no
# pixel outside the body differs from the same run once every particle is
# gone. Catches particles painted outside the page body.
f=$out/x-fx-clip.txt
show x-fx-clip --page "$fx_page" --click "$(at 3 5)" --click "$(at 97 5)" --advance 250 --receipt \
    --sheet "$out/clip-1.raw" --advance 8000 --sheet "$out/clip-0.raw" ||
    fail "x-fx-clip did not run"
[ "$(effects "$f" 1 out)" -gt 0 ] ||
    fail "x-fx-clip: no particle left the page body, so the clip is untested"
{ cmp -l "$out/clip-0.raw" "$out/clip-1.raw" || true; } |
    awk -v w=1180 -v x0="$body_x" -v y0="$body_y" -v bw="$body_w" -v bh="$body_h" '
        { p = int(($1 - 1) / 4); x = p % w; y = int(p / w); ++changed
          if (x < x0 || y < y0 || x >= x0 + bw || y >= y0 + bh) { print x "," y; bad = 1; exit } }
        END { exit bad || changed == 0 ? 1 : 0 }' > "$out/clip-outside.txt" ||
    fail "x-fx-clip: a particle painted outside the page body (at $(cat "$out/clip-outside.txt"))"
rm -f "$out"/clip-*.raw

# x-fx-ink: sparks add light on a dark surface and ink over a light one:
# every pixel they change around the click is brighter under gruvbox-dark
# and darker under solarized-light. Catches ADD on a light surface (sparks
# that vanish into it) and sparks that darken a dark one.
point=$(at 35 45)
px=${point%,*} py=${point#*,}
for scheme in gruvbox-dark:up solarized-light:down; do
    name=${scheme%:*}
    show "x-fx-ink-$name" --scheme "$name" --page "$fx_page" --click sparks --advance 8000 \
        --pointer "$point" --advance 40 --sheet "$out/ink-0.raw" --click "$point" --advance 40 \
        --sheet "$out/ink-1.raw" || fail "x-fx-ink did not run"
    { cmp -l "$out/ink-0.raw" "$out/ink-1.raw" || true; } |
        awk -v w=1180 -v cx="$px" -v cy="$py" -v way="${scheme#*:}" '
            { p = int(($1 - 1) / 4); c = ($1 - 1) % 4; x = p % w; y = int(p / w)
              if (c == 3 || x < cx - 80 || x > cx + 80 || y < cy - 80 || y > cy + 80) next
              d[p] += $3 - $2 }
            END { for (p in d) { ++n; if ((way == "up") != (d[p] > 0)) ++wrong }
                  print n " changed, " wrong + 0 " the wrong way"; exit n == 0 || wrong > 0 }' \
            > "$out/ink-verdict.txt" ||
        fail "x-fx-ink: under $name sparks read $(cat "$out/ink-verdict.txt")"
done
rm -f "$out"/ink-*.raw

# x-fx-leave: leaving the page frees every slot and forgets the last burst.
# Catches pools that outlive the page (and survive a rescale's leave).
f=$out/x-fx-leave.txt
show x-fx-leave --page "$fx_page" --click "$(at 50 50)" --advance 16 --page 0 --page "$fx_page" --receipt ||
    fail "x-fx-leave did not run"
[ "$(effects "$f" 1 box)" = none ] && [ "$(effects "$f" 1 last)" = none ] ||
    fail "x-fx-leave: re-entered, the page still holds $(effects "$f" 1 box) / $(effects "$f" 1 last)"

# A hidden particle topic must neither publish pools nor keep an emitter awake.
f=$out/x-fx-hidden.txt
show x-fx-hidden --page "$fx_page" --click sparks --click trail --pointer stage \
    --advance 16 --click page-view:1 --advance 100 --receipt ||
    fail "x-fx-hidden did not run"
! grep -q '^rmgui-showcase: FX ' "$f" &&
    [ "$(field_of "$f" CLOCK 1 wake)" = 0 ] ||
    fail "x-fx-hidden: hidden particles still publish a receipt or wake the host"
f=$out/x-fx-reenter.txt
show x-fx-reenter --page "$fx_page" --click sparks --click page-view:0 --key tab \
    --pointer stage --press --pointer @40,0 --advance 16 --key enter \
    --click page-view:0 --receipt ||
    fail "x-fx-reenter did not run"
[ "$(effects "$f" 1 box)" = none ] && [ "$(effects "$f" 1 last)" = none ] &&
    [ "$(effects "$f" 1 wake)" = 0 ] ||
    fail "x-fx-reenter: switching away left particle pools or a captured spray"

# x-fx-scale: a burst is one physical size at every scale: the shockwave
# ring (one speed on every angle, no gravity, no drag) at 200 spans twice
# its span at 100 +-2 px; and rescaled from 100 the FX line is a fresh
# --scale 200 run's. Catches speeds, spawn boxes or sizes left in device
# px, and pools that survive a rescale.
at200() {
    echo "$((2 * body_x + 2 * body_w * $1 / 100)),$((2 * body_y + 2 * body_h * $2 / 100))"
}
show x-fx-scale-100 --page "$fx_page" --click shockwave --advance 8000 --click "$(at 45 50)" \
    --advance 200 --receipt || fail "x-fx-scale did not run"
show x-fx-scale-200 --size 2360x1520 --scale 200 --page "$fx_page" --click shockwave --advance 8000 \
    --click "$(at200 45 50)" --advance 200 --receipt || fail "x-fx-scale did not run"
show x-fx-scale-rescaled --page "$fx_page" --click coins --click count --resize 2360x1520@200 \
    --click shockwave --advance 8000 --click "$(at200 45 50)" --advance 200 --receipt ||
    fail "x-fx-scale did not run"
# shellcheck disable=SC2046
set -- $(effects "$out/x-fx-scale-100.txt" 1 box | tr ',' ' ') \
    $(effects "$out/x-fx-scale-200.txt" 1 box | tr ',' ' ')
[ "$#" = 8 ] && [ $(($3 - $1)) -gt 100 ] &&
    [ $((($7 - $5) - 2 * ($3 - $1))) -ge -2 ] && [ $((($7 - $5) - 2 * ($3 - $1))) -le 2 ] &&
    [ $((($8 - $6) - 2 * ($4 - $2))) -ge -2 ] && [ $((($8 - $6) - 2 * ($4 - $2))) -le 2 ] ||
    fail "x-fx-scale: the shockwave spans $1,$2..$3,$4 at 100 and $5,$6..$7,$8 at 200"
a=$(grep '^rmgui-showcase: FX ' "$out/x-fx-scale-200.txt")
b=$(grep '^rmgui-showcase: FX ' "$out/x-fx-scale-rescaled.txt")
[ -n "$a" ] && [ "$a" = "$b" ] ||
    fail "x-fx-scale: rescaled from 100, FX reads '$b'; fresh at 200 it reads '$a'"
