# scaleb.sh — the UI scale on LAYOUT, SCROLL and OVERLAY,
# sourced by tests/showcase.sh (its helpers, $out and $runner in scope).
# scaleb.pages adds the three pages to the x-scale gate.
scaleb_scroll=$(page_of SCROLL)
scaleb_overlay=$(page_of OVERLAY)

# scaleb_lines <file> <n>: the HOT and TEXT lines of the n-th receipt of <file>
scaleb_lines() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && ($2 == "HOT" || $2 == "TEXT")' "$1"
}
# scaleb_nodes <file> <n>: the node count of the n-th receipt of <file>
scaleb_nodes() {
    sed -n 's/^rmgui-showcase: target=[a-z]* .*nodes=\([0-9]*\) .*/\1/p' "$1" |
        sed -n "$2p"
}

# scaleb-hot: x-scale matches HOT rects by label, and these pages' viewport
# labels carry device px (offset=, max=, content=), so it never pairs them.
# Here every HOT rect of these pages is paired by hotspot and order instead:
# 1.75x..2.25x at 200 against 100 on each axis, 2 px slack. Thumb
# lengths depend on scroll range, so they are checked for thickness below.
# Catches a viewport left at 1x: a SCROLL pane or a LAYOUT scroll box at a fixed height.
for label in LAYOUT SCROLL OVERLAY; do
    page=$(page_of "$label")
    awk '
        function rect(    i) {
            for (i = 3; i <= NF; ++i) if ($i ~ /^rect=/) return substr($i, 6)
        }
        $2 != "HOT" || $3 == "hotspot=scroll-thumb-y" || $3 == "hotspot=scroll-thumb-x" { next }
        { k = $3 " #" (++seen[FILENAME, $3]) }
        FNR == NR { one[k] = rect(); next }
        !(k in one) { print "only at 200: " $0; bad = 1; next }
        {
            split(one[k], a, ","); split(rect(), b, ",")
            for (i = 3; i <= 4; ++i)
                if (b[i] < 1.75 * a[i] - 2 || b[i] > 2.25 * a[i] + 2) {
                    print "was " one[k] ": " $0; bad = 1; break
                }
            ++paired
        }
        END { exit bad || !paired ? 1 : 0 }' \
        "$out/receipt-$page.txt" "$out/x-scale-$page.txt" ||
        fail "scaleb: page $page has a target that is not 2x at scale 200"
done

# Every SCROLL thumb keeps its axis count while its 14 px thickness doubles.
awk '
    $1 == "rmgui-showcase:" && $2 == "HOT" &&
        ($3 == "hotspot=scroll-thumb-y" || $3 == "hotspot=scroll-thumb-x") {
        axis = substr($3, length($3), 1)
        thickness = -1
        for (i = 4; i <= NF; ++i)
            if ($i ~ /^rect=/) {
                split(substr($i, 6), r, ",")
                thickness = r[axis == "y" ? 3 : 4]
                break
            }
        expected = FNR == NR ? 14 : 28
        if (thickness != expected) {
            print "expected " expected " px thumb thickness: " $0
            bad = 1
        }
        ++count[FNR == NR, axis]
    }
    END {
        if (!count[1, "y"] || !count[1, "x"] ||
            count[1, "y"] != count[0, "y"] ||
            count[1, "x"] != count[0, "x"]) {
            print "SCROLL thumb axis counts differ or are empty"
            bad = 1
        }
        exit bad
    }' "$out/receipt-$scaleb_scroll.txt" "$out/x-scale-$scaleb_scroll.txt" ||
    fail "scaleb: SCROLL scrollbar thumb thickness or counts did not scale"

# scaleb-rescale-*: a page's own state after --resize 2360x1520@200 from
# scale 100 against a fresh --scale 200 run. Each rescaled run first changes
# the page's state at 100 (receipt 1 proves it did), then the scale change
# runs the page's leave hook: its targets, labels and text (receipt 2) must
# read as the fresh page. LAYOUT: a Grow click (the CLIP box and caption at
# 100 px + GROW_PX). SCROLL: four notches on the host pane (its offset and
# the notch readout, both device px) — also every sheet pixel of the page
# body. OVERLAY: an AT_POINTER popup opened at a scale-100 click.
# Catches a leave hook that keeps page state from the old scale: a
# grow_steps that survives, a host.offset_y or last_wheel still holding
# scale-100 device px, an open popup still anchored at a scale-100 pointer.
for spec in "LAYOUT --click layout-grow" "SCROLL --pointer scroll-pane --wheel 4" \
    "OVERLAY --click place:4"; do
    label=${spec%% *}
    page=$(page_of "$label")
    # shellcheck disable=SC2086
    show "scaleb-fresh-$page" --size 2360x1520 --scale 200 --page "$page" --receipt \
        --sheet "$out/scaleb-fresh-$page.raw" ||
        fail "scaleb: page $page did not render at --scale 200"
    # shellcheck disable=SC2086
    show "scaleb-rescaled-$page" --page "$page" ${spec#* } --receipt \
        --resize 2360x1520@200 --receipt --sheet "$out/scaleb-rescaled-$page.raw" ||
        fail "scaleb: page $page did not rescale to 200"
    f=$out/scaleb-rescaled-$page.txt
    case $label in
    LAYOUT) receipt_has "$f" 1 '^rmgui-showcase: TEXT .* text="CLIP, 170 px"$' ;;
    SCROLL) receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=scroll-pane .* offset=0,120 ' ;;
    OVERLAY) receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=popup-close ' ;;
    esac || fail "scaleb: page $page: '${spec#* }' did not change the page at scale 100"
    [ "$(scaleb_nodes "$f" 2)" = "$(scaleb_nodes "$out/scaleb-fresh-$page.txt" 1)" ] ||
        fail "scaleb: page $page arranges $(scaleb_nodes "$f" 2) nodes rescaled to 200, $(scaleb_nodes "$out/scaleb-fresh-$page.txt" 1) fresh"
    scaleb_lines "$out/scaleb-fresh-$page.txt" 1 > "$out/scaleb-fresh-$page.lines"
    scaleb_lines "$f" 2 > "$out/scaleb-rescaled-$page.lines"
    cmp -s "$out/scaleb-fresh-$page.lines" "$out/scaleb-rescaled-$page.lines" || {
        diff "$out/scaleb-fresh-$page.lines" "$out/scaleb-rescaled-$page.lines" || true
        fail "scaleb: page $page rescaled from 100 keeps state the fresh page at 200 does not have"
    }
