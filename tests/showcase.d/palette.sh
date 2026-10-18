# shellcheck shell=sh
# The palette route (rmgui/core/style_palette.h, skin.h's asset codec) through
# the showcase host, sourced by tests/showcase.sh with its helpers (show,
# fail, receipt_has, field_of) in scope. Each check names the wrong
# implementation it catches.
#
# --palette installs a palette; --style is always asset-aware and decodes
# against it. Every receipt lists the installed style's eleven colour roles
# (ROLE <name> kind=<literal|slot|role> slot=<n> rgba=<r,g,b,a>, in enum
# order) and one PALETTE line with the number of non-literal role references.

# pal_rgb <seed> <slot>: the "r,g,b" of Base16 slot <slot> of palette <seed>
pal_rgb() {
    echo "$(( ($2 * 17 + $1 * 40) % 256 )),$(( ($2 * 29 + $1 * 70 + 5) % 256 )),$(( ($2 * 11 + $1 * 90 + 9) % 256 ))"
}
# pal_write <file> <seed> <overlay>: a palette document of sixteen distinct
# slots; with <overlay> 1 also a panel overlay that is no slot's colour
pal_write() {
    {
        printf 'schema 3\npalette {\n'
        pal_slot=0
        while [ "$pal_slot" -lt 16 ]; do
            pal_c=$(pal_rgb "$2" "$pal_slot")
            printf '    base%02x %s %s %s 255\n' "$pal_slot" "${pal_c%%,*}" \
                "$(echo "$pal_c" | cut -d, -f2)" "${pal_c##*,}"
            pal_slot=$((pal_slot + 1))
        done
        if [ "$3" = 1 ]; then
            printf '    roles {\n        panel 201 202 203 255\n    }\n'
        fi
        printf '}\n'
    } > "$1"
}
# pal_role <file> <role index 1..11> <key>: <key>= of that ROLE line
pal_role() {
    field_of "$1" ROLE "$2" "$3"
}
pal_slots_a=1
pal_slots_b=2
pal_write "$out/pal-a.kdl" "$pal_slots_a" 0
pal_write "$out/pal-b.kdl" "$pal_slots_b" 1
# role indices: background 1 panel 2 raised 3 hover 4 pressed 5 text 6
# text-muted 7 border 8 border-strong 9 accent 10 focus 11
printf 'schema 3\ncolors {\n    background base00\n    panel role-panel\n    accent base0d\n    focus role-focus\n    text 10 20 30 255\n}\n' \
    > "$out/pal-iface.kdl"
# The fixed fallback of an absent role overlay: panel is slot 1, focus slot 12.
pal_a_bg=$(pal_rgb "$pal_slots_a" 0),255
pal_a_panel=$(pal_rgb "$pal_slots_a" 1),255
pal_a_accent=$(pal_rgb "$pal_slots_a" 13),255
pal_a_focus=$(pal_rgb "$pal_slots_a" 12),255
pal_b_bg=$(pal_rgb "$pal_slots_b" 0),255
pal_b_slot_panel=$(pal_rgb "$pal_slots_b" 1),255
pal_b_accent=$(pal_rgb "$pal_slots_b" 13),255
pal_b_focus=$(pal_rgb "$pal_slots_b" 12),255
[ "$pal_a_bg" != "$pal_b_bg" ] && [ "$pal_b_slot_panel" != 201,202,203,255 ] ||
    fail "palette: the two fixture palettes do not differ where the gate needs them to"

# pal-none: no palette, no document: every role is a literal and none is
# bound. Catches a palette applied by default, or a host that marks the
# builtin declaration's roles as bound.
show pal-none --receipt || fail "pal-none did not run"
f=$out/pal-none.txt
receipt_has "$f" 1 '^rmgui-showcase: PALETTE active=0 refs=0 skins=0 ' ||
    fail "pal-none: the builtin declaration reports a palette or bound roles"
pal_i=1
while [ "$pal_i" -le 11 ]; do
    [ "$(pal_role "$f" "$pal_i" kind)" = literal ] ||
        fail "pal-none: role $pal_i is not a literal ($(pal_role "$f" "$pal_i" kind))"
    pal_i=$((pal_i + 1))
done

# pal-swap: one interface document, `background base00; panel role-panel;
# accent base0d; focus role-focus`, decoded against two palettes. Explicit
# baseNN must read its slot, role-* its overlay or, with none, its fixed
# fallback slot; the literal stays; the two palettes give different colours
# and identical identities. Catches an overlay that overrides an explicit
# baseNN (B's panel overlay shows in `background` or `accent`), a role-* that
# ignores a present overlay (B's panel reads its slot 1) or that reads an
# absent overlay as black, a slot index off by one, and refs erased to RGBA
# (the identities differ between runs or the colours do not follow the palette).
show pal-a --palette "$out/pal-a.kdl" --style "$out/pal-iface.kdl" --receipt ||
    fail "pal-swap: palette A did not decode the interface document"
