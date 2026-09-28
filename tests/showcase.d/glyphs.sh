# shellcheck shell=sh
# The TEXT_FIELD page's glyph motion (page 4), sourced by tests/showcase.sh
# with its helpers. Sheets are the default 1180x760; every comparison reads
# the live field's own rect from its ENTRY line.

# gl_crop <raw> <x,y,w,h> <out>: the rect's pixel rows of a 1180-wide sheet
gl_crop() {
    set -- "$1" "$(echo "$2" | tr ',' ' ')" "$3"
    # shellcheck disable=SC2086
    set -- "$1" "$3" $2
    : > "$2"
    gl_y=$4
    while [ "$gl_y" -lt $(($4 + $6)) ]; do
        dd if="$1" bs=4 skip=$((gl_y * 1180 + $3)) count="$5" 2> /dev/null >> "$2"
        gl_y=$((gl_y + 1))
    done
}
# gl_diff <a> <b>: how many bytes of two crops differ
gl_diff() {
    cmp -l "$1" "$2" 2> /dev/null | wc -l | tr -d ' '
}

# x-glyphs: in each mode, "ab" typed and settled, then "c" typed with sheets
# at +0/+40/+80/+120/+200 ms, then a backspace with sheets at the same ages.
# The field's pixels (its ENTRY rect) move toward their resting paint at
# every step, reaching it by +200 with the host idle again; the deleted
# glyph's field ends byte-identical to the settled "ab" field, and the two
# modes rest on identical pixels while differing mid-animation. Catches a
# glyph drawn whole at once (no progression), an animation that never
# settles or keeps waking the host, a ghost left behind by a deletion, a
# rest paint that depends on the mode, and modes aliased to one another.
for mode in wipe land; do
    toggle=
    [ "$mode" = land ] && toggle="--click field-glyphs"
    p=$out/gl-$mode
    # shellcheck disable=SC2086
    show "x-glyphs-$mode" --page 4 $toggle --click live --leave --key ctrl+end --text ab \
        --advance 200 --sheet "$p-ab.raw" --text c --receipt --sheet "$p-t0.raw" \
        --advance 40 --sheet "$p-t40.raw" --advance 40 --sheet "$p-t80.raw" \
        --advance 40 --sheet "$p-t120.raw" --advance 80 --sheet "$p-t200.raw" --receipt \
        --key backspace --receipt --sheet "$p-b0.raw" --advance 40 --sheet "$p-b40.raw" \
        --advance 40 --sheet "$p-b80.raw" --advance 40 --sheet "$p-b120.raw" \
        --advance 80 --sheet "$p-b200.raw" --receipt || fail "x-glyphs-$mode did not run"
    f=$out/x-glyphs-$mode.txt
    rect=$(record ENTRY "$f" 1 rect)
    [ -n "$rect" ] || fail "x-glyphs-$mode: no ENTRY rect"
    for sheet in ab t0 t40 t80 t120 t200 b0 b40 b80 b120 b200; do
        gl_crop "$p-$sheet.raw" "$rect" "$p-$sheet.crop"
        rm -f "$p-$sheet.raw"
    done
    upper=$(echo "$mode" | tr a-z A-Z)
    receipt_has "$f" 1 "^rmgui-showcase: ENTRY .* glyphs=$upper animating=1 moving=1 " &&
        [ "$(record CLOCK "$f" 1 wake)" = 1 ] &&
        receipt_has "$f" 2 '^rmgui-showcase: ENTRY .* animating=0 moving=0 ' &&
        [ "$(record CLOCK "$f" 2 wake)" != 1 ] &&
        receipt_has "$f" 3 '^rmgui-showcase: ENTRY .* animating=1 moving=1 ' &&
        receipt_has "$f" 4 '^rmgui-showcase: ENTRY .* animating=0 moving=0 .* text="type hereab"$' ||
        fail "x-glyphs-$mode: an edit did not start the glyph motion and wake the host, or it did not settle by +200 ms"
    for phase in t b; do
        d0=$(gl_diff "$p-${phase}0.crop" "$p-${phase}200.crop")
        d40=$(gl_diff "$p-${phase}40.crop" "$p-${phase}200.crop")
        d80=$(gl_diff "$p-${phase}80.crop" "$p-${phase}200.crop")
        d120=$(gl_diff "$p-${phase}120.crop" "$p-${phase}200.crop")
        [ "$d0" -gt 0 ] && [ "$d40" -gt 0 ] &&
            [ "$d0" -ge "$d40" ] && [ "$d40" -ge "$d80" ] && [ "$d80" -ge "$d120" ] &&
            [ "$(printf '%s\n' "$d0" "$d40" "$d80" "$d120" | sort -u | wc -l)" -ge 3 ] ||
            fail "x-glyphs-$mode: the $phase phase's field is $d0/$d40/$d80/$d120 bytes from its rest at +0/+40/+80/+120 ms, not a progression"
    done
    cmp -s "$p-b200.crop" "$p-ab.crop" ||
        fail "x-glyphs-$mode: after the backspace settled the field is $(gl_diff "$p-b200.crop" "$p-ab.crop") bytes off the settled \"ab\" field"
done
for sheet in ab t200 b200; do
    cmp -s "$out/gl-wipe-$sheet.crop" "$out/gl-land-$sheet.crop" ||
        fail "x-glyphs: at rest ($sheet) the field paints differently under WIPE and LAND"
done
for sheet in t0 t40 t80; do
    ! cmp -s "$out/gl-wipe-$sheet.crop" "$out/gl-land-$sheet.crop" ||
        fail "x-glyphs: mid-animation ($sheet) WIPE and LAND paint the same field"
done
receipt_has "$out/x-glyphs-land.txt" 1 '^rmgui-showcase: EMIT n=[0-9]* event=change value=glyphs=LAND$' ||
    fail "x-glyphs: the Glyphs button did not switch to LAND"

# x-glyphs-split: the clock is split-invariant through the glyph motion: 80
# ms advanced as 30 + 50 and as 80 after an edit paint the same sheet, in
# both modes. Catches ages that round per step.
for mode in wipe land; do
    toggle=
    [ "$mode" = land ] && toggle="--click field-glyphs"
    # shellcheck disable=SC2086
    show "x-glyphs-split-$mode" --page 4 $toggle --click live --leave --text xy \
        --advance 30 --advance 50 --sheet "$out/gl-split-a.raw" &&
        show "x-glyphs-whole-$mode" --page 4 $toggle --click live --leave --text xy \
            --advance 80 --sheet "$out/gl-split-b.raw" || fail "x-glyphs-split did not run"
    cmp -s "$out/gl-split-a.raw" "$out/gl-split-b.raw" ||
        fail "x-glyphs-split: under $mode 30+50 ms and 80 ms after an edit paint different sheets"
done
rm -f "$out"/gl-*.crop "$out"/gl-split-*.raw
