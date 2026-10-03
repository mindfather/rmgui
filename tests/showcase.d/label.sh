# shellcheck shell=sh
# TEXT's METRICS view animated label, sourced by tests/showcase.sh with
# its helpers. Sheets are the default 1180x760; every comparison reads the
# label panel's rect from the TEXT line of its "posts" readout.

lb_text_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=TEXT .*/\1/p' "$out/receipt-boot.txt")
[ -n "$lb_text_page" ] || fail "label: no TEXT page"

# lb_crop <raw> <x,y,w,h> <out>: the rect's pixel rows of a 1180-wide sheet
lb_crop() {
    set -- "$1" "$(echo "$2" | tr ',' ' ')" "$3"
    # shellcheck disable=SC2086
    set -- "$1" "$3" $2
    : > "$2"
    lb_y=$4
    while [ "$lb_y" -lt $(($4 + $6)) ]; do
        dd if="$1" bs=4 skip=$((lb_y * 1180 + $3)) count="$5" 2> /dev/null >> "$2"
        lb_y=$((lb_y + 1))
    done
}
# lb_diff <a> <b>: how many bytes of two crops differ
lb_diff() {
    cmp -l "$1" "$2" 2> /dev/null | wc -l | tr -d ' '
}

# x-label: a click on Post appends one styled message to the label, which
# the page paints through a LAND record (hotspot text-label-land) and a WIPE
# record (text-label-wipe); sheets at +0/+40/+80/+120/+200/+1000 ms. The
# click reports ACTIVATE and the new length and run count, both records
# animate one edit and wake the host, and by +200 both rest with the host
# idle. Each half's pixels move toward their rest at every step and are at
# rest by +200 (equal to +1000); mid-animation the halves differ from each
# other, at rest they are the same picture. Catches a Post that records
# nothing, a label painted without its record, an animation that never
# settles or keeps waking the host, a rest that still changes or depends on
# the mode, and modes aliased to one another.
p=$out/lb
show x-label --page "$lb_text_page" --receipt --click text-label --receipt --sheet "$p-t0.raw" \
    --advance 40 --sheet "$p-t40.raw" --advance 40 --sheet "$p-t80.raw" \
    --advance 40 --sheet "$p-t120.raw" --advance 80 --sheet "$p-t200.raw" --receipt \
    --advance 800 --sheet "$p-t1000.raw" --receipt || fail "x-label did not run"
f=$out/x-label.txt
for half in land wipe; do
    rect=$(sed -n "s/^rmgui-showcase: HOT hotspot=text-label-$half .* rect=\([0-9,]*\) .*/\1/p" "$f" |
        head -n 1)
    [ -n "$rect" ] || fail "x-label: no text-label-$half hotspot"
    for sheet in t0 t40 t80 t120 t200 t1000; do
        lb_crop "$p-$sheet.raw" "$rect" "$p-$half-$sheet.crop"
    done
done
rm -f "$p"-t*.raw
receipt_has "$f" 1 '^rmgui-showcase: TEXT .* text="posts 0: [0-9]+ bytes in 1 runs, note = 0"$' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT .*target=text-label result=ACTIVATE' &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=0 event=change value=label=[0-9]+ bytes runs=4$' &&
    receipt_has "$f" 2 '^rmgui-showcase: TEXT .* text="LAND \(top\) 1/8 moving=1, WIPE 1/8 moving=1"$' &&
    [ "$(record CLOCK "$f" 2 wake)" = 1 ] &&
    receipt_has "$f" 3 '^rmgui-showcase: TEXT .* text="LAND \(top\) 0/8 moving=0, WIPE 0/8 moving=0"$' &&
    [ "$(record CLOCK "$f" 3 wake)" != 1 ] ||
    fail "x-label: Post did not record one styled edit in both labels and wake the host, or they did not settle by +200 ms"
for half in land wipe; do
    d0=$(lb_diff "$p-$half-t0.crop" "$p-$half-t200.crop")
    d40=$(lb_diff "$p-$half-t40.crop" "$p-$half-t200.crop")
    d80=$(lb_diff "$p-$half-t80.crop" "$p-$half-t200.crop")
    d120=$(lb_diff "$p-$half-t120.crop" "$p-$half-t200.crop")
    [ "$d0" -gt 0 ] && [ "$d40" -gt 0 ] &&
        [ "$d0" -ge "$d40" ] && [ "$d40" -ge "$d80" ] && [ "$d80" -ge "$d120" ] &&
        [ "$(printf '%s\n' "$d0" "$d40" "$d80" "$d120" | sort -u | wc -l)" -ge 3 ] ||
        fail "x-label: the $half label is $d0/$d40/$d80/$d120 bytes from its rest at +0/+40/+80/+120 ms, not a progression"
    cmp -s "$p-$half-t200.crop" "$p-$half-t1000.crop" ||
        fail "x-label: the $half label still changed after +200 ms"
done
cmp -s "$p-land-t200.crop" "$p-wipe-t200.crop" ||
    fail "x-label: at rest the LAND and WIPE labels paint different pictures"
for sheet in t0 t40 t80; do
    ! cmp -s "$p-land-$sheet.crop" "$p-wipe-$sheet.crop" ||
        fail "x-label: mid-animation ($sheet) the LAND and WIPE labels paint the same picture"
done

# x-label-split: the clock is split-invariant through the label's motion:
# 80 ms advanced as 30 + 50 and as 80 after a Post paint the same sheet.
# Catches ages that round per step.
show x-label-split --page "$lb_text_page" --click text-label --advance 30 --advance 50 \
    --sheet "$out/lb-split-a.raw" &&
    show x-label-whole --page "$lb_text_page" --click text-label --advance 80 \
        --sheet "$out/lb-split-b.raw" || fail "x-label-split did not run"
cmp -s "$out/lb-split-a.raw" "$out/lb-split-b.raw" ||
    fail "x-label-split: 30+50 ms and 80 ms after a Post paint different sheets"
rm -f "$out"/lb-*.crop "$out"/lb-split-*.raw

# A view switch retires the moving label rather than advancing a hidden
# METRICS topic. Reentry starts the original label, not the abandoned edit.
show x-label-view-leave --page "$lb_text_page" --click text-label --receipt \
    --click page-view:1 --receipt --advance 40 --receipt \
    --click page-view:0 --receipt || fail "x-label-view-leave did not run"
f=$out/x-label-view-leave.txt
[ "$(record CLOCK "$f" 1 wake)" = 1 ] &&
    receipt_has "$f" 2 '^rmgui-showcase: DOC pane=code ' ||
    fail "x-label-view-leave: the moving label or DOCUMENT view was not entered"
for n in 2 3; do
    [ "$(record CLOCK "$f" "$n" wake)" = 0 ] &&
        ! receipt_has "$f" "$n" '^rmgui-showcase: HOT hotspot=text-label' ||
        fail "x-label-view-leave: the hidden label retained its input surface or wake"
done
receipt_has "$f" 4 '^rmgui-showcase: TEXT .* text="posts 0: [0-9]+ bytes in 1 runs, note = 0"$' &&
    [ "$(record CLOCK "$f" 4 wake)" = 0 ] &&
    ! receipt_has "$f" 4 '^rmgui-showcase: DOC ' ||
    fail "x-label-view-leave: reentry retained the abandoned edit or hidden document"
