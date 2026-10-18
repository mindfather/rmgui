# shellcheck shell=sh
# Site-wide interaction motion (showcase/rmgui_showcase_anim.c): every
# interactive element moves as its class's resolved motion record says,
# through rmgui_element_motion_* and layer.h, on the showcase clock alone.
# Sourced by tests/showcase.sh with its helpers (show, fail, receipt_has) in
# scope. Each check names the wrong implementation it catches.

# sw_anim <file> <n> <role> <key>: <key>= of the n-th receipt's ANIM line for
# an element of <role>; empty when that receipt animates none.
sw_anim() {
    awk -v n="$2" -v role="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "ANIM" && index($0, " role=" role " ") {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# sw_anims <file> <n> <key>: <key>= of the n-th receipt's ANIMS line
sw_anims() {
    awk -v n="$2" -v key="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "ANIMS" {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# sw_2x <v100> <v200>: v200 is 2 * v100 within one device pixel of rounding
sw_2x() {
    [ -n "$1" ] && [ -n "$2" ] && [ $(($2 - 2 * $1)) -le 1 ] && [ $((2 * $1 - $2)) -le 1 ]
}
# sw_tab_field <kdl> <field>: the value of <field> in the tab block of <kdl>
sw_tab_field() {
    awk -v field="$2" '
        /^tab \{$/ { tab = 1; next }
        tab && /^}$/ { tab = 0 }
        tab && $1 == field { print $2; exit }' "$1"
}
sw_tab=page-tab:2

# sw-1 hover: a top-bar tab hovered paints nothing new at +0 ms (the springs
# start at rest), glows by +120 ms with pixels to show for it while the host
# keeps waking, and by +2000 ms still holds the hover, settled, waking
# nothing. Catches a glow snapped on without its spring, a receipt the sheet
# does not paint, a motion wake not folded into rmgui_showcase_advance (the
# browser's frame loop would stop mid-glow), and one that never settles.
f=$out/sw-hover.txt
show sw-hover --pointer "$sw_tab" --receipt --sheet "$out/sw-hover-0.raw" \
    --advance 120 --receipt --sheet "$out/sw-hover-120.raw" \
    --advance 1880 --receipt || fail "sw-hover did not run"
sw_glow=$(sw_anim "$f" 2 page-tab shadow)
sw_full=$(sw_anim "$f" 3 page-tab shadow)
[ "$(sw_anim "$f" 1 page-tab levels)" = h-- ] &&
    [ "$(sw_anim "$f" 1 page-tab shadow)" = none:0 ] &&
    [ "$(sw_anim "$f" 1 page-tab scale)" = 65536 ] &&
    [ "$(sw_anim "$f" 1 page-tab path)" = plain ] &&
    [ "${sw_glow%%:*}" = add ] && [ "${sw_glow#*:}" -gt 0 ] &&
    [ "$(sw_anim "$f" 2 page-tab path)" = direct ] &&
    [ "$(sw_anims "$f" 2 wake)" = 1 ] &&
    receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=120 wake=1 ' &&
    ! cmp -s "$out/sw-hover-0.raw" "$out/sw-hover-120.raw" &&
    [ "$(sw_anim "$f" 3 page-tab levels)" = h-- ] &&
    [ "$(sw_anim "$f" 3 page-tab moving)" = 0 ] &&
    [ "${sw_full#*:}" -gt "${sw_glow#*:}" ] &&
    [ "$(sw_anims "$f" 3 wake)" = 0 ] &&
    receipt_has "$f" 3 '^rmgui-showcase: CLOCK clock=2000 wake=0 ' ||
    fail "sw-hover: a hovered tab did not glow from rest, keep the host awake while it moved and settle: $(grep -E ': (ANIM|ANIMS|CLOCK) ' "$f" | tr '\n' '|')"

# sw-2 leave: the pointer leaves the settled tab; the glow decays, and at
# rest the slot is released and the sheet is byte-identical to a run of the
# same inputs and clock whose hover never had time to glow. Catches a glow
# dropped without decay, a slot or layer kept past rest, and a stale glow
# still painted after release.
f=$out/sw-leave.txt
show sw-leave --pointer "$sw_tab" --advance 2000 --leave --advance 60 --receipt \
    --advance 3000 --receipt --sheet "$out/sw-leave.raw" || fail "sw-leave did not run"
show sw-never --pointer "$sw_tab" --leave --advance 5060 --receipt \
    --sheet "$out/sw-never.raw" || fail "sw-never did not run"
sw_decay=$(sw_anim "$f" 1 page-tab shadow)
[ "$(sw_anim "$f" 1 page-tab levels)" = --- ] &&
    [ "$(sw_anim "$f" 1 page-tab moving)" = 1 ] &&
    [ "${sw_decay#*:}" -gt 0 ] && [ "${sw_decay#*:}" -lt "${sw_full#*:}" ] &&
    [ -z "$(sw_anim "$f" 2 page-tab levels)" ] &&
    [ "$(sw_anims "$f" 2 active)" = 0 ] && [ "$(sw_anims "$f" 2 wake)" = 0 ] &&
    cmp -s "$out/sw-leave.raw" "$out/sw-never.raw" ||
    fail "sw-leave: the left tab did not decay, release its slot and paint as if never hovered: $(grep -E ': ANIMS? ' "$f" | tr '\n' '|')"

# sw-3 split: one advance and the same advance in two steps paint the same
# bytes, for a glow (direct path) and a press pop (surface path). Catches
# motion stepped per frame or per call rather than by the clock's dt.
show sw-split-a --pointer "$sw_tab" --advance 120 --sheet "$out/sw-split-a.raw" &&
    show sw-split-b --pointer "$sw_tab" --advance 60 --advance 60 --sheet "$out/sw-split-b.raw" &&
    show sw-split-c --pointer live-specimen --press --advance 90 --receipt \
        --sheet "$out/sw-split-c.raw" &&
    show sw-split-d --pointer live-specimen --press --advance 45 --advance 45 \
        --sheet "$out/sw-split-d.raw" || fail "sw-split did not run"
[ "$(sw_anim "$out/sw-split-c.txt" 1 specimen path)" = surface ] &&
    cmp -s "$out/sw-split-a.raw" "$out/sw-split-b.raw" &&
    cmp -s "$out/sw-split-c.raw" "$out/sw-split-d.raw" ||
    fail "sw-split: +120 and +60+60 (or +90 and +45+45 of a press) paint different sheets"

# sw-4 press: the live BUTTON pops (scale above 1, through the layer's
# surface) while pressed; its completed activation does not shake it (the
# shake is the refusal of a DISABLED press, sw-5); after both the scale is 1
# and the offset 0. Catches PRESSED not held as a level, a pop that sticks
# after release, and a host that still starts the attention shake on a
# normal click.
f=$out/sw-press.txt
show sw-press --pointer live-specimen --press --advance 150 --receipt \
    --release --advance 60 --receipt --advance 2000 --receipt || fail "sw-press did not run"
[ "$(sw_anim "$f" 1 specimen class)" = BUTTON ] &&
    [ "$(sw_anim "$f" 1 specimen levels)" = hp- ] &&
    [ "$(sw_anim "$f" 1 specimen scale)" -gt 65536 ] &&
    [ "$(sw_anim "$f" 1 specimen path)" = surface ] &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=0 event=activate ' &&
    [ "$(sw_anim "$f" 2 specimen levels)" = h-- ] &&
    [ "$(sw_anim "$f" 2 specimen dx)" = 0 ] &&
    [ "$(sw_anim "$f" 3 specimen scale)" = 65536 ] &&
    [ "$(sw_anim "$f" 3 specimen dx)" = 0 ] &&
    [ "$(sw_anim "$f" 3 specimen moving)" = 0 ] ||
    fail "sw-press: the pressed BUTTON did not pop, stay unshaken on activation and come back: $(grep -E ': ANIM ' "$f" | tr '\n' '|')"

# sw-5 refusal: a press on the DISABLED live element is REFUSED and shakes
# it (offset, no hover or press levels) until the authored duration ends,
# when its slot is released: on the BUTTON page (the builtin's refusal) and
# the TEXT_FIELD page (the preset's), while the SLIDER, which authors none,
# does not move. Catches a refusal never triggered, a shake that outlives
# its duration, levels held on a disabled element, and a refusal read from a
# record other than the element's class's.
for sw_page in 0 4 2; do
    show "sw-refuse-$sw_page" --page "$sw_page" --click disabled-toggle \
        --pointer live-specimen --press --receipt --release --advance 30 --receipt \
        --advance 600 --receipt || fail "sw-refuse did not run on page $sw_page"
    f=$out/sw-refuse-$sw_page.txt
    receipt_has "$f" 1 '^rmgui-showcase: INPUT event=POINTER_PRESS .* result=REFUSED ' ||
        fail "sw-refuse: the disabled live element of page $sw_page did not refuse the press"
    if [ "$sw_page" = 2 ]; then
        [ -z "$(sw_anim "$f" 2 specimen dx)" ] && [ "$(sw_anims "$f" 2 active)" = 0 ] ||
            fail "sw-refuse: the SLIDER, which authors no refusal, moved: $(grep -E ': ANIMS? ' "$f" | tr '\n' '|')"
        continue
    fi
    [ "$(sw_anim "$f" 2 specimen levels)" = --- ] &&
        [ "$(sw_anim "$f" 2 specimen dx)" != 0 ] &&
        [ "$(sw_anim "$f" 2 specimen path)" = direct ] &&
        [ -z "$(sw_anim "$f" 3 specimen dx)" ] && [ "$(sw_anims "$f" 3 active)" = 0 ] ||
        fail "sw-refuse: the disabled live element of page $sw_page did not shake for its authored duration: $(grep -E ': ANIMS? ' "$f" | tr '\n' '|')"
done

# sw-6 lift: dragging the Settings window by its title lifts it (WINDOW
# lift scale above 1 and an OVER shadow, the whole window through one
# layer surface, nothing falling back), and it settles and is released
# after the drop. Catches LIFTED never held, a lift painted without its
# layer, and a lift that stays after the drop.
f=$out/sw-lift.txt
show sw-lift --click settings --pointer settings-part:0 --press --pointer @-100,40 \
    --advance 200 --receipt --release --advance 2000 --receipt || fail "sw-lift did not run"
sw_shadow=$(sw_anim "$f" 1 settings shadow)
[ "$(sw_anim "$f" 1 settings class)" = WINDOW ] &&
    [ "$(sw_anim "$f" 1 settings levels)" = --l ] &&
    [ "$(sw_anim "$f" 1 settings scale)" -gt 65536 ] &&
    [ "${sw_shadow%%:*}" = over ] && [ "${sw_shadow#*:}" -gt 0 ] &&
    [ "$(sw_anim "$f" 1 settings path)" = surface ] &&
    [ "$(sw_anims "$f" 1 fallback)" = 0 ] &&
    [ -z "$(sw_anim "$f" 2 settings levels)" ] ||
    fail "sw-lift: the dragged Settings window did not lift through its layer and settle: $(grep -E ': ANIMS? ' "$f" | tr '\n' '|')"

# sw-7 scale: the same glow, refusal and lift at --scale 200, the pointer
# moved twice as many device px: the glow blur, the refusal offset and the
# lift shadow's drop are 2x within rounding, alphas and scales equal, and the
# lift blur is 2x up to the resolver's RMGUI_LAYER_BLUR_MAX device px.
# Catches a visual computed at scale 100 (half the motion at 200) and a
# layer sized in logical px (refused: path=fallback).
sw_blur_max=$(sed -n 's/^#define RMGUI_LAYER_BLUR_MAX \([0-9]*\).*/\1/p' rmgui/effects/layer.h)
[ -n "$sw_blur_max" ] || fail "sw-scale: RMGUI_LAYER_BLUR_MAX not found in rmgui/effects/layer.h"
for sw_pct in 100 200; do
    show "sw-scale-$sw_pct" --size "$((1180 * sw_pct / 100))x$((760 * sw_pct / 100))" \
        --scale "$sw_pct" --pointer "$sw_tab" --advance 120 --receipt --leave \
        --click disabled-toggle --click live-specimen --advance 30 --receipt \
        --click disabled-toggle --click settings --pointer settings-part:0 --press \
        --pointer "@$((-sw_pct)),$((sw_pct * 2 / 5))" --advance 200 --receipt ||
        fail "sw-scale: the scale-$sw_pct run did not run"
done
a=$out/sw-scale-100.txt
b=$out/sw-scale-200.txt
sw_ga=$(sw_anim "$a" 1 page-tab shadow) sw_gb=$(sw_anim "$b" 1 page-tab shadow)
sw_la=$(sw_anim "$a" 3 settings shadow) sw_lb=$(sw_anim "$b" 3 settings shadow)
sw_lift_blur=$(sw_anim "$a" 3 settings blur)
[ -n "$sw_lift_blur" ] || fail "sw-scale: the scale-100 run lifted no Settings window"
sw_lift_blur=$((2 * ${sw_lift_blur:-0}))
[ "$sw_lift_blur" -le "$sw_blur_max" ] || sw_lift_blur=$sw_blur_max
[ "${sw_ga#*:}" -gt 0 ] && [ "$sw_ga" = "$sw_gb" ] &&
    sw_2x "$(sw_anim "$a" 1 page-tab blur)" "$(sw_anim "$b" 1 page-tab blur)" &&
    [ "$(sw_anim "$a" 2 specimen dx)" != 0 ] &&
    sw_2x "$(sw_anim "$a" 2 specimen dx)" "$(sw_anim "$b" 2 specimen dx)" &&
    [ "${sw_la#*:}" -gt 0 ] && [ "$sw_la" = "$sw_lb" ] &&
    [ "$(sw_anim "$a" 3 settings scale)" = "$(sw_anim "$b" 3 settings scale)" ] &&
    sw_2x "$(sw_anim "$a" 3 settings dy)" "$(sw_anim "$b" 3 settings dy)" &&
    [ "$(sw_anim "$b" 3 settings blur)" = "$sw_lift_blur" ] &&
    [ "$(sw_anim "$b" 3 settings path)" = surface ] &&
    [ "$(sw_anims "$b" 3 fallback)" = 0 ] ||
    fail "sw-scale: at scale 200 the motion is not the scale-100 motion at 2x: $(grep -E ': ANIMS? ' "$b" | tr '\n' '|') against $(grep -E ': ANIMS? ' "$a" | tr '\n' '|')"

# sw-8 authored: the inspector sets the TAB template's hover-glow-blur to 0;
# a hovered tab then casts no glow and paints the same bytes at +0 and +300,
# where the unedited run glows. Catches a glow the host paints whatever the
# declaration says (a constant blur, a hardcoded record).
show sw-edit-rows --page 5 --click settings --receipt || fail "sw-edit: the TAB page did not open Settings"
sw_row=$(sed -n 's/^rmgui-showcase: VAR index=\([0-9]*\) field=tab\.hover-glow-blur .*/\1/p' \
    "$out/sw-edit-rows.txt")
[ -n "$sw_row" ] || fail "sw-edit: the TAB group lists no tab.hover-glow-blur row"
f=$out/sw-edit.txt
show sw-edit --page 5 --click settings --var "$sw_row,0,0" --pointer "$sw_tab" --receipt \
    --sheet "$out/sw-edit-0.raw" --advance 300 --receipt --sheet "$out/sw-edit-300.raw" ||
    fail "sw-edit did not run"
show sw-edit-base --page 5 --click settings --pointer "$sw_tab" --receipt \
    --sheet "$out/sw-edit-base-0.raw" --advance 300 --receipt \
    --sheet "$out/sw-edit-base-300.raw" || fail "sw-edit-base did not run"
sw_base=$(sw_anim "$out/sw-edit-base.txt" 2 page-tab shadow)
receipt_has "$f" 1 "^rmgui-showcase: VAR index=$sw_row field=tab\\.hover-glow-blur .* value=0 " &&
    [ "$(sw_anim "$f" 2 page-tab shadow)" = none:0 ] &&
    [ "$(sw_anim "$f" 2 page-tab path)" = plain ] &&
    cmp -s "$out/sw-edit-0.raw" "$out/sw-edit-300.raw" &&
    [ "${sw_base%%:*}" = add ] &&
    ! cmp -s "$out/sw-edit-base-0.raw" "$out/sw-edit-base-300.raw" ||
    fail "sw-edit: hover-glow-blur 0 set in the inspector did not remove the tab's glow"

# sw-9 builtin: `schema 2` alone and `schema 3` alone decode over the
# builtin, so --style of either runs the builtin declaration, whose TAB
# declares no motion: a hovered tab takes no slot, never wakes the host and
# paints the same bytes at +0 and +300, while the default run's export
# carries the preset's TAB motion. Every export is written as schema 3, the
# compatible schema 2 input included. Catches motion hardcoded in the host
# rather than authored by the style, a preset missing from the starting
# declaration, a schema 2 document refused or a schema 3 document that
# decodes differently, and an export that still names schema 2.
show sw-preset --export --export-text "$out/sw-preset-export.kdl" || fail "sw-preset did not run"
for sw_schema in 2 3; do
    printf 'schema %s\n' "$sw_schema" > "$out/sw-builtin-$sw_schema.kdl"
    f=$out/sw-builtin-$sw_schema.txt
    show "sw-builtin-$sw_schema" --style "$out/sw-builtin-$sw_schema.kdl" --pointer "$sw_tab" --receipt \
        --sheet "$out/sw-builtin-0.raw" --advance 300 --receipt --sheet "$out/sw-builtin-300.raw" \
        --export --export-text "$out/sw-builtin-export-$sw_schema.kdl" ||
        fail "sw-builtin: --style of a schema $sw_schema document did not run"
    [ "$(sw_tab_field "$out/sw-builtin-export-$sw_schema.kdl" hover-glow-blur)" = 0 ] &&
        [ "$(sw_tab_field "$out/sw-builtin-export-$sw_schema.kdl" press-pop-scale-pct)" = 100 ] &&
        [ "$(sw_anims "$f" 1 active)" = 0 ] && [ "$(sw_anims "$f" 2 active)" = 0 ] &&
        [ "$(sw_anims "$f" 2 wake)" = 0 ] &&
        receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=300 wake=0 ' &&
        cmp -s "$out/sw-builtin-0.raw" "$out/sw-builtin-300.raw" &&
        [ "$(sed -n '1p' "$out/sw-builtin-export-$sw_schema.kdl")" = 'schema 3' ] ||
        fail "sw-builtin: under the builtin declaration (schema $sw_schema) a hovered tab animated, or the export does not start schema 3"
done
[ "$(sw_tab_field "$out/sw-preset-export.kdl" hover-glow-blur)" = 6 ] &&
    [ "$(sw_tab_field "$out/sw-preset-export.kdl" press-pop-scale-pct)" = 104 ] &&
    [ "$(sed -n '1p' "$out/sw-preset-export.kdl")" = 'schema 3' ] ||
    fail "sw-builtin: the preset is not the starting declaration, or its export does not start schema 3"
rm -f "$out"/sw-*.raw
