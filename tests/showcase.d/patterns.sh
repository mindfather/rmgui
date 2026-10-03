# shellcheck shell=sh
# The PATTERNS page (page 21), sourced by tests/showcase.sh with its helpers.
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
show x-pat-cell --page 22 --receipt --click cell:3 --receipt --click cell:0 --receipt ||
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
show x-pat-grout --page 22 --receipt --click grout:2 --receipt || fail "x-pat-grout did not run"
[ "$(pat "$f" 1 grout)" = 2 ] && [ "$(pat "$f" 2 grout)" = 3 ] &&
    [ "$(pat "$f" 1 digest)" != "$(pat "$f" 2 digest)" ] ||
    fail "x-pat-grout: grout 2 -> 3 did not change the tile and the panel"

# x-pat-outside: the light, the relief, the depth and Turn change the plates
# and nothing the panel is made of: no tile, panel, shape or hatch render
# and the same panel digest. Catches a relief control that dirties the
# zellige caches.
f=$out/x-pat-outside.txt
show x-pat-outside --page 22 --receipt --click dir:2 --click relief:1 --click depth:3 \
    --click dir:8 --receipt || fail "x-pat-outside did not run"
for key in tile panel shapes hatch masks; do
    [ "$(render_count "$f" 1 "$key")" = "$(render_count "$f" 2 "$key")" ] ||
        fail "x-pat-outside: choosing light, relief and depth re-rendered the $key cache"
done
[ "$(pat "$f" 1 digest)" = "$(pat "$f" 2 digest)" ] ||
    fail "x-pat-outside: the panel pixels changed with the relief controls"
[ "$(pat "$f" 2 light)" = SE ] && [ "$(pat "$f" 2 relief)" = RECESSED ] &&
    [ "$(pat "$f" 2 depth)" = 4 ] ||
    fail "x-pat-outside: the controls did not set light SE (E then Turn), RECESSED, depth 4 px (read $(pat "$f" 2 light) $(pat "$f" 2 relief) $(pat "$f" 2 depth))"

# x-pat-colors: Fez and Rose are opaque, so the panel pixel at a star centre
# is the set's star colour; Glass is translucent, so its tile pixel is the
# premultiplied star (alpha 0x96, not 0xff) and the same panel pixel is the
# star over the gradient: neither Glass's star colour nor Fez's pixel.
# Catches a translucent set painted opaque and a gradient that never shows
# through.
f=$out/x-pat-colors.txt
show x-pat-colors --page 22 --receipt --click colors:1 --receipt --click colors:2 --receipt ||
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
set -- --page 22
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
show x-pat-depth --page 22 --receipt --click depth:0 --receipt --click depth:2 --receipt \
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
show x-pat-turn --page 22 --receipt --click dir:8 --receipt --click dir:8 --receipt ||
    fail "x-pat-turn did not run"
[ "$(pat "$f" 1 light)" = NW ] && [ "$(pat "$f" 2 light)" = N ] && [ "$(pat "$f" 3 light)" = NE ] ||
    fail "x-pat-turn: Turn read $(pat "$f" 1 light) $(pat "$f" 2 light) $(pat "$f" 3 light), not NW N NE"

# x-pat-idle: at rest nothing animates and nothing re-renders as the clock
# runs.
f=$out/x-pat-idle.txt
show x-pat-idle --page 22 --receipt --advance 5000 --receipt --advance 5000 --receipt ||
    fail "x-pat-idle did not run"
[ "$(pat "$f" 1 wake)" = 0 ] && [ "$(pat "$f" 3 wake)" = 0 ] &&
    [ "$(field_of "$f" CLOCK 3 wake)" = 0 ] &&
    [ "$(pat "$f" 1 renders)" = "$(pat "$f" 3 renders)" ] &&
    [ "$(pat "$f" 1 digest)" = "$(pat "$f" 3 digest)" ] ||
    fail "x-pat-idle: the page animates or re-renders at rest"

# x-pat-scheme: a colour scheme re-renders the hatch tiles (their colours
# are the style's) and leaves the zellige, which is the set's.
f=$out/x-pat-scheme.txt
show x-pat-scheme --page 22 --receipt --scheme nord --receipt || fail "x-pat-scheme did not run"
[ "$(render_count "$f" 1 hatch)" = 1 ] && [ "$(render_count "$f" 2 hatch)" = 2 ] &&
    [ "$(render_count "$f" 2 tile)" = 1 ] && [ "$(pat "$f" 1 digest)" = "$(pat "$f" 2 digest)" ] ||
    fail "x-pat-scheme: a scheme did not re-render the hatch tiles alone"

# x-pat-rescale: a resize from scale 100 to 200 prints the line a fresh
# scale-200 run prints: tiles, masks and stages re-made at the new scale,
# the cell and grout in device px doubled.
show x-pat-rescale-fresh --size 2360x1520 --scale 200 --page 22 --receipt &&
    show x-pat-rescale-resized --page 22 --receipt --resize 2360x1520@200 --receipt ||
    fail "x-pat-rescale did not run"
fresh=$(sed -n 's/^rmgui-showcase: PATTERNS //p' "$out/x-pat-rescale-fresh.txt")
resized=$(sed -n 's/^rmgui-showcase: PATTERNS //p' "$out/x-pat-rescale-resized.txt" | tail -n 1)
[ -n "$fresh" ] && [ "$fresh" = "$resized" ] ||
    fail "x-pat-rescale: rescaled to 200 the page reads '$resized', a fresh scale-200 run '$fresh'"
[ "$(pat "$out/x-pat-rescale-fresh.txt" 1 period)" = 48 ] ||
    fail "x-pat-rescale: the 24 px cell is not 48 device px at scale 200"

# x-pat-small: a narrow sheet wraps the exhibits rather than dropping them.
# Wheel to the bottom, then operate a relief control through the real input
# path: both the scroll and the previously hidden button must be reachable.
show x-pat-small --size 720x520 --page 22 --pointer 300,300 --wheel 100 --receipt \
    --click dir:8 --receipt || fail "x-pat-small did not run"
receipt_has "$out/x-pat-small.txt" 1 \
    '^rmgui-showcase: INPUT event=WHEEL .*target=patterns-viewport result=CHANGE ' &&
    [ "$(pat "$out/x-pat-small.txt" 2 light)" = N ] ||
    fail "x-pat-small: scroll did not reach the wrapped relief controls"

echo "patterns: live tile period, grout and translucent palettes; selective caches; all eight lit-edge directions and both reliefs; depth bands; idle, rescale and narrow-sheet scrolling PASS"
