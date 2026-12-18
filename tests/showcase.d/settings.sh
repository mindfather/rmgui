# settings.sh — the Settings window: schema tabs and INTERFACE choices for
# colour scheme, skin, fonts and an optional host-offered renderer. Sourced
# by tests/showcase.sh with its helpers in scope.
#
# - Census: every tab of every page, opened through --group, arranges under
#   RMGUI_SHOWCASE_NODE_CAPACITY; a schema tab holds one row per schema field of its
#   group (rows = group-fields = controls: nothing is paged away), the last
#   tab is INTERFACE with six choices by default, seven when offered, and
#   choice controls are published on INTERFACE and on no other tab. Catches: a tab
#   that pages or truncates its rows, the choice rows left on (or copied to)
#   a schema tab, a tab past the node cap.
# - Sections, title alignment and the dependent block: see settings_sections
#   and the scenarios after it.
# - At the window's minimum frame (the RB grip dragged far past it), on every
#   tab of every page (and page 6 again at scale 200): Tab alone walks the
#   focus through every row, each receipt showing the focused row wholly
#   inside the viewport; the wheel alone, from the top, shows every row and
#   reaches the maximum offset. Catches: a list that does not follow the
#   focus (Tab leaves the list at its viewport's edge), a minimum too low to
#   show the first row whole (Tab skips the list), a wheel the list ignores.
# - A thumb drag scrolls the list; resizing the surface and the window never
#   changes a tab's rows. Catches: a scrollbar that is painted but not
#   grabbable, rows that follow the window size (paging).
settings_rb=$(($(enum_index RMGUI_WINDOW_FRAME_PART_RESIZE_RB) - 1))
settings_choice_hot='^rmgui-showcase: HOT hotspot=(scheme|skin|font|sans-serif-font|serif-font|mono-font|renderer) '

# settings_tab <groups> <group>: the hotspot that opens tab <group>
settings_tab() {
    if [ "$2" = $(($1 - 1)) ]; then
        echo interface-tab
    else
        echo "group-tab:$2"
    fi
}

