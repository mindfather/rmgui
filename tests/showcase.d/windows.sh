# shellcheck shell=sh
# The WINDOW page's desktop (page 6), sourced by tests/showcase.sh with its
# helpers (show, fail, receipt_has, field_of, pixel) in scope. Every rect is
# read back from the DESK lines, and every pointer target is a published
# desk-* hotspot.

# desk <file> <n> <who> <key>: on the n-th receipt of <file>, the value of
# <key>= on the DESK line of window <who> (desktop: the desktop's own line)
desk() {
    awk -v n="$2" -v who="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "DESK" &&
            ($3 == "window=" who || (who == "desktop" && $3 ~ /^desktop=/)) {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# desk_rect <file> <n> <who> <key>: that rect as "X Y W H"
desk_rect() {
    desk "$@" | tr ',' ' '
}
# desk_hot <file> <n> <kind>: the n-th receipt publishes hotspot <kind>
desk_hot() {
    receipt_has "$1" "$2" "^rmgui-showcase: HOT hotspot=$3 "
}
# desk_inside <X Y W H> <X Y W H>: the first rect lies inside the second
desk_inside() {
    [ "$1" -ge "$5" ] && [ "$2" -ge "$6" ] &&
        [ $(($1 + $3)) -le $(($5 + $7)) ] && [ $(($2 + $4)) -le $(($6 + $8)) ]
}
desk_w=1180

# win-idle: five windows, all open, declaration order back to front; the
# desktop fills the sheet's height down to its bottom edge with no taskbar
# band, so the area every window is kept in is the whole desktop, and no
# taskbar or globe target is published. Catches a desktop left at a fixed
# height above empty sheet, a band still reserved under the windows, and
# windows placed outside the area.
f=$out/win-idle.txt
show win-idle --page 6 --receipt --sheet "$out/win-idle.raw" || fail "win-idle did not run"
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 desktop desktop) $(desk_rect "$f" 1 desktop taskbar) \
    $(desk_rect "$f" 1 desktop area) $(field_of "$f" LAYOUT 1 sheet | tr ',' ' ')
[ "$#" = 16 ] || fail "win-idle: no DESK desktop, taskbar or area, or no LAYOUT sheet"
[ $(($2 + $4)) = $((${14} + ${16})) ] && [ "$8" = 0 ] &&
    [ "$9" = "$1" ] && [ "${10}" = "$2" ] && [ "${11}" = "$3" ] && [ "${12}" = "$4" ] ||
    fail "win-idle: desktop $1,$2 ${3}x$4, taskbar height $8, area $9,${10} ${11}x${12} against sheet bottom $((${14} + ${16}))"
! desk_hot "$f" 1 desk-start && ! desk_hot "$f" 1 desk-task-notes && desk_hot "$f" 1 desk-reopen ||
    fail "win-idle: the WINDOW page publishes a taskbar or globe target, or no REOPEN cell"
desk_area="$9 ${10} ${11} ${12}"
[ "$(desk "$f" 1 desktop z)" = notes,mail,clock,welcome,card ] &&
    [ "$(desk "$f" 1 desktop active)" = card ] && [ "$(desk "$f" 1 desktop drag)" = - ] ||
    fail "win-idle: z=$(desk "$f" 1 desktop z) active=$(desk "$f" 1 desktop active), not every window open in declaration order"
for w in notes mail clock welcome card; do
    # shellcheck disable=SC2046,SC2086
    desk_inside $(desk_rect "$f" 1 "$w" frame) $desk_area && [ "$(desk "$f" 1 "$w" state)" = open ] ||
        fail "win-idle: window $w ($(desk "$f" 1 "$w" state)) at $(desk "$f" 1 "$w" frame) is not open inside the area $desk_area"
done

# win-controls: the control rects each window keeps. Notes keeps both; Mail
# (no close) has its minimize control where Notes has its close control,
# measured from the frame's right edge; Clock keeps close only; Welcome none,
# with no control hotspot, a title label reaching into the width the
# controls would take, a title pixel where Notes paints its close glyph, and
# a click there that neither closes nor minimizes it. Catches a removed
# control left in input or paint, a minimize control left beside an empty
# slot, and a title never given the freed width.
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 notes frame) $(desk_rect "$f" 1 notes close) \
    $(desk_rect "$f" 1 notes minimize)
