# shellcheck shell=sh
# Standalone shell receipts need neither the library-surface census nor the
# preceding showcase gates: skins.sh --shell-oracle [tiger|vista|both] OUT RUNNER...
if [ "${1:-}" = --shell-oracle ]; then
    set -eu
    shift
    sk_shell_platform=both
    case "${1:-}" in tiger|vista|both) sk_shell_platform=$1; shift;; esac
    [ "$#" -ge 2 ] || {
        echo "usage: skins.sh --shell-oracle [tiger|vista|both] OUT RUNNER..." >&2
        exit 2
    }
    out=$1
    shift
    runner=$*
    mkdir -p "$out"
    SKIN_SHELL_ORACLE_ONLY=1
    fail() { echo "skins: FAIL ($*)" >&2; exit 1; }
    show() {
        name=$1
        shift
        # shellcheck disable=SC2086
        $runner "$@" > "$out/$name.txt"
    }
    show receipt-boot --receipt || fail "RECEIPT-SOURCE: boot"
fi
if [ "${SKIN_SHELL_ORACLE_ONLY:-0}" != 1 ]; then
sk_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=SKINS .*/\1/p' "$out/receipt-boot.txt")
[ -n "$sk_page" ] || fail "skins: no SKINS page"
# The page-local remix inventory is independent of the host's active skin.
sk_entries=999
show x-skins --page "$sk_page" --receipt --click skins-palette --receipt \
    --click skins-palette --receipt --click skins-palette --receipt ||
    fail "skins: palette interaction"
sk_file=$out/x-skins.txt
sk_n=1
for sk_palette in accent focus text-muted accent; do
    receipt_has "$sk_file" "$sk_n" \
        "^rmgui-showcase: HOT hotspot=skins-palette .*palette=$sk_palette skin=remix bound=1 entries=$sk_entries\"" ||
        fail "skins: named palette $sk_palette did not bind remix"
    sk_n=$((sk_n + 1))
done
# The page's binding is its own: the host's declaration set and binding stay empty.
for sk_n in 1 2 3 4; do
    receipt_has "$sk_file" "$sk_n" '^rmgui-showcase: PALETTE active=0 refs=0 skins=0 bound=0' ||
        fail "skins: receipt $sk_n shows the page's skins in the host's declaration"
done
for sk_skin in bevel-classic flat-hairline pixel-retro experience lion remix; do
    case "$sk_skin" in lion) sk_count=1191;; experience) sk_count=1107;; *) sk_count=999;; esac
    show "x-skins-inventory-$sk_skin" --page "$sk_page" --skin "$sk_skin" --receipt ||
        fail "skins: $sk_skin inventory did not run"
    receipt_has "$out/x-skins-inventory-$sk_skin.txt" 1 \
        "^rmgui-showcase: PALETTE .* skins=$sk_count bound=1\$" ||
        fail "skins: $sk_skin inventory is not $sk_count"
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
    RMGUI_SKIN_PART_THUMB_HORIZONTAL RMGUI_SKIN_PART_TRACK_HORIZONTAL \
    RMGUI_SKIN_NINE_PATCH RMGUI_SKIN_TILE RMGUI_SKIN_TINT_NONE \
    RMGUI_SKIN_TINT_LITERAL RMGUI_SKIN_TINT_ROLE; do
    grep -Eq "^rmgui-showcase: EXHIBIT name=$sk_id pages=.*SKINS" "$sk_file" ||
        fail "skins: missing real exhibit $sk_id"
done

# Palette choices change role-derived remix art, not the plain controls.
sk_look=$out/x-skins-look.txt
show x-skins-look --size 1180x1500 --page "$sk_page" --leave \
    --sheet "$out/sk-0.raw" --receipt \
    --click skins-palette --leave --sheet "$out/sk-1.raw" --receipt \
    --click skins-palette --leave --sheet "$out/sk-2.raw" --receipt \
    --click skins-palette --leave --sheet "$out/sk-3.raw" --receipt ||
    fail "skins: named palette interaction"
