# shellcheck shell=sh
# TEXTURES, primitive RELIEF and BUTTON/RELIEF, sourced by tests/showcase.sh.
pat_backdrops=$(page_of BACKDROPS)
pat_effects=$(page_of EFFECTS)
pat_button=$(page_of BUTTON)
# pat <file> <n> <group> [<key>]: record of the n-th PATTERNS line of <file>.
pat() {
    record PATTERNS "$@"
}
# luma <#rrggbb>: the sum of the three channels.
luma() {
    echo "$1" | awk '{
        s = substr($0, 2); n = 0; hex = "0123456789abcdef"
        for (i = 1; i <= 6; i += 2) {
            hi = index(hex, substr(s, i, 1)) - 1
            lo = index(hex, substr(s, i + 1, 1)) - 1
            n += hi * 16 + lo
        }
        print n }'
}
# render_count <file> <n> <cache>: how often the n-th line's `renders` counted <cache>.
render_count() {
    pat "$1" "$2" renders "$3"
}

# x-pat-cell: the Cell buttons choose the tile's period and re-render the
# panel: the period follows 24 -> 48 -> 16, each choice renders exactly one
# new tile and one new panel, and the panel's fixed sampled pixel and digest
# differ at every size. Only the two zellige shape swatches re-render;
# the hatch, the masks and the hatch swatches stay. Catches a tile that
# ignores the choice, a panel kept from the old tile, and caches that
# re-render everything.
f=$out/x-pat-cell.txt
show x-pat-cell --page "$pat_backdrops" --click page-view:1 --receipt --click cell:3 --receipt --click cell:0 --receipt ||
    fail "x-pat-cell did not run"
[ "$(pat "$f" 1 period)" = 24 ] && [ "$(pat "$f" 2 period)" = 48 ] &&
    [ "$(pat "$f" 3 period)" = 16 ] ||
    fail "x-pat-cell: the tile periods were $(pat "$f" 1 period) $(pat "$f" 2 period) $(pat "$f" 3 period), not 24 48 16"
[ "$(pat "$f" 1 tile)" = 24x24 ] && [ "$(pat "$f" 2 tile)" = 48x48 ] ||
    fail "x-pat-cell: the tile is not one cell square"
[ "$(pat "$f" 1 digest)" != "$(pat "$f" 2 digest)" ] &&
    [ "$(pat "$f" 2 digest)" != "$(pat "$f" 3 digest)" ] &&
    [ "$(pat "$f" 1 digest)" != "$(pat "$f" 3 digest)" ] ||
    fail "x-pat-cell: a new cell size did not repaint the panel"
[ "$(pat "$f" 1 probe)" != "$(pat "$f" 2 probe)" ] &&
    [ "$(pat "$f" 2 probe)" != "$(pat "$f" 3 probe)" ] &&
    [ "$(pat "$f" 1 probe)" != "$(pat "$f" 3 probe)" ] ||
    fail "x-pat-cell: the fixed sampled pixel did not change with the tile period"
[ "$(render_count "$f" 1 tile)" = 1 ] && [ "$(render_count "$f" 2 tile)" = 2 ] &&
    [ "$(render_count "$f" 3 tile)" = 3 ] && [ "$(render_count "$f" 2 panel)" = 2 ] &&
    [ "$(render_count "$f" 3 panel)" = 3 ] ||
    fail "x-pat-cell: tile/panel renders were not one per choice"
[ "$(render_count "$f" 1 shapes)" = 4 ] && [ "$(render_count "$f" 2 shapes)" = 6 ] &&
    [ "$(render_count "$f" 3 shapes)" = 8 ] ||
    fail "x-pat-cell: the two zellige shape swatches were not re-rendered alone"
[ "$(render_count "$f" 3 hatch)" = 1 ] && [ "$(render_count "$f" 3 masks)" = 1 ] ||
    fail "x-pat-cell: a cell size re-rendered the hatch tiles or the masks"