[ "$#" = 12 ] && [ "$7" -gt 0 ] && [ "${11}" -gt 0 ] || fail "win-controls: Notes lacks a control"
close_off=$(($1 + $3 - $5))
controls_w=$(($1 + $3 - $9))
glyph_x=$(($5 + $7 / 2))
glyph_y=$(($6 + $8 / 2))
glyph_dx=$(($7 / 2))
glyph_dy=$((glyph_y - $2))
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 mail frame) $(desk_rect "$f" 1 mail minimize)
[ "$(desk "$f" 1 mail close)" = 0,0,0,0 ] && [ $(($1 + $3 - $5)) = "$close_off" ] &&
    ! desk_hot "$f" 1 desk-close-mail && desk_hot "$f" 1 desk-minimize-mail ||
    fail "win-controls: Mail keeps a close control, or its minimize control is not in the close control's place"
[ "$(desk "$f" 1 clock minimize)" = 0,0,0,0 ] && [ "$(desk "$f" 1 clock close)" != 0,0,0,0 ] &&
    desk_hot "$f" 1 desk-close-clock && ! desk_hot "$f" 1 desk-minimize-clock ||
    fail "win-controls: Clock keeps a minimize control or lost its close control"
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 welcome frame) $(desk_rect "$f" 1 welcome label)
[ "$(desk "$f" 1 welcome close)" = 0,0,0,0 ] && [ "$(desk "$f" 1 welcome minimize)" = 0,0,0,0 ] &&
    ! desk_hot "$f" 1 desk-close-welcome && ! desk_hot "$f" 1 desk-minimize-welcome ||
    fail "win-controls: the control-less Welcome window keeps a control or a control hotspot"
[ $(($5 + $7)) -gt $(($1 + $3 - controls_w)) ] ||
    fail "win-controls: Welcome's title label ends at $(($5 + $7)), inside the $controls_w px the controls took (frame right $(($1 + $3)))"
gone_x=$(($1 + $3 - close_off + glyph_dx))
gone_y=$(($2 + glyph_dy))
[ "$(pixel "$out/win-idle.raw" $desk_w "$gone_x" "$gone_y")" != \
    "$(pixel "$out/win-idle.raw" $desk_w "$glyph_x" "$glyph_y")" ] ||
    fail "win-controls: Welcome paints a close glyph at $gone_x,$gone_y"
f=$out/win-gone.txt
show win-gone --page 6 --click "$gone_x,$gone_y" --receipt || fail "win-gone did not run"
[ "$(desk "$f" 1 welcome state)" = open ] &&
    [ "$(desk "$f" 1 welcome frame)" = "$(desk "$out/win-idle.txt" 1 welcome frame)" ] &&
    [ "$(desk "$f" 1 desktop active)" = welcome ] ||
    fail "win-controls: a click where Welcome's close control would be left it $(desk "$f" 1 welcome state) at $(desk "$f" 1 welcome frame), active $(desk "$f" 1 desktop active)"

# win-drag: Notes dragged by its title moves by the pointer's travel, keeps
# its size, is raised and active, reports the held MOVE mid-drag and none
# after the release, and paints where it went: the pixel under its old title
# changes. Catches a drag that never reaches the arrangement (the frame
# snaps back to its default), a move that resizes, a raise that waits for
# the release, and a painter that ignores the dragged frame.
f=$out/win-drag.txt
show win-drag --page 6 --pointer desk-title-notes --press --pointer @30,20 --receipt \
    --pointer @30,20 --release --receipt --sheet "$out/win-drag.raw" || fail "win-drag did not run"
# shellcheck disable=SC2046
set -- $(desk_rect "$out/win-idle.txt" 1 notes frame) $(desk_rect "$f" 1 notes frame) \
    $(desk_rect "$f" 2 notes frame)
[ "$#" = 12 ] && [ "$5" = $(($1 + 30)) ] && [ "$6" = $(($2 + 20)) ] && [ "$7" = "$3" ] &&
    [ "$8" = "$4" ] && [ "$9" = $(($1 + 60)) ] && [ "${10}" = $(($2 + 40)) ] &&
    [ "${11}" = "$3" ] && [ "${12}" = "$4" ] ||
    fail "win-drag: Notes went $1,$2 ${3}x$4 -> $5,$6 ${7}x$8 -> $9,${10} ${11}x${12}, not moved 30,20 twice at its size"
