# shellcheck shell=sh
tracks_page=$(page_of 'Motion tracks')
f=$out/x-tracks.txt
show x-tracks --size 1500x1700 --page "$tracks_page" \
    --pointer tracks:0 --press --advance 70 --release \
    --click tracks:8 --advance 180 --click tracks:8 --advance 180 \
    --click tracks:9 --advance 300 --click tracks:10 --advance 450 \
    --click tracks:11 --click tracks:13 --click tracks:12 \
    --click tracks:14 --click tracks:11 --advance 2200 --receipt ||
    fail 'Motion tracks sandbox interactions refused'
for symbol in rmgui_tracks_init rmgui_tracks_play rmgui_tracks_trigger \
    rmgui_tracks_step rmgui_tracks_value rmgui_tracks_retarget rmgui_tracks_seek \
    rmgui_tracks_clear rmgui_tracks_stagger rmgui_tracks_layer rmgui_tracks_feel \
    rmgui_tracks_number; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
        fail "Motion tracks did not demonstrate $symbol"
done
grep -q 'event=tracks value=hp=66 score=250 combo=2 .*rc=0$' "$f" ||
    fail 'Motion tracks lost host HP, combo or count-up target during interruption'
printf 'showcase Motion tracks: inventory, impact, reward, level-up, scrub and pause PASS\n'

# The four corner channels are independently sampled into both the card
# painter and its layer shadow/glow. Drag is a lifted layer, not just a receipt.
for rounded_pct in 100 200 250; do
    rounded_w=$((1500 * rounded_pct / 100))
    rounded_h=$((1700 * rounded_pct / 100))
    show "x-tracks-rounded-$rounded_pct" --size "${rounded_w}x${rounded_h}" \
        --scale "$rounded_pct" --page "$tracks_page" --click tracks-corners --advance 400 --pointer tracks:0 --advance 240 \
        --sheet "$out/tracks-rounded-hover.raw" --press --advance 100 \
        --pointer "@$((24 * rounded_pct / 100)),$((12 * rounded_pct / 100))" \
        --advance 16 --sheet "$out/tracks-rounded-drag.raw" --release --advance 1200 \
        --click tracks-radius --advance 180 --click tracks-corners --advance 400 \
        --click tracks-cast --receipt ||
        fail "Motion tracks rounded drag/toggles refused at $rounded_pct%"
    f=$out/x-tracks-rounded-$rounded_pct.txt
    for panel in 'VITALS / reactive HP' 'ARC / cooldown sweep' \
        'BOUNTY / score ticker' 'TIMELINE / interruptible'; do
        grep -q "HOT hotspot=tracks .*label=\"$panel\"" "$f" ||
            fail "Motion tracks telemetry panel lacks its unique title at $rounded_pct%"
    done
    grep -q 'event=tracks-corners value=radius=3 mixed=0 casts=0$' "$f" &&
        ! cmp -s "$out/tracks-rounded-hover.raw" "$out/tracks-rounded-drag.raw" ||
        fail "Motion tracks rounded drag/toggles failed at $rounded_pct%"
    for symbol in RMGUI_TRACK_RADIUS_TOP_LEFT RMGUI_TRACK_RADIUS_TOP_RIGHT \
        RMGUI_TRACK_RADIUS_BOTTOM_RIGHT RMGUI_TRACK_RADIUS_BOTTOM_LEFT; do
        grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
            fail "Motion tracks did not expose $symbol"
    done
done
rm -f "$out"/tracks-rounded-*.raw
printf 'showcase Motion tracks: four-corner hover, lifted drag and radius/cast controls PASS\n'
