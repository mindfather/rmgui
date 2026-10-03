# shellcheck shell=sh
# BACKDROPS/SCENES, sourced by tests/showcase.sh with its helpers.
bd_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=BACKDROPS .*/\1/p' \
    "$out/receipt-boot.txt")
[ -n "$bd_page" ] || fail "backdrops: no BACKDROPS page"
# bd <file> <n> <group> [<key>]: record of the n-th BD line of <file>.
bd() {
    record BD "$@"
}
# bd_axes <file> <n>: "far_x far_y near_x near_y" of the n-th BD line
bd_axes() {
    printf '%s %s\n' "$(bd "$1" "$2" parallax far | tr ',' ' ')" \
        "$(bd "$1" "$2" parallax near | tr ',' ' ')"
}

# x-bd-parallax: the pointer moved over the page steers two springs; once
# they settle (wake 0) the near star tile sits twice as far from rest as the
# far one on each axis (0 or 1 px of floor rounding), and the far tile's
# offset follows the pointer. Catches both tiles at one depth, springs that
# never settle, and stars that ignore the pointer.
for side in -150,0 150,40; do
    show "x-bd-parallax-${side%%,*}" --page "$bd_page" --pointer scene --pointer "@$side" \
        --advance 2000 --receipt || fail "x-bd-parallax did not run"
done
for p in "$out/x-bd-parallax--150.txt" "$out/x-bd-parallax-150.txt"; do
    # shellcheck disable=SC2046
    set -- $(bd_axes "$p" 1)
    [ "$#" = 4 ] && [ $(($3 - 2 * $1)) -ge 0 ] && [ $(($3 - 2 * $1)) -le 1 ] &&
        [ $(($4 - 2 * $2)) -ge 0 ] && [ $(($4 - 2 * $2)) -le 1 ] &&
        [ "$(bd "$p" 1 wake)" = 0 ] ||
        fail "x-bd-parallax: far $1,$2 and near $3,$4 are not one depth and twice it, or the springs did not settle"
done
[ "$(bd "$out/x-bd-parallax--150.txt" 1 parallax far)" != \
    "$(bd "$out/x-bd-parallax-150.txt" 1 parallax far)" ] ||
    fail "x-bd-parallax: the far stars did not follow the pointer"

# x-bd-scheme: the base palette starts at the scheme's surface under a dark
# and a light scheme, and a scheme picked while the page is shown paints the
# sheet entering under it paints. Catches palettes that ignore the scheme and
# a look or scene cache kept across a style change.
for scheme in gruvbox-dark solarized-light; do
    show "x-bd-scheme-$scheme" --scheme "$scheme" --page "$bd_page" --receipt ||
        fail "x-bd-scheme did not run"
    p=$out/x-bd-scheme-$scheme.txt
    [ -n "$(bd "$p" 1 stop0)" ] && [ "$(bd "$p" 1 stop0)" = "$(bd "$p" 1 surface)" ] ||
        fail "x-bd-scheme: under $scheme stop0 $(bd "$p" 1 stop0) is not the surface $(bd "$p" 1 surface)"
done
[ "$(bd "$out/x-bd-scheme-gruvbox-dark.txt" 1 stop0)" != \
    "$(bd "$out/x-bd-scheme-solarized-light.txt" 1 stop0)" ] ||
    fail "x-bd-scheme: two schemes built the same base palette"
show x-bd-scheme-entered --scheme solarized-light --page "$bd_page" --sheet "$out/bd-scheme-entered.raw" &&
    show x-bd-scheme-switched --page "$bd_page" --scheme solarized-light \
        --sheet "$out/bd-scheme-switched.raw" || fail "x-bd-scheme did not run"
cmp -s "$out/bd-scheme-entered.raw" "$out/bd-scheme-switched.raw" ||
    fail "x-bd-scheme: a scheme picked on the page paints another backdrop than entering under it"
rm -f "$out"/bd-scheme-*.raw

# x-bd-canvas-cache: with Drift on and the pointer moving the springs, the
# scene paints what a run painting its canvases afresh paints: the second
# run's scheme round trip rebuilds every cached canvas at the last frame,
# and the scene's rows (the status band below it differs) must match.
# Catches a canvas cache that misses an input its pixels depend on (the
# drift offsets, the parallax springs) and keeps a stale canvas.
for run in warm fresh; do
    again=
    [ "$run" = fresh ] && again="--scheme solarized-light --scheme gruvbox-dark"
    # shellcheck disable=SC2086
    show "x-bd-canvas-cache-$run" --scheme gruvbox-dark --page "$bd_page" --pointer drift --press \
        --release --pointer scene --pointer @-150,20 --advance 900 $again --receipt \
        --sheet "$out/bd-canvas-$run.raw" || fail "x-bd-canvas-cache did not run"
done
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=scene .*rect=[0-9]*,\([0-9]*\),[0-9]*,\([0-9]*\) .*/\1 \2/p' \
    "$out/x-bd-canvas-cache-warm.txt" | head -n 1)
sheet_w=$(sed -n 's/^rmgui-showcase: target=[a-z-]* size=\([0-9]*\)x.*/\1/p' \
    "$out/x-bd-canvas-cache-warm.txt" | head -n 1)
