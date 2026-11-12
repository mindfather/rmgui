# shellcheck shell=sh
# The CHARTS page, sourced by tests/showcase.sh with its helpers
# (show, fail, field_of, center_of, pixel in scope; the runner carries
# --quiet-check and --damage-check, so every run below also holds each
# quiet pointer move to an unchanged sheet and every frame to the whole
# repaint). The page boots warm — the plot, ghost strip, sparkline and a
# full candle ring are populated before any Run click — and rests until
# Run is on.
charts_page=$(page_of CHARTS)

# cg <file> <n> <key>: <key>= of the n-th CHARTS line of <file>
cg() {
    field_of "$1" CHARTS "$2" "$3"
}

# x-charts-warm: the boot sheet is populated before any Run click: the
# readout already holds the page's WARM_TICKS samples while the page rests
# (moving=0, wake=0), the sine's area fill paints at the plot's lower left
# (an empty plot is the class box there), and the ghost strip's reduced
# columns paint inside the strip cell. Catches a page that boots empty and
# only fills once Run is on.
f=$out/x-charts-warm.txt
show x-charts-warm --page "$charts_page" --sheet "$out/charts-boot.raw" --receipt ||
    fail "x-charts-warm did not run"
n0=$(cg "$f" 1 samples)
[ "$n0" -ge 96 ] || fail "x-charts-warm: the boot plot holds $n0 samples"
[ "$(cg "$f" 1 moving)" = 0 ] || fail "x-charts-warm: the page runs at boot"
[ "$(cg "$f" 1 wake)" = 0 ] || fail "x-charts-warm: the boot wake is $(cg "$f" 1 wake)"
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=plot page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-warm: no plot hotspot"
[ "$(pixel "$out/charts-boot.raw" 1180 $(($1 + 6)) $(($2 + $4 - 24)))" != \
    "$(pixel "$out/charts-boot.raw" 1180 $(($1 + $3 - 2)) $(($2 + 2)))" ] ||
    fail "x-charts-warm: the boot plot paints no series (no area fill at $(( $1 + 6 )),$(( $2 + $4 - 24 )))"
# The ghost strip: the sawtooth's last peak column (the 6th of the
# WARM_TICKS/GHOST_REDUCTION = 12 warm columns) holds a solid band; a
# strip of nothing is the class box at every probe.
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=ghost page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-warm: no ghost hotspot"
band=0
for gdx in 0 8; do
    for gdy in 28 32 36; do
        [ "$(pixel "$out/charts-boot.raw" 1180 \
            $(($1 + 11 * $3 / 24 + $gdx)) $(($2 + $gdy)))" = \
            "$(pixel "$out/charts-boot.raw" 1180 $(($1 + $3 - 2)) $(($2 + 2)))" ] ||
            band=1
    done
done
[ "$band" = 1 ] ||
    fail "x-charts-warm: the ghost strip holds no columns at boot"

# x-charts-live: the two live series push one sample per tick (the readout's
# samples grows by one per --advance of one tick past the warm boot), the
# sheet after 16 ticks differs from the boot sheet, and the pixels that
# moved stay inside the plot cell: the gap between the plot and the
# sparkline is byte-identical across the ticks while the plot's middle
# moved. Catches a page that never advances, one that advances more than
# one sample per tick, and a painter that leaks past its cell.
f=$out/x-charts-live.txt
show x-charts-live --page "$charts_page" --sheet "$out/charts-t0.raw" --click run \
    --advance 512 --receipt \
    --sheet "$out/charts-t16.raw" --advance 32 --receipt --advance 32 --receipt ||
    fail "x-charts-live did not run"
n1=$(cg "$f" 1 samples)
n2=$(cg "$f" 2 samples)
n3=$(cg "$f" 3 samples)
[ "$n1" -ge 96 ] && [ "$n2" = "$((n1 + 1))" ] && [ "$n3" = "$((n2 + 1))" ] ||
    fail "x-charts-live: samples did not advance one per tick ($n1 $n2 $n3)"
! cmp -s "$out/charts-t0.raw" "$out/charts-t16.raw" ||
    fail "x-charts-live: 16 ticks painted the same sheet as boot"
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=plot page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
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
show x-charts-hit --page "$charts_page" --click run --advance 128 --sheet "$out/charts-rest.raw" \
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
# The rows read as a flame graph: each depth paints its own explicit
# colour (the page's clipped per-depth passes) and every label carries its
# frame's share ("render 30%"). Catches a flame hit test that disagrees
# with the painted layout and a hover that highlights nothing.
f=$out/x-charts-flame.txt
show x-charts-flame --page "$charts_page" --click run --advance 128 --sheet "$out/flame-rest.raw" \
    --pointer flame-root --receipt --sheet "$out/flame-root.raw" \
    --pointer flame-child --receipt --sheet "$out/flame-child.raw" ||
    fail "x-charts-flame did not run"
