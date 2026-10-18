# shellcheck shell=sh
# Missing repeat dispatch leaves offset=30 at 400 ms; jump-track mode captures a drag.
scroll_page=$(page_of SCROLL)
[ -n "$scroll_page" ] || fail "scrollparts: missing SCROLL page"
show x-scrollparts-repeat --page "$scroll_page" --click scroll-parts-toggle \
    --pointer scroll-increment:0 --press \
    --advance 399 --receipt --advance 1 --receipt --advance 60 --receipt \
    --release --receipt || fail "scrollparts: held-arrow scenario did not run"
f=$out/x-scrollparts-repeat.txt
receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=scroll-parts-both .*label="offset=30 repeat=1 pressed=increment hover=increment min=42"' &&
receipt_has "$f" 2 '^rmgui-showcase: HOT hotspot=scroll-parts-both .*label="offset=60 repeat=60 pressed=increment hover=increment min=42"' &&
receipt_has "$f" 3 '^rmgui-showcase: HOT hotspot=scroll-parts-both .*label="offset=90 repeat=60 pressed=increment hover=increment min=42"' &&
receipt_has "$f" 4 '^rmgui-showcase: HOT hotspot=scroll-parts-both .*label="offset=90 repeat=0 pressed=none hover=none min=42"' ||
    fail "scrollparts: immediate step, 399/400/460 ms repeat or release differs"

show x-scrollparts-page --page "$scroll_page" --click scroll-parts-toggle \
    --pointer scroll-page-after:1 --press --receipt \
    --advance 460 --receipt --release --receipt || fail "scrollparts: page-track scenario did not run"
awk '
    /^rmgui-showcase: target=/ { receipt++ }
    $2=="HOT" && $3=="hotspot=scroll-parts-start" {
        for (i=4;i<=NF;i++) {
            if ($i ~ /^rect=/) { split(substr($i,6),r,","); width=r[3]+0 }
            if ($i ~ /^label="offset=/) { offset=$i; sub(/^label="offset=/,"",offset); offset+=0 }
            if ($i ~ /^repeat=/) { repeat=$i; sub(/^repeat=/,"",repeat); repeat+=0 }
            if ($i ~ /^pressed=/) { pressed=$i; sub(/^pressed=/,"",pressed) }
        }
        if (offset!=width || repeat!=0 || (receipt<3 && pressed!="after") ||
            (receipt==3 && pressed!="none")) bad=1;
        rows++;
    }
    END { exit bad || rows!=3 }
' "$out/x-scrollparts-page.txt" || fail "scrollparts: page press must move one viewport without drag/repeat"

show x-scrollparts-endpoint --page "$scroll_page" --click scroll-parts-toggle \
    --click scroll-decrement:2 --receipt ||
    fail "scrollparts: disabled endpoint did not run"
receipt_has "$out/x-scrollparts-endpoint.txt" 1 '^rmgui-showcase: HOT hotspot=scroll-parts-end .*label="offset=0 repeat=0 pressed=none hover=none min=42"' ||
    fail "scrollparts: endpoint arrow acquired capture"
for name in RMGUI_SCROLL_ARROWS_NONE RMGUI_SCROLL_ARROWS_BOTH RMGUI_SCROLL_ARROWS_START \
    RMGUI_SCROLL_ARROWS_END RMGUI_SCROLL_TRACK_JUMP RMGUI_SCROLL_TRACK_PAGE \
    RMGUI_SCROLL_PART_NONE RMGUI_SCROLL_PART_TRACK_BEFORE RMGUI_SCROLL_PART_TRACK_AFTER \
    RMGUI_SCROLL_PART_THUMB RMGUI_SCROLL_PART_DECREMENT RMGUI_SCROLL_PART_INCREMENT \
    rmgui_scroll_paint_styled rmgui_scroll_step; do
    grep -q "^rmgui-showcase: EXHIBIT name=$name " "$out/x-scrollparts-repeat.txt" ||
        fail "scrollparts: missing executed exhibit $name"
done