[ "$(desk "$f" 1 desktop drag)" = notes:MOVE ] && [ "$(desk "$f" 2 desktop drag)" = - ] &&
    [ "$(desk "$f" 1 desktop active)" = notes ] &&
    [ "$(desk "$f" 2 desktop z)" = mail,clock,welcome,card,notes ] ||
    fail "win-drag: drag $(desk "$f" 1 desktop drag) then $(desk "$f" 2 desktop drag), z $(desk "$f" 2 desktop z): not held, raised and released"
[ "$(pixel "$out/win-drag.raw" $desk_w $(($1 + 4)) $(($2 + 4)))" != \
    "$(pixel "$out/win-idle.raw" $desk_w $(($1 + 4)) $(($2 + 4)))" ] ||
    fail "win-drag: the pixel under Notes' old title corner did not change"

# win-clamp: dragged far past each corner, Notes stops at the area's
# top-left and then its bottom-right; resized to the minimum surface, every
# open window is still inside the smaller area. Catches a drag bounded by
# the surface instead of the desktop and dragged frames kept outside an
# area that shrank.
f=$out/win-clamp.txt
show win-clamp --page 6 --drag desk-title-notes @-3000,-3000 --receipt \
    --drag desk-title-notes @5000,5000 --receipt --resize 720x520 --receipt ||
    fail "win-clamp did not run"
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 notes frame) $(desk_rect "$f" 2 notes frame) $desk_area
[ "$#" = 12 ] && [ "$1" = "$9" ] && [ "$2" = "${10}" ] &&
    [ $(($5 + $7)) = $((${9} + ${11})) ] && [ $(($6 + $8)) = $((${10} + ${12})) ] ||
    fail "win-clamp: Notes at $1,$2 then $5,$6 ${7}x$8 is not held at the corners of the area $desk_area"
for w in notes mail clock welcome card; do
    # shellcheck disable=SC2046
    desk_inside $(desk_rect "$f" 3 "$w" frame) $(desk_rect "$f" 3 desktop area) ||
        fail "win-clamp: at 720x520 window $w at $(desk "$f" 3 "$w" frame) leaves the area $(desk "$f" 3 desktop area)"
done

# win-raise: a click on Mail's title, where Notes (behind it) is not, then
# on Notes' visible title raises each in turn; the pixel inside both frames
# on Mail's title row shows Mail's title bar, then Notes' content. Catches a
# z-order the receipt reports but the painter ignores, and a raise on some
# event other than the press.
# shellcheck disable=SC2046
set -- $(desk_rect "$out/win-idle.txt" 1 notes frame) $(desk_rect "$out/win-idle.txt" 1 mail title)
ox=$(($5 + 6))
oy=$(($6 + $8 / 2))
[ "$ox" -lt $(($1 + $3)) ] && [ "$oy" -lt $(($2 + $4)) ] ||
    fail "win-raise: the default layout no longer overlaps Mail's title with Notes"
f=$out/win-raise.txt
show win-raise --page 6 --click desk-title-mail --receipt --sheet "$out/win-raise-a.raw" \
    --click desk-title-notes --receipt --sheet "$out/win-raise-b.raw" || fail "win-raise did not run"
[ "$(desk "$f" 1 desktop z)" = notes,clock,welcome,card,mail ] &&
    [ "$(desk "$f" 2 desktop z)" = clock,welcome,card,mail,notes ] &&
    [ "$(desk "$f" 2 desktop active)" = notes ] ||
    fail "win-raise: z $(desk "$f" 1 desktop z) then $(desk "$f" 2 desktop z), not Mail then Notes raised"
[ "$(pixel "$out/win-raise-a.raw" $desk_w "$ox" "$oy")" != \
    "$(pixel "$out/win-raise-b.raw" $desk_w "$ox" "$oy")" ] &&
    [ "$(pixel "$out/win-raise-b.raw" $desk_w "$ox" "$oy")" = \
        "$(pixel "$out/win-raise-b.raw" $desk_w $(($1 + 3)) $(($2 + $4 - 4)))" ] ||
    fail "win-raise: at $ox,$oy the raised Notes does not paint over Mail's title"