[ "$(cg "$f" 1 frame)" = 0 ] ||
    fail "x-charts-flame: the root's cell hit frame $(cg "$f" 1 frame)"
[ "$(cg "$f" 2 frame)" = 1 ] ||
    fail "x-charts-flame: the first child's cell hit frame $(cg "$f" 2 frame)"
# shellcheck disable=SC2046
set -- $(center_of "$f" "hotspot=flame-root page=$charts_page")
[ "$#" = 2 ] || fail "x-charts-flame: no flame-root hotspot"
[ "$(pixel "$out/flame-rest.raw" 1180 "$1" "$2")" != \
    "$(pixel "$out/flame-root.raw" 1180 "$1" "$2")" ] ||
    fail "x-charts-flame: the hovered frame's cell did not change at $1,$2"
# The three depths paint three different colours down one column through
# the root's span (root, a child, a grandchild of it).
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=flame page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-flame: no flame hotspot"
d0=$(pixel "$out/flame-rest.raw" 1180 $(($1 + $3 / 8)) $(($2 + $4 / 6)))
d1=$(pixel "$out/flame-rest.raw" 1180 $(($1 + $3 / 8)) $(($2 + $4 / 2)))
d2=$(pixel "$out/flame-rest.raw" 1180 $(($1 + $3 / 16)) $(($2 + 5 * $4 / 6)))
[ "$d0" != "$d1" ] && [ "$d1" != "$d2" ] && [ "$d0" != "$d2" ] ||
    fail "x-charts-flame: the three depths paint the same colour ($d0 $d1 $d2)"

# x-charts-candles: one candle forms per CANDLE_SPAN ticks, so the oldest
# visible candle's time advances by CANDLE_SPAN*TICK_MS = 512 per --advance
# of 512, the ring drifts on the sheet, and the newest up and down candle
# bodies carry exactly the colours the receipt reports from the
# declaration. Catches a ring that never drifts and a colour rule that
# flipped.
f=$out/x-charts-candles.txt
show x-charts-candles --page "$charts_page" --click run --advance 512 --receipt \
    --sheet "$out/candles-a.raw" \
    --advance 512 --receipt --advance 512 --receipt --sheet "$out/candles-b.raw" ||
    fail "x-charts-candles did not run"
c1=$(cg "$f" 1 candle)
c2=$(cg "$f" 2 candle)
c3=$(cg "$f" 3 candle)
[ "$c2" = "$((c1 + 512))" ] && [ "$c3" = "$((c1 + 1024))" ] ||
    fail "x-charts-candles: first_t went $c1 $c2 $c3, not one candle per 512ms"
! cmp -s "$out/candles-a.raw" "$out/candles-b.raw" ||
    fail "x-charts-candles: the ring did not drift in 16 ticks"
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

# x-charts-wick: the ACTIVE candle forms: fresh after each freeze (wick
# range active=0), its wick range grows over the next five ticks and only
# ever extends, the active column's pixels move on the sheet, and a frozen
# candle's column is byte-equal across the two sheets — the fixed value
# window maps a frozen candle to the same pixels for the page's whole
# life, so nothing but the active candle moves inside the cell. Catches a
# wick that never grows and a view that remaps the frozen ring.
f=$out/x-charts-wick.txt
show x-charts-wick --page "$charts_page" --click run --advance 512 --receipt \
    --sheet "$out/wick-a.raw" --advance 160 --receipt \
    --sheet "$out/wick-b.raw" --advance 160 --receipt ||
    fail "x-charts-wick did not run"
a1=$(cg "$f" 1 active)
a2=$(cg "$f" 2 active)
a3=$(cg "$f" 3 active)
[ "$a1" = 0 ] && [ "$a2" -gt "$a1" ] && [ "$a3" -ge "$a2" ] ||
    fail "x-charts-wick: the active wick range went $a1 $a2 $a3, not growing from 0"
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=candles page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-wick: no candles hotspot"
cx=$1
cy=$2
cw=$3
ch=$4
slotw=$((cw / 25))
[ "$slotw" -gt 1 ] || fail "x-charts-wick: the candles cell is too narrow"
# The active candle is the last of the 25 slots; its wick is the 1px line
# at the slot's body centre.
ax=$((cx + 24 * cw / 25 + (slotw - 1) / 2))
moved=0
for wdy in 10 40 75 110 140; do
    [ "$(pixel "$out/wick-a.raw" 1180 "$ax" "$((cy + wdy))")" = \
        "$(pixel "$out/wick-b.raw" 1180 "$ax" "$((cy + wdy))")" ] || moved=1