# x-pat-grout: the grout width is part of the tile: 2 -> 3 px changes the
# device grout of the receipt and the panel.
f=$out/x-pat-grout.txt
show x-pat-grout --page "$pat_backdrops" --click page-view:1 --receipt --click grout:2 --receipt || fail "x-pat-grout did not run"
[ "$(pat "$f" 1 grout)" = 2 ] && [ "$(pat "$f" 2 grout)" = 3 ] &&
    [ "$(pat "$f" 1 digest)" != "$(pat "$f" 2 digest)" ] ||
    fail "x-pat-grout: grout 2 -> 3 did not change the tile and the panel"

# Primitive relief has every control without constructing hidden textures.
f=$out/x-pat-controls.txt
show x-pat-controls --page "$pat_effects" --click page-view:1 --receipt \
    --click dir:2 --click relief:1 --click depth:3 --click dir:8 --receipt ||
    fail "x-pat-controls did not run"
[ "$(pat "$f" 2 light)" = SE ] && [ "$(pat "$f" 2 relief)" = RECESSED ] &&
    [ "$(pat "$f" 2 depth)" = 4 ] ||
    fail "x-pat-controls: primitive relief did not set E then Turn, RECESSED and depth 4"
[ "$(pat "$f" 2 tile)" = 0x0 ] && [ "$(pat "$f" 2 panel)" = 0x0 ] ||
    fail "x-pat-controls: primitive relief allocated hidden texture stages"

# x-pat-colors: Fez and Rose are opaque, so the panel pixel at a star centre
# is the set's star colour; Glass is translucent, so its tile pixel is the
# premultiplied star (alpha 0x96, not 0xff) and the same panel pixel is the
# star over the gradient: neither Glass's star colour nor Fez's pixel.
# Catches a translucent set painted opaque and a gradient that never shows
# through.
f=$out/x-pat-colors.txt
show x-pat-colors --page "$pat_backdrops" --click page-view:1 --receipt --click colors:1 --receipt --click colors:2 --receipt ||
    fail "x-pat-colors did not run"
[ "$(pat "$f" 1 colors)" = Fez ] && [ "$(pat "$f" 1 stage)" = '#1f5f8b' ] &&
    [ "$(pat "$f" 1 tile00)" = '#1f5f8bff' ] ||
    fail "x-pat-colors: the opaque Fez set's star pixel is not its star colour"
[ "$(pat "$f" 2 colors)" = Rose ] && [ "$(pat "$f" 2 stage)" = '#e8c15a' ] ||
    fail "x-pat-colors: the opaque Rose set's star pixel is not its star colour"
[ "$(pat "$f" 3 colors)" = Glass ] && [ "$(pat "$f" 3 tile00)" = '#12418796' ] ||
    fail "x-pat-colors: the Glass set's tile pixel is $(pat "$f" 3 tile00), not the premultiplied star #12418796"
[ "$(pat "$f" 3 stage)" != '#1e6ee6' ] && [ "$(pat "$f" 3 stage)" != "$(pat "$f" 1 stage)" ] &&
    [ "$(pat "$f" 3 digest)" != "$(pat "$f" 1 digest)" ] ||
    fail "x-pat-colors: the translucent set does not blend with the gradient behind it"

