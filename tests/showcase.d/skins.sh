# shellcheck shell=sh
sk_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=SKINS .*/\1/p' "$out/receipt-boot.txt")
[ -n "$sk_page" ] || fail "skins: no SKINS page"
# One declaration set of 55 parts at tiers 100, 150 and 200.
sk_entries=165
show x-skins --page "$sk_page" --receipt --click skins-palette --receipt \
    --click skins-palette --receipt || fail "skins: palette interaction"
sk_file=$out/x-skins.txt
receipt_has "$sk_file" 1 "^rmgui-showcase: HOT hotspot=skins-palette .*palette=0 bound=1 entries=$sk_entries\"" ||
    fail "skins: generated sheets were not bound"
receipt_has "$sk_file" 2 "^rmgui-showcase: HOT hotspot=skins-palette .*palette=1 bound=1 entries=$sk_entries\"" ||
    fail "skins: palette swap did not activate"
receipt_has "$sk_file" 3 "^rmgui-showcase: HOT hotspot=skins-palette .*palette=0 bound=1 entries=$sk_entries\"" ||
    fail "skins: palette swap did not restore"
# The page's binding is its own: the host's declaration set and binding stay empty.
for sk_n in 1 2 3; do
    receipt_has "$sk_file" "$sk_n" '^rmgui-showcase: PALETTE active=0 refs=0 skins=0 bound=0' ||
        fail "skins: receipt $sk_n shows the page's skins in the host's declaration"
done
for sk_id in rmgui_skin_bind rmgui_skin_paint rmgui_style_resolve_with_skins \
    RMGUI_SKIN_NAME_CAP RMGUI_SKIN_MAX_ENTRIES \
    RMGUI_SKIN_TARGET_BUTTON RMGUI_SKIN_TARGET_DROPDOWN RMGUI_SKIN_TARGET_SLIDER \
    RMGUI_SKIN_TARGET_CHOICE RMGUI_SKIN_TARGET_LIST_ROW RMGUI_SKIN_TARGET_TEXT_FIELD \
    RMGUI_SKIN_TARGET_TAB RMGUI_SKIN_TARGET_WINDOW RMGUI_SKIN_TARGET_CONTEXT_MENU \
    RMGUI_SKIN_TARGET_PROGRESS RMGUI_SKIN_TARGET_SCROLLBAR RMGUI_SKIN_TARGET_PANEL \
    RMGUI_SKIN_TARGET_BACKDROP \
    RMGUI_SKIN_PART_FACE RMGUI_SKIN_PART_BODY RMGUI_SKIN_PART_CARD RMGUI_SKIN_PART_TITLE \
    RMGUI_SKIN_PART_TRACK RMGUI_SKIN_PART_FILL RMGUI_SKIN_PART_THUMB RMGUI_SKIN_PART_INDICATOR \
    RMGUI_SKIN_PART_DECREMENT RMGUI_SKIN_PART_INCREMENT RMGUI_SKIN_PART_CLOSE \
    RMGUI_SKIN_PART_MINIMIZE RMGUI_SKIN_PART_MAXIMIZE RMGUI_SKIN_PART_RESTORE \
    RMGUI_SKIN_PART_CLOSE_GLYPH RMGUI_SKIN_PART_MINIMIZE_GLYPH \
    RMGUI_SKIN_PART_MAXIMIZE_GLYPH RMGUI_SKIN_PART_RESTORE_GLYPH RMGUI_SKIN_PART_STRIPES \
    RMGUI_SKIN_PART_TOOLBAR RMGUI_SKIN_PART_STATUS \
    RMGUI_SKIN_PART_TAB_SEGMENT_FIRST RMGUI_SKIN_PART_TAB_SEGMENT_LAST \
    RMGUI_SKIN_NINE_PATCH RMGUI_SKIN_TILE RMGUI_SKIN_TINT_NONE \
    RMGUI_SKIN_TINT_LITERAL RMGUI_SKIN_TINT_ROLE; do
    grep -Eq "^rmgui-showcase: EXHIBIT name=$sk_id pages=.*SKINS" "$sk_file" ||
        fail "skins: missing real exhibit $sk_id"
done

# The look switch: look 0 / palette 0, palette 1, look 1 / palette 1, palette 0.
# A tall sheet keeps every sample on screen. The button face is untinted art, the
# progress fill is accent-tinted art; the plain side is painted with no skin set.
sk_look=$out/x-skins-look.txt
show x-skins-look --size 1180x1500 --page "$sk_page" --sheet "$out/sk-0.raw" --receipt \
    --click skins-palette --sheet "$out/sk-1.raw" --receipt \
    --click skins-theme --sheet "$out/sk-2.raw" --receipt \
    --click skins-palette --sheet "$out/sk-3.raw" --receipt || fail "skins: look interaction"
receipt_has "$sk_look" 1 "^rmgui-showcase: HOT hotspot=skins-theme .*theme=0 look=cool-blue bound=1 entries=$sk_entries\"" &&
    receipt_has "$sk_look" 3 "^rmgui-showcase: HOT hotspot=skins-theme .*theme=1 look=warm-metal bound=1 entries=$sk_entries\"" &&
    receipt_has "$sk_look" 3 "^rmgui-showcase: HOT hotspot=skins-palette .*palette=1 bound=1 entries=$sk_entries\"" ||
    fail "skins: the theme switch did not select the warm look"
