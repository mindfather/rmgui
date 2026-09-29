# shellcheck shell=sh
# The CHARTS page (page 19), sourced by tests/showcase.sh with its helpers
# (show, fail, field_of, center_of, pixel in scope; the runner carries
# --quiet-check and --damage-check, so every run below also holds each
# quiet pointer move to an unchanged sheet and every frame to the whole
# repaint).
# cg <file> <n> <key>: <key>= of the n-th CHARTS line of <file>
cg() {
    field_of "$1" CHARTS "$2" "$3"
}

# x-charts-live: the two live series push one sample per tick (the readout's
# samples grows by one per --advance of one tick), the sheet after 16 ticks
# differs from the entry sheet, and the pixels that moved stay inside the
# plot cell: the gap between the plot and the sparkline is byte-identical
# across the ticks while the plot's middle moved. Catches a page that never
# advances, one that advances more than one sample per tick, and a painter
# that leaks past its cell.
f=$out/x-charts-live.txt
show x-charts-live --page 19 --sheet "$out/charts-t0.raw" --click run \
    --advance 512 --receipt \
    --sheet "$out/charts-t16.raw" --advance 32 --receipt --advance 32 --receipt ||
    fail "x-charts-live did not run"
n1=$(cg "$f" 1 samples)
n2=$(cg "$f" 2 samples)
n3=$(cg "$f" 3 samples)
[ "$n1" -gt 0 ] && [ "$n2" = "$((n1 + 1))" ] && [ "$n3" = "$((n2 + 1))" ] ||
    fail "x-charts-live: samples did not advance one per tick ($n1 $n2 $n3)"
! cmp -s "$out/charts-t0.raw" "$out/charts-t16.raw" ||
    fail "x-charts-live: 16 ticks painted the same sheet as entry"
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=plot page=19 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-live: no plot hotspot"
gx=$(($1 + $3 + 2))
gy=$(($2 + $4 / 2))
[ "$(pixel "$out/charts-t0.raw" 1180 "$gx" "$gy")" = \
    "$(pixel "$out/charts-t16.raw" 1180 "$gx" "$gy")" ] ||
    fail "x-charts-live: a series painted outside the plot cell at $gx,$gy"
[ "$(pixel "$out/charts-t0.raw" 1180 $(($1 + $3 / 2)) "$gy")" != \
    "$(pixel "$out/charts-t16.raw" 1180 $(($1 + $3 / 2)) "$gy")" ] ||
    fail "x-charts-live: the plot's middle did not move in 16 ticks"

# x-charts-hit: the pointer into the plot hits the nearest sample (hit=<idx>
# with its mapped pixel), the crosshair paints there, and the pointer out
# reports hit=-1 again. Catches a hit test that misses, a crosshair that
# paints somewhere else than the reported sample, and a hit that survives
# the pointer leaving.
f=$out/x-charts-hit.txt
show x-charts-hit --page 19 --click run --advance 128 --sheet "$out/charts-rest.raw" \
    --pointer plot --receipt --sheet "$out/charts-hover.raw" \
    --pointer readout --receipt || fail "x-charts-hit did not run"
hit=$(cg "$f" 1 hit)
[ "$hit" -ge 0 ] || fail "x-charts-hit: the pointer into the plot hit nothing"
[ "$(cg "$f" 2 hit)" = -1 ] ||
    fail "x-charts-hit: the pointer out left hit=$(cg "$f" 2 hit)"