[ "$#" = 2 ] && [ -n "$sheet_w" ] &&
    cmp -s -i $(($1 * sheet_w * 4)) -n $(($2 * sheet_w * 4)) "$out/bd-canvas-warm.raw" \
        "$out/bd-canvas-fresh.raw" ||
    fail "x-bd-canvas-cache: rows $1..+$2 of a ${sheet_w}-px sheet differ between cached and fresh canvases"
rm -f "$out"/bd-canvas-*.raw

# x-bd-drift: Drift scrolls the stars on the clock, the near tile exactly
# twice as fast, and wakes the host while on; off, with the pointer at
# rest, the page idles and the stars stay where drift left them. At scale
# 200 the same drift moves twice the device px. Catches a drift that never
# stops waking the host, one that runs while off, and one in unscaled px.
for scale in 100 200; do
    show "x-bd-drift-$scale" --scale "$scale" --size "$((1180 * scale / 100))x$((760 * scale / 100))" \
        --page "$bd_page" --pointer drift --advance 2000 --receipt --press --release --advance 800 \
        --receipt --press --release --advance 2000 --receipt || fail "x-bd-drift did not run"
    f=$out/x-bd-drift-$scale.txt
    # shellcheck disable=SC2046
    set -- $(bd_axes "$f" 1) $(bd_axes "$f" 2)
    [ "$#" = 8 ] && [ "$(bd "$f" 1 wake)" = 0 ] && [ "$(bd "$f" 2 wake)" = 1 ] &&
        [ "$(bd "$f" 2 drift)" = on ] && [ "$5" -gt "$1" ] &&
        [ $(($7 - $3)) -eq $((2 * ($5 - $1))) ] &&
        [ "$(bd "$f" 3 moving)" = 0 ] && [ "$(bd "$f" 3 wake)" = 0 ] &&
        [ "$(bd "$f" 3 parallax far)" = "$(bd "$f" 2 parallax far)" ] ||
        fail "x-bd-drift: at scale $scale drift on/off read far $1,$2 -> $5,$6 near $3,$4 -> $7,$8, wakes $(bd "$f" 1 wake) $(bd "$f" 2 wake) $(bd "$f" 3 wake)"
    eval "drift_$scale=$(($5 - $1))"
done
# shellcheck disable=SC2154
[ "$drift_200" -eq $((2 * drift_100)) ] ||
    fail "x-bd-drift: 800 ms of drift moved the far stars $drift_100 px at scale 100 and $drift_200 px at 200"

# x-bd-lifecycle: leaving BACKDROPS frees its tiles and scene cache.
# Catches a leave hook that keeps its pixel blocks.
show x-bd-lifecycle --page "$bd_page" --page 0 --receipt || fail "x-bd-lifecycle did not run"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_fb_free pages=([A-Z_]+,)*BACKDROPS(,|$)' \
    "$out/x-bd-lifecycle.txt" && ! grep -q '^rmgui-showcase: BD ' "$out/x-bd-lifecycle.txt" ||
    fail "x-bd-lifecycle: leaving BACKDROPS did not free its framebuffers"

# x-bd-rescale: a resize from scale 100 to 200 on the page prints the BD
# line a fresh scale-200 run prints: tiles and cache re-made at the new
# scale. Catches page state (tiles sized at the old scale) kept across the
# rescale's leave.
show x-bd-rescale-fresh --size 2360x1520 --scale 200 --page "$bd_page" --receipt &&
    show x-bd-rescale-resized --page "$bd_page" --receipt --resize 2360x1520@200 --receipt ||
    fail "x-bd-rescale did not run"
fresh=$(sed -n 's/^rmgui-showcase: BD //p' "$out/x-bd-rescale-fresh.txt")
resized=$(sed -n 's/^rmgui-showcase: BD //p' "$out/x-bd-rescale-resized.txt" | tail -n 1)
[ -n "$fresh" ] && [ "$fresh" = "$resized" ] ||
    fail "x-bd-rescale: rescaled to 200 the page reads '$resized', a fresh scale-200 run '$fresh'"

# A hidden SCENES topic must not publish its receipt or keep Drift waking.
# Returning to it starts with released scene state, not the hidden drift.
f=$out/x-bd-topic-lifecycle.txt
show x-bd-topic-lifecycle --page "$bd_page" --click drift --advance 800 --receipt \
    --click page-view:1 --pointer 4,4 --advance 2000 --receipt \
    --click page-view:0 --pointer 4,4 --advance 2000 --receipt ||
    fail "x-bd-topic-lifecycle did not run"
receipt_has "$f" 1 '^rmgui-showcase: BD .* drift=on ' &&
    ! receipt_has "$f" 2 '^rmgui-showcase: BD ' &&
    ! receipt_has "$f" 2 '^rmgui-showcase: HOT hotspot=(scene|drift) ' &&
    receipt_has "$f" 2 '^rmgui-showcase: CLOCK .* wake=0 ' &&
    receipt_has "$f" 3 '^rmgui-showcase: BD .* moving=0 wake=0 drift=off drift_ms=0 ' ||
    fail "x-bd-topic-lifecycle: hidden scenes retained a receipt, pointer surface or drift wake"
