# shellcheck shell=sh
# A desktop window larger than the layer's surface cap, lifted (page 6),
# sourced by tests/showcase.sh with its helpers (show, fail, receipt_has) in
# scope. At 4000x3000 Mail's frame is taller than RMGUI_LAYER_MAX_PX at
# 100%, so its lift composes: painted into the scratch and put through
# rmgui_layer_composite with the shadow tiled.

lt_max=$(sed -n 's/^#define RMGUI_LAYER_MAX_PX \([0-9]*\).*/\1/p' rmgui/effects/layer.h)
[ -n "$lt_max" ] || fail "lift-oversized: RMGUI_LAYER_MAX_PX not found in rmgui/effects/layer.h"
lt_w=4000
lt_lift="--size ${lt_w}x3000 --page 6 --pointer desk-title-mail --press --pointer @120,40
    --advance 150 --pointer @-240,10 --advance 120"

# lift-oversized: held mid-drag, Mail is scaled, leaning and shadowed, and
# no element fell back to a plain paint; the band of rows just below its
# arranged frame, where only the lifted visual paints, differs from the
# same band once the lift has settled after the drop; the runner's
# --damage-check holds every frame's partial repaint to the whole one.
# Catches an oversized lift that falls back (fallback > 0, the band
# unchanged), a composed paint that loses the element or its shadow, and
# bounds that miss the composed visual.
f=$out/lift-oversized.txt
# shellcheck disable=SC2086
show lift-oversized $lt_lift --receipt --sheet "$out/lift-oversized.raw" ||
    fail "lift-oversized did not run"
# shellcheck disable=SC2086
show lift-settled $lt_lift --release --advance 3000 --receipt \
    --sheet "$out/lift-settled.raw" || fail "lift-settled did not run"
lt_mail=$(awk '$2 == "DESK" && $3 == "window=mail"' "$f")
# shellcheck disable=SC2046
set -- $(printf '%s\n' "$lt_mail" | sed -n 's/.* frame=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p')
[ "$#" = 4 ] || fail "lift-oversized: no DESK line for Mail"
lt_x=$1 lt_bottom=$(($2 + $4)) lt_fw=$3 lt_fh=$4
[ "$lt_fw" -gt "$lt_max" ] || [ "$lt_fh" -gt "$lt_max" ] ||
    fail "lift-oversized: Mail's frame ${lt_fw}x$lt_fh fits RMGUI_LAYER_MAX_PX=$lt_max; the check proves nothing"
printf '%s\n' "$lt_mail" | grep -q ' scale=65536 ' &&
    fail "lift-oversized: Mail is not scaled mid-lift ($lt_mail)"
printf '%s\n' "$lt_mail" | grep -Eq ' turn=0 | shadow=0$' &&
    fail "lift-oversized: Mail does not lean or cast a shadow mid-lift ($lt_mail)"
receipt_has "$f" 1 '^rmgui-showcase: ANIMS active=[0-9]* fallback=0 ' ||
    fail "lift-oversized: $(grep '^rmgui-showcase: ANIMS ' "$f"), expected fallback=0"
# lt_band <raw>: the 24 rows below Mail's arranged frame, across its width
lt_band() {
    lt_r=0
    while [ "$lt_r" -lt 24 ]; do
        dd if="$1" bs=4 skip=$(((lt_bottom + lt_r) * lt_w + lt_x)) count="$lt_fw" 2>/dev/null
        lt_r=$((lt_r + 1))
    done
}
lt_band "$out/lift-oversized.raw" > "$out/lift-oversized.band"
lt_band "$out/lift-settled.raw" > "$out/lift-settled.band"
[ -s "$out/lift-settled.band" ] && ! cmp -s "$out/lift-oversized.band" "$out/lift-settled.band" ||
    fail "lift-oversized: the rows below Mail's frame are unchanged by its lift"
rm -f "$out"/lift-oversized.raw "$out"/lift-settled.raw "$out"/lift-*.band
printf 'layertile: %sx%s window lifted past RMGUI_LAYER_MAX_PX=%s, composed with a tiled shadow, fallback=0 PASS\n' \
    "$lt_fw" "$lt_fh" "$lt_max"