# shellcheck disable=SC2046
set -- $(cg "$f" 1 hit_at)
hx=${1%,*}
hy=${1#*,}
[ "$(pixel "$out/charts-rest.raw" 1180 "$hx" "$hy")" != \
    "$(pixel "$out/charts-hover.raw" 1180 "$hx" "$hy")" ] ||
    fail "x-charts-hit: no crosshair at the reported sample pixel $hx,$hy"

# x-charts-flame: the pointer into the root's cell hits frame 0 and into
# the first child's cell hits frame 1 — the fixture the page publishes —
# and the hovered frame takes the SELECTED face: its cell's pixels change.
# Catches a flame hit test that disagrees with the painted layout and a
# hover that highlights nothing.
f=$out/x-charts-flame.txt
show x-charts-flame --page 19 --click run --advance 128 --sheet "$out/flame-rest.raw" \
    --pointer flame-root --receipt --sheet "$out/flame-root.raw" \
    --pointer flame-child --receipt --sheet "$out/flame-child.raw" ||
    fail "x-charts-flame did not run"
[ "$(cg "$f" 1 frame)" = 0 ] ||
    fail "x-charts-flame: the root's cell hit frame $(cg "$f" 1 frame)"
[ "$(cg "$f" 2 frame)" = 1 ] ||
    fail "x-charts-flame: the first child's cell hit frame $(cg "$f" 2 frame)"
# shellcheck disable=SC2046
set -- $(center_of "$f" "hotspot=flame-root page=19")
[ "$#" = 2 ] || fail "x-charts-flame: no flame-root hotspot"
[ "$(pixel "$out/flame-rest.raw" 1180 "$1" "$2")" != \
    "$(pixel "$out/flame-root.raw" 1180 "$1" "$2")" ] ||
    fail "x-charts-flame: the hovered frame's cell did not change at $1,$2"

# x-charts-candles: candle=<first_t> advances by one candle per tick, the
# ring drifts on the sheet, and the newest up and down candle bodies carry
# exactly the colours the receipt reports from the declaration. Catches a
# ring that never drifts and a colour rule that flipped.
f=$out/x-charts-candles.txt
show x-charts-candles --page 19 --click run --advance 512 --receipt \
    --sheet "$out/candles-a.raw" \
    --advance 32 --receipt --advance 32 --receipt --sheet "$out/candles-b.raw" ||
    fail "x-charts-candles did not run"
c1=$(cg "$f" 1 candle)
c2=$(cg "$f" 2 candle)
c3=$(cg "$f" 3 candle)
[ "$c2" = "$((c1 + 32))" ] && [ "$c3" = "$((c1 + 64))" ] ||
    fail "x-charts-candles: first_t went $c1 $c2 $c3, not one candle per tick"
! cmp -s "$out/candles-a.raw" "$out/candles-b.raw" ||
    fail "x-charts-candles: the ring did not drift in two ticks"
# shellcheck disable=SC2046
set -- $(cg "$f" 3 up_at)
ux=${1%,*}
uy=${1#*,}
# shellcheck disable=SC2046
set -- $(pixel "$out/candles-b.raw" 1180 "$ux" "$uy")
[ "$1/$2/$3" = "$(cg "$f" 3 up_rgb)" ] ||
    fail "x-charts-candles: the up candle at $ux,$uy is $1 $2 $3, not $(cg "$f" 3 up_rgb)"
# shellcheck disable=SC2046
set -- $(cg "$f" 3 down_at)
dx=${1%,*}
dy=${1#*,}
# shellcheck disable=SC2046
set -- $(pixel "$out/candles-b.raw" 1180 "$dx" "$dy")
[ "$1/$2/$3" = "$(cg "$f" 3 down_rgb)" ] ||
    fail "x-charts-candles: the down candle at $dx,$dy is $1 $2 $3, not $(cg "$f" 3 down_rgb)"

# x-charts-quiet: with the runner's --quiet-check and --damage-check held,
# every frame and every quiet move of the run verifies. Exhibit pages
# repaint whole by design (damage_read narrows class pages only), so the
# "only the live cells dirty" contract is read off the sheets: hovering the
# plot changes the crosshair and the readout and nothing else — the spark,
# bars, flame, candles and heat cells and the gap beside the plot are
# byte-identical — and pointing out restores the readout. A move onto the
# top bar, away from every cell, is quiet. Catches a hover that dirties
# cells nothing told it to change, and a page that repaints on moves that
# changed nothing.
f=$out/x-charts-quiet.txt
show x-charts-quiet --page 19 --click run --advance 128 --pointer 10,300 --receipt \
    --sheet "$out/charts-q0.raw" --pointer plot --receipt \
    --sheet "$out/charts-q1.raw" --pointer readout --receipt \
    --sheet "$out/charts-q2.raw" --pointer 4,4 --quiet-counts --damage-counts ||
    fail "x-charts-quiet did not run"
[ "$(field_of "$f" QUIET 1 moves)" -ge 4 ] &&
    [ "$(field_of "$f" DAMAGE 1 frames)" -ge 6 ] ||
    fail "x-charts-quiet: the sweep made no verified frames ($(grep -E 'QUIET|DAMAGE' "$f" | tr '\n' ' '))"
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=plot page=19 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-quiet: no plot hotspot"
gx=$(($1 + $3 + 2))
gy=$(($2 + $4 / 2))
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=readout page=19 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-quiet: no readout hotspot"
ry=$(($2 + 12))
for at in "spark $(center_of "$f" 'hotspot=spark page=19')" \
    "bars $(center_of "$f" 'hotspot=bars page=19')" \
    "candles $(center_of "$f" 'hotspot=candles page=19')" \
    "heat $(center_of "$f" 'hotspot=heat page=19')"; do
    name=${at%% *}
    # shellcheck disable=SC2086
    set -- $at
    shift
    [ "$(pixel "$out/charts-q0.raw" 1180 "$1" "$2")" = \
        "$(pixel "$out/charts-q1.raw" 1180 "$1" "$2")" ] ||
        fail "x-charts-quiet: hovering the plot repainted the $name cell at $1,$2"
done
[ "$(pixel "$out/charts-q0.raw" 1180 "$gx" "$gy")" = \
    "$(pixel "$out/charts-q1.raw" 1180 "$gx" "$gy")" ] ||
    fail "x-charts-quiet: hovering the plot repainted the gap at $gx,$gy"
# readout_row <file> <x> <y> <w>: the raw bytes of one row run, to compare
# the readout's hit= line rather than one pixel of its constant prefix
readout_row() {
    od -An -v -tu1 -j $((($3 * 1180 + $2) * 4)) -N $(($4 * 4)) "$1" | tr -s ' \n' ' '
}
[ "$(readout_row "$out/charts-q0.raw" 0 "$ry" 900)" != \
    "$(readout_row "$out/charts-q1.raw" 0 "$ry" 900)" ] ||
    fail "x-charts-quiet: hovering the plot left the readout unchanged at y=$ry"
[ "$(readout_row "$out/charts-q0.raw" 0 "$ry" 900)" = \
    "$(readout_row "$out/charts-q2.raw" 0 "$ry" 900)" ] ||
    fail "x-charts-quiet: pointing out did not restore the readout at y=$ry"

rm -f "$out"/charts-*.raw "$out"/flame-*.raw "$out"/candles-*.raw
echo "charts: two live series advance and clip, the crosshair follows and reports, flame frames highlight under the pointer, candles drift one per tick in up/down colours, quiet moves stay quiet and damaged frames match whole ones PASS"