settings_busiest=0
page=0
while [ "$page" -lt "$pages" ]; do
    show "settings-open-$page" --page "$page" --click settings --receipt ||
        fail "settings: page $page did not open the Settings window"
    groups=$(field_of "$out/settings-open-$page.txt" PLAY 1 groups)
    [ -n "$groups" ] && [ "$groups" -ge 2 ] ||
        fail "settings: page $page offers ${groups:-no} Settings tabs, not SHARED and INTERFACE at least"
    set -- --page "$page" --click settings
    group=0
    while [ "$group" -lt "$groups" ]; do
        set -- "$@" --group "$group" --receipt
        group=$((group + 1))
    done
    show "settings-census-$page" "$@" || fail "settings: page $page did not open every tab"
    nodes=$(awk -v cap="$NODE_CAP" -v groups="$groups" -v re="$settings_choice_hot" '
        function verdict() {
            if (r == 0) return
            interface = label == "INTERFACE"
            if (nodes >= cap) { print "tab " group " arranges " nodes " nodes"; bad = 1 }
            if (interface != (group == groups - 1)) { print "tab " group " is " label; bad = 1 }
            if (interface && (rows != 6 || choices != 6)) {
                print "INTERFACE holds " rows " rows, " choices " choice controls"; bad = 1
            }
            if (renderer) { print "renderer offered by default"; bad = 1 }
            if (!interface && (rows != fields || controls != fields || choices != 0)) {
                print label ": " rows " rows, " controls " controls of " fields " fields, " choices " choice controls"
                bad = 1
            }
            if (nodes > busiest) busiest = nodes
        }
        function value(key,    i) {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        /^rmgui-showcase: target=/ { verdict(); ++r; nodes = value("nodes") + 0; choices = 0; renderer = 0 }
        $0 ~ re { ++choices }
        /^rmgui-showcase: HOT hotspot=renderer / { ++renderer }
        $2 == "PLAY" { group = value("group"); label = value("group-label")
                       fields = value("group-fields") + 0; controls = value("controls") + 0 }
        $2 == "SETTINGS" { rows = value("rows") + 0 }
        END {
            verdict()
            if (r != groups) { print r " receipts for " groups " tabs"; bad = 1 }
            if (bad) exit 1
            print busiest
        }' "$out/settings-census-$page.txt") ||
        fail "settings: page $page has a tab that pages, misplaces the choice rows or breaks the node cap ($nodes)"
    [ "$nodes" -gt "$settings_busiest" ] && settings_busiest=$nodes
    page=$((page + 1))
done

renderer_busiest=0
page=0
while [ "$page" -lt "$pages" ]; do
    show "settings-renderer-census-$page" --offer-renderer --page "$page" \
        --click settings --click interface-tab --receipt --click renderer --receipt ||
        fail "settings: page $page did not offer the renderer choice and popup"
    f=$out/settings-renderer-census-$page.txt
    for n in 1 2; do
        [ "$(field_of "$f" SETTINGS "$n" rows)" = 7 ] ||
            fail "settings: offered INTERFACE does not hold seven rows on page $page"
        receipt_has "$f" "$n" '^rmgui-showcase: HOT hotspot=renderer .*label="cpu"' ||
            fail "settings: offered renderer does not report cpu on page $page"
    done
    receipt_has "$f" 2 '^rmgui-showcase: HOT hotspot=renderer-option .*label="cpu"' &&
        receipt_has "$f" 2 '^rmgui-showcase: HOT hotspot=renderer-option .*label="gpu"' ||
        fail "settings: renderer does not offer cpu and gpu on page $page"
    count=$(grep -Ec "$settings_choice_hot" "$f")
    [ "$count" = 14 ] ||
        fail "settings: offered INTERFACE does not publish seven choice controls twice on page $page"
    nodes=$(nodes_of "$f")
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "settings: page $page renderer popup arranges $nodes nodes"
    [ "$nodes" -le "$renderer_busiest" ] || renderer_busiest=$nodes
    page=$((page + 1))
done
show settings-renderer --offer-renderer --click settings --click interface-tab --receipt \
    --click renderer --click renderer-option:0 --receipt \
    --click renderer --click renderer-option:1 --receipt --reset --receipt \
    --export --export-text "$out/settings-renderer.kdl" \
    --style "$out/settings-renderer.kdl" --receipt ||
    fail "settings: renderer request did not survive Reset and style installation"
for pair in '1 cpu 0' '2 cpu 0' '3 gpu 1' '4 gpu 1' '5 gpu 1'; do
    set -- $pair
    receipt_has "$out/settings-renderer.txt" "$1" "^rmgui-showcase: RENDERER requested=$2 serial=$3\$" ||
        fail "settings: renderer getter or change serial is wrong at receipt $1"
done
if grep -Eiq 'renderer|(^|[^[:alnum:]_-])(cpu|gpu)([^[:alnum:]_-]|$)' "$out/settings-renderer.kdl"; then
    fail "settings: renderer host configuration leaked into exported KDL"
fi
printf 'settings: offered renderer popup busiest %s of RMGUI_SHOWCASE_NODE_CAPACITY=%s nodes\n' \
    "$renderer_busiest" "$NODE_CAP"

# - Schema 3 rows: the inspector enumerates the whole schema, 381 rows, and
#   the census of the page that owns each new class lists every added WINDOW,
#   PROGRESS and SCROLLBAR row in its own section with its declared range and
#   default. Catches a row dropped from enumeration, a range or default that
#   drifted from the declaration, a row filed under another section, and a
#   new class whose group the Settings window omits.
schema_fields=$(field_of "$out/settings-open-0.txt" PLAY 1 schema-fields)
[ "$schema_fields" = 381 ] ||
    fail "settings: the schema enumerates ${schema_fields:-no} rows, not 381"
# settings_int <census> <section> <name> <min> <max> <default>: the census
# lists the integer row <section>.<name> with that range and value
settings_int() {
    grep -Eq "^rmgui-showcase: VAR index=[0-9]+ field=$2\\.$3 painted=(\\* )?[^ ]+ kind=int value=$6 range=$4,$5 " "$1" ||
        fail "settings: $1 lists no integer row $2.$3 with range $4..$5 and default $6"
}
# settings_kind <census> <section> <name> <kind>: the census lists the row
# <section>.<name> of <kind>
settings_kind() {
    grep -Eq "^rmgui-showcase: VAR index=[0-9]+ field=$2\\.$3 painted=(\\* )?[^ ]+ kind=$4 " "$1" ||
        fail "settings: $1 lists no $4 row $2.$3"
}
# settings_motion <census> <section>: the census lists the eleven motion rows
# of <section>
settings_motion() {
    for row in press-shake-amplitude press-shake-duration-ms refusal-shake-amplitude \
        refusal-shake-duration-ms press-pop-scale-pct hover-glow-blur lift-scale-pct \
        lift-shadow-blur; do
        settings_kind "$1" "$2" "$row" int
    done
    settings_kind "$1" "$2" spring-preset spring
    settings_kind "$1" "$2" hover-glow color
    settings_kind "$1" "$2" lift-shadow color
}
census=$out/settings-census-$(page_of WINDOW).txt
settings_int "$census" window title-height 0 128 0
settings_int "$census" window controls-side 0 1 0
settings_int "$census" window controls-order 0 5 0
settings_int "$census" window close-size 0 48 0
settings_int "$census" window minimize-size 0 48 0
settings_int "$census" window maximize-size 0 48 0
settings_int "$census" window close-gap -1 16 -1
settings_int "$census" window minimize-gap -1 16 -1
settings_int "$census" window maximize-gap -1 16 -1
settings_int "$census" window title-alignment 0 1 0
settings_int "$census" window glyph-hover-only 0 1 0
settings_int "$census" window shadow-offset-x -64 64 0
settings_int "$census" window shadow-offset-y -64 64 0
settings_int "$census" window shadow-blur 0 16 0
settings_int "$census" window shadow-inset -32 32 0
settings_int "$census" window shadow-radius 0 64 0
settings_int "$census" window frame-stroke-width 0 8 0
settings_int "$census" window opening-radius 0 64 0
settings_int "$census" window title-button-alignment 0 1 0
for row in shadow title-button-hover title-button-pressed title-button-disabled \
    title-button-inactive; do
    settings_kind "$census" window "$row" color
done
census=$out/settings-census-$(page_of PROGRESS).txt
settings_int "$census" progress min-length 1 1024 24
settings_int "$census" progress preferred-length 1 1024 160
settings_int "$census" progress min-thickness 1 128 4
settings_int "$census" progress preferred-thickness 1 128 16
settings_int "$census" progress border-width 0 8 1
settings_int "$census" progress radius 0 64 0
settings_int "$census" progress padding 0 32 2
settings_int "$census" progress chunk-length 1 64 8
settings_int "$census" progress chunk-gap 0 32 2
settings_int "$census" progress chunk-cross-size 1 128 12
settings_int "$census" progress indeterminate-size-pct 1 100 25
settings_int "$census" progress indeterminate-period-ms 1 4096 1200
settings_int "$census" progress stripe-period-ms 1 4096 600
settings_int "$census" progress fill-mode 0 2 0
settings_kind "$census" progress text-style text-style
for row in track fill fill-disabled border text; do
    settings_kind "$census" progress "$row" color
done
settings_motion "$census" progress
census=$out/settings-census-$(page_of SCROLL).txt
settings_int "$census" scrollbar min-thumb-length 1 256 18
settings_int "$census" scrollbar arrow-layout 0 3 0
settings_int "$census" scrollbar arrow-size 1 64 14
settings_int "$census" scrollbar step-size 1 256 30
settings_int "$census" scrollbar repeat-delay-ms 1 2000 400
settings_int "$census" scrollbar repeat-interval-ms 1 1000 60
settings_int "$census" scrollbar thumb-radius 0 64 0
settings_int "$census" scrollbar grip-count 0 8 0
settings_int "$census" scrollbar grip-length 1 32 6
settings_int "$census" scrollbar grip-gap 0 16 2
settings_int "$census" scrollbar track-action 0 1 0
for row in track border thumb thumb-hover thumb-pressed thumb-disabled arrow \
    arrow-hover arrow-pressed arrow-disabled glyph glyph-disabled grip; do
    settings_kind "$census" scrollbar "$row" color
done
settings_motion "$census" scrollbar

# settings_walk <name> <page> <group> <host args>...: at the minimum frame,
# Tab through tab <group> of <page>, then wheel it from the top
settings_walk() {
    walk=$1
    walk_page=$2
    walk_group=$3
    shift 3
    walk_args="$*"
    census=$out/settings-census-$walk_page.txt
    walk_groups=$(field_of "$census" PLAY 1 groups)
    rows=$(field_of "$census" SETTINGS $((walk_group + 1)) rows)
    tab=$(settings_tab "$walk_groups" "$walk_group")
    set -- "$@" --page "$walk_page" --click settings \
        --drag "settings-part:$settings_rb" @-3000,-3000 --click "$tab" --receipt
    presses=0
    while [ "$presses" -le $((3 * rows + 2)) ]; do
        set -- "$@" --key tab --receipt
        presses=$((presses + 1))
    done
    show "settings-$walk-tab" "$@" || fail "settings: $walk did not run the Tab walk"
    awk -v rows="$rows" '
        function value(key,    i) {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        $2 == "VAR" && value("enabled") == "0" { off[value("index") + 0] = 1 }
        $2 != "SETTINGS" { next }
        ++n == 1 {
            split(value("frame"), f, ","); split(value("min"), m, ",")
            if (f[3] != m[1] || f[4] != m[2]) { print "frame " value("frame") " is not the minimum " value("min"); bad = 1 }
        }
        {
            if (value("rows") + 0 != rows) { print "rows=" value("rows"); bad = 1 }
            row = value("focus-row") + 0
            if (row < 0) next
            split(value("shown"), s, "-")
            if (value("shown") == "-" || row < s[1] + 0 || row > s[2] + 0) {
                print "focus-row=" row " outside shown=" value("shown"); bad = 1
            }
            seen[row] = 1
        }
        END {
            for (i = 0; i < rows; ++i) {
                if (!(i in off) && !(i in seen)) { print "row " i " never focused"; bad = 1 }
                if ((i in off) && (i in seen)) { print "disabled row " i " took the focus"; bad = 1 }
            }
            exit bad ? 1 : 0
        }' "$out/settings-$walk-tab.txt" ||
        fail "settings: $walk: Tab at the minimum frame does not walk every enabled row, and no disabled one, into view"
    max=$(awk '$2 == "SETTINGS" { for (i = 3; i <= NF; ++i) if ($i ~ /^scroll=/) { split(substr($i, 8), v, ","); m = v[2] } }
        END { print m + 0 }' "$out/settings-$walk-tab.txt")
    # shellcheck disable=SC2086
    set -- $walk_args --page "$walk_page" --click settings \
        --drag "settings-part:$settings_rb" @-3000,-3000 --click "$tab" \
        --pointer settings-list --receipt
    notches=0
    while [ "$notches" -le $((max / 30 + 1)) ]; do
        set -- "$@" --wheel 1 --receipt
        notches=$((notches + 1))
    done
    show "settings-$walk-wheel" "$@" ||
        fail "settings: $walk did not run the wheel walk"
    awk -v rows="$rows" -v max="$max" '
        function value(key,    i) {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        $2 != "SETTINGS" { next }
        {
            if (value("focus-row") + 0 >= 0) { print "the wheel moved the focus"; bad = 1 }
            if (value("shown") != "-") {
                split(value("shown"), s, "-")
                for (i = s[1] + 0; i <= s[2] + 0; ++i) seen[i] = 1
            }
            split(value("scroll"), v, ","); last = v[1] + 0
        }
        END {
            for (i = 0; i < rows; ++i) if (!(i in seen)) { print "row " i " never shown"; bad = 1 }
            if (last != max) { print "the wheel stopped at " last " of " max; bad = 1 }
            exit bad ? 1 : 0
        }' "$out/settings-$walk-wheel.txt" ||
        fail "settings: $walk: the wheel at the minimum frame does not show every row"
}

page=0
while [ "$page" -lt "$pages" ]; do
    groups=$(field_of "$out/settings-census-$page.txt" PLAY 1 groups)
    group=0
    while [ "$group" -lt "$groups" ]; do
        settings_walk "p$page-g$group" "$page" "$group"
        group=$((group + 1))
    done
    page=$((page + 1))
done
groups=$(field_of "$out/settings-census-6.txt" PLAY 1 groups)
group=0
while [ "$group" -lt "$groups" ]; do
    settings_walk "p6-g$group-200" 6 "$group" --size 2360x1520 --scale 200
    group=$((group + 1))
done
# Each INTERFACE control still changes the real state through its popup at
# the minimum frame. Catches a tab that only paints the rows, a font
# assignment that changes only the dropdown label, or a scheme that does not
# recolour the installed declaration.
f=$out/settings-interface-edit.txt
show settings-interface-edit --size 720x520 --page 0 --click settings \
    --drag "settings-part:$settings_rb" @-3000,-3000 --click interface-tab \
    --pointer settings-list --wheel 10 \
    --click sans-serif-font --click sans-serif-font-option:1 --receipt \
    --pointer settings-list --wheel 10 \
    --click serif-font --click serif-font-option:0 --receipt \
    --pointer settings-list --wheel 10 \
    --click mono-font --click mono-font-option:0 --receipt \
    --pointer settings-list --wheel -10 \
    --click font --click font-option:2 --receipt \
    --click scheme --click scheme-option:1 --receipt ||
    fail "settings: INTERFACE controls could not be edited at the minimum frame"
receipt_has "$f" 1 '^rmgui-showcase: FONT interface=sans-serif sans-serif=noto-serif serif=noto-serif mono=noto-sans-mono$' &&
    receipt_has "$f" 2 '^rmgui-showcase: FONT interface=sans-serif sans-serif=noto-serif serif=noto-sans mono=noto-sans-mono$' &&
    receipt_has "$f" 3 '^rmgui-showcase: FONT interface=sans-serif sans-serif=noto-serif serif=noto-sans mono=noto-sans$' &&
    receipt_has "$f" 4 '^rmgui-showcase: FONT interface=serif sans-serif=noto-serif serif=noto-sans mono=noto-sans$' &&
    receipt_has "$f" 5 '^rmgui-showcase: STYLE scheme=gruvbox-dark modified=0$' ||
    fail "settings: INTERFACE controls did not apply the scheme, interface font and three font assignments"


# A wheel may hide a focused row. The next Tab must continue from that row,
# not jump to the last visible row or leave the window: without the pre-Tab
# reveal the kernel excludes the clipped focused node from its traversal.
# Four Tabs land mid-way through row 0's focus stops (schema-2 gives the
# group strip and each row's controls stops of their own), so the focused
# row is 0 both before and after the wheel.
f=$out/settings-focus-wheel.txt
show settings-focus-wheel --page 6 --click settings \
    --drag "settings-part:$settings_rb" @-3000,-3000 \
    --click interface-tab --click group-tab:1 \
    --key tab --key tab --key tab --key tab --receipt \
    --pointer settings-list --wheel 100 --receipt \
    --key tab --receipt ||
    fail "settings: focus-after-wheel scenario did not run"
shown2=$(field_of "$f" SETTINGS 2 shown)
shown3=$(field_of "$f" SETTINGS 3 shown)
[ "$(field_of "$f" SETTINGS 1 focus-row)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS 2 focus-row)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS 3 focus-row)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS 2 focus)" = 1 ] &&
    [ "$(field_of "$f" SETTINGS 3 focus)" = 1 ] &&
    [ "${shown2%%-*}" -gt 0 ] &&
    [ "${shown3%%-*}" -eq 0 ] ||
    fail "settings: Tab after a wheel did not resume from the hidden focused row"

f=$out/x-settings-scroll.txt
show x-settings-scroll --page 6 --click settings --receipt \
    --drag settings-thumb @0,120 --receipt \
    --resize 720x520 --receipt --resize 2360x1520@200 --receipt \
    --drag "settings-part:$settings_rb" @-3000,-3000 --receipt ||
    fail "x-settings-scroll did not run"
rows=$(field_of "$f" SETTINGS 1 rows)
[ "$(field_of "$f" SETTINGS 1 scroll)" = "0,$(field_of "$f" SETTINGS 2 scroll | cut -d, -f2)" ] &&
    [ "$(field_of "$f" SETTINGS 2 scroll | cut -d, -f1)" -gt 0 ] &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=settings-list result=' ||
    fail "x-settings-scroll: dragging the list's thumb did not scroll it ($(field_of "$f" SETTINGS 2 scroll))"
before=$(field_of "$f" SETTINGS 3 scroll | cut -d, -f1)
after=$(field_of "$f" SETTINGS 4 scroll | cut -d, -f1)
[ "$after" -eq $((2 * before)) ] ||
    fail "x-settings-scroll: scaling from 100 to 200 carried the list offset from $before px to $after, not $((2 * before))"
n=1
while [ "$n" -le 5 ]; do
    [ "$(field_of "$f" SETTINGS "$n" rows)" = "$rows" ] &&
        [ "$(field_of "$f" PLAY "$n" controls)" = "$rows" ] ||
        fail "x-settings-scroll: receipt $n holds $(field_of "$f" SETTINGS "$n" rows) rows, not $rows (the window size pages the tab)"
    n=$((n + 1))
done

# - Sections: every tab lists its rows in sections. In every receipt each
#   row belongs to exactly one section and lies in its content box; the rows
#   of a section share one label x (the content box's left edge), one
#   controls x and one controls right edge (the content box's), and no label
#   reaches its controls; a titled section's title lies in it above the
#   content box, an untitled one has no title box, every section holding
#   rows is titled, and sections follow one another without overlap. Catches
#   rows left outside a panel, per-row control placement (a ragged controls
#   edge), a label column narrower than its widest name, and a title painted
#   over a row.
settings_sections() {
    awk '
        function value(key,    i) {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        function say(text) { print "receipt " r ": " text; bad = 1 }
        function verdict(    s, v, a, b, listed) {
            if (r == 0) return
            if (sections == 0) say("no section")
            listed = 0
            for (s = 0; s < sections; ++s) {
                split(rect[s], R, ","); split(title[s], T, ","); split(content[s], C, ",")
                if (C[1] < R[1] || C[2] < R[2] || C[1] + C[3] > R[1] + R[3] || C[2] + C[4] > R[2] + R[4])
                    say("section " s " content " content[s] " leaves " rect[s])
                if (titled[s] && (T[3] <= 0 || T[4] <= 0 || T[2] < R[2] || T[2] + T[4] > C[2] || T[1] < C[1] || T[1] + T[3] > C[1] + C[3]))
                    say("section " s " title " title[s] " is not above content " content[s])
                if (!titled[s] && (T[3] != 0 || T[4] != 0 || span[s] != "-"))
                    say("untitled section " s " has a title box or rows")
                if (s > 0 && R[2] < floor) say("section " s " overlaps the one above")
                floor = R[2] + R[4]
                if (span[s] == "-") continue
                split(span[s], ab, "-"); a = ab[1] + 0; b = ab[2] + 0
                listed += b - a + 1
                if (vars == 0) continue
                for (v = a; v <= b; ++v) {
                    if (of[v] != s) { say("row " v " names section " of[v] ", not " s); continue }
                    split(row[v], W, ","); split(label[v], L, ","); split(controls[v], K, ",")
                    if (W[1] < C[1] || W[2] < C[2] || W[1] + W[3] > C[1] + C[3] || W[2] + W[4] > C[2] + C[4])
                        say("row " v " " row[v] " leaves content " content[s])
                    if (L[1] != C[1]) say("row " v " label starts at " L[1] ", not " C[1])
                    if (K[1] + K[3] != C[1] + C[3]) say("row " v " controls end at " K[1] + K[3])
                    if (L[1] + L[3] > K[1]) say("row " v " label reaches its controls")
                    if (v > a && K[1] != edge) say("row " v " controls start at " K[1] ", not " edge)
                    edge = K[1]
                }
            }
            if (vars > 0 && listed != vars) say(listed " rows listed for " vars " controls")
        }
        /^rmgui-showcase: target=/ { verdict(); ++r; sections = 0; vars = 0 }
        $2 == "VAR" {
            v = value("index") + 0; ++vars; of[v] = value("section") + 0; row[v] = value("rect")
            label[v] = value("label_rect"); controls[v] = value("controls_rect")
        }
        $2 == "SECTION" {
            s = value("index") + 0; ++sections; span[s] = value("rows"); rect[s] = value("rect")
            title[s] = value("title_rect"); content[s] = value("content"); titled[s] = value("titled") + 0
        }
        END { verdict(); exit bad ? 1 : 0 }' "$1"
}
page=0
while [ "$page" -lt "$pages" ]; do
    settings_sections "$out/settings-census-$page.txt" ||
        fail "settings: page $page has a tab whose rows are not aligned in titled sections"
    page=$((page + 1))
done
set -- --size 2360x1520 --scale 200 --page 6 --click settings
group=0
while [ "$group" -lt "$(field_of "$out/settings-census-6.txt" PLAY 1 groups)" ]; do
    set -- "$@" --group "$group" --receipt
    group=$((group + 1))
done
show settings-sections-200 "$@" || fail "settings: page 6 did not open every tab at scale 200"
settings_sections "$out/settings-sections-200.txt" ||
    fail "settings: at scale 200 a tab's rows are not aligned in titled sections"

# settings_var <receipts> <field>: the index of the row editing <field>
settings_var() {
    awk -v field="$2" '$2 == "VAR" && $4 == "field=" field { print substr($3, 7); exit }' "$1"
}
# A section title follows the installed WINDOW template's title alignment:
# centred in the content box, or at its left edge. Catches sections that
# ignore the template.
census=$out/settings-census-$(page_of WINDOW).txt
var=$(settings_var "$census" window.title-alignment)
[ -n "$var" ] || fail "settings: no window.title-alignment row"
f=$out/settings-section-title.txt
show settings-section-title --page "$(page_of WINDOW)" --click settings --group 1 --receipt \
    --var "$var,0,1" --receipt || fail "settings: the title alignment scenario did not run"
awk '
    function value(key,    i) {
        for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
        return ""
    }
    /^rmgui-showcase: target=/ { ++r }
    $2 == "SECTION" {
        ++seen[r]; split(value("title_rect"), T, ","); split(value("content"), C, ",")
        slack = 2 * T[1] + T[3] - 2 * C[1] - C[3]
        if (r == 1 && (value("align") != "center" || slack < -1 || slack > 1 || T[1] == C[1])) bad = 1
        if (r == 2 && (value("align") != "start" || T[1] != C[1])) bad = 1
    }
    END { exit bad || seen[1] < 1 || seen[2] != seen[1] ? 1 : 0 }' "$f" ||
    fail "settings: section titles do not follow window.title-alignment (centred, then at the content edge)"

# A section's face carries a faint zellige over its whole background. The
# strip of the first INTERFACE section's title band left of its centred
# title holds neither text nor a control, so every colour there is the face
# or the pattern: it must hold more than one colour, and no channel may span
# more than 16 of 255. The row two px under the section's top edge, clear of
# both corners, lies above the padding and must hold more than one colour
# too. Under the plain treatment, a skinned light face and a light scheme.
# Under Lion, whose face has rounded corners, the section's corner pixel
# lies outside the corner and must equal the pixel beside it. Catches a
# face left flat (the tile not rendered or not laid), a pattern laid at
# strength or in a second hue, a pattern that stops at the padding short of
# the border, and one laid square over a rounded face.
# section_texture <receipts> <raw> <width>: "<colours> <widest channel span>"
# of that strip
section_texture() {
    set -- "$2" "$3" $(awk '
        function value(key,    i) {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        $2 == "SECTION" && value("index") == 0 && value("align") == "center" {
            split(value("title_rect"), T, ","); split(value("content"), C, ",")
            print C[1], T[2], T[1] - C[1] - 2, T[4]; exit
        }' "$1")
    [ "$#" = 6 ] && [ "$5" -gt 0 ] && [ "$6" -gt 0 ] || return 1
    od -An -tu1 -v -j $(($4 * $2 * 4)) -N $(($6 * $2 * 4)) "$1" |
        awk -v w="$2" -v x0="$3" -v x1="$(($3 + $5))" '
            { for (i = 1; i <= NF; ++i) b[n++] = $i }
            END {
                for (c = 0; c < 3; ++c) { lo[c] = 255; hi[c] = 0 }
                for (p = 0; 4 * p < n; ++p) {
                    if (p % w < x0 || p % w >= x1) continue
                    key = b[4 * p] "," b[4 * p + 1] "," b[4 * p + 2]
                    if (!(key in seen)) { seen[key] = 1; ++colours }
                    for (c = 0; c < 3; ++c) {
                        v = b[4 * p + c]
                        if (v < lo[c]) lo[c] = v
                        if (v > hi[c]) hi[c] = v
                    }
                }
                for (c = 0; c < 3; ++c) if (hi[c] - lo[c] > span) span = hi[c] - lo[c]
                print colours + 0, span + 0
            }'
}
# section_edge <receipts> <raw> <width>: "<colours of the row two px under
# the first section's top edge> <1 when its corner pixel equals the pixel
# left of it, else 0>"
section_edge() {
    set -- "$2" "$3" $(sed -n \
        's/^rmgui-showcase: SECTION index=0 .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),[0-9]* .*/\1 \2 \3/p' \
        "$1" | sed -n 1p)
    [ "$#" = 5 ] && [ "$3" -gt 0 ] && [ "$5" -gt 32 ] || return 1
    set -- "$@" "$(od -An -tu1 -v -j $((($4 + 2) * $2 * 4 + ($3 + 16) * 4)) -N $((($5 - 32) * 4)) "$1" |
        awk '{ for (i = 1; i <= NF; ++i) b[n++] = $i }
            END {
                for (p = 0; 4 * p < n; ++p) {
                    key = b[4 * p] "," b[4 * p + 1] "," b[4 * p + 2]
                    if (!(key in seen)) { seen[key] = 1; ++colours }
                }
                print colours + 0
            }')"
    if [ "$(pixel "$1" "$2" "$3" "$4")" = "$(pixel "$1" "$2" "$(($3 - 1))" "$4")" ]; then
        echo "$6 1"
    else
        echo "$6 0"
    fi
}
n=0
for treatment in '--skin none' '--skin lion' '--scheme gruvbox-light'; do
    n=$((n + 1))
    # shellcheck disable=SC2086
    show settings-section-texture-$n --size 1180x760 --page 0 $treatment --click settings \
        --click interface-tab --receipt --sheet "$out/settings-section-texture-$n.raw" ||
        fail "settings: the section texture scenario did not run under $treatment"
    texture=$(section_texture "$out/settings-section-texture-$n.txt" \
        "$out/settings-section-texture-$n.raw" 1180) ||
        fail "settings: no centred first section to sample under $treatment"
    edge=$(section_edge "$out/settings-section-texture-$n.txt" \
        "$out/settings-section-texture-$n.raw" 1180) ||
        fail "settings: no first section edge to sample under $treatment"
    rm -f "$out/settings-section-texture-$n.raw"
    [ "${texture% *}" -gt 1 ] && [ "${texture#* }" -ge 1 ] && [ "${texture#* }" -le 16 ] ||
        fail "settings: under $treatment the section face is not a faint zellige (colours and widest channel span: $texture)"
    [ "${edge% *}" -gt 1 ] ||
        fail "settings: under $treatment the zellige stops short of the section's border (${edge% *} colour under its top edge)"
    [ "$treatment" != '--skin lion' ] || [ "${edge#* }" = 1 ] ||
        fail "settings: under $treatment the zellige is laid over the section's rounded corner"
done

# A dependent block: the SCROLLBAR grip's length, gap and colour change
# nothing while grip-count is 0, so those rows are DISABLED (and no other
# row is); a click on a disabled track edits nothing; raising grip-count
# enables them and the same click edits. Catches a block that is only
# painted dim, one that stays off, and rows disabled without a controller.
scroll_page=$(page_of SCROLL)
census=$out/settings-census-$scroll_page.txt
off=$(awk '$2 == "VAR" && / enabled=0$/ { sub(/^field=scrollbar\./, "", $4); printf "%s ", $4 }' "$census")
[ "$off" = "grip-length grip-gap grip " ] ||
    fail "settings: the SCROLLBAR tab disables '$off', not the grip block under grip-count 0"
page=0
while [ "$page" -lt "$pages" ]; do
    [ "$page" = "$scroll_page" ] ||
        ! grep -q '^rmgui-showcase: VAR .* enabled=0$' "$out/settings-census-$page.txt" ||
        fail "settings: page $page disables a row with no controlling field"
    page=$((page + 1))
done
# settings_field <receipts> <n> <field> <key>: <key> of the row editing
# <field> in receipt <n>
settings_field() {
    awk -v n="$2" -v field="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "VAR" && $4 == "field=" field {
            for (i = 3; i <= NF; ++i) if (index($i, key "=") == 1) print substr($i, length(key) + 2)
        }' "$1"
}
count=$(settings_var "$census" scrollbar.grip-count)
at=$(settings_field "$census" 2 scrollbar.grip-length center0)
rest=$(settings_field "$census" 2 scrollbar.grip-length value)
[ -n "$count" ] && [ -n "$at" ] && [ -n "$rest" ] || fail "settings: no grip-count or grip-length row"
f=$out/settings-dependent.txt
show settings-dependent --page "$scroll_page" --click settings --group 1 --click "$at" --receipt \
    --var "$count,0,2" --receipt --click "$at" --receipt ||
    fail "settings: the dependent block scenario did not run"
[ "$(settings_field "$f" 1 scrollbar.grip-length enabled)" = 0 ] &&
    [ "$(settings_field "$f" 1 scrollbar.grip-length value)" = "$rest" ] &&
    [ "$(field_of "$f" PLAY 1 edits)" = 0 ] ||
    fail "settings: a click on the disabled grip-length track edited it"
[ "$(settings_field "$f" 2 scrollbar.grip-length enabled)" = 1 ] &&
    [ "$(settings_field "$f" 2 scrollbar.grip-length value)" = "$rest" ] &&
    [ "$(settings_field "$f" 3 scrollbar.grip-length enabled)" = 1 ] &&
    [ "$(settings_field "$f" 3 scrollbar.grip-length value)" != "$rest" ] ||
    fail "settings: grip-count 2 did not enable grip-length, or its track does not edit"
printf 'settings: busiest tab %s of RMGUI_SHOWCASE_NODE_CAPACITY=%s nodes; every tab row reached by wheel and Tab at the minimum frame\n' \
    "$settings_busiest" "$NODE_CAP"

# The visible Skin menu follows the descriptor table used by skin_count.
# Clipped/offscreen options are not declaration coverage.
skin_names=$(awk '
    /const showcase_skin_descriptor_t SHOWCASE_SKINS\[\]/ { names = 1; next }
    names && /^};/ { exit }
    names && match($0, /"[^"]+"/) { print substr($0, RSTART + 1, RLENGTH - 2) }
' showcase/rmgui_showcase_skins.c)
skin_count=$(printf '%s\n' "$skin_names" | wc -l | tr -d ' ')
[ "$skin_count" -gt 0 ] || fail "settings: empty published skin descriptor inventory"
for skin in $skin_names; do
    for scheme in default gruvbox-dark solarized-light catppuccin-latte; do
        show settings-skin-menu --page 0 --skin "$skin" --scheme "$scheme" \
            --click settings --click interface-tab --click skin --leave --receipt ||
            fail "settings: $skin/$scheme Skin menu did not open"
        f=$out/settings-skin-menu.txt
        count=$(grep -c '^rmgui-showcase: HOT hotspot=skin-option ' "$f" || true)
        [ "$count" = "$skin_count" ] ||
            fail "settings: $skin/$scheme Skin menu publishes $count options, expected$skin_count"
        awk -v labels="$skin_names" '
            BEGIN { expected_count = split(labels, expected, /[ \t\n]+/) }
            /^rmgui-showcase: HOT hotspot=skin-option / {
                label = $0; sub(/^.* label="/, "", label); sub(/".*$/, "", label)
                if (label != expected[++seen]) bad = 1
            }
            END { exit bad || seen != expected_count ? 1 : 0 }
        ' "$f" || fail "settings: $skin/$scheme Skin labels are missing, reordered or obsolete"
        text_boxed "$f" && settings_inside "$f" ||
            fail "settings: $skin/$scheme menu clips text or escapes Settings"
        nodes=$(nodes_of "$f")
        [ "$nodes" -lt "$NODE_CAP" ] ||
            fail "settings: $skin/$scheme menu exceeds node cap"
    done
done
