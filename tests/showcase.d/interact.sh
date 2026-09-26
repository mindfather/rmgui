# interact.sh — focus follows the click, and the CONTEXT_MENU page's menu is
# a real context menu. Sourced by tests/showcase.sh with its helpers.
#
# Wrong implementations these catch:
#   x-unfocus-N   a click that completes on no focusable node leaves the
#                 focus where it was (SPACE then still toggles the Settings
#                 button it left: open=1), or a click on a second focusable
#                 node (the page's own tab) leaves the focus on the first
#                 (SPACE then toggles the Settings button: open=1);
#   x-unlive-N    the live element keeps FOCUSED after a click on empty space;
#   x-unsettle    a click on the Settings window's empty content or on its
#                 title bar keeps the window's focus (focus=1);
#   x-context     the menu opens anywhere but the pointer, escapes the surface
#                 near its edge, opens off the page body or through the
#                 Settings window, or does not close (and dock) on Escape, an
#                 outside click or a pick; or the focus it takes is not
#                 handed back when it closes from the keyboard or a pick;
#   x-context-disabled  a popped DISABLED menu, which reports no CANCEL,
#                 stays open on Escape or a click outside.

# live_rect <file> <n>: X,Y,W,H of the live specimen in the n-th receipt
live_rect() {
    sed -n 's/^rmgui-showcase: SPEC .* rect=\([0-9,-]*\) .*live=1.*/\1/p' "$1" |
        sed -n "$2p"
}
# hot_rect <file> <kind>: X Y W H of the first HOT line of <kind>
hot_rect() {
    sed -n "s/^rmgui-showcase: HOT hotspot=$2 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" \
        "$1" | head -n 1
}

# ---------------------------------------------------- focus on click-off
for page in $(seq 0 $((pages - 1))); do
    k=$(awk -v page="$page" '
        /^rmgui-showcase: HOT hotspot=page-tab / {
            if ($0 ~ (" page=" page " ")) { print n + 0; exit }
            ++n
        }' "$out/receipt-$page.txt")
    [ -n "$k" ] || fail "x-unfocus: page $page publishes no page tab of its own"
    # Two clicks on the Settings button leave it focused and the window shut
    # (SPACE opens it: the control); SPACE shuts it again, and then a click on
    # the page's own tab, and a click on empty space, each take the focus
    # off the button.
    f=$out/x-unfocus-$page.txt
    show "x-unfocus-$page" --page "$page" --click settings --click settings \
        --key space --receipt --key space --click "page:$k" --key space --receipt \
        --click settings --click settings --click 2,2 --key space --receipt ||
        fail "x-unfocus did not run on page $page"
    [ "$(field_of "$f" SETTINGS 1 open)" = 1 ] ||
        fail "x-unfocus: page $page: a click did not focus the Settings button"
    [ "$(field_of "$f" SETTINGS 2 open)" = 0 ] ||
        fail "x-unfocus: page $page: a click on the page tab left the Settings button focused"
    [ "$(field_of "$f" SETTINGS 3 open)" = 0 ] ||
        fail "x-unfocus: page $page: a click on empty space left the Settings button focused"
done

for page in $class_pages; do
    f=$out/x-unlive-$page.txt
    show "x-unlive-$page" --page "$page" --click live --receipt --click 2,2 \
        --receipt || fail "x-unlive did not run on page $page"
    label=$(sed -n 's/^rmgui-showcase: LIVE .* label=\([A-Z_]*\) .*/\1/p' "$f" | head -n 1)
    # An open dropdown's popup scope holds the focus, so its click is not
    # the control.
    if [ "$label" != DROPDOWN ]; then
        receipt_has "$f" 1 '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' &&
            receipt_has "$f" 2 '^rmgui-showcase: INPUT event=FOCUS_OUT ' ||
            fail "x-unlive: page $page ($label): a click did not focus the live element, or the click-off sent it no FOCUS_OUT"
    fi
    ! receipt_has "$f" 2 '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' ||
        fail "x-unlive: page $page ($label): the live element kept FOCUSED after a click on empty space"
done

# The Settings window: its group tab takes the focus; a click on the
# content's empty corner, or on the title bar, clears it.
set -- $(hot_rect "$out/settings-0.txt" settings-content)
[ "$#" = 4 ] || fail "x-unsettle: the Settings window publishes no settings-content"
f=$out/x-unsettle.txt
show x-unsettle --page 0 --click settings --click group-tab --receipt \
    --click "$(($1 + 2)),$(($2 + $4 - 3))" --receipt --click group-tab --receipt \
    --click settings-part --receipt || fail "x-unsettle did not run"
[ "$(field_of "$f" SETTINGS 1 focus)" = 1 ] && [ "$(field_of "$f" SETTINGS 2 focus)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS 3 focus)" = 1 ] && [ "$(field_of "$f" SETTINGS 4 focus)" = 0 ] ||
    fail "x-unsettle: Settings focus read $(field_of "$f" SETTINGS 1 focus) $(field_of "$f" SETTINGS 2 focus) $(field_of "$f" SETTINGS 3 focus) $(field_of "$f" SETTINGS 4 focus), expected 1 0 1 0"

# ------------------------------------------- the CONTEXT_MENU page's menu
menu_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=CONTEXT_MENU .*/\1/p' \
    "$out/receipt-boot.txt")
[ -n "$menu_page" ] || fail "x-context: no CONTEXT_MENU page"
f=$out/receipt-$menu_page.txt
sheet=$(sed -n 's/^rmgui-showcase: LAYOUT .* sheet=\([0-9,]*\) .*/\1/p' "$f")
surface=$(sed -n 's/^rmgui-showcase: LAYOUT size=\([0-9x]*\) .*/\1/p' "$f")
IFS=, read -r sx sy sw sh <<EOF
$sheet
EOF
IFS=x read -r surface_w surface_h <<EOF
$surface
EOF
px=$((sx + sw / 2))
py=$((sy + sh / 2))
qx=$((sx + sw - 3))
qy=$((sy + sh - 3))
set -- $(center_of "$f" "hotspot=page-tab page=$menu_page")
[ "$#" = 2 ] || fail "x-context: page $menu_page publishes no page tab"
tx=$1
ty=$2
set -- $(center_of "$out/settings-$menu_page.txt" 'hotspot=settings-content')
[ "$#" = 2 ] || fail "x-context: page $menu_page publishes no settings-content"
f=$out/x-context.txt
show x-context --page "$menu_page" --click live --receipt \
    --context "$px,$py" --receipt \
    --key down --key down --key enter --receipt \
    --context "$qx,$qy" --receipt \
    --key escape --receipt \
    --context "$px,$py" --click 2,2 --receipt \
    --context "$px,$py" --click menu-action:3 --receipt \
    --context "$tx,$ty" --receipt \
    --click settings --context "$1,$2" --receipt || fail "x-context did not run"
docked=$(live_rect "$f" 1)
[ -n "$docked" ] || fail "x-context: no live menu"
case "$(live_rect "$f" 2)" in
"$px,$py,"*) ;;
*) fail "x-context: a right click at $px,$py opened the menu at $(live_rect "$f" 2)" ;;
esac
receipt_has "$f" 2 '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' &&
    receipt_has "$f" 2 "^rmgui-showcase: EMIT n=0 event=open value=at=$px,$py\$" ||
    fail "x-context: the opened menu did not take the focus or emit its opening"