# edge_expect <dir index> <RAISED|RECESSED> <n|e|s|w>: lit, dark or face -
# the edge toward the light is lit when RAISED and dark when RECESSED, the
# edge away from it the other, an edge square to the light neither.
edge_expect() {
    case $1 in
    0) dx=0 dy=-1 ;; 1) dx=1 dy=-1 ;; 2) dx=1 dy=0 ;; 3) dx=1 dy=1 ;;
    4) dx=0 dy=1 ;; 5) dx=-1 dy=1 ;; 6) dx=-1 dy=0 ;; *) dx=-1 dy=-1 ;;
    esac
    case $3 in
    n) dot=$((-dy)) ;; e) dot=$dx ;; s) dot=$dy ;; *) dot=$((-dx)) ;;
    esac
    [ "$2" = RECESSED ] && dot=$((-dot))
    if [ "$dot" -gt 0 ]; then echo lit; elif [ "$dot" -lt 0 ]; then echo dark; else echo face; fi
}
# edge_seen <file> <n> <n|e|s|w>: lit, dark or face by the edge pixel against
# the plate's face pixel.
edge_seen() {
    edge=$(luma "$(pat "$1" "$2" plate "$3")")
    face=$(luma "$(pat "$1" "$2" plate face)")
    if [ "$edge" -gt "$face" ]; then echo lit; elif [ "$edge" -lt "$face" ]; then echo dark; else echo face; fi
}
# x-pat-light: each of the eight light directions is reachable by its button
# and lights exactly the edges of the embossed button plate that face it
# (RAISED), and RECESSED swaps lit and dark on every edge. Catches a
# direction wired to the wrong compass point, a mirrored axis and a relief
# that does not change the pixels.
set -- --page "$pat_button" --click page-view:3
i=0
while [ "$i" -lt 8 ]; do
    set -- "$@" --click "dir:$i" --receipt
    i=$((i + 1))
done
set -- "$@" --click relief:1
i=0
while [ "$i" -lt 8 ]; do
    set -- "$@" --click "dir:$i" --receipt
    i=$((i + 1))
done
show x-pat-light "$@" || fail "x-pat-light did not run"
f=$out/x-pat-light.txt
i=0
while [ "$i" -lt 8 ]; do
    for edge in n e s w; do
        [ "$(edge_seen "$f" $((i + 1)) $edge)" = "$(edge_expect $i RAISED $edge)" ] ||
            fail "x-pat-light: RAISED, light button $i, edge $edge reads $(edge_seen "$f" $((i + 1)) $edge), expected $(edge_expect $i RAISED $edge)"
        [ "$(edge_seen "$f" $((i + 9)) $edge)" = "$(edge_expect $i RECESSED $edge)" ] ||
            fail "x-pat-light: RECESSED, light button $i, edge $edge reads $(edge_seen "$f" $((i + 9)) $edge), expected $(edge_expect $i RECESSED $edge)"
    done
    i=$((i + 1))
done
[ "$(pat "$f" 1 light)" = N ] && [ "$(pat "$f" 3 light)" = E ] && [ "$(pat "$f" 5 light)" = S ] &&
    [ "$(pat "$f" 7 light)" = W ] && [ "$(pat "$f" 8 light)" = NW ] &&
    [ "$(pat "$f" 9 relief)" = RECESSED ] ||
    fail "x-pat-light: the receipt's light names do not follow the compass buttons"

# x-pat-depth: the lit band is as wide as the depth: with the light at NW
# the pixel two rows in from the plate's top edge is the plain face at depth
# 1 and 2 px and lit at 3 and 4 px. Catches a depth control that is ignored
# and one that widens the band by the wrong amount.
f=$out/x-pat-depth.txt
show x-pat-depth --page "$pat_button" --click page-view:3 --receipt --click depth:0 --receipt --click depth:2 --receipt \
    --click depth:3 --receipt || fail "x-pat-depth did not run"
[ "$(pat "$f" 1 depth)" = 2 ] && [ "$(pat "$f" 2 depth)" = 1 ] && [ "$(pat "$f" 3 depth)" = 3 ] &&
    [ "$(pat "$f" 4 depth)" = 4 ] ||
    fail "x-pat-depth: the depth buttons do not set 1 3 4 px"
for n in 1 2 3 4; do
    inside=$(luma "$(pat "$f" $n plate in)")
    face=$(luma "$(pat "$f" $n plate face)")
    case $n in
    1 | 2) [ "$inside" = "$face" ] || fail "x-pat-depth: receipt $n lights two rows in at depth $(pat "$f" $n depth)" ;;
    *) [ "$inside" -gt "$face" ] || fail "x-pat-depth: receipt $n does not light two rows in at depth $(pat "$f" $n depth)" ;;
    esac
done

