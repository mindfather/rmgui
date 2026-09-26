# scalea.sh — DRAW (9), TEXT (10) and ABOUT (14) at the UI scale, sourced by
# tests/showcase.sh after the x-scale gate (scalea.pages lists the pages, so
# $out/receipt-N.txt and $out/x-scale-N.txt exist for each).
#
# x-scalea-printed: every px length these pages print is the device length
# they paint and measure with: at scale 200 the DRAW rounded radii and vgrad
# mark row, and the TEXT sample size, fit width and flow width, read twice
# their scale-100 values. Catches a readout that prints the logical constant
# while the painter and the measure use dpx() of it.
# x-scalea-rescaled: DRAW's page-lifetime state is re-created at the new
# scale. Toggled large at 100 and then rescaled with --resize 2360x1520@200,
# the page's TEXT and HOT lines equal a fresh --scale 200 run's. Catches a
# length or scratch kept from the old scale across the rescale (a value
# computed once per process, or a leave hook that keeps it).

# scalea_fields <file> <ERE> <fields>: the numbers at 1-based positions
# <fields> (comma-separated) among the digit runs of the first TEXT line whose
# text matches <ERE>, space-separated
scalea_fields() {
    awk -v re="$2" -v fields="$3" '/^rmgui-showcase: TEXT / {
            t = substr($0, index($0, " text=\"") + 7)
            if (t !~ re) next
            gsub(/[^0-9]+/, " ", t)
            split(t, v, " ")
            n = split(fields, f, ",")
            for (i = 1; i <= n; ++i) printf "%s%s", (i > 1 ? " " : ""), v[f[i]]
            print ""
            exit
        }' "$1"
}

for check in "9 1,2,3 ^rmgui_draw_fill_rounded radius" "9 1 ^row [0-9]+ =" \
    "10 1 ^[ 0-9]+ px: width" "10 1 ^max_w" "10 1 ^at [0-9]+ px wide" \
    "10 2 ^measure_layout"; do
    page=${check%% *}
    rest=${check#* }
    fields=${rest%% *}
    re=${rest#* }
    [ -s "$out/receipt-$page.txt" ] && [ -s "$out/x-scale-$page.txt" ] ||
        fail "x-scalea-printed: page $page has no scale 100 / 200 receipt (scalea.pages)"
    one=$(scalea_fields "$out/receipt-$page.txt" "$re" "$fields")
    two=$(scalea_fields "$out/x-scale-$page.txt" "$re" "$fields")
    want=$(echo "$one" | awk '{ for (i = 1; i <= NF; ++i) printf "%s%d", (i > 1 ? " " : ""), 2 * $i; print "" }')
    [ -n "$one" ] && [ "$two" = "$want" ] ||
        fail "x-scalea-printed: page $page '$re' prints '$two' at scale 200, '$one' at 100 (want '$want')"
done

show x-scalea-fresh --size 2360x1520 --scale 200 --page 9 --receipt ||
    fail "x-scalea-rescaled: page 9 did not render at --scale 200"
show x-scalea-rescaled --page 9 --click draw-resize --receipt \
    --resize 2360x1520@200 --receipt ||
    fail "x-scalea-rescaled: page 9 did not re-arrange after --resize 2360x1520@200"
receipt_has "$out/x-scalea-rescaled.txt" 1 '^rmgui-showcase: TEXT .* text="scratch 64x48,' ||
    fail "x-scalea-rescaled: draw-resize did not toggle the scratch large at scale 100"
awk '/^rmgui-showcase: (TEXT|HOT) /' "$out/x-scalea-fresh.txt" > "$out/x-scalea-fresh.lines"
awk '/^rmgui-showcase: target=/ { ++r } r == 2 && /^rmgui-showcase: (TEXT|HOT) /' \
    "$out/x-scalea-rescaled.txt" > "$out/x-scalea-rescaled.lines"
[ -s "$out/x-scalea-fresh.lines" ] &&
    cmp -s "$out/x-scalea-fresh.lines" "$out/x-scalea-rescaled.lines" ||
    fail "x-scalea-rescaled: page 9 rescaled from 100 differs from a fresh scale 200 run: $(diff "$out/x-scalea-fresh.lines" "$out/x-scalea-rescaled.lines" | sed -n 2p)"