sk_width=$(sed -n 's/^rmgui-showcase: target=[a-z-]* size=\([0-9]*\)x.*/\1/p' "$sk_look" | head -n 1)
sk_sample() {
    # shellcheck disable=SC2046
    set -- "$1" "$2" "$3" $(center_of "$sk_look" "hotspot=skins-sample page=$sk_page label=\"side=$1 part=$2\"")
    [ "$#" = 5 ] || return 1
    pixel "$out/sk-$3.raw" "$sk_width" "$4" "$5"
}
for sk_part in button fill; do
    sk_plain=$(sk_sample plain "$sk_part" 0) &&
        sk_art=$(sk_sample skinned "$sk_part" 0) ||
        fail "skins: missing $sk_part sample"
    [ "$sk_plain" != "$sk_art" ] ||
        fail "skins: remix $sk_part paints the plain side"
    for sk_n in 1 2 3; do
        [ "$(sk_sample plain "$sk_part" "$sk_n")" = "$sk_plain" ] ||
            fail "skins: palette selection changed plain $sk_part"
    done
    [ "$(sk_sample skinned "$sk_part" 3)" = "$sk_art" ] ||
        fail "skins: palette cycle did not restore remix $sk_part"
done
sk_fill0=$(sk_sample skinned fill 0)
sk_fill1=$(sk_sample skinned fill 1)
sk_fill2=$(sk_sample skinned fill 2)
[ "$sk_fill0" != "$sk_fill1" ] && [ "$sk_fill1" != "$sk_fill2" ] &&
    [ "$sk_fill0" != "$sk_fill2" ] ||
    fail "skins: accent/focus/text-muted palettes did not change the remix fill"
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
printf 'skins: page-local remix binding, three named role palettes, plain controls, host chrome and complete target/part census PASS\n'
fi

