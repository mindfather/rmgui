# shellcheck shell=sh
# Oversized desktop clients translate without a transform scratch or a
# resampled layer. Every row spanning the desktop is identical held and settled.
lt_max=$(sed -n 's/^#define RMGUI_LAYER_MAX_PX \([0-9]*\).*/\1/p' rmgui/effects/layer.h)
[ -n "$lt_max" ] || fail "rigid-oversized: missing layer cap"
lt_drag="--size 4000x3000 --page 6 --pointer desk-title-mail --press --receipt
    --pointer @120,40 --advance 150 --pointer @-240,10 --advance 120"
f=$out/rigid-oversized.txt
# shellcheck disable=SC2086
show rigid-oversized $lt_drag --receipt --sheet "$out/rigid-oversized.raw" ||
    fail "rigid-oversized did not run"
# shellcheck disable=SC2086
show rigid-settled $lt_drag --release --advance 3000 --receipt \
    --sheet "$out/rigid-settled.raw" || fail "rigid-settled did not run"
lt_frame() {
    awk -v n="$1" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "DESK" && $3 == "window=mail" {
            for (i = 4; i <= NF; ++i) if (index($i, "frame=") == 1) {
                value = substr($i, 7); gsub(",", " ", value); print value; exit
            }
        }' "$f"
}
# shellcheck disable=SC2046
set -- $(lt_frame 1) $(lt_frame 2)
[ "$#" = 8 ] || fail "rigid-oversized: missing Mail frames"
[ "$7" -gt "$lt_max" ] || [ "$8" -gt "$lt_max" ] ||
    fail "rigid-oversized: ${7}x$8 does not exceed layer cap $lt_max"
[ "$5" -eq $(($1 - 120)) ] && [ "$6" -eq $(($2 + 50)) ] &&
    [ "$7" = "$3" ] && [ "$8" = "$4" ] ||
    fail "rigid-oversized: pointer translation changed window geometry"
lt_fw=$7 lt_fh=$8
# shellcheck disable=SC2046
set -- $(awk '$2 == "DESK" && index($3, "desktop=") == 1 {
    split(substr($3, 9), r, ","); print r[2], r[4]; exit
}' "$f")
[ "$#" = 2 ] || fail "rigid-oversized: missing desktop rows"
dd if="$out/rigid-oversized.raw" bs=16000 skip="$1" count="$2" of="$out/rigid-held.crop" 2>/dev/null
dd if="$out/rigid-settled.raw" bs=16000 skip="$1" count="$2" of="$out/rigid-settled.crop" 2>/dev/null
cmp -s "$out/rigid-held.crop" "$out/rigid-settled.crop" ||
    fail "rigid-oversized: release changed desktop pixels"
receipt_has "$f" 2 '^rmgui-showcase: ANIMS active=[0-9]* fallback=0 ' ||
    fail "rigid-oversized: animation fallback"
rm -f "$out/rigid-oversized.raw" "$out/rigid-settled.raw" "$out/rigid-held.crop" "$out/rigid-settled.crop"
printf 'layertile: %sx%s client past cap %s translates exactly, held/released pixels equal, fallback=0 PASS\n' \
    "$lt_fw" "$lt_fh" "$lt_max"