show pal-b --palette "$out/pal-b.kdl" --style "$out/pal-iface.kdl" --receipt ||
    fail "pal-swap: palette B did not decode the interface document"
for pal_run in a b; do
    f=$out/pal-$pal_run.txt
    receipt_has "$f" 1 '^rmgui-showcase: PALETTE active=1 refs=4 skins=0 ' ||
        fail "pal-swap: palette $pal_run: expected four bound roles and no skins ($(grep '^rmgui-showcase: PALETTE ' "$f"))"
    [ "$(pal_role "$f" 1 kind)" = slot ] && [ "$(pal_role "$f" 1 slot)" = 0 ] &&
        [ "$(pal_role "$f" 2 kind)" = role ] &&
        [ "$(pal_role "$f" 10 kind)" = slot ] && [ "$(pal_role "$f" 10 slot)" = 13 ] &&
        [ "$(pal_role "$f" 11 kind)" = role ] &&
        [ "$(pal_role "$f" 6 kind)" = literal ] && [ "$(pal_role "$f" 6 rgba)" = 10,20,30,255 ] ||
        fail "pal-swap: palette $pal_run: a reference kind or slot changed identity ($(grep '^rmgui-showcase: ROLE ' "$f" | tr '\n' '|'))"
done
[ "$(pal_role "$out/pal-a.txt" 1 rgba)" = "$pal_a_bg" ] &&
    [ "$(pal_role "$out/pal-a.txt" 2 rgba)" = "$pal_a_panel" ] &&
    [ "$(pal_role "$out/pal-a.txt" 10 rgba)" = "$pal_a_accent" ] &&
    [ "$(pal_role "$out/pal-a.txt" 11 rgba)" = "$pal_a_focus" ] ||
    fail "pal-swap: palette A (no overlays) did not give slot 0, the panel fallback slot 1, slot 13 and the focus fallback slot 12"
[ "$(pal_role "$out/pal-b.txt" 1 rgba)" = "$pal_b_bg" ] &&
    [ "$(pal_role "$out/pal-b.txt" 2 rgba)" = 201,202,203,255 ] &&
    [ "$(pal_role "$out/pal-b.txt" 10 rgba)" = "$pal_b_accent" ] &&
    [ "$(pal_role "$out/pal-b.txt" 11 rgba)" = "$pal_b_focus" ] ||
    fail "pal-swap: palette B gave panel $(pal_role "$out/pal-b.txt" 2 rgba), not its overlay 201,202,203,255, or an explicit baseNN left its slot"

# A replacement in the same running host must re-evaluate retained references,
# not merely decode a second interface against the new palette.
show pal-live-swap --palette "$out/pal-a.kdl" --style "$out/pal-iface.kdl" \
    --receipt --palette "$out/pal-b.kdl" --receipt ||
    fail "pal-live-swap: replacing a bound palette did not run"
receipt_has "$out/pal-live-swap.txt" 2 "^rmgui-showcase: ROLE background kind=slot slot=0 rgba=$pal_b_bg " &&
    receipt_has "$out/pal-live-swap.txt" 2 '^rmgui-showcase: ROLE panel kind=role slot=0 rgba=201,202,203,255 ' &&
    receipt_has "$out/pal-live-swap.txt" 2 "^rmgui-showcase: ROLE accent kind=slot slot=13 rgba=$pal_b_accent " ||
    fail "pal-live-swap: retained slot/role bindings did not follow the replacement"

# pal-export: the export of an asset-aware declaration keeps slot and role
# identities and the literal, begins schema 3, and decoded against the SAME
# palette reproduces every role; against the OTHER palette it keeps the
# identities and changes the colours. Catches an exporter that writes plain
# RGBA (the roles then no longer follow palette B) or drops the role-* spelling.
show pal-export --palette "$out/pal-a.kdl" --style "$out/pal-iface.kdl" --export \
    --export-text "$out/pal-export.kdl" --receipt || fail "pal-export did not run"
bytes=$(sed -n 's/^rmgui-showcase: export serial=[0-9]* ok=1 bytes=\([0-9]*\) .*/\1/p' "$out/pal-export.txt")
[ -n "$bytes" ] && [ "$bytes" -eq "$(wc -c < "$out/pal-export.kdl")" ] ||
    fail "pal-export: the export did not verify or did not write its bytes"
