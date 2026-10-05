# shellcheck shell=sh
# What the sheet shows around scrolled content, hover glows, the slider's
# thumb and dragged windows, read from the painted pixels and the receipts.
# Sourced by tests/showcase.sh with its helpers (show, fail, receipt_has,
# field_of) in scope. Sheets are the default 1180x760. Each check names the
# wrong implementation it catches.

# vis_hot <file> <kind> [<k>]: "X Y W H" of the k-th (default 1st) HOT line
# of <kind> in <file>
vis_hot() {
    awk -v kind="$2" -v k="${3:-1}" '
        $2 == "HOT" && $3 == "hotspot=" kind && ++seen == k {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) { gsub(",", " ", $i); print substr($i, 6); exit }
        }' "$1"
}
# vis_crop <raw> <x> <y> <w> <h> <out>: the rect's pixel rows
vis_crop() {
    : > "$6"
    vis_y=$3
    while [ "$vis_y" -lt $(($3 + $5)) ]; do
        dd if="$1" bs=4 skip=$((vis_y * 1180 + $2)) count="$4" 2> /dev/null >> "$6"
        vis_y=$((vis_y + 1))
    done
}
# vis_changed <a> <b>: "x y" of every pixel two sheets disagree on
vis_changed() {
    cmp -l "$1" "$2" 2> /dev/null |
        awk '{ p = int(($1 - 1) / 4); if (NR == 1 || p != last) print p % 1180, int(p / 1180); last = p }'
}
# vis_in <in|out> <x> <y> <w> <h>...: of the "x y" lines on stdin, the ones
# inside some rect (in) or inside none (out)
vis_in() {
    vis_mode=$1
    shift
    awk -v mode="$vis_mode" -v rects="$*" '
        BEGIN { n = split(rects, r, " ") }
        {
            inside = 0
            for (i = 1; i + 3 <= n; i += 4)
                inside = inside || ($1 >= r[i] && $1 < r[i] + r[i + 2] &&
                                    $2 >= r[i + 1] && $2 < r[i + 1] + r[i + 3])
            if (inside == (mode == "in")) print
        }'
}
# vis_thumb <raw> <x> <y> <w>: the first column of row y in [x, x+w) whose
# pixel differs from the one at x: a slider thumb's left edge on a row the
# thumb crosses above its track
vis_thumb() {
    od -An -tu1 -v -j $((($3 * 1180 + $2) * 4)) -N $(($4 * 4)) "$1" |
        awk -v x0="$2" '
            { for (i = 1; i <= NF; ++i) b[n++] = $i }
            END {
                for (p = 1; 4 * p < n; ++p)
                    if (b[4 * p] != b[0] || b[4 * p + 1] != b[1] || b[4 * p + 2] != b[2]) {
                        print x0 + p; exit
                    }
            }'
}
# vis_desk <file> <n> <window> <key>: <key>= of the n-th receipt's DESK line
# of <window>
vis_desk() {
    awk -v n="$2" -v who="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "DESK" && $3 == "window=" who {
            for (i = 4; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# vis_settings <file> <n> <key>: <key>= of the n-th receipt's ANIM line for
# the Settings window; empty when it has none
vis_settings() {
    awk -v n="$2" -v key="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "ANIM" && index($0, " role=settings ") {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# vis_lift <scale> <turn> <lift>: a lift whose full scale (the scale over
# the lift spring's Q16 progress) is above 100% and at most the preset's
# 102%, within the one Q16 unit the scale rounds by, leaning by a nonzero
# angle under the 2-degree bound (2 * 65536 / 360 Q16 turns)
vis_lift() {
    [ -n "$1" ] && [ -n "$2" ] && [ -n "$3" ] && [ "$3" -gt 0 ] && [ "$1" -gt 65536 ] &&
        [ $((($1 - 65536 - 1) * 100)) -le $((2 * $3)) ] &&
        [ "$2" != 0 ] && [ "${2#-}" -lt $((2 * 65536 / 360)) ]
}
# vis_moves <dx> [<ms>]: the pointer dragged dx px per 16 ms of clock (or
# per <ms> ms), 8 times (10 px: 625 px/s, under the full-lean speed)
vis_moves() {
    vis_i=0
    while [ "$vis_i" -lt 8 ]; do
        printf ' --advance %s --pointer @%s,0' "${2:-16}" "$1"
        vis_i=$((vis_i + 1))
    done
}

# vis-1 scroll: the SCROLL page's Y viewport scrolled a partial row (its
# thumb dragged 7 px) paints its content exactly as at offset 0 moved up by
# the offset, and no pixel changes outside the viewport, its scrollbar and
# its caption (which reports the offset). Catches painters handed the
# element's rect pre-clipped to the viewport (a row squashed at the edge
# instead of sliding under it) and content painted past the viewport's clip.
f=$out/vis-scroll.txt
show vis-scroll --page "$(page_of SCROLL)" --drag scroll-thumb-y @0,7 --receipt --sheet "$out/vis-scroll-k.raw" ||
    fail "vis-scroll did not run"
show vis-scroll-0 --page "$(page_of SCROLL)" --drag scroll-thumb-y @0,0 --receipt \
    --sheet "$out/vis-scroll-0.raw" || fail "vis-scroll-0 did not run"
vis_k=$(sed -n 's/^rmgui-showcase: HOT hotspot=scroll-y .*offset=0,\([0-9]*\) .*/\1/p' "$f")
vis_view=$(sed -n 's/^rmgui-showcase: HOT hotspot=scroll-y .* view=\([0-9]*\)x[0-9]*".*/\1/p' "$f")
# shellcheck disable=SC2046
set -- $(vis_hot "$f" scroll-y) $(vis_hot "$f" scroll-caption)
[ "$#" = 8 ] && [ -n "$vis_k" ] && [ "$vis_k" -gt 0 ] && [ "$vis_k" -lt 40 ] && [ -n "$vis_view" ] ||
    fail "vis-scroll: no partial offset (offset ${vis_k:-none}) or no scroll-y viewport and caption"
vis_crop "$out/vis-scroll-k.raw" "$1" "$2" "$vis_view" $(($4 - vis_k)) "$out/vis-scroll-k.crop"
vis_crop "$out/vis-scroll-0.raw" "$1" $(($2 + vis_k)) "$vis_view" $(($4 - vis_k)) "$out/vis-scroll-0.crop"
vis_stray=$(vis_changed "$out/vis-scroll-0.raw" "$out/vis-scroll-k.raw" | vis_in out "$@" | head -n 3)
cmp -s "$out/vis-scroll-k.crop" "$out/vis-scroll-0.crop" && [ -z "$vis_stray" ] &&
    ! cmp -s "$out/vis-scroll-0.raw" "$out/vis-scroll-k.raw" ||
    fail "vis-scroll: at offset $vis_k the viewport's content is not the offset-0 content moved up by $vis_k, or pixels changed outside it: $(echo $vis_stray)"

# vis-2 tab glow: a hovered page tab's glow (+0 against +300 ms, the same
# states) changes pixels around the tab and none below its bottom edge, and
# none inside any other page or bank tab. Catches a tab glow cast into the
# panel under the strip, and a glow composited over its neighbours rather
# than beneath them.
f=$out/vis-tab.txt
show vis-tab --pointer page-tab:2 --receipt --sheet "$out/vis-tab-0.raw" --advance 300 \
    --sheet "$out/vis-tab-300.raw" || fail "vis-tab did not run"
# shellcheck disable=SC2046
set -- $(vis_hot "$f" page-tab 3)
[ "$#" = 4 ] || fail "vis-tab: no third page tab"
vis_tab="$*"
vis_others=$(awk -v hovered="rect=$1,$2,$3,$4" '
    $2 == "HOT" && ($3 == "hotspot=page-tab" || $3 == "hotspot=bank-tab") {
        for (i = 4; i <= NF; ++i)
            if (index($i, "rect=") == 1 && $i != hovered) { r = substr($i, 6); gsub(",", " ", r); printf "%s ", r }
    }' "$f")
vis_changed "$out/vis-tab-0.raw" "$out/vis-tab-300.raw" > "$out/vis-tab.changed"
# shellcheck disable=SC2086
vis_into=$(vis_in in $vis_others < "$out/vis-tab.changed" | head -n 3)
vis_below=$(awk -v edge=$(($2 + $4)) '$2 >= edge' "$out/vis-tab.changed" | head -n 3)
# shellcheck disable=SC2086
vis_around=$(vis_in out $vis_tab < "$out/vis-tab.changed" | wc -l | tr -d ' ')
[ -z "$vis_into" ] && [ -z "$vis_below" ] && [ "$vis_around" -gt 0 ] ||
    fail "vis-tab: the hovered tab's glow ($vis_around px around it) reached a neighbouring tab ($(echo $vis_into)) or fell below its bottom edge ($(echo $vis_below))"

# vis-3 choice glow: the hovered live checkbox's glow (+0 against +300 ms)
# changes pixels left of its indicator and none from the label's first ink
# column (on the element's middle row, right of the indicator) rightward:
# not the label, and not the band above, below or beyond it. The
# indicator's right edge ends the run of rim pixels its SPEC edge sample
# starts. Catches a glow cast from the whole element (indicator and label:
# a halo around the text) and one composited over the text.
f=$out/vis-choice.txt
show vis-choice --page 3 --pointer live-specimen --receipt --sheet "$out/vis-choice-0.raw" \
    --advance 300 --sheet "$out/vis-choice-300.raw" || fail "vis-choice did not run"
# shellcheck disable=SC2046
set -- $(vis_hot "$f" live-specimen) \
    $(sed -n 's/^rmgui-showcase: SPEC .* edge=\([0-9]*\),\([0-9]*\) .*live=1.*/\1 \2/p' "$f")
[ "$#" = 6 ] || fail "vis-choice: no live checkbox or its indicator's edge sample"
vis_rim=$(vis_thumb "$out/vis-choice-0.raw" "$5" "$6" $(($1 + $3 - $5)))
vis_ink=$(vis_thumb "$out/vis-choice-0.raw" "$vis_rim" $(($2 + $4 / 2)) $(($1 + $3 - vis_rim)))
[ -n "$vis_rim" ] && [ -n "$vis_ink" ] || fail "vis-choice: no indicator edge or label ink found"
vis_changed "$out/vis-choice-0.raw" "$out/vis-choice-300.raw" > "$out/vis-choice.changed"
vis_label=$(awk -v x="$vis_ink" '$1 >= x' "$out/vis-choice.changed" | head -n 3)
vis_beside=$(awk -v x="$5" '$1 < x' "$out/vis-choice.changed" | wc -l | tr -d ' ')
[ -z "$vis_label" ] && [ "$vis_beside" -gt 0 ] ||
    fail "vis-choice: the glow changed $vis_beside px left of the indicator, or pixels from the label's x=$vis_ink rightward: $(echo $vis_label)"

# vis-4 slider: a key step (the pointer gone, the hover settled) glides the
# live slider's thumb: at +0 it is where it was, at +40 ms strictly between
# the old and the new place with the host waking for it alone, at rest on
# the place a pointer drag to the same value puts it in the drag's own
# frame, with the host idle. Catches a thumb that snaps (no glide), a drag
# that lags behind the pointer, a glide whose wake is not folded into
# rmgui_showcase_advance (the browser's frame loop would stop mid-glide),
# and one that never lands on the value.
f=$out/vis-slider.txt
show vis-slider --page 2 --click live-specimen --leave --advance 1000 --receipt \
    --sheet "$out/vis-slider-old.raw" --key right --sheet "$out/vis-slider-0.raw" \
    --advance 40 --receipt --sheet "$out/vis-slider-40.raw" --advance 1000 --receipt \
    --sheet "$out/vis-slider-rest.raw" || fail "vis-slider did not run"
show vis-slider-drag --page 2 --pointer live-specimen --press --pointer @26,0 --receipt \
    --sheet "$out/vis-slider-drag.raw" || fail "vis-slider-drag did not run"
# shellcheck disable=SC2046
set -- $(vis_hot "$f" live-specimen)
[ "$#" = 4 ] || fail "vis-slider: no live slider"
vis_row=$(($2 + 3))
vis_old=$(vis_thumb "$out/vis-slider-old.raw" "$1" "$vis_row" "$3")
vis_t0=$(vis_thumb "$out/vis-slider-0.raw" "$1" "$vis_row" "$3")
vis_t40=$(vis_thumb "$out/vis-slider-40.raw" "$1" "$vis_row" "$3")
vis_rest=$(vis_thumb "$out/vis-slider-rest.raw" "$1" "$vis_row" "$3")
vis_drag=$(vis_thumb "$out/vis-slider-drag.raw" "$1" "$vis_row" "$3")
receipt_has "$f" 2 '^rmgui-showcase: LIVE .* value=6 ' &&
    receipt_has "$out/vis-slider-drag.txt" 1 '^rmgui-showcase: LIVE .* value=6 ' &&
    receipt_has "$f" 2 '^rmgui-showcase: ANIMS active=0 .* wake=0' &&
    receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=1040 wake=1 ' &&
    receipt_has "$f" 3 '^rmgui-showcase: CLOCK clock=2040 wake=0 ' &&
    [ -n "$vis_old" ] && [ -n "$vis_rest" ] && [ "$vis_t0" = "$vis_old" ] &&
    [ "$vis_t40" -gt "$vis_old" ] && [ "$vis_t40" -lt "$vis_rest" ] &&
    [ "$vis_rest" = "$vis_drag" ] ||
    fail "vis-slider: thumb at x $vis_old, then +0 $vis_t0, +40 $vis_t40, rest $vis_rest, a drag to the same value $vis_drag: $(grep -E ': (LIVE|ANIMS|CLOCK) ' "$f" | tr '\n' '|')"

# vis-5 Settings lift: dragged by its title at 625 px/s, the Settings window
# lifts toward no more than 102% and leans by a nonzero angle under 2
# degrees; let go, it is back at rest (its slot released: identity paint).
# Catches the lift of the older 103% preset, a lean never fed the pointer's
# travel, and the MOTION page's larger angle used for the window.
f=$out/vis-settings.txt
# shellcheck disable=SC2086
show vis-settings --click settings --pointer settings-part:0 --press $(vis_moves -10) --receipt \
    --sheet "$out/vis-settings.raw" --release --advance 2000 --receipt ||
    fail "vis-settings did not run"
vis_lift "$(vis_settings "$f" 1 scale)" "$(vis_settings "$f" 1 turn)" \
    "$(vis_settings "$f" 1 lift)" &&
    [ "$(vis_settings "$f" 1 levels)" = --l ] && [ -z "$(vis_settings "$f" 2 levels)" ] ||
    fail "vis-settings: the dragged Settings window lifted to $(vis_settings "$f" 1 scale), leaned $(vis_settings "$f" 1 turn) or stayed lifted: $(grep -E ': ANIM ' "$f" | tr '\n' '|')"
vis_set_scale=$(vis_settings "$f" 1 scale)
vis_set_turn=$(vis_settings "$f" 1 turn)
vis_set_shadow=$(vis_settings "$f" 1 shadow)

# vis-6 desktop lift: a WINDOW-page window dragged by its title the same
# way, rightward, lifts and leans exactly as the Settings window did (the
# same scale and shadow, the mirrored lean) and is painted so: its sheet
# differs from the same drag with the clock held, inside the desktop only.
# The lift is paint only (the arranged frame moves with the pointer alone),
# a window never dragged stays at identity, and at rest the dragged one is
# back at identity with the host idle. Catches desktop windows without the
# lift or not painted through it, a lean at another angle or record than
# the Settings window's, a lift that changes the arranged frame (hit
# testing would follow the visual) and one that never settles.
f=$out/vis-desk.txt
# shellcheck disable=SC2086
show vis-desk --page 6 --pointer desk-title-notes --press --receipt $(vis_moves 10) --receipt \
    --sheet "$out/vis-desk.raw" --release --advance 2000 --receipt || fail "vis-desk did not run"
# shellcheck disable=SC2086
show vis-desk-held --page 6 --pointer desk-title-notes --press $(vis_moves 10 0) \
    --sheet "$out/vis-desk-held.raw" || fail "vis-desk-held did not run"
# shellcheck disable=SC2046
set -- $(vis_desk "$f" 1 notes frame | tr ',' ' ') $(vis_desk "$f" 2 notes frame | tr ',' ' ') \
    $(awk '$2 == "DESK" && index($3, "desktop=") == 1 { gsub(",", " ", $3); print substr($3, 9); exit }' "$f")
[ "$#" = 12 ] || fail "vis-desk: no Notes frame or desktop rect"
vis_stray=$(vis_changed "$out/vis-desk-held.raw" "$out/vis-desk.raw" | vis_in out "$9" "${10}" "${11}" "${12}" |
    head -n 3)
[ "$(vis_desk "$f" 2 notes scale)" = "$vis_set_scale" ] &&
    [ "$(vis_desk "$f" 2 notes turn)" = $((-vis_set_turn)) ] &&
    [ "$(vis_desk "$f" 2 notes shadow)" = "${vis_set_shadow#*:}" ] &&
    ! cmp -s "$out/vis-desk-held.raw" "$out/vis-desk.raw" && [ -z "$vis_stray" ] &&
    [ "$5" = $(($1 + 80)) ] && [ "$6" = "$2" ] && [ "$7" = "$3" ] && [ "$8" = "$4" ] &&
    [ "$(vis_desk "$f" 2 mail scale)" = 65536 ] && [ "$(vis_desk "$f" 2 mail turn)" = 0 ] &&
    [ "$(vis_desk "$f" 3 notes scale)" = 65536 ] && [ "$(vis_desk "$f" 3 notes turn)" = 0 ] &&
    [ "$(vis_desk "$f" 3 notes shadow)" = 0 ] &&
    receipt_has "$f" 3 '^rmgui-showcase: CLOCK clock=2128 wake=0 ' ||
    fail "vis-desk: the dragged Notes window: frame $1,$2 -> $5,$6, lift $(vis_desk "$f" 2 notes scale) turn $(vis_desk "$f" 2 notes turn) shadow $(vis_desk "$f" 2 notes shadow) (Settings: $vis_set_scale $vis_set_turn $vis_set_shadow), stray $(echo $vis_stray), at rest $(vis_desk "$f" 3 notes scale)/$(vis_desk "$f" 3 notes turn)"
rm -f "$out"/vis-*.raw "$out"/vis-*.crop "$out"/vis-*.changed
echo "visual: scroll slides under its viewport, tab and choice glows beneath and beside, slider glide, Settings and desktop lift and lean PASS"