done
[ "$moved" = 1 ] ||
    fail "x-charts-wick: the active column did not move in 5 ticks at x=$ax"
# col_of <file> <x> <y0> <y1>: one pixel column's bytes as one string
col_of() {
    y=$3
    while [ "$y" -lt "$4" ]; do
        od -An -v -tu1 -j $((($y * 1180 + $2) * 4)) -N4 "$1" | tr -s ' \n' '__'
        y=$((y + 1))
    done
}
for fs in 2 12 20; do
    fx=$((cx + fs * cw / 25 + (slotw - 1) / 2))
    [ "$(col_of "$out/wick-a.raw" "$fx" "$cy" "$((cy + ch))")" = \
        "$(col_of "$out/wick-b.raw" "$fx" "$cy" "$((cy + ch))")" ] ||
        fail "x-charts-wick: frozen candle $fs's wick column moved at x=$fx"
done

# x-charts-quiet: with the runner's --quiet-check and --damage-check held,
# every frame and every quiet move of the run verifies. Exhibit pages
# repaint whole by design (damage_read narrows class pages only), so the
# "only the live cells dirty" contract is read off the sheets: hovering the
# plot changes the crosshair and the readout and nothing else — the ghost
# strip, spark, bars, flame, candles and heat cells and the gap beside the
# plot are byte-identical — and pointing out restores the readout. A move
# onto the top bar, away from every cell, is quiet. Catches a hover that
# dirties cells nothing told it to change, and a page that repaints on
# moves that changed nothing.
f=$out/x-charts-quiet.txt
show x-charts-quiet --page "$charts_page" --click run --advance 128 --pointer 10,300 --receipt \
    --sheet "$out/charts-q0.raw" --pointer plot --receipt \
    --sheet "$out/charts-q1.raw" --pointer readout --receipt \
    --sheet "$out/charts-q2.raw" --pointer 4,4 --quiet-counts --damage-counts ||
    fail "x-charts-quiet did not run"
[ "$(field_of "$f" QUIET 1 moves)" -ge 4 ] &&
    [ "$(field_of "$f" DAMAGE 1 frames)" -ge 6 ] ||
    fail "x-charts-quiet: the sweep made no verified frames ($(grep -E 'QUIET|DAMAGE' "$f" | tr '\n' ' '))"
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=plot page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-quiet: no plot hotspot"
gx=$(($1 + $3 + 2))
gy=$(($2 + $4 / 2))
# shellcheck disable=SC2046
set -- $(sed -n "s/^rmgui-showcase: HOT hotspot=readout page=$charts_page .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$f" | sed -n 1p)
[ "$#" = 4 ] || fail "x-charts-quiet: no readout hotspot"
ry=$(($2 + 12))
for at in "ghost $(center_of "$f" "hotspot=ghost page=$charts_page")" \
    "spark $(center_of "$f" "hotspot=spark page=$charts_page")" \
    "bars $(center_of "$f" "hotspot=bars page=$charts_page")" \
    "candles $(center_of "$f" "hotspot=candles page=$charts_page")" \
    "heat $(center_of "$f" "hotspot=heat page=$charts_page")"; do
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

for skin in lion experience; do
    show "x-charts-grid-$skin" --page "$charts_page" --skin "$skin" --leave \
        --sheet "$out/charts-grid-$skin.raw" ||
        fail "x-charts-grid: $skin did not run"
    # shellcheck disable=SC2046
    set -- $(pixel "$out/charts-grid-$skin.raw" 1180 900 104)
    grid_luma=$(((54 * $1 + 183 * $2 + 19 * $3) / 256))
    # shellcheck disable=SC2046
    set -- $(pixel "$out/charts-grid-$skin.raw" 1180 900 185)
    zero_luma=$(((54 * $1 + 183 * $2 + 19 * $3) / 256))
    # shellcheck disable=SC2046
    set -- $(pixel "$out/charts-grid-$skin.raw" 1180 900 110)
    panel_luma=$(((54 * $1 + 183 * $2 + 19 * $3) / 256))
    [ "$zero_luma" -lt "$grid_luma" ] && [ "$grid_luma" -lt "$panel_luma" ] ||
        fail "x-charts-grid: $skin grid/zero/panel luminance is $grid_luma/$zero_luma/$panel_luma"
done

rm -f "$out"/charts-*.raw "$out"/flame-*.raw "$out"/candles-*.raw "$out"/wick-*.raw
echo "charts: warm boot is populated and resting, the live series advance and clip, the crosshair follows and reports, the flame reads depths and shares and highlights under the pointer, candles form one per 512ms in up/down colours with a growing active wick, quiet moves stay quiet and damaged frames match whole ones PASS"