[ "$(sed -n '1p' "$out/pal-export.kdl")" = 'schema 3' ] &&
    grep -q '^ *background base00$' "$out/pal-export.kdl" &&
    grep -q '^ *panel role-panel$' "$out/pal-export.kdl" &&
    grep -q '^ *accent base0d$' "$out/pal-export.kdl" &&
    grep -q '^ *focus role-focus$' "$out/pal-export.kdl" &&
    grep -q '^ *text 10 20 30 255$' "$out/pal-export.kdl" ||
    fail "pal-export: the export lost a slot or role spelling, the literal, or does not start schema 3"
show pal-again --palette "$out/pal-a.kdl" --style "$out/pal-export.kdl" --receipt ||
    fail "pal-export: the export did not decode against its own palette"
show pal-other --palette "$out/pal-b.kdl" --style "$out/pal-export.kdl" --receipt ||
    fail "pal-export: the export did not decode against the other palette"
[ "$(grep '^rmgui-showcase: ROLE ' "$out/pal-a.txt")" = "$(grep '^rmgui-showcase: ROLE ' "$out/pal-again.txt")" ] ||
    fail "pal-export: decoding the export against its palette did not reproduce the roles"
[ "$(grep '^rmgui-showcase: ROLE ' "$out/pal-b.txt")" = "$(grep '^rmgui-showcase: ROLE ' "$out/pal-other.txt")" ] ||
    fail "pal-export: decoding the export against the other palette did not give that palette's roles"

# pal-edit: a literal edit of a root colour clears its palette reference and
# leaves the rest bound; the edited role is a literal with only the edited
# channel changed. Catches an edit that keeps the ref (the role still reads
# its slot) or that clears every ref.
set -- --palette "$out/pal-a.kdl" --style "$out/pal-iface.kdl" --click settings
show pal-open "$@" --receipt || fail "pal-edit: Settings did not open"
pal_groups=$(field_of "$out/pal-open.txt" PLAY 1 groups)
[ -n "$pal_groups" ] || fail "pal-edit: no Settings group count"
pal_g=0
while [ "$pal_g" -lt "$pal_groups" ]; do
    set -- "$@" --group "$pal_g" --receipt
    pal_g=$((pal_g + 1))
done
show pal-census "$@" || fail "pal-edit: the Settings tabs did not open"
pal_found=$(awk '
    /^rmgui-showcase: target=/ { ++r }
    /^rmgui-showcase: VAR index=[0-9]+ field=colors\.background / {
        split($3, a, "="); print r - 1, a[2]; exit
    }' "$out/pal-census.txt")
[ -n "$pal_found" ] || fail "pal-edit: no Settings tab lists colors.background"
# shellcheck disable=SC2086
set -- $pal_found
pal_r=$(echo "$pal_a_bg" | cut -d, -f1)
pal_new=$(( (pal_r + 100) % 256 ))
show pal-edit --palette "$out/pal-a.kdl" --style "$out/pal-iface.kdl" --click settings \
    --group "$1" --var "$2,0,$pal_new" --receipt || fail "pal-edit: the edit did not run"
f=$out/pal-edit.txt
receipt_has "$f" 1 '^rmgui-showcase: PALETTE active=1 refs=3 skins=0 ' &&
    [ "$(pal_role "$f" 1 kind)" = literal ] &&
    [ "$(pal_role "$f" 1 rgba)" = "$pal_new,$(echo "$pal_a_bg" | cut -d, -f2-)" ] &&
    [ "$(pal_role "$f" 2 kind)" = role ] && [ "$(pal_role "$f" 10 kind)" = slot ] ||
    fail "pal-edit: editing colors.background did not turn exactly that role into a literal ($(grep -E '^rmgui-showcase: (PALETTE|ROLE background) ' "$f" | tr '\n' '|'))"

# pal-refuse: a palette or document the codec refuses ends the run with a
# diagnostic and changes nothing: a palette with one slot missing, a schema-2
# document spelling a slot, and a palette document given as the style. Catches
# a host that installs a half-decoded palette or erases refs it cannot keep.
printf 'schema 3\npalette {\n    base00 1 2 3 255\n}\n' > "$out/pal-short.kdl"
printf 'schema 2\ncolors {\n    background base00\n}\n' > "$out/pal-v2slot.kdl"
for pal_bad in "--palette $out/pal-short.kdl" "--style $out/pal-v2slot.kdl" \
    "--style $out/pal-a.kdl"; do
    pal_rc=0
    # shellcheck disable=SC2086
    $runner $pal_bad --receipt > "$out/pal-refused.txt" 2> "$out/pal-refused.err" || pal_rc=$?
    [ "$pal_rc" = 1 ] && [ -s "$out/pal-refused.err" ] ||
        fail "pal-refuse: '$pal_bad' exited $pal_rc with diagnostic '$(cat "$out/pal-refused.err")'"
done
rm -f "$out"/pal-*.raw
printf 'palette: slots, roles, overlays, swap, export, edit and refusals PASS\n'