# RECEIPT-SOURCE: validate shell state, arranged hits and painted icon slots,
# not a reported pass/fail flag. Counterfactuals mutate those same sources.
sk_shell_field() {
    awk -v n="$2" -v row="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "DESK" && $3 == row {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
sk_shell_oracle() {
    awk -v platform="$2" '
        function field(key, i) {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        /^rmgui-showcase: target=/ { ++r }
        $2 == "DESK" && $3 ~ /^desktop=/ { area[r] = field("area"); desktop[r] = field("desktop") }
        $2 == "DESK" && $3 == "window=volume" { volume[r] = field("state") }
        $2 == "DESK" && $3 == "shell=" platform {
            ++shell[r]; opened[r] = field("menu_open")
            progress[r] = field("dock_progress_q16"); fade[r] = field("menu_progress_q16")
            moving[r] = field("animating"); dock[r] = field("dock")
            menu[r] = field("menu"); content[r] = field("menu_content")
            navigation[r] = field("menu_navigation"); bar[r] = field("taskbar")
            art[r] = field("art_generation"); skin[r] = field("skin_generation")
        }
        $2 == "DESK" && $3 ~ /^shell_hit=/ {
            id = field("shell_hit") + 0
            if (field("disabled") == "0") {
                hit[r, id] = field("rect")
                if (id >= 100 && id <= 110) ++programs[r]
            }
        }
        $2 == "SETTINGS" { settings[r] = field("open") }
        END {
            count = platform == "tiger" ? 12 : 9
            if (r != count) exit 1
            for (i = 1; i <= count; ++i) {
                if (shell[i] != 1 || art[i] == "" || skin[i] == "") exit 1
                if (art[i] != art[1] || skin[i] != skin[1]) exit 1
                if (platform == "tiger") {
                    want = i == 6 || i == 8
                    if (opened[i] != want || settings[i] != (i == 10)) exit 1
                    if (i <= 5 && area[i] != area[1]) exit 1
                } else {
                    want = i == 2 || i == 3 || i == 5
                    if (opened[i] != want || settings[i] != (i == 9)) exit 1
                    split(bar[i], b, ","); split(desktop[i], d, ",")
                    if (b[4] != 24 || b[1] != d[1] || b[3] != d[3] ||
                        b[2] + b[4] != d[2] + d[4]) exit 1
                    for (j = 20; j <= 24; ++j) {
                        if (j == 21 || j == 24) {
                            if ((i SUBSEP j) in hit) exit 1
                            continue
                        }
                        if (!((i SUBSEP j) in hit)) exit 1
                        split(hit[i, j], h, ",")
                        if (h[2] != b[2] || h[4] != 24 || h[3] < 84 || h[3] > 140) exit 1
                    }
                }
            }
            if (platform == "tiger") {
                split(desktop[1], d, ",")
                if (d[3] != 800 || d[4] != 600) exit 1
                if (progress[1] != 0 || progress[2] != 0 || progress[3] != 57344 ||
                    progress[4] != 65536 || progress[5] != 0 ||
                    moving[1] != 0 || moving[2] != 1 || moving[3] != 1 ||
                    moving[4] != 0 || moving[5] != 0) exit 1
                if ((1 SUBSEP 200) in hit || (5 SUBSEP 200) in hit ||
                    !((3 SUBSEP 200) in hit) || !((4 SUBSEP 200) in hit)) exit 1
                split(dock[1], a, ","); split(dock[3], b, ","); split(dock[4], c, ",")
                if (!(a[2] > b[2] && b[2] > c[2]) || dock[1] != dock[5]) exit 1
                if (menu[6] == "0,0,0,0" || menu[8] == "0,0,0,0" ||
                    !((6 SUBSEP 100) in hit) || !((8 SUBSEP 100) in hit) ||
                    volume[11] != "minimized" || volume[12] != "open") exit 1
            } else {
                if (fade[2] != 65536 || fade[4] != 0 || fade[5] != 65536 ||
                    fade[6] != 0 || programs[2] < 2 || programs[3] != 0 ||
                    !((2 SUBSEP 141) in hit) || volume[7] != "minimized" ||
                    volume[8] != "open") exit 1
                split(content[2], a, ","); split(navigation[2], b, ",")
                if (a[3] <= 0 || b[3] <= 0 || a[1] + a[3] > b[1]) exit 1
            }
        }' "$1"
}
sk_shell_role() {
    awk -v role="$2" '$2 == "ROLE" && $3 == role {
        for (i = 4; i <= NF; ++i)
            if ($i ~ /^rgba=/) { sub(/^rgba=/, "", $i); print $i; exit }
    }' "$1"
}
sk_shell_pixel() {
    od -An -tu1 -j $((($4 * $2 + $3) * 4)) -N4 "$1" |
        awk '{ for (i = 1; i <= NF; ++i) { printf "%s%s", sep, $i; sep = "," } } END { print "" }'
}
sk_shell_surface_points() {
    if [ "$2" = tiger ]; then
        for sk_surface_hit in 1011 1021; do
            sk_surface_rect=$(sk_shell_field "$1" 1 "shell_hit=$sk_surface_hit" rect)
            set -- "$1" "$2" $(printf '%s\n' "$sk_surface_rect" | tr ',' ' ')
            [ "$#" = 6 ] || return 1
            # Unselected row/tile upper-left: before icons, text and borders.
            printf 'background %s %s\n' "$(($3 + 2))" "$(($4 + 2))"
        done
    else
        sk_surface_log=$1
        sk_surface_rect=$(sk_shell_field "$sk_surface_log" 1 shell=vista menu_content)
        set -- $(printf '%s\n' "$sk_surface_rect" | tr ',' ' ')
        [ "$#" = 4 ] || return 1
        printf 'background %s %s\n' "$(($1 + 2))" "$(($2 + 2))"
        sk_surface_rect=$(sk_shell_field "$sk_surface_log" 1 shell_hit=141 rect)
        set -- $(printf '%s\n' "$sk_surface_rect" | tr ',' ' ')
        [ "$#" = 4 ] || return 1
        # Search's right inset is beyond the magnifier and before the border.
        printf 'background %s %s\n' "$(($1 + $3 - 3))" "$(($2 + $4 / 2))"
        sk_surface_rect=$(sk_shell_field "$sk_surface_log" 1 shell=vista menu_navigation)
        set -- $(printf '%s\n' "$sk_surface_rect" | tr ',' ' ')
        [ "$#" = 4 ] || return 1
        printf 'navigation %s %s\n' "$(($1 + 2))" "$(($2 + $4 / 2))"
    fi
}
sk_shell_surface_oracle() {
    sk_surface_receipt=$1 sk_surface_raw=$2 sk_surface_platform=$3
    sk_surface_background=$(sk_shell_role "$sk_surface_receipt" background)
    sk_surface_text=$(sk_shell_role "$sk_surface_receipt" text)
    [ -n "$sk_surface_background" ] && [ -n "$sk_surface_text" ] || return 1
    sk_shell_surface_points "$sk_surface_receipt" "$sk_surface_platform" > "$out/sk-shell-sample.points" || return 1
    sk_surface_want=2
    [ "$sk_surface_platform" != vista ] || sk_surface_want=3
    [ "$(wc -l < "$out/sk-shell-sample.points")" -eq "$sk_surface_want" ] || return 1
    while read -r sk_surface_kind sk_surface_x sk_surface_y; do
            sk_surface_pixel=$(sk_shell_pixel "$sk_surface_raw" 1180 "$sk_surface_x" "$sk_surface_y")
            if [ "$sk_surface_kind" = background ]; then
                [ "$sk_surface_pixel" = "$sk_surface_background" ] || return 1
            else
                awk -v pixel="$sk_surface_pixel" -v bg="$sk_surface_background" -v text="$sk_surface_text" '
                    function luma(c) { return 2126*c[1] + 7152*c[2] + 722*c[3] }
                    BEGIN {
                        split(pixel, p, ","); split(bg, b, ","); split(text, t, ",")
                        light = luma(b) > luma(t) ? luma(b) : luma(t)
                        exit p[4] != 255 || pixel == bg || 2*luma(p) >= light
                    }' || return 1
            fi
    done < "$out/sk-shell-sample.points"
}
sk_shell_surface_cases() {
    sk_surface_case_platform=$1
    case "$sk_surface_case_platform" in tiger) sk_surface_skin=lion;; *) sk_surface_skin=experience;; esac
    for sk_surface_scheme in default catppuccin-latte gruvbox-dark solarized-light; do
        sk_surface_name="x-shell-$sk_surface_case_platform-content-$sk_surface_scheme"
        set -- --size 1180x984 --page "$sk_shell_page" --skin "$sk_surface_skin" \
            --scheme "$sk_surface_scheme" --click desk-title-volume --leave --advance 1000
        if [ "$sk_surface_case_platform" = vista ]; then
            set -- "$@" --click shell-hit-1 --leave --advance 120
        fi
        show "$sk_surface_name" "$@" --receipt --sheet "$out/sk-shell-content.raw" ||
            fail "RECEIPT-SOURCE: $sk_surface_case_platform/$sk_surface_scheme content capture"
        sk_surface_log=$out/$sk_surface_name.txt
        sk_shell_surface_oracle "$sk_surface_log" "$out/sk-shell-content.raw" "$sk_surface_case_platform" ||
            fail "RECEIPT-SOURCE: $sk_surface_case_platform/$sk_surface_scheme content or navigation pixels"
        sk_shell_surface_points "$sk_surface_log" "$sk_surface_case_platform" > "$out/sk-shell-content.points"
        cp "$out/sk-shell-content.raw" "$out/sk-shell-content-wrong.raw"
        sk_surface_first=1
        while read -r sk_surface_kind sk_surface_x sk_surface_y; do
            if [ "$sk_surface_kind" = background ] && [ "$sk_surface_first" = 1 ]; then
                printf '\001\002\003\377' | dd of="$out/sk-shell-content-wrong.raw" bs=4 count=1 \
                    seek=$((sk_surface_y * 1180 + sk_surface_x)) conv=notrunc 2>/dev/null
                sk_surface_first=0
            fi
        done < "$out/sk-shell-content.points"
        if sk_shell_surface_oracle "$sk_surface_log" "$out/sk-shell-content-wrong.raw" "$sk_surface_case_platform"; then
            fail "RECEIPT-SOURCE: colored $sk_surface_case_platform content pixels were accepted"
        fi
        if [ "$sk_surface_case_platform" = vista ]; then
            cp "$out/sk-shell-content.raw" "$out/sk-shell-content-wrong.raw"
            while read -r sk_surface_kind sk_surface_x sk_surface_y; do
                if [ "$sk_surface_kind" = background ]; then
                    sk_surface_bg_x=$sk_surface_x sk_surface_bg_y=$sk_surface_y
                else
                    dd if="$out/sk-shell-content.raw" bs=4 count=1 \
                        skip=$((sk_surface_bg_y * 1180 + sk_surface_bg_x)) 2>/dev/null |
                        dd of="$out/sk-shell-content-wrong.raw" bs=4 count=1 \
                            seek=$((sk_surface_y * 1180 + sk_surface_x)) conv=notrunc 2>/dev/null
                fi
            done < "$out/sk-shell-content.points"
            if sk_shell_surface_oracle "$sk_surface_log" "$out/sk-shell-content-wrong.raw" vista; then
                fail "RECEIPT-SOURCE: content-colored Start navigation was accepted"
            fi
        fi
    done
    rm -f "$out"/sk-shell-content*.raw
    printf 'RECEIPT-SOURCE: %s exact scheme content and separate navigation chrome; painted counterfactuals rejected PASS\n' "$sk_surface_case_platform"
}
sk_vista_navigation_oracle() {
    awk -v scale="$2" '
        function value(key, i) {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        $2 == "DESK" && $3 == "shell=vista" {
            if (value("menu_open") != 1) bad = 1
            split(value("menu_navigation"), nav, ","); ++menus
        }
        $2 == "DESK" && $3 ~ /^shell_hit=/ {
            id = value("shell_hit") + 0
            if (id >= 120 && id <= 127) {
                if (value("disabled") != 0) bad = 1
                split(value("rect"), row, ",")
                label_h = int(16 * scale / 100)
                label_y = row[2] + int((row[4] - label_h) / 2)
                if (row[4] < int(18 * scale / 100) ||
                    label_y < row[2] || label_y + label_h > row[2] + row[4] ||
                    row[1] < nav[1] || row[1] + row[3] > nav[1] + nav[3] ||
                    row[2] < nav[2] || row[2] + row[4] > nav[2] + nav[4] ||
                    (seen && row[2] < last_bottom) || ids[id]++) bad = 1
                last_bottom = row[2] + row[4]; ++seen
            }
            if (id == 142) {
                split(value("rect"), power, ","); ++powers
            }
        }
        END {
            exit bad || menus != 1 || seen != 8 || powers != 1 ||
                last_bottom > power[2] - int(2 * scale / 100)
        }' "$1"
}
sk_shell_page=$(awk '$2 == "PAGE" {
    name = $0; sub(/^.* label=/, "", name); sub(/ [a-z0-9_]+=.*/, "", name)
    if (name != "Desktop Environment") next
    sub(/^page=/, "", $3); print $3; ++seen
} END { if (seen != 1) exit 1 }' "$out/receipt-boot.txt") ||
    fail "RECEIPT-SOURCE: no unique Desktop Environment page"
if [ "${sk_shell_platform:-both}" != vista ]; then
show x-shell-tiger-geometry --size 816x984 --page "$sk_shell_page" --skin lion \
    --leave --advance 1000 --receipt || fail "RECEIPT-SOURCE: Tiger arrange"
sk_dock=$(sk_shell_field "$out/x-shell-tiger-geometry.txt" 1 shell=tiger dock)
# The reveal point is read from the arranged hidden two-pixel Dock edge.
set -- $(printf '%s\n' "$sk_dock" | tr ',' ' ')
[ "$#" = 4 ] || fail "RECEIPT-SOURCE: missing Tiger Dock rectangle"
sk_edge="$(($1 + $3 / 2)),$2"
show x-shell-tiger --size 816x984 --page "$sk_shell_page" --skin lion \
    --leave --advance 1000 --receipt --pointer "$sk_edge" --receipt \
    --advance 90 --receipt --advance 90 --receipt --leave --advance 450 --receipt \
    --click shell-hit-12 --receipt --key escape --receipt \
    --click shell-hit-14 --receipt --key escape --receipt \
    --click shell-hit-10 --click shell-hit-105 --receipt \
    --click settings-close --click desk-title-volume --click desk-minimize-volume --advance 160 --receipt \
    --pointer "$sk_edge" --advance 180 --click shell-hit-200 --advance 160 --receipt ||
    fail "RECEIPT-SOURCE: Tiger Dock/menu/Settings/minimize sequence"
sk_shell_oracle "$out/x-shell-tiger.txt" tiger ||
    fail "RECEIPT-SOURCE: Tiger 0/90/180/leave450 or menu/window source mismatch"
for sk_wrong in dock menu; do
    awk -v wrong="$sk_wrong" '
        /^rmgui-showcase: target=/ { ++r }
        /DESK shell=tiger / && wrong == "dock" && r == 3 {
            sub(/dock_progress_q16=[0-9]+/, "dock_progress_q16=65536")
        }
        /DESK shell_hit=100 / && wrong == "menu" && r == 6 { next }
        { print }' "$out/x-shell-tiger.txt" > "$out/x-shell-tiger-wrong-$sk_wrong.txt"
    if sk_shell_oracle "$out/x-shell-tiger-wrong-$sk_wrong.txt" tiger; then
        fail "RECEIPT-SOURCE: Tiger oracle accepted wrong $sk_wrong source"
    fi
done
sk_shell_surface_cases tiger
printf 'RECEIPT-SOURCE: Tiger Dock/menu/Settings/minimize/restore sources; manufactured wrong Dock/menu sources rejected PASS\n'
fi
if [ "${sk_shell_platform:-both}" != tiger ]; then
show x-shell-vista --page "$sk_shell_page" --skin experience --leave --advance 1000 \
    --sheet "$out/sk-vista-icons.raw" --receipt \
    --click shell-hit-1 --advance 120 --receipt \
    --text zz-no-local-program --receipt --key escape --advance 120 --receipt \
    --click shell-hit-1 --advance 120 --receipt \
    --click desk-title-volume --advance 120 --receipt \
    --click desk-title-volume --click desk-minimize-volume --advance 160 --receipt \
    --click shell-hit-20 --advance 160 --receipt \
    --click shell-hit-1 --advance 120 --click shell-hit-127 --receipt ||
    fail "RECEIPT-SOURCE: Vista Start/search/Escape/clickaway/minimize/Settings sequence"
sk_shell_oracle "$out/x-shell-vista.txt" vista ||
    fail "RECEIPT-SOURCE: Vista shell source mismatch"
for sk_wrong in search taskbar restore; do
    awk -v wrong="$sk_wrong" '
        /^rmgui-showcase: target=/ { ++r }
        /DESK shell=vista / && wrong == "taskbar" && r == 1 {
            sub(/taskbar=[^ ]+/, "taskbar=8,600,1164,56")
        }
        /DESK window=volume / && wrong == "restore" && r == 8 { sub(/state=open/, "state=minimized") }
        /DESK shell_hit=141 / && wrong == "search" && r == 3 {
            print "rmgui-showcase: DESK shell_hit=100 window_id=-1 item=0 kind=1 disabled=0 rect=20,300,200,28"
        }
        { print }' "$out/x-shell-vista.txt" > "$out/x-shell-vista-wrong-$sk_wrong.txt"
    if sk_shell_oracle "$out/x-shell-vista-wrong-$sk_wrong.txt" vista; then
        fail "RECEIPT-SOURCE: Vista oracle accepted wrong $sk_wrong source"
    fi
done
sk_shell_crop() {
    sk_crop_raw=$1 sk_crop_x=$2 sk_crop_y=$3 sk_crop_out=$4
    : > "$sk_crop_out"
    sk_crop_row=0
    while [ "$sk_crop_row" -lt 16 ]; do
        dd if="$sk_crop_raw" bs=4 skip=$(((sk_crop_y + sk_crop_row) * 1180 + sk_crop_x)) \
            count=16 2>/dev/null >> "$sk_crop_out"
        sk_crop_row=$((sk_crop_row + 1))
    done
}
sk_vista_icon_oracle() {
    sk_icon_raw=$1
    sk_icon_signatures=
    for sk_id in 22 23 30 31; do
        sk_rect=$(sk_shell_field "$out/x-shell-vista.txt" 1 "shell_hit=$sk_id" rect)
        set -- $(printf '%s\n' "$sk_rect" | tr ',' ' ')
        [ "$#" = 4 ] || return 1
        case "$sk_id" in
            22|23) sk_icon_x=$(($1 + 6)) sk_icon_y=$(($2 + 4));;
            *) sk_icon_x=$1 sk_icon_y=$2;;
        esac
        sk_shell_crop "$sk_icon_raw" "$sk_icon_x" "$sk_icon_y" "$out/sk-icon-$sk_id.crop"
        set -- $(cksum "$out/sk-icon-$sk_id.crop")
        [ "$2" = 1024 ] || return 1
        case " $sk_icon_signatures " in *" $1 "*) return 1;; esac
        sk_icon_signatures="$sk_icon_signatures $1"
    done
}
sk_vista_icon_oracle "$out/sk-vista-icons.raw" ||
    fail "RECEIPT-SOURCE: Vista task and tray entries lack four distinct defined mesh icon slots"