# win-minimize: minimize hides Notes (no title hotspot, the desktop shows
# through its old title) without closing it; REOPEN restores it where it was
# and raises it. Welcome, which has no minimize control, cannot be hidden.
# Catches a minimized window still painted or hit, and a restore that
# forgets the frame.
f=$out/win-minimize.txt
show win-minimize --page 6 --drag desk-title-notes @30,20 --receipt \
    --click desk-minimize-notes --receipt --sheet "$out/win-min.raw" \
    --click desk-reopen --receipt || fail "win-minimize did not run"
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 notes title) $desk_area
[ "$(desk "$f" 2 notes state)" = minimized ] && [ "$(desk "$f" 2 desktop z)" = mail,clock,welcome,card ] &&
    ! desk_hot "$f" 2 desk-title-notes &&
    [ "$(pixel "$out/win-min.raw" $desk_w $(($1 + 4)) $(($2 + 4)))" = \
        "$(pixel "$out/win-min.raw" $desk_w $(($5 + 1)) $(($6 + 1)))" ] ||
    fail "win-minimize: minimized Notes is $(desk "$f" 2 notes state), still painted or hit"
[ "$(desk "$f" 3 notes state)" = open ] && [ "$(desk "$f" 3 desktop active)" = notes ] &&
    [ "$(desk "$f" 3 notes frame)" = "$(desk "$f" 1 notes frame)" ] &&
    [ "$(desk "$f" 3 welcome state)" = open ] ||
    fail "win-minimize: REOPEN left Notes $(desk "$f" 3 notes state) at $(desk "$f" 3 notes frame), active $(desk "$f" 3 desktop active)"

# win-close: close removes Clock and the Card (state, paint order and title
# hotspots); Mail and Welcome offer no close; REOPEN returns both in front,
# at their default frames. Catches a close that only hides and closed
# windows lost for good.
f=$out/win-close.txt
show win-close --page 6 --drag desk-title-clock @-40,30 --click desk-close-clock --receipt \
    --click desk-close-card --receipt --click desk-reopen --receipt || fail "win-close did not run"
[ "$(desk "$f" 1 clock state)" = closed ] && [ "$(desk "$f" 2 card state)" = closed ] &&
    [ "$(desk "$f" 2 desktop z)" = notes,mail,welcome ] &&
    ! desk_hot "$f" 2 desk-title-clock && ! desk_hot "$f" 2 desk-title-card ||
    fail "win-close: Clock $(desk "$f" 1 clock state) and Card $(desk "$f" 2 card state), z $(desk "$f" 2 desktop z): not removed"
[ "$(desk "$f" 3 desktop z)" = notes,mail,welcome,clock,card ] &&
    [ "$(desk "$f" 3 clock frame)" = "$(desk "$out/win-idle.txt" 1 clock frame)" ] &&
    desk_hot "$f" 3 desk-title-clock && desk_hot "$f" 3 desk-title-card ||
    fail "win-close: REOPEN left z $(desk "$f" 3 desktop z), Clock at $(desk "$f" 3 clock frame)"

# win-rescaled: a drag at scale 100, then a rescale to 200: every window is
# where a fresh scale-200 run puts it. Catches dragged frames carried across
# the scale change in the old scale's device px.
show win-fresh --size 2360x1520 --scale 200 --page 6 --receipt || fail "win-fresh did not run"
show win-rescaled --page 6 --drag desk-title-notes @60,40 --resize 2360x1520@200 --receipt ||
    fail "win-rescaled did not run"
a=$(awk '$2 == "DESK" && $3 ~ /^window=/ { print $3, $5 }' "$out/win-fresh.txt")
b=$(awk '$2 == "DESK" && $3 ~ /^window=/ { print $3, $5 }' "$out/win-rescaled.txt")
[ -n "$a" ] && [ "$a" = "$b" ] ||
    fail "win-rescaled: rescaled from 100 the frames read '$b'; fresh at 200 they read '$a'"
rm -f "$out"/win-*.raw
printf 'windows: drag, clamp, raise, minimize, close and reopen, control-less chrome PASS\n'