[ "$(live_rect "$f" 3)" = "$docked" ] &&
    receipt_has "$f" 3 '^rmgui-showcase: INPUT event=KEY key=ENTER .*target=CONTEXT_MENU result=ACTION value=1$' &&
    receipt_has "$f" 3 '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' ||
    fail "x-context: Down, Down, Enter did not pick Copy, dock the menu and hand the focus back to the docked menu"
IFS=, read -r mx my mw mh <<EOF
$(live_rect "$f" 4)
EOF
[ "$mx" -ge 0 ] && [ "$my" -ge 0 ] && [ $((mx + mw)) -le "$surface_w" ] &&
    [ $((my + mh)) -le "$surface_h" ] && [ "$mx,$my" != "$qx,$qy" ] ||
    fail "x-context: a right click at $qx,$qy placed the menu at $(live_rect "$f" 4), not kept inside ${surface_w}x$surface_h"
[ "$(live_rect "$f" 5)" = "$docked" ] &&
    receipt_has "$f" 5 '^rmgui-showcase: INPUT event=KEY key=ESCAPE .*result=CANCEL' ||
    fail "x-context: Escape did not close the menu"
[ "$(live_rect "$f" 6)" = "$docked" ] &&
    ! receipt_has "$f" 6 '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' ||
    fail "x-context: a click outside did not close the menu, or left it focused"
[ "$(live_rect "$f" 7)" = "$docked" ] &&
    receipt_has "$f" 7 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=CONTEXT_MENU result=ACTION value=3$' ||
    fail "x-context: a click on Select all did not pick it and close the menu"
[ "$(live_rect "$f" 8)" = "$docked" ] && [ "$(live_rect "$f" 9)" = "$docked" ] ||
    fail "x-context: a right click on the top bar or through the Settings window opened the menu"

# A DISABLED menu picks nothing and reports no CANCEL, yet popped it still
# opens at the pointer and closes on Escape and on a click outside.
f=$out/x-context-disabled.txt
show x-context-disabled --page "$menu_page" --click toggle \
    --context "$px,$py" --receipt --key escape --receipt \
    --context "$px,$py" --click 2,2 --receipt || fail "x-context-disabled did not run"
case "$(live_rect "$f" 1)" in
"$px,$py,"*) ;;
*) fail "x-context-disabled: a right click at $px,$py opened the DISABLED menu at $(live_rect "$f" 1)" ;;
esac
[ "$(live_rect "$f" 2)" = "$docked" ] && [ "$(live_rect "$f" 3)" = "$docked" ] ||
    fail "x-context-disabled: Escape or a click outside did not close the DISABLED menu"

# At scale 200 the menu opens at the device-px pointer it was asked at.
f=$out/x-context-200.txt
show x-context-200 --size 2360x1520 --scale 200 --page "$menu_page" \
    --context "$((px * 2)),$((py * 2))" --receipt || fail "x-context-200 did not run"
case "$(live_rect "$f" 1)" in
"$((px * 2)),$((py * 2)),"*) ;;
*) fail "x-context-200: a right click at $((px * 2)),$((py * 2)) opened the menu at $(live_rect "$f" 1)" ;;
esac
