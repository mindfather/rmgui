# shellcheck shell=sh
sk_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=SKINS .*/\1/p' "$out/receipt-boot.txt")
[ -n "$sk_page" ] || fail "skins: no SKINS page"
show x-skins --page "$sk_page" --receipt --click skins-palette --receipt \
    --click skins-palette --receipt || fail "skins: palette interaction"
sk_file=$out/x-skins.txt
receipt_has "$sk_file" 1 '^rmgui-showcase: HOT hotspot=skins-palette .*palette=0 bound=1 entries=35' ||
    fail "skins: synthetic sheets were not bound"
receipt_has "$sk_file" 2 '^rmgui-showcase: HOT hotspot=skins-palette .*palette=1 bound=1 entries=35' ||
    fail "skins: palette swap did not activate"
receipt_has "$sk_file" 3 '^rmgui-showcase: HOT hotspot=skins-palette .*palette=0 bound=1 entries=35' ||
    fail "skins: palette swap did not restore"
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
    RMGUI_SKIN_NINE_PATCH RMGUI_SKIN_TILE RMGUI_SKIN_TINT_NONE \
    RMGUI_SKIN_TINT_LITERAL RMGUI_SKIN_TINT_ROLE; do
    grep -Eq "^rmgui-showcase: EXHIBIT name=$sk_id pages=.*SKINS" "$sk_file" ||
        fail "skins: missing real exhibit $sk_id"
done
printf 'skins: bound synthetic sheets, palette swap, exact-state fallbacks and complete decoded target/part atlas PASS\n'