done
# The SCROLL page body, byte for byte: the notch readout and the host
# pane's lines are painted, not published.
set -- $(field_of "$out/scaleb-fresh-$scaleb_scroll.txt" LAYOUT 1 sheet | tr ',' ' ')
[ "$#" = 4 ] || fail "scaleb: no LAYOUT sheet rect for SCROLL"
cmp -s -i $(($2 * 2360 * 4)) -n $(($4 * 2360 * 4)) \
    "$out/scaleb-fresh-$scaleb_scroll.raw" "$out/scaleb-rescaled-$scaleb_scroll.raw" ||
    fail "scaleb: SCROLL rescaled from 100 paints its body unlike the fresh page at 200"

# scaleb-layers-*: OVERLAY's layers open, at 200 against 100 (x-scale sees
# them closed). Every popup is arranged on the same asked/placed side with a
# 1.75x..2.25x gap (RMGUI_LAYOUT_OVERLAY_GAP is 4 logical px, kernel-scaled)
# and 1.75x..2.25x its size (2 px slack); the modal's dialog paragraph, the
# tooltip's label and every target inside a layer are 1.75x..2.25x. Catches a
# layer length left at 1x: a dialog at 1x width wraps its 2x text into twice
# the lines, a popup or tooltip at a fixed size stops growing with its text.
for spec in "p0 --click place:0" "p1 --click place:1" "p2 --click place:2" \
    "p3 --click place:3" "p4 --click place:4" "modal --click modal-open" \
    "tooltip --pointer tooltip-anchor"; do
    layer=${spec%% *}
    # shellcheck disable=SC2086
    show "scaleb-layers-$layer-100" --page "$scaleb_overlay" ${spec#* } --receipt &&
        show "scaleb-layers-$layer-200" --size 2360x1520 --scale 200 --page "$scaleb_overlay" \
            ${spec#* } --receipt ||
        fail "scaleb: OVERLAY did not open its $layer layer"
    one=$out/scaleb-layers-$layer-100.txt
    two=$out/scaleb-layers-$layer-200.txt
    rects_2x "$one" "$two" ||
        fail "scaleb: OVERLAY's $layer layer has a target or label that is not 2x at scale 200"
    case $layer in
    p*)
        awk '
            /^rmgui-showcase: EMIT .* event=placed / {
                split($0, v, " value="); n = split(v[2], f, " ")
                split(substr(f[3], 6), r, ","); w[FNR == NR] = r[3]; h[FNR == NR] = r[4]
                split(f[n], gp, "="); g = gp[2]
                gap[FNR == NR] = (g ~ /^[0-9]+$/) ? g + 0 : ""
                side[FNR == NR] = f[1] " " f[2]
            }
            END {
                if (side[1] == "" || side[1] != side[0]) exit 1
                if (w[0] < 1.75 * w[1] - 2 || w[0] > 2.25 * w[1] + 2) exit 1
                if (h[0] < 1.75 * h[1] - 2 || h[0] > 2.25 * h[1] + 2) exit 1
                if ((gap[1] != "" || gap[0] != "") &&
                    (gap[0] == "" || gap[1] == "" ||
                     gap[0] < 1.75 * gap[1] - 2 || gap[0] > 2.25 * gap[1] + 2)) exit 1
            }' "$one" "$two" ||
            fail "scaleb: OVERLAY's $layer popup is not placed alike and 2x at scale 200: $(grep 'event=placed' "$one" "$two" | tr '\n' ' ')"
        ;;
    modal)
        awk '
            function rect(    i) {
                for (i = 3; i <= NF; ++i) if ($i ~ /^rect=/) return substr($i, 6)
            }
            /^rmgui-showcase: TEXT .* text="Tab and Shift\+Tab/ {
                split(rect(), r, ","); w[FNR == NR] = r[3]; h[FNR == NR] = r[4]
            }
            END {
                if (w[1] == "" || w[0] == "") exit 1
                if (w[0] < 1.75 * w[1] - 2 || w[0] > 2.25 * w[1] + 2) exit 1
                if (h[0] < 1.75 * h[1] - 2 || h[0] > 2.25 * h[1] + 2) exit 1
            }' "$one" "$two" ||
            fail "scaleb: OVERLAY's modal dialog text is not 2x at scale 200"
        ;;
    esac
done