cp "$out/sk-icon-22.crop" "$out/sk-icon-repeat.crop"
cp "$out/sk-vista-icons.raw" "$out/sk-vista-icons-wrong.raw"
for sk_id in 22 23 30 31; do
    sk_rect=$(sk_shell_field "$out/x-shell-vista.txt" 1 "shell_hit=$sk_id" rect)
    set -- $(printf '%s\n' "$sk_rect" | tr ',' ' ')
    case "$sk_id" in
        22|23) sk_icon_x=$(($1 + 6)) sk_icon_y=$(($2 + 4));;
        *) sk_icon_x=$1 sk_icon_y=$2;;
    esac
    sk_row=0
    while [ "$sk_row" -lt 16 ]; do
        dd if="$out/sk-icon-repeat.crop" of="$out/sk-vista-icons-wrong.raw" \
            bs=4 skip=$((sk_row * 16)) count=16 \
            seek=$(((sk_icon_y + sk_row) * 1180 + sk_icon_x)) conv=notrunc 2>/dev/null
        sk_row=$((sk_row + 1))
    done
done
if sk_vista_icon_oracle "$out/sk-vista-icons-wrong.raw"; then
    fail "RECEIPT-SOURCE: Vista icon oracle accepted repeated icon pixels"
fi
rm -f "$out"/sk-vista-icons*.raw "$out"/sk-icon-*.crop
sk_shell_surface_cases vista
for sk_nav_scale in 100 150 200; do
    sk_nav_name="x-shell-vista-compact-$sk_nav_scale"
    show "$sk_nav_name" --size "$((720 * sk_nav_scale / 100))x$((520 * sk_nav_scale / 100))" \
        --scale "$sk_nav_scale" --page "$sk_shell_page" --skin experience --scheme default \
        --click shell-hit-1 --leave --advance 120 --receipt ||
        fail "RECEIPT-SOURCE: compact Vista navigation at $sk_nav_scale"
    sk_vista_navigation_oracle "$out/$sk_nav_name.txt" "$sk_nav_scale" ||
        fail "RECEIPT-SOURCE: compact Vista eight navigation label lanes at $sk_nav_scale"
    awk -v height="$((15 * sk_nav_scale / 100))" '
        /DESK shell_hit=120 / {
            for (i = 1; i <= NF; ++i) if ($i ~ /^rect=/) {
                split($i, r, ","); $i = r[1] "," r[2] "," r[3] "," height
            }
        }
        { print }' "$out/$sk_nav_name.txt" > "$out/$sk_nav_name-wrong.txt"
    if sk_vista_navigation_oracle "$out/$sk_nav_name-wrong.txt" "$sk_nav_scale"; then
        fail "RECEIPT-SOURCE: compact Vista accepted a short navigation label lane"
    fi
done
printf 'RECEIPT-SOURCE: Vista Start/search/Escape/clickaway/minimize/restore/thin-taskbar/distinct-icon sources; manufactured wrong sources rejected PASS\n'
fi