# x-pat-turn: Turn steps the light one compass point clockwise and wraps
# NW -> N.
f=$out/x-pat-turn.txt
show x-pat-turn --page "$pat_effects" --click page-view:1 --receipt --click dir:8 --receipt --click dir:8 --receipt ||
    fail "x-pat-turn did not run"
[ "$(pat "$f" 1 light)" = NW ] && [ "$(pat "$f" 2 light)" = N ] && [ "$(pat "$f" 3 light)" = NE ] ||
    fail "x-pat-turn: Turn read $(pat "$f" 1 light) $(pat "$f" 2 light) $(pat "$f" 3 light), not NW N NE"

# x-pat-idle: at rest nothing animates and nothing re-renders as the clock
# runs.
f=$out/x-pat-idle.txt
show x-pat-idle --page "$pat_backdrops" --click page-view:1 --receipt --advance 5000 --receipt --advance 5000 --receipt ||
    fail "x-pat-idle did not run"
[ "$(pat "$f" 1 wake)" = 0 ] && [ "$(pat "$f" 3 wake)" = 0 ] &&
    [ "$(field_of "$f" CLOCK 3 wake)" = 0 ] &&
    [ "$(pat "$f" 1 renders)" = "$(pat "$f" 3 renders)" ] &&
    [ "$(pat "$f" 1 digest)" = "$(pat "$f" 3 digest)" ] ||
    fail "x-pat-idle: the page animates or re-renders at rest"

# x-pat-scheme: a colour scheme re-renders the hatch tiles (their colours
# are the style's) and leaves the zellige, which is the set's.
f=$out/x-pat-scheme.txt
show x-pat-scheme --page "$pat_backdrops" --click page-view:1 --receipt --scheme nord --receipt || fail "x-pat-scheme did not run"
[ "$(render_count "$f" 1 hatch)" = 1 ] && [ "$(render_count "$f" 2 hatch)" = 2 ] &&
    [ "$(render_count "$f" 2 tile)" = 1 ] && [ "$(pat "$f" 1 digest)" = "$(pat "$f" 2 digest)" ] ||
    fail "x-pat-scheme: a scheme did not re-render the hatch tiles alone"

# Selected-topic resize must match fresh scale-200 resources and pixels.
for topic in textures relief button; do
    case $topic in
    textures) p=$pat_backdrops; v=1 ;;
    relief) p=$pat_effects; v=1 ;;
    button) p=$pat_button; v=3 ;;
    esac
    show "x-pat-rescale-$topic-fresh" --size 2360x1520 --scale 200 \
        --page "$p" --click "page-view:$v" --receipt &&
        show "x-pat-rescale-$topic-resized" --page "$p" --click "page-view:$v" \
            --receipt --resize 2360x1520@200 --receipt ||
        fail "x-pat-rescale: $topic did not run"
    fresh=$(sed -n 's/^rmgui-showcase: PATTERNS //p' "$out/x-pat-rescale-$topic-fresh.txt")
    resized=$(sed -n 's/^rmgui-showcase: PATTERNS //p' "$out/x-pat-rescale-$topic-resized.txt" | tail -n 1)
    [ -n "$fresh" ] && [ "$fresh" = "$resized" ] ||
        fail "x-pat-rescale: $topic resized '$resized' differs from fresh '$fresh'"
done
[ "$(pat "$out/x-pat-rescale-textures-fresh.txt" 1 period)" = 48 ] ||
    fail "x-pat-rescale: the 24 px cell is not 48 device px at scale 200"

# Each topic remains bounded at the minimum sheet and exposes its controls.
for topic in textures relief button; do
    case $topic in
    textures) p=$pat_backdrops; v=1; control=cell:3; key=period; value=48 ;;
    relief) p=$pat_effects; v=1; control=dir:8; key=light; value=N ;;
    button) p=$pat_button; v=3; control=dir:8; key=light; value=N ;;
    esac
    show "x-pat-small-$topic" --size 720x520 --page "$p" --click "page-view:$v" \
        --receipt --click "$control" --receipt ||
        fail "x-pat-small: $topic did not run"
    [ "$(pat "$out/x-pat-small-$topic.txt" 2 "$key")" = "$value" ] ||
        fail "x-pat-small: $topic controls are unreachable"