sk_width=$(sed -n 's/^rmgui-showcase: target=[a-z-]* size=\([0-9]*\)x.*/\1/p' "$sk_look" | head -n 1)
# sk_sample <side> <part> <sheet>: "R G B" at the centre of the sample hotspot
# of that side and part, in sheet <sheet>
sk_sample() {
    # shellcheck disable=SC2046
    set -- "$1" "$2" "$3" $(center_of "$sk_look" "hotspot=skins-sample page=$sk_page label=\"side=$1 part=$2\"")
    [ "$#" = 5 ] || return 1
    pixel "$out/sk-$3.raw" "$sk_width" "$4" "$5"
}
sk_pb0=$(sk_sample plain button 0) && sk_pf0=$(sk_sample plain fill 0) &&
    sk_sb0=$(sk_sample skinned button 0) && sk_sf0=$(sk_sample skinned fill 0) &&
    sk_pb1=$(sk_sample plain button 1) && sk_pf1=$(sk_sample plain fill 1) &&
    sk_sb1=$(sk_sample skinned button 1) && sk_sf1=$(sk_sample skinned fill 1) &&
    sk_pb2=$(sk_sample plain button 2) && sk_pf2=$(sk_sample plain fill 2) &&
    sk_sb2=$(sk_sample skinned button 2) && sk_sf2=$(sk_sample skinned fill 2) &&
    sk_sb3=$(sk_sample skinned button 3) && sk_sf3=$(sk_sample skinned fill 3) ||
    fail "skins: a sample hotspot is missing or off the sheet"
[ "$sk_sb0" != "$sk_pb0" ] && [ "$sk_sf0" != "$sk_pf0" ] ||
    fail "skins: the skinned side paints the plain side's button face or progress fill"
[ "$sk_sf1" != "$sk_sf0" ] && [ "$sk_sb1" = "$sk_sb0" ] &&
    [ "$sk_pf1" = "$sk_pf0" ] && [ "$sk_pb1" = "$sk_pb0" ] ||
    fail "skins: the palette swap must retint the progress fill alone, over the same button art"
[ "$sk_sb2" != "$sk_sb1" ] && [ "$sk_sf2" != "$sk_sf1" ] &&
    [ "$sk_pb2" = "$sk_pb1" ] && [ "$sk_pf2" = "$sk_pf1" ] ||
    fail "skins: the look switch must repaint the skinned side's art and leave the plain side alone"
[ "$sk_sf3" != "$sk_sf2" ] && [ "$sk_sb3" = "$sk_sb2" ] ||
    fail "skins: the palette swap under the warm look must retint the fill over unchanged art"
rm -f "$out"/sk-?.raw

# The chrome around the page paints with the host's own declaration: the
# selected ELEMENTS bank tab and the Settings title bar are the same pixels
# beside the SKINS page as beside the BUTTON page.
sk_chrome_a=$out/x-skins-chrome-a.txt
sk_chrome_b=$out/x-skins-chrome-b.txt
show x-skins-chrome-a --page 0 --click settings --receipt --sheet "$out/sk-chrome-a.raw" ||
    fail "skins: chrome reference did not run"
show x-skins-chrome-b --page "$sk_page" --click settings --receipt --sheet "$out/sk-chrome-b.raw" ||
    fail "skins: chrome beside SKINS did not run"
sk_rect() {
    sed -n "s/^rmgui-showcase: HOT $2 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p" "$1" |
        head -n 1
}
sk_tab=$(sk_rect "$sk_chrome_a" 'hotspot=bank-tab page=0')
[ -n "$sk_tab" ] && [ "$sk_tab" = "$(sk_rect "$sk_chrome_b" 'hotspot=bank-tab page=0')" ] ||
    fail "skins: the ELEMENTS bank tab moved beside the SKINS page"
sk_settings=$(field_of "$sk_chrome_a" SETTINGS 1 frame)
[ -n "$sk_settings" ] && [ "$sk_settings" = "$(field_of "$sk_chrome_b" SETTINGS 1 frame)" ] ||
    fail "skins: the Settings frame moved beside the SKINS page"
sk_width_a=$(sed -n 's/^rmgui-showcase: target=[a-z-]* size=\([0-9]*\)x.*/\1/p' "$sk_chrome_a" | head -n 1)
sk_width_b=$(sed -n 's/^rmgui-showcase: target=[a-z-]* size=\([0-9]*\)x.*/\1/p' "$sk_chrome_b" | head -n 1)
# shellcheck disable=SC2046
set -- $sk_tab
sk_tab_x=$(($1 + 3)) sk_tab_y=$(($2 + $4 / 2))
[ "$(pixel "$out/sk-chrome-a.raw" "$sk_width_a" "$sk_tab_x" "$sk_tab_y")" = \
    "$(pixel "$out/sk-chrome-b.raw" "$sk_width_b" "$sk_tab_x" "$sk_tab_y")" ] ||
    fail "skins: the selected ELEMENTS bank tab is painted with the page's skins beside the SKINS page"
# shellcheck disable=SC2046
set -- $(printf '%s' "$sk_settings" | tr ',' ' ')
sk_title_x=$(($1 + 8)) sk_title_y=$(($2 + 8))
[ "$(pixel "$out/sk-chrome-a.raw" "$sk_width_a" "$sk_title_x" "$sk_title_y")" = \
    "$(pixel "$out/sk-chrome-b.raw" "$sk_width_b" "$sk_title_x" "$sk_title_y")" ] ||
    fail "skins: the Settings title bar is painted with the page's skins beside the SKINS page"
rm -f "$out"/sk-chrome-?.raw
printf 'skins: page-local bindings, look and palette switch, tinted and untinted art, unskinned chrome and the complete decoded target/part atlas PASS\n'