done

# pat_rect <file> <receipt> <hotspot> [<occurrence>]: current arranged X Y W H.
pat_rect() {
    awk -v n="$2" -v kind="$3" -v occurrence="${4:-1}" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=" kind && ++seen == occurrence {
            for (i = 4; i <= NF; ++i) if ($i ~ /^rect=/) {
                v = substr($i, 6); gsub(/,/, " ", v); print v; exit
            }
        }' "$1"
}

# The thumb owns captured motion down the track.
# RELEASE and LEAVE must each end that ownership; a later move cannot scroll.
f=$out/x-pat-drag.txt
show x-pat-drag --size 720x520 --scale 100 --page "$pat_backdrops" --click page-view:1 --receipt \
    --pointer scroll-thumb-y --press --pointer @0,100 --receipt \
    --release --pointer @0,-30 --receipt \
    --pointer scroll-thumb-y --press --pointer @0,-20 --receipt \
    --leave --pointer @0,20 --receipt || fail "x-pat-drag did not run"
receipt_has "$f" 2 \
    '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=patterns-viewport result=CHANGE value=[1-9][0-9]*$' &&
    receipt_has "$f" 4 \
        '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=patterns-viewport result=CHANGE ' ||
    fail "x-pat-drag: the viewport did not own captured thumb motion"
[ "$(pat_rect "$f" 1 scroll-thumb-y)" != "$(pat_rect "$f" 2 scroll-thumb-y)" ] &&
    [ "$(pat_rect "$f" 2 scroll-thumb-y)" = "$(pat_rect "$f" 3 scroll-thumb-y)" ] &&
    [ "$(pat_rect "$f" 4 scroll-thumb-y)" = "$(pat_rect "$f" 5 scroll-thumb-y)" ] ||
    fail "x-pat-drag: the thumb did not move, or RELEASE/LEAVE kept the drag alive"

# Press a real track point below the thumb, not a synthetic scroll event.
# shellcheck disable=SC2046
set -- $(pat_rect "$f" 1 scroll-track-y)
pat_track_x=$(($1 + $3 / 2))
pat_track_y=$(($2 + $4 - 2))
f=$out/x-pat-track.txt
show x-pat-track --size 720x520 --scale 100 --page "$pat_backdrops" --click page-view:1 \
    --pointer "$pat_track_x,$pat_track_y" --press --receipt --release --receipt ||
    fail "x-pat-track did not run"
receipt_has "$f" 1 \
    '^rmgui-showcase: INPUT event=POINTER_PRESS .*target=patterns-viewport result=CHANGE value=[1-9][0-9]*$' ||
    fail "x-pat-track: pressing below the thumb did not scroll"

# Capture also moves the thumb while the pointer is over other content.
# Observe the arrangement, not a footer that subsequent hover can replace.
f=$out/x-pat-offtrack.txt
show x-pat-offtrack --size 720x520 --scale 100 --page "$pat_backdrops" --click page-view:1 --receipt \
    --pointer scroll-thumb-y --press --pointer @-100,100 --receipt \
    --release --pointer @0,-30 --receipt || fail "x-pat-offtrack did not run"
[ "$(pat_rect "$f" 1 scroll-thumb-y)" != "$(pat_rect "$f" 2 scroll-thumb-y)" ] &&
    [ "$(pat_rect "$f" 2 scroll-thumb-y)" = "$(pat_rect "$f" 3 scroll-thumb-y)" ] &&
    [ "$(pat_rect "$f" 1 panel)" != "$(pat_rect "$f" 2 panel)" ] &&
    [ "$(pat_rect "$f" 2 panel)" = "$(pat_rect "$f" 3 panel)" ] ||
    fail "x-pat-offtrack: capture did not move the thumb and content, or survived RELEASE"

# Source disagreement: after painting the plate at the bottom, scroll to
# the top and overwrite those pixels with unrelated content. Hidden and
# partially clipped plates cannot publish the old coordinates' hex values.
f=$out/x-pat-visibility.txt
show x-pat-visibility --size 720x520 --scale 100 --page "$pat_button" --click page-view:3 --pointer scroll-track-y \
    --wheel 100 --receipt --sheet "$out/pat-visible-1.raw" \
    --wheel -100 --receipt --sheet "$out/pat-hidden.raw" \
    --wheel 100 --receipt --sheet "$out/pat-visible-3.raw" \
    --wheel -2 --receipt --wheel 1 --receipt --sheet "$out/pat-visible-5.raw" ||
    fail "x-pat-visibility did not run"
[ "$(pat "$f" 2 plate)" = 'n:-,e:-,s:-,w:-,in:-,face:-' ] ||
    fail "x-pat-visibility: a hidden plate published unrelated old-coordinate pixels"
# The first plate cell is the chosen Apply plate.
# shellcheck disable=SC2046
set -- $(pat_rect "$f" 1 plate)
pat_old_x=$(($1 + ($3 - 104) / 2 + 104 / 6))
pat_old_y=$(($2 + 24 + 20))
# shellcheck disable=SC2046
pat_decoy=$(printf '#%02x%02x%02x' $(pixel "$out/pat-hidden.raw" 720 "$pat_old_x" "$pat_old_y"))
[ "$pat_decoy" != "$(pat "$f" 1 plate face)" ] ||
    fail "x-pat-visibility: old-coordinate face pixels did not disagree with the painted plate"
# shellcheck disable=SC2046
set -- $(pat_rect "$f" 4 plate) $(pat_rect "$f" 4 scroll-track-y)
[ "$#" = 8 ] && [ $(($2 + 24 + 40)) -gt $(($6 + $8)) ] &&
    [ "$(pat "$f" 4 plate)" = 'n:-,e:-,s:-,w:-,in:-,face:-' ] ||
    fail "x-pat-visibility: a partially clipped button plate published samples"

# Every available receipt sample equals the current sheet pixel at the
# current arranged plate, including a visible position changed by scrolling.
for n in 1 3 5; do
    # shellcheck disable=SC2046
    set -- $(pat_rect "$f" "$n" plate) $(pat_rect "$f" "$n" scroll-track-y)
    [ "$#" = 8 ] && [ $(($2 + 24)) -ge "$6" ] &&
        [ $(($2 + 24 + 40)) -le $(($6 + $8)) ] ||
        fail "x-pat-visibility: receipt $n does not show the entire chosen button plate"
    pat_x=$(($1 + ($3 - 104) / 2))
    pat_y=$(($2 + 24))
    for sample in n e s w in face; do
        case $sample in
        n) px=$((pat_x + 52)); py=$pat_y ;;
        e) px=$((pat_x + 103)); py=$((pat_y + 20)) ;;
        s) px=$((pat_x + 52)); py=$((pat_y + 39)) ;;
        w) px=$pat_x; py=$((pat_y + 20)) ;;
        in) px=$((pat_x + 52)); py=$((pat_y + 2)) ;;
        face) px=$((pat_x + 104 / 6)); py=$((pat_y + 20)) ;;
        esac
        # shellcheck disable=SC2046
        painted=$(printf '#%02x%02x%02x' $(pixel "$out/pat-visible-$n.raw" 720 "$px" "$py"))
        [ "$(pat "$f" "$n" plate "$sample")" = "$painted" ] ||
            fail "x-pat-visibility: receipt $n $sample is not the current painted pixel $painted"
    done
done
[ "$(pat_rect "$f" 1 plate)" != "$(pat_rect "$f" 5 plate)" ] ||
    fail "x-pat-visibility: no visible plate movement tested the sample coordinates"
rm -f "$out"/pat-visible-*.raw "$out/pat-hidden.raw"

echo "patterns: live tile period, grout and translucent palettes; selective caches; all eight lit-edge directions and both reliefs; depth bands; idle and rescale; track/thumb capture and cancellation; current visible plate pixels and clipped sample refusal PASS"
