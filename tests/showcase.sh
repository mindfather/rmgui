#!/bin/sh
# showcase.sh — the showcase host (showcase/), driven through its CLI receipts.
#
#   1. every page renders under RMGUI_LAYOUT_MAX_NODES with the Settings
#      window closed and open, every sampled specimen pixel of a class or
#      kernel page is the colour the installed declaration assigns (face and
#      stroke), no text leaves the box that bounds it, no control name or
#      specimen content box is cut, the open window is MODELESS and inside the
#      surface, every style class is on exactly one page with exactly one live
#      element, and every node kind is demonstrated;
#   2. on every class page the live element's state SET follows hover, press,
#      focus, selection and the DISABLED toggle, its pixels follow each set,
#      and Tab alone reaches it;
#   3. the scripted interactions (x-*) reach every behaviour a static page
#      cannot show, each with the receipt it must produce;
#   4. every public function, enum constant and value macro of the target —
#      read from its archive and its preprocessed umbrella header, never
#      listed here — is named by an EXHIBIT line of some run, every EXHIBIT
#      name is public, every public function is referenced by the showcase
#      objects, and no page source is still a skeleton.
#
# The class, state-flag and node-kind vocabularies and the node cap are read
# from the library sources at run time: a class, flag or kind added without a
# specimen is red by construction, as is a public identifier without an
# exhibit.
#
# Run from the repository root: the host reads its faces from assets/fonts/
# relative to the working directory.
#
# usage: showcase.sh <out-dir> <nm> <cc> <target-dir> <runner>...
set -eu

[ "$#" -ge 5 ] || {
    echo "usage: showcase.sh <out-dir> <nm> <cc> <target-dir> <runner>..." >&2
    exit 2
}
out=$1
nm=$2
cc=$3
target=$4
shift 4
runner=$*

fail() {
    echo "showcase: FAIL ($*)" >&2
    exit 1
}

rm -rf "$out"
mkdir -p "$out"

# show <name> <host arguments>...: the host's stdout, with every EXHIBIT line
# of the run, in <out>/<name>.txt
show() {
    name=$1
    shift
    # shellcheck disable=SC2086
    if ! $runner "$@" --exhibits > "$out/$name.txt"; then
        cat "$out/$name.txt"
        return 1
    fi
}

# receipt_has <file> <n> <ERE>: the n-th receipt of <file> has a line
# matching <ERE>
receipt_has() {
    awk -v n="$2" -v re="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $0 ~ re { found = 1 }
        END { exit found ? 0 : 1 }' "$1"
}

# field_of <file> <kind> <n> <key>: the value of <key>= on the n-th <kind>
# line of <file>
field_of() {
    awk -v kind="$2" -v n="$3" -v key="$4" '
        $2 == kind && ++seen == n {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}

nodes_of() {
    sed -n 's/^rmgui-showcase: target=[a-z]* .*nodes=\([0-9]*\) .*/\1/p' "$1" |
        tail -n 1
}

# text_boxed <file>: no text leaves its box or truncates, no inspector row
# truncates, and every specimen's content box is inside its element.
text_boxed() {
    awk '
        /^rmgui-showcase: TEXT / && !/inside=1/ { print; bad = 1 }
        /^rmgui-showcase: TEXT / && /truncated=1/ { print; bad = 1 }
        /^rmgui-showcase: VAR / && !/truncated=0/ { print; bad = 1 }
        /^rmgui-showcase: SPEC / && !/boxed=1/ { print; bad = 1 }
        END { exit bad ? 1 : 0 }' "$1"
}

# specs_agree <file> <page>: every sampled specimen pixel of <file> is the
# colour the installed declaration assigns. `rgb`/`edge_rgb` are
# declaration-derived, `painted`/`edge_painted` are what the painters left
# there. `sampled=0` means the kernel clipped the specimen out of its
# viewport: reported, never compared. Exhibit pages register no specimens.
specs_agree() {
    awk -v page="$2" '
        /^rmgui-showcase: SPEC / {
            rgb = ""; painted = ""; edge = ""; edge_painted = ""; sampled = "";
            for (i = 1; i <= NF; ++i) {
                if ($i ~ /^rgb=/) rgb = substr($i, 5);
                if ($i ~ /^painted=/) painted = substr($i, 9);
                if ($i ~ /^edge_rgb=/) edge = substr($i, 10);
                if ($i ~ /^edge_painted=/) edge_painted = substr($i, 14);
                if ($i ~ /^sampled=/) sampled = substr($i, 9);
            }
            if (rgb == "" || painted == "" || edge == "" ||
                edge_painted == "" || sampled == "") {
                printf("page %s: a specimen row is missing its sample pair\n",
                       page);
                bad = 1;
            } else if (sampled == "1" &&
                       (rgb != painted || edge != edge_painted)) {
                printf("page %s: %s\n", page, $0);
                bad = 1;
            }
            rows++;
            if (sampled == "1") sampled_rows++;
        }
        END {
            if (rows == 0) { printf("page %s painted no specimen\n", page); bad = 1 }
            if (sampled_rows == 0) {
                printf("page %s clipped every specimen it has\n", page);
                bad = 1;
            }
            exit bad ? 1 : 0
        }' "$1"
}

# ------------------------------------------------------ the vocabularies
skeletons=$(grep -l '^ \* Skeleton:' showcase/*.c || true)
[ -z "$skeletons" ] ||
    fail "page sources are still skeletons: $(echo $skeletons)"

CLASSES=$(sed -n 's/^ *RMGUI_STYLE_CLASS_\([A-Z_0-9]*\),$/\1/p' rmgui/core/style.h |
    grep -v '^COUNT$')
# The flag names every receipt's `names=` field is spelled from.
STATES=$(sed -n '/const char \*const FLAGS\[RMGUI_STYLE_STATE_FLAG_COUNT\]/,/};/p' \
    rmgui/core/style_resolve.c | grep -o '"[A-Z_]*"' | tr -d '"')
KINDS=$(sed -n '/typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED/,/RMGUI_LAYOUT_NODE_KIND_COUNT/p' \
    rmgui/core/layout.h | grep -o 'RMGUI_LAYOUT_NODE_KIND_[A-Z_]*' |
    sed 's/^RMGUI_LAYOUT_NODE_KIND_//' | grep -v '^COUNT$')
NODE_CAP=$(sed -n 's/^#define RMGUI_LAYOUT_MAX_NODES \([0-9]*\).*/\1/p' rmgui/core/layout.h)
class_count=$(printf '%s\n' "$CLASSES" | wc -l | tr -d ' ')
state_count=$(printf '%s\n' "$STATES" | wc -l | tr -d ' ')
kind_count=$(printf '%s\n' "$KINDS" | wc -l | tr -d ' ')
[ "$class_count" -gt 0 ] && [ "$state_count" -gt 0 ] && [ "$kind_count" -gt 0 ] &&
    [ -n "$NODE_CAP" ] ||
    fail "could not extract the style/kernel vocabularies from rmgui/"

# The target's public surface: the archive's text symbols, and every
# enumerator and value macro of the installed umbrella header.
lib=$target/librmgui.a
inc=$target/include
# shellcheck disable=SC2086
$nm -g --defined-only "$lib" > "$out/archive-symbols.txt" ||
    fail "could not read the symbols of $lib"
awk '$2 == "T" && $3 ~ /^rmgui_[^_]/ { print $3 }' "$out/archive-symbols.txt" |
    sort -u > "$out/surface-functions.txt"
# shellcheck disable=SC2086
printf '#include <rmgui/rmgui.h>\n' | $cc -std=c11 -E -P -I"$inc" -x c - \
    > "$out/umbrella.i" || fail "could not preprocess <rmgui/rmgui.h>"
tr '\n' ' ' < "$out/umbrella.i" > "$out/umbrella.txt"
grep -o 'enum[ A-Za-z0-9_]*{[^}]*}' "$out/umbrella.txt" | sed 's/^[^{]*{//; s/}$//' |
    tr ',' '\n' | sed 's/=.*//; s/^[ \t]*//; s/[ \t]*$//' |
    grep -E '^RMGUI_[A-Z0-9_]+$' | sort -u > "$out/surface-enums.txt"
cat "$inc"/rmgui/*.h |
    sed -n 's/^[ \t]*#[ \t]*define[ \t]\{1,\}\(RMGUI_[A-Z0-9_]*\)[ \t]\{1,\}[^ \t].*$/\1/p' |
    sort -u | comm -23 - "$out/surface-enums.txt" > "$out/surface-macros.txt"
for s in functions enums macros; do
    [ -s "$out/surface-$s.txt" ] || fail "could not extract the public $s"
done

# enum_members <RMGUI_X>: every enumerator of the enum declaring <RMGUI_X>,
# in declaration order
enum_members() {
    grep -o 'enum[ A-Za-z0-9_]*{[^}]*}' "$out/umbrella.txt" |
        grep -E "[{ ,]$1[ ,=}]" | sed 's/^[^{]*{//; s/}$//' | tr ',' '\n' |
        sed 's/=.*//; s/^[ \t]*//; s/[ \t]*$//' | grep -E '^RMGUI_[A-Z0-9_]+$'
}
# enum_index <RMGUI_X>: the position of <RMGUI_X> in its enum, from 0
enum_index() {
    enum_members "$1" | awk -v name="$1" '$0 == name { print NR - 1; exit }'
}

# ------------------------------------------------------- 1. the receipts
show receipt-boot --page 0 --receipt || fail "the surface did not render page 0"
pages=$(sed -n 's/^rmgui-showcase: target=[a-z]* .*pages=\([0-9]*\) .*/\1/p' \
    "$out/receipt-boot.txt")
[ -n "$pages" ] && [ "$pages" -gt 0 ] || fail "the surface published no page count"
listed=$(grep -c '^rmgui-showcase: PAGE ' "$out/receipt-boot.txt" || true)
[ "$listed" = "$pages" ] ||
    fail "the page table lists $listed pages, the surface reports $pages"
kind_of() {
    sed -n "s/^rmgui-showcase: PAGE page=$1 .* kind=\([a-z]*\)\$/\1/p" \
        "$out/receipt-boot.txt"
}
class_pages=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) .* kind=class$/\1/p' \
    "$out/receipt-boot.txt")
class_page_count=$(printf '%s\n' "$class_pages" | grep -c . || true)
max_nodes=0
max_open=0
for page in $(seq 0 $((pages - 1))); do
    kind=$(kind_of "$page")
    case $kind in
    class | kernel | exhibit) ;;
    *) fail "page $page publishes no kind (class, kernel or exhibit)" ;;
    esac
    show "receipt-$page" --page "$page" --receipt || fail "page $page did not render"
    nodes=$(nodes_of "$out/receipt-$page.txt")
    [ -n "$nodes" ] || fail "page $page emitted no node count"
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "page $page arranged $nodes nodes, at or over RMGUI_LAYOUT_MAX_NODES=$NODE_CAP"
    [ "$nodes" -le "$max_nodes" ] || max_nodes=$nodes
    if [ "$kind" != exhibit ]; then
        specs_agree "$out/receipt-$page.txt" "$page" ||
            fail "a specimen's painted pixel disagrees with the installed declaration (page $page)"
    fi
    text_boxed "$out/receipt-$page.txt" ||
        fail "page $page paints text or specimen content outside its box, or truncates a name"

    # The same page with the Settings window open over it.
    show "settings-$page" --page "$page" --click settings --receipt ||
        fail "page $page did not open the Settings window"
    nodes=$(nodes_of "$out/settings-$page.txt")
    [ -n "$nodes" ] || fail "page $page with the Settings window emitted no node count"
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "page $page with the Settings window arranged $nodes nodes, at or over RMGUI_LAYOUT_MAX_NODES=$NODE_CAP"
    [ "$nodes" -le "$max_open" ] || max_open=$nodes
    awk '
        /^rmgui-showcase: SETTINGS / {
            for (i = 3; i <= NF; ++i) {
                split($i, kv, "=");
                v[kv[1]] = kv[2];
            }
            split(v["frame"], f, ",");
            split(v["surface"], s, "x");
            if (v["open"] != "1" || v["minimized"] != "0" || v["layer"] != "MODELESS" ||
                f[3] <= 0 || f[4] <= 0 || f[1] < 0 || f[2] < 0 ||
                f[1] + f[3] > s[1] + 0 || f[2] + f[4] > s[2] + 0) { print; bad = 1 }
            seen++
        }
        END { exit bad || seen != 1 ? 1 : 0 }' "$out/settings-$page.txt" ||
        fail "page $page: the Settings window is not an open MODELESS layer inside the surface"
    text_boxed "$out/settings-$page.txt" ||
        fail "page $page with the Settings window paints text outside its box, or truncates a name"
done

cat "$out"/receipt-[0-9]*.txt > "$out/receipts.txt"
for class in $CLASSES; do
    hosts=$(grep -c "^rmgui-showcase: PAGE .*class[0-9]*=$class\( \|$\)" \
        "$out/receipt-0.txt" || true)
    [ "$hosts" = "1" ] ||
        fail "RMGUI_STYLE_CLASS_$class appears on $hosts pages of the page table, expected exactly 1"
    grep -q "SPEC .*vocabulary=$class " "$out/receipts.txt" ||
        fail "no specimen for $class"
done
for kind in $KINDS; do
    grep -q "SPEC .*vocabulary=$kind states=0 names=- " "$out/receipts.txt" ||
        fail "no kernel-vocabulary specimen for RMGUI_LAYOUT_NODE_KIND_$kind"
done
live_pages=$(grep -c '^rmgui-showcase: SPEC .*live=1' "$out/receipts.txt" || true)
[ "$class_page_count" -gt 0 ] && [ "$live_pages" = "$class_page_count" ] ||
    fail "$live_pages live elements across $class_page_count class pages: every class page must have exactly one"

# ------------------------------------------- 2. the live element's state SET
live_states_at() {
    sed -n 's/^rmgui-showcase: LIVE .*states=\([0-9]*\) names=.*/\1/p' "$1" |
        sed -n "$2p"
}

for page in $class_pages; do
    label=$(sed -n "s/^rmgui-showcase: target=[a-z]* .*page=$page label=\([A-Z_]*\) nodes.*/\1/p" \
        "$out/receipt-$page.txt")
    # Seven observations in one process: hover; hover+pressed;
    # hover+focused+selected; focused+selected (pointer left); focused
    # (clicked again, selection cleared); disabled+selected;
    # focused+disabled+selected.
    show "interact-$page" --page "$page" \
        --pointer live --receipt \
        --press --receipt \
        --release --receipt \
        --leave --receipt \
        --click live --leave --receipt \
        --click live --click toggle --leave --receipt \
        --click live --click live --leave --receipt ||
        fail "interaction script failed on page $page"
    # An activated DROPDOWN opens its popup, whose input scope owns the focus,
    # so FOCUSED is absent while it is open. A DISABLED dropdown never opens,
    # so the last observation keeps the focus the click gave it.
    if [ "$label" = "DROPDOWN" ]; then
        sequence='1 3 17 16 0 24 28'
    else
        sequence='1 3 21 20 4 24 28'
    fi
    n=1
    for expected in $sequence; do
        observed=$(live_states_at "$out/interact-$page.txt" "$n")
        [ "$observed" = "$expected" ] ||
            fail "page $page ($label) step $n reported live states $observed, expected $expected (1 hover, 2 pressed, 4 focused, 8 disabled, 16 selected)"
        n=$((n + 1))
    done
    awk '/^rmgui-showcase: SPEC / && /live=1/ && /sampled=1/ {
            rgb = ""; painted = ""; edge = ""; edge_painted = "";
            for (i = 1; i <= NF; ++i) {
                if ($i ~ /^rgb=/) rgb = substr($i, 5);
                if ($i ~ /^painted=/) painted = substr($i, 9);
                if ($i ~ /^edge_rgb=/) edge = substr($i, 10);
                if ($i ~ /^edge_painted=/) edge_painted = substr($i, 14);
            }
            if (rgb != painted || edge != edge_painted) { print; bad = 1 }
            rows++;
        }
        END { if (rows < 7) { printf("only %d live rows observed\n", rows); bad = 1 }
              exit bad ? 1 : 0 }' "$out/interact-$page.txt" ||
        fail "the live element's painted pixels did not follow its state set on page $page"

    # Tab alone reaches the live element within the page's focus order.
    set -- --page "$page"
    tab=0
    while [ "$tab" -lt 24 ]; do
        set -- "$@" --key tab --receipt
        tab=$((tab + 1))
    done
    show "keyboard-$page" "$@" || fail "keyboard script failed on page $page"
    grep -q '^rmgui-showcase: LIVE .*names=[A-Z+]*FOCUSED' \
        "$out/keyboard-$page.txt" ||
        fail "page $page ($label): Tab never focused the live element"
done

# ------------------------------------------- 3. the scripted interactions
f=$out/x-button.txt
show x-button --page 0 --click live --key space --receipt --key enter --receipt ||
    fail "x-button did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=SPACE .*result=ACTIVATE' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=KEY key=ENTER .*result=ACTIVATE' ||
    fail "x-button: SPACE and ENTER on the focused button did not both ACTIVATE"

f=$out/x-slider.txt
show x-slider --page 2 --click live --key right --key left --key up --key down \
    --key page_up --key page_down --key home --key end --receipt ||
    fail "x-slider did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=END .*target=SLIDER result=CHANGE' &&
    grep -q '^rmgui-showcase: EMIT n=0 event=change value=value=\([0-9]*\) of \1$' "$f" &&
    grep -q '^rmgui-showcase: EMIT n=1 event=change value=value=0 of ' "$f" ||
    fail "x-slider: HOME did not reach the minimum and END the maximum"

f=$out/x-dropdown.txt
show x-dropdown --page 1 --click live --receipt --key down --key page_down \
    --key page_up --key up --key home --key end --pointer option:0 --wheel 1 --receipt \
    --key escape --receipt --click live --click option:1 --click row:1 --key down \
    --key page_down --receipt || fail "x-dropdown did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=DROPDOWN result=OPEN' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=WHEEL .*target=DROPDOWN' &&
    receipt_has "$f" 3 '^rmgui-showcase: INPUT event=KEY key=ESCAPE .*target=DROPDOWN result=CANCEL' &&
    receipt_has "$f" 4 '^rmgui-showcase: EMIT n=[0-9] event=change value=selected=1 ' ||
    fail "x-dropdown: the popup did not OPEN, take the wheel, CANCEL on ESC and pick option 1"

f=$out/x-field.txt
show x-field --page 4 --click live --key end --text xy --key backspace --key home \
    --key delete --key shift+right --key shift+right --key ctrl+end --receipt \
    --click field-adopt --pointer live --wheel 2 --click live --key enter --receipt ||
    fail "x-field did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=END mods=CTRL target=FIELD' &&
    receipt_has "$f" 1 '^rmgui-showcase: EMIT n=0 event=change value=text="ype herex"$' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=KEY key=ENTER .*target=FIELD result=SUBMIT' &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=0 event=submit ' ||
    fail "x-field: typing, deletion, the modified keys and the SUBMIT of the adopted text did not all land"

# The actions are picked from the popup after a context click, not from the
# docked demonstration: the popup is the menu a user actually opens. Paste
# stays open because it is disabled; the next action uses that same popup.
f=$out/x-menu.txt
set -- --page 7
for action in $(enum_members RMGUI_CONTEXT_MENU_ACTION_CUT | grep -v '_COUNT$'); do
    set -- "$@" --context 500,400 --click "menu-action:$(enum_index "$action")" --receipt
done
show x-menu "$@" || fail "x-menu did not run"
for action in $(enum_members RMGUI_CONTEXT_MENU_ACTION_CUT | grep -v '_COUNT$'); do
    k=$(enum_index "$action")
    if [ "$action" = RMGUI_CONTEXT_MENU_ACTION_PASTE ]; then
        expected='result=NONE'
    else
        expected="result=ACTION value=$k\$"
    fi
    receipt_has "$f" $((k + 1)) "^rmgui-showcase: INPUT .*target=CONTEXT_MENU $expected" ||
        fail "x-menu: a click on $action did not report $expected (PASTE is disabled)"
done

f=$out/x-tab.txt
show x-tab --page 5 --click tab:1 --receipt --key enter --receipt || fail "x-tab did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=panel-strip result=CHANGE value=1$' &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=0 event=change value=selected=1 .* focus=panel$' ||
    fail "x-tab: a click did not select tab 1, or ENTER did not move the focus into its panel"

f=$out/x-window.txt
show x-window --page 6 --pointer window-minimize --click window-minimize --receipt \
    --click window-minimize --click close --receipt || fail "x-window did not run"
minimize=$(enum_index RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE)
close=$(enum_index RMGUI_WINDOW_FRAME_CONTROL_CLOSE)
receipt_has "$f" 1 "^rmgui-showcase: INPUT .*target=WINDOW_FRAME result=ACTION value=$minimize\$" &&
    receipt_has "$f" 1 '^rmgui-showcase: EMIT n=0 event=activate value=control=minimize minimized=1$' &&
    receipt_has "$f" 2 "^rmgui-showcase: INPUT .*target=WINDOW_FRAME result=ACTION value=$close\$" &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=1 event=activate value=control=minimize minimized=0$' ||
    fail "x-window: minimize, restore and close did not report their controls"

# The Settings window: every chrome part under the pointer, a move, an
# oversize and an undersize resize, a page switch, an edit, minimize and
# restore, Tab cycling into and out of the window, close and reopen, a
# smaller surface; then a slider press released over the chrome, and a held
# move, a minimize and a close reported on the input line. r counts the
# receipts; r_<step> names the one of a step.
f=$out/x-settings.txt
parts=$(enum_members RMGUI_WINDOW_FRAME_PART_NONE | sed 's/^RMGUI_WINDOW_FRAME_PART_//' |
    grep -v '^NONE$')
set -- --page 0 --click settings --receipt
r=1
k=0
for part in $parts; do
    set -- "$@" --pointer "settings-part:$k" --receipt
    k=$((k + 1))
done
r_parts=$((r + 1))
r=$((r + k))
set -- "$@" --pointer settings-content --receipt \
    --drag settings-part:0 @-200,60 --receipt \
    --drag "settings-part:$((k - 1))" @3000,3000 --receipt \
    --drag "settings-part:$((k - 1))" @-3000,-3000 --receipt \
    --drag settings-part:5 @-40,-40 --receipt \
    --page 5 --receipt \
    --var 0,0,5 --receipt \
    --click settings-minimize --receipt \
    --click settings-minimize --receipt
r_content=$((r + 1))
r_move=$((r + 2))
r_big=$((r + 3))
r_small=$((r + 4))
r_lt=$((r + 5))
r_page=$((r + 6))
r_var=$((r + 7))
r_min=$((r + 8))
r_restore=$((r + 9))
r=$((r + 9))
tab=0
while [ "$tab" -lt 40 ]; do
    set -- "$@" --key tab --receipt
    tab=$((tab + 1))
done
r_tabs=$((r + 1))
r=$((r + tab))
lb=$(($(enum_index RMGUI_WINDOW_FRAME_PART_RESIZE_LB) - 1))
set -- "$@" --key shift_tab --receipt --click settings-close --receipt \
    --click settings --receipt --resize 720x520 --receipt \
    --page 2 --pointer live --press --pointer settings-part:0 --release --receipt \
    --pointer live --receipt \
    --pointer settings-part:0 --press --pointer "settings-part:$lb" --receipt \
    --release --click settings-minimize --receipt \
    --click settings-minimize --click settings-close --receipt
r_close=$((r + 2))
r_reopen=$((r + 3))
r_resize=$((r + 4))
r_held_release=$((r + 5))
r_hover=$((r + 6))
r_held_move=$((r + 7))
r_minimize=$((r + 8))
r_close_input=$((r + 9))
show x-settings "$@" || fail "x-settings did not run"
frame_at() {
    frame=$(field_of "$f" SETTINGS "$1" frame)
    [ -n "$frame" ] || fail "x-settings: no SETTINGS line in receipt $1"
    printf '%s\n' "$frame" | tr ',' ' '
}
min_at() {
    field_of "$f" SETTINGS "$1" min | tr ',' ' '
}
n=$r_parts
for part in $parts; do
    [ "$(field_of "$f" SETTINGS "$n" part)" = "$part" ] ||
        fail "x-settings: settings-part:$((n - r_parts)) reads part=$(field_of "$f" SETTINGS "$n" part), expected $part"
    n=$((n + 1))
done
[ "$(field_of "$f" SETTINGS "$r_content" part)" = NONE ] ||
    fail "x-settings: the window content is not part NONE"
# shellcheck disable=SC2046
set -- $(frame_at "$r_content") $(frame_at "$r_move")
[ "$5" -eq $(($1 - 200)) ] && [ "$6" -eq $(($2 + 60)) ] && [ "$7" -eq "$3" ] &&
    [ "$8" -eq "$4" ] || fail "x-settings: the MOVE drag did not move the frame by -200,60 ($*)"
# shellcheck disable=SC2046
set -- $(frame_at "$r_big")
[ $(($1 + $3)) -eq 1180 ] && [ $(($2 + $4)) -eq 760 ] ||
    fail "x-settings: the oversize resize is not clamped to the 1180x760 surface ($*)"
# shellcheck disable=SC2046
set -- $(frame_at "$r_small") $(min_at "$r_small")
[ "$3" -eq "$5" ] && [ "$4" -eq "$6" ] ||
    fail "x-settings: the undersize resize did not stop at the measured minimum ($*)"
# shellcheck disable=SC2046
set -- $(frame_at "$r_small") $(frame_at "$r_lt")
[ "$5" -eq $(($1 - 40)) ] && [ "$6" -eq $(($2 - 40)) ] &&
    [ "$7" -eq $(($3 + 40)) ] && [ "$8" -eq $(($4 + 40)) ] ||
    fail "x-settings: the top-left resize did not grow the frame by 40,40 ($*)"
lt=$(field_of "$f" SETTINGS "$r_lt" frame)
[ "$(field_of "$f" SETTINGS "$r_page" frame)" = "$lt" ] ||
    fail "x-settings: the frame changed across a page switch"
receipt_has "$f" "$r_var" '^rmgui-showcase: PLAY page=5 .* edits=1 .*diagnostic=""$' ||
    fail "x-settings: --var did not install one edit through the open window"
# shellcheck disable=SC2046
set -- $(frame_at "$r_min") $(min_at "$r_min")
[ "$(field_of "$f" SETTINGS "$r_min" minimized)" = 1 ] &&
    [ "$(field_of "$f" SETTINGS "$r_min" rows)" = 0 ] && [ "$4" -eq "$6" ] ||
    fail "x-settings: minimize did not collapse the window to its title bar ($*)"
[ "$(field_of "$f" SETTINGS "$r_restore" minimized)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS "$r_restore" frame)" = "$lt" ] ||
    fail "x-settings: the second minimize did not restore the frame"
awk -v first="$r_tabs" -v last="$((r_tabs + 39))" '
    $2 == "SETTINGS" && ++n >= first && n <= last {
        if ($0 ~ / focus=1$/) inside = 1; else outside = 1
    }
    END { exit inside && outside ? 0 : 1 }' "$f" ||
    fail "x-settings: Tab did not cycle into and out of the window"
[ "$(field_of "$f" SETTINGS "$r_close" open)" = 0 ] &&
    [ "$(field_of "$f" SETTINGS "$r_reopen" open)" = 1 ] &&
    [ "$(field_of "$f" SETTINGS "$r_reopen" frame)" = "$lt" ] ||
    fail "x-settings: close and reopen did not keep the frame"
# shellcheck disable=SC2046
set -- $(frame_at "$r_resize")
[ "$(field_of "$f" SETTINGS "$r_resize" surface)" = 720x520 ] && [ "$1" -ge 0 ] &&
    [ "$2" -ge 0 ] && [ $(($1 + $3)) -le 720 ] && [ $(($2 + $4)) -le 520 ] ||
    fail "x-settings: the window left the 720x520 surface ($*)"
receipt_has "$f" "$r_held_release" '^rmgui-showcase: LIVE page=2 label=SLIDER .* names=NORMAL ' &&
    receipt_has "$f" "$r_held_release" '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=SLIDER ' &&
    receipt_has "$f" "$r_hover" '^rmgui-showcase: LIVE page=2 label=SLIDER .* names=HOVER ' &&
    receipt_has "$f" "$r_hover" '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=SLIDER result=NONE ' ||
    fail "x-settings: a slider press released over the window chrome did not end at the slider"
move=$(enum_index RMGUI_WINDOW_FRAME_PART_MOVE)
receipt_has "$f" "$r_held_move" "^rmgui-showcase: INPUT event=POINTER_MOVE .*target=settings-window result=CHANGE value=$move\$" &&
    receipt_has "$f" "$r_minimize" "^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=settings-window result=ACTION value=$minimize\$" &&
    receipt_has "$f" "$r_close_input" "^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=settings-window result=ACTION value=$close\$" &&
    [ "$(field_of "$f" SETTINGS "$r_close_input" open)" = 0 ] ||
    fail "x-settings: the input line did not pair the window's drag, minimize and close with their pointer events"

f=$out/x-io.txt
show x-io --page 0 --click settings --export --export-text "$out/export.kdl" \
    --style "$out/export.kdl" --receipt || fail "x-io did not run"
bytes=$(sed -n 's/^rmgui-showcase: export serial=[0-9]* ok=1 bytes=\([0-9]*\) .*/\1/p' "$f")
[ -n "$bytes" ] && [ "$bytes" -eq "$(wc -c < "$out/export.kdl")" ] &&
    receipt_has "$f" 1 '^rmgui-showcase: PLAY .* generation=2 .*diagnostic=""$' ||
    fail "x-io: the export did not verify, write its bytes and install back"

f=$out/x-scroll.txt
step=$(grep -o 'RMGUI_SCROLL_WHEEL_STEP *= *[0-9]*' "$out/umbrella.txt" | sed 's/.*= *//')
[ -n "$step" ] || fail "could not read RMGUI_SCROLL_WHEEL_STEP from <rmgui/rmgui.h>"
show x-scroll --page 12 --pointer scroll-y --wheel 2 --pointer scroll-x --wheel 3 \
    --pointer scroll-both --wheel 1 --receipt --drag scroll-thumb:0 @0,40 \
    --click pane-bottom --click pane-top --receipt \
    --drag scroll-both @-200,0 --receipt || fail "x-scroll did not run"
receipt_has "$f" 1 "^rmgui-showcase: INPUT event=WHEEL .*target=scroll-both result=CHANGE value=$step\$" &&
    receipt_has "$f" 2 "^rmgui-showcase: HOT hotspot=scroll-x .* offset=$((3 * step)),0 " &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT .*target=pane-top result=ACTIVATE' ||
    fail "x-scroll: one notch did not move by RMGUI_SCROLL_WHEEL_STEP=$step, or the X pane or the host pane did not scroll"
receipt_has "$f" 2 "^rmgui-showcase: HOT hotspot=scroll-both .* offset=0,$step max=[1-9][0-9]*," &&
    receipt_has "$f" 3 "^rmgui-showcase: HOT hotspot=scroll-both .* offset=200,$step " ||
    fail "x-scroll: dragging the BOTH pane's content 200 px left did not pan its x offset from 0 to 200"

f=$out/x-overlay.txt
places=$(enum_members RMGUI_LAYOUT_PLACE_BELOW | sed 's/^RMGUI_LAYOUT_PLACE_//')
set -- --page 13
p=0
for place in $places; do
    set -- "$@" --click "place:$p" --receipt --key escape
    p=$((p + 1))
done
set -- "$@" --pointer tooltip-anchor --receipt --leave --click modal-open \
    --key tab --receipt --key tab --receipt --key escape --receipt \
    --click modal-open --click modal-ok --receipt
show x-overlay "$@" || fail "x-overlay did not run"
n=1
for place in $places; do
    receipt_has "$f" "$n" "^rmgui-showcase: EMIT n=0 event=placed value=asked=$place placed=[A-Z_]+ " ||
        fail "x-overlay: place:$((n - 1)) did not open a popup asked $place with its placement read back"
    n=$((n + 1))
done
awk '/^rmgui-showcase: EMIT n=0 event=placed / {
        split($5, a, "="); split($6, p, "=");
        if (a[3] != p[2]) flipped = 1
    }
    END { exit flipped ? 0 : 1 }' "$f" ||
    fail "x-overlay: no popup at the sheet's edge flipped (placement is not read back)"
receipt_has "$f" $((n + 1)) '^rmgui-showcase: EMIT n=0 event=focus value=cell=[a-z-]+ layer=MODAL$' &&
    receipt_has "$f" $((n + 2)) '^rmgui-showcase: EMIT n=0 event=focus value=cell=[a-z-]+ layer=MODAL$' &&
    receipt_has "$f" $((n + 3)) '^rmgui-showcase: INPUT event=KEY key=ESCAPE .*target=modal result=CANCEL' &&
    receipt_has "$f" $((n + 4)) '^rmgui-showcase: INPUT .*target=modal result=ACTIVATE' ||
    fail "x-overlay: Tab left the modal, or ESC and OK did not close it"

f=$out/x-kernel.txt
show x-kernel --page 8 --pointer 400,300 --receipt --click settings \
    --pointer settings-content --receipt || fail "x-kernel did not run"
receipt_has "$f" 1 '^rmgui-showcase: KERNEL .*demo=pointer .* hit=1 .* contains=1 settings=0$' &&
    receipt_has "$f" 2 '^rmgui-showcase: KERNEL .*demo=pointer .* hit=1 .* contains=1 settings=1$' ||
    fail "x-kernel: the pointer probe did not hit the page, then the Settings window"

f=$out/x-layout.txt
show x-layout --page 11 --click layout-grow --receipt || fail "x-layout did not run"
clip_w() {
    sed -n 's/^rmgui-showcase: TEXT .* text="CLIP, \([0-9]*\) px"$/\1/p' "$1"
}
before=$(clip_w "$out/receipt-11.txt")
after=$(clip_w "$f")
[ -n "$before" ] && [ -n "$after" ] && [ "$before" != "$after" ] &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=layout-grow result=ACTIVATE' ||
    fail "x-layout: the grow button did not update the CLIP box ($before -> $after)"
receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=layout-scroll .* label="axes=X content=[0-9]*x[0-9]* max=[1-9][0-9]*,0"' &&
    receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=layout-scroll .* label="axes=BOTH content=[0-9]*x[0-9]* max=[1-9][0-9]*,[1-9][0-9]*"' ||
    fail "x-layout: the SCROLL_X box does not overflow x, or the SCROLL_BOTH box does not overflow both axes"

f=$out/x-draw.txt
show x-draw --page 9 --click draw-resize --receipt || fail "x-draw did not run"
scratch() {
    sed -n 's/^rmgui-showcase: TEXT .* text="scratch \([0-9]*x[0-9]*\),.*/\1/p' "$1"
}
before=$(scratch "$out/receipt-9.txt")
after=$(scratch "$f")
[ -n "$before" ] && [ -n "$after" ] && [ "$before" != "$after" ] &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=draw-resize result=ACTIVATE' ||
    fail "x-draw: the resize button did not resize the scratch framebuffer ($before -> $after)"

f=$out/x-lifecycle.txt
show x-lifecycle --page 9 --page 10 --page 16 --page 0 --receipt || fail "x-lifecycle did not run"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_fb_free pages=([A-Z_]+,)*DRAW(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_font_fini pages=([A-Z_]+,)*TEXT(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_layer_free pages=([A-Z_]+,)*MOTION(,|$)' "$f" ||
    fail "x-lifecycle: leaving DRAW did not free its framebuffer, leaving TEXT did not finalize its font, or leaving MOTION did not free its layers"

# record <kind> <file> <n> <group> [<key>]: on the n-th <kind> line of
# <file>, the value of `<group>=` (or `<group>:`), or of `<key>:` inside it
# (`card=rect:X,Y,W,H,slot:B,...` -> rect gives X,Y,W,H).
record() {
    awk -v kind="$1" -v n="$3" -v grp="$4" -v key="${5:-}" '
        $2 == kind && ++seen == n {
            for (i = 3; i <= NF; ++i) {
                if (index($i, grp "=") != 1 && index($i, grp ":") != 1) continue
                v = substr($i, length(grp) + 2)
                if (key == "") { print v; exit }
                m = split(v, part, ",")
                out = ""; on = 0
                for (j = 1; j <= m; ++j) {
                    if (part[j] ~ /^[a-z_]+:/) {
                        if (on) break
                        if (index(part[j], key ":") == 1) { on = 1; out = substr(part[j], length(key) + 2) }
                    } else if (on) {
                        out = out "," part[j]
                    }
                }
                print out; exit
            }
        }' "$2"
}
# The MOTION page (page 16). motion <file> <n> <group> [<key>]: record of
# the n-th MOTION line.
motion() {
    record MOTION "$@"
}
# pixel <raw> <width> <x> <y>: "R G B" of one sheet pixel
pixel() {
    od -An -tu1 -j $((($4 * $2 + $3) * 4)) -N3 "$1" | tr -s ' '
}

# x-motion-shake: activate starts the sine shake, and it returns to rest on
# exactly the pixels it left. Catches a shake that never starts (R2's pixels
# equal R1's) and one that does not come back exactly (R3's differ).
f=$out/x-motion-shake.txt
show x-motion-shake --page 16 --click shake --leave --advance 2000 --receipt \
    --key space --advance 80 --receipt --advance 2000 --receipt ||
    fail "x-motion-shake did not run"
rest=$(motion "$f" 1 shake digest)
[ "$(motion "$f" 1 shake dx)" = 0 ] && [ "$(motion "$f" 2 shake dx)" != 0 ] &&
    [ "$(motion "$f" 2 moving)" = 1 ] && [ "$(motion "$f" 2 shake digest)" != "$rest" ] &&
    [ "$(motion "$f" 3 shake dx)" = 0 ] && [ "$(motion "$f" 3 moving)" = 0 ] &&
    [ "$(motion "$f" 3 wake)" = 0 ] && [ "$(motion "$f" 3 shake digest)" = "$rest" ] ||
    fail "x-motion-shake: SPACE did not shake the button, or it did not return to its resting pixels"

# x-motion-refuse: a press on the DISABLED button reports no activation and
# starts the noise refusal shake, which settles. Catches a refusal routed as
# an activation, and a refusal with no feedback.
f=$out/x-motion-refuse.txt
show x-motion-refuse --page 16 --click locked --advance 60 --receipt --advance 2000 \
    --receipt || fail "x-motion-refuse did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=locked result=NONE ' &&
    [ "$(motion "$f" 1 refuse dx)" != 0 ] && [ "$(motion "$f" 1 moving)" = 1 ] &&
    [ "$(motion "$f" 2 refuse dx)" = 0 ] && [ "$(motion "$f" 2 moving)" = 0 ] ||
    fail "x-motion-refuse: a press on the DISABLED button activated it, or did not shake it and settle"

# x-motion-lift: a grabbed card lifts (scale, shadow), sways with the
# pointer's velocity (right: clockwise, then back), paints above slot B's
# border it is dragged over, and is not hit where only its visual lies; the
# drop, off slot B's centre, commits the layout (a hit test at the drop point
# finds the card inside slot B) and every spring, the offset carrying the
# card from the drop point to its new place included, comes to rest.
# Catches sway ignoring velocity, a lift painted under its neighbours, hit
# testing moved by the transform, a layout never committed, and a drop that
# never settles.
f=$out/x-motion-lift.txt
lift_script="--page 16 --pointer card --press --advance 100 --pointer @40,0 --advance 16
    --pointer @40,0 --advance 16"
# shellcheck disable=SC2086
show x-motion-lift $lift_script --receipt --sheet "$out/lift-1.raw" \
    --pointer @-40,0 --advance 16 --pointer @-40,0 --advance 16 --receipt \
    --pointer slot-b --pointer @30,20 --advance 16 --release --advance 3000 --receipt \
    --pointer @0,0 --receipt || fail "x-motion-lift did not run"
rot1=$(motion "$f" 1 card rotation)
rot2=$(motion "$f" 2 card rotation)
[ "$(motion "$f" 1 card held)" = 1 ] && [ "$(motion "$f" 1 card scale)" -gt 65536 ] &&
    [ "$(motion "$f" 1 card shadow)" -gt 0 ] && [ "$rot1" -gt 0 ] &&
    [ "$(motion "$f" 1 hit_visual)" != card ] && [ "$rot2" -lt "$rot1" ] ||
    fail "x-motion-lift: the held card did not lift, sway with the pointer ($rot1 then $rot2) or keep its hit area"
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=slot-b .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' \
    "$out/receipt-16.txt") $(motion "$f" 1 card rect | tr ',' ' ')
[ "$#" = 8 ] || fail "x-motion-lift: no slot-b hotspot or card rect"
slot_x=$1 slot_y=$2 slot_w=$3 slot_h=$4 card_y=$6 card_h=$8
show x-motion-rest --page 16 --sheet "$out/lift-0.raw" || fail "x-motion-lift: the resting sheet did not render"
[ "$(pixel "$out/lift-1.raw" 1180 "$slot_x" $((card_y + card_h / 2)))" != \
    "$(pixel "$out/lift-0.raw" 1180 "$slot_x" $((card_y + card_h / 2)))" ] ||
    fail "x-motion-lift: slot B's border shows through the lifted card (painted under its neighbour)"
# shellcheck disable=SC2046
set -- $(motion "$f" 3 card rect | tr ',' ' ')
[ "$(motion "$f" 3 card held)" = 0 ] && [ "$(motion "$f" 3 moving)" = 0 ] &&
    [ "$(motion "$f" 3 wake)" = 0 ] && [ "$(motion "$f" 3 card slot)" = B ] &&
    [ "$(motion "$f" 3 card offset)" = 0,0 ] && [ "$(motion "$f" 3 card scale)" = 65536 ] &&
    [ "$(motion "$f" 3 card rotation)" = 0 ] && [ "$(motion "$f" 3 card shadow)" = 0 ] &&
    [ "$1" -ge "$slot_x" ] && [ $(($1 + $3)) -le $((slot_x + slot_w)) ] &&
    [ "$2" -ge "$slot_y" ] && [ $(($2 + $4)) -le $((slot_y + slot_h)) ] &&
    receipt_has "$f" 4 '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=card ' ||
    fail "x-motion-lift: the dropped card did not come to rest arranged in slot B"

# x-motion-partition: the lift script with one advance split two ways
# paints the same bytes, in flight and at rest, while held across the
# pointer's idle deadline too. Catches frame-count dependence, per-call
# rounding, and a sway that drops at the next call instead of at the
# deadline.
for split in "150:50 100" "3000:1234 1766"; do
    whole=${split%%:*}
    parts=${split#*:}
    set --
    for ms in $parts; do set -- "$@" --advance "$ms"; done
    # shellcheck disable=SC2086
    show x-motion-partition-a $lift_script --pointer slot-b --pointer @30,20 --advance 16 \
        --release --advance "$whole" --sheet "$out/part-a.raw" &&
        show x-motion-partition-b $lift_script --pointer slot-b --pointer @30,20 --advance 16 \
            --release "$@" --sheet "$out/part-b.raw" || fail "x-motion-partition did not run"
    cmp -s "$out/part-a.raw" "$out/part-b.raw" ||
        fail "x-motion-partition: --advance $whole and --advance $parts after the drop paint different sheets"
done
# shellcheck disable=SC2086
show x-motion-partition-a $lift_script --advance 120 --sheet "$out/part-a.raw" &&
    show x-motion-partition-b $lift_script --advance 60 --advance 60 \
        --sheet "$out/part-b.raw" || fail "x-motion-partition did not run"
cmp -s "$out/part-a.raw" "$out/part-b.raw" ||
    fail "x-motion-partition: a held card paints differently after --advance 120 and --advance 60 --advance 60 (its idle deadline falls in the first 60)"
rm -f "$out"/lift-*.raw "$out"/part-*.raw

# x-motion-pop: the badge pops in past full size and settles at it. Catches
# a linear or clamped pop.
f=$out/x-motion-pop.txt
show x-motion-pop --page 16 --click pop --advance 120 --receipt --advance 120 --receipt \
    --advance 400 --receipt || fail "x-motion-pop did not run"
s1=$(motion "$f" 1 pop scale)
s2=$(motion "$f" 2 pop scale)
{ [ "$s1" -gt 65536 ] || [ "$s2" -gt 65536 ]; } &&
    [ "$(motion "$f" 3 pop scale)" = 65536 ] && [ "$(motion "$f" 3 pop opacity)" = 255 ] &&
    [ "$(motion "$f" 3 moving)" = 0 ] ||
    fail "x-motion-pop: the badge did not overshoot ($s1, $s2) and settle at scale 65536"

# x-motion-score: 0 -> 1250 on a linear 1000 ms tween reads 313 at 250 ms
# (the round-half-up mix of 0..1250 at 16384) and 1250 from 1000 ms. Catches
# a wrong mix rounding and a tween that does not saturate.
f=$out/x-motion-score.txt
show x-motion-score --page 16 --click score --advance 250 --receipt --advance 750 \
    --receipt || fail "x-motion-score did not run"
[ "$(motion "$f" 1 score)" = 313/1250 ] && [ "$(motion "$f" 2 score)" = 1250/1250 ] ||
    fail "x-motion-score: the count-up read $(motion "$f" 1 score) and $(motion "$f" 2 score)"

# x-motion-flash: the flash covers the sheet's background, then is gone
# from it. Catches a flash that sticks.
f=$out/x-motion-flash.txt
show x-motion-flash --page 16 --click flash --receipt --sheet "$out/flash-1.raw" \
    --advance 260 --receipt --sheet "$out/flash-2.raw" || fail "x-motion-flash did not run"
show x-motion-flash-bg --page 16 --sheet "$out/flash-0.raw" || fail "x-motion-flash did not run"
bg=$(pixel "$out/flash-0.raw" 1180 1179 759)
[ "$(motion "$f" 1 flash alpha)" = 200 ] && [ "$(pixel "$out/flash-1.raw" 1180 1179 759)" != "$bg" ] &&
    [ "$(motion "$f" 2 flash alpha)" = 0 ] && [ "$(pixel "$out/flash-2.raw" 1180 1179 759)" = "$bg" ] ||
    fail "x-motion-flash: the flash did not cover the background, or did not leave it"
rm -f "$out"/flash-*.raw

# x-motion-identity: a button through rmgui_layer_begin with
# RMGUI_LAYER_IDENTITY leaves the bytes plain painting leaves. Catches the
# identity routed through the surface.
[ "$(motion "$out/receipt-16.txt" 1 identity_equal)" = 1 ] ||
    fail "x-motion-identity: the identity layer did not paint what plain painting paints"

# The EFFECTS page (page 17). effects <file> <n> <group> [<key>]: record of
# the n-th FX line; live <file> <n> <pool>: that pool's live count.
effects() {
    record FX "$@"
}
live() {
    v=$(effects "$1" "$2" "$3" live)
    printf '%s\n' "${v%/*}"
}
# shellcheck disable=SC2046
set -- $(sed -n 's/^rmgui-showcase: HOT hotspot=backdrop .* rect=\([0-9]*\),\([0-9]*\),\([0-9]*\),\([0-9]*\) .*/\1 \2 \3 \4/p' \
    "$out/receipt-17.txt")
[ "$#" = 4 ] || fail "x-fx: page 17 publishes no backdrop (page body) hotspot"
body_x=$1 body_y=$2 body_w=$3 body_h=$4

# x-fx-pool: a burst takes its count, a full pool refuses the rest and
# counts them, and every particle dies, idling the host. Catches a pool
# written past its capacity, a refusal not counted, and particles that
# never die (or a wake that never returns to 0).
f=$out/x-fx-pool.txt
show x-fx-pool --page 17 --seed 7 --click confetti --advance 16 --receipt \
    --click confetti --click confetti --advance 16 --receipt --advance 6000 --receipt ||
    fail "x-fx-pool did not run"
[ "$(effects "$f" 1 confetti live)" = 160/256 ] && [ "$(effects "$f" 1 confetti spawned)" = 160 ] &&
    [ "$(effects "$f" 1 confetti refused)" = 0 ] && [ "$(effects "$f" 1 wake)" = 1 ] &&
    [ "$(effects "$f" 2 confetti live)" = 256/256 ] && [ "$(effects "$f" 2 confetti refused)" = 224 ] &&
    [ "$(effects "$f" 3 confetti live)" = 0/256 ] && [ "$(effects "$f" 3 moving)" = 0 ] &&
    [ "$(effects "$f" 3 wake)" = 0 ] ||
    fail "x-fx-pool: bursts of 160 into 256 slots read $(effects "$f" 1 confetti), $(effects "$f" 2 confetti), then $(effects "$f" 3 confetti) wake=$(effects "$f" 3 wake)"

# x-fx-seed: the same seed paints the same burst, in another process and
# after another seed ran in this one; another seed paints another. Catches
# hidden global or time-based randomness, a generator --seed does not
# reseed, and a seed the particles ignore.
for run in a b; do
    show "x-fx-seed-$run" --page 17 --seed 7 --click confetti --advance 300 \
        --sheet "$out/seed-$run.raw" || fail "x-fx-seed did not run"
done
show x-fx-seed-c --page 17 --seed 8 --click confetti --advance 300 --sheet "$out/seed-c.raw" ||
    fail "x-fx-seed did not run"
cmp -s "$out/seed-a.raw" "$out/seed-b.raw" && ! cmp -s "$out/seed-a.raw" "$out/seed-c.raw" ||
    fail "x-fx-seed: seed 7 painted two different sheets, or seed 8 painted seed 7's"
rm -f "$out"/seed-*.raw
f=$out/x-fx-seed.txt
show x-fx-seed --page 17 --seed 7 --click confetti --advance 300 --receipt --advance 6000 \
    --seed 8 --click confetti --advance 300 --receipt --advance 6000 \
    --seed 7 --click confetti --advance 300 --receipt || fail "x-fx-seed did not run"
d1=$(effects "$f" 1 confetti digest)
[ "$(effects "$f" 1 seed)" = 7 ] && [ "$(effects "$f" 2 seed)" = 8 ] &&
    [ "$(effects "$f" 3 seed)" = 7 ] && [ "$(effects "$f" 3 confetti digest)" = "$d1" ] &&
    [ "$(effects "$f" 2 confetti digest)" != "$d1" ] ||
    fail "x-fx-seed: seeds 7, 8, 7 in one run gave confetti digests $d1, $(effects "$f" 2 confetti digest), $(effects "$f" 3 confetti digest)"

# x-fx-sparks: the burst lights the pixels its heads land on, and dies.
# Catches sparks that paint nothing or darken, and sparks that never die.
f=$out/x-fx-sparks.txt
show x-fx-sparks --page 17 --click sparks --advance 40 --receipt --advance 2000 --receipt ||
    fail "x-fx-sparks did not run"
[ "$(live "$f" 1 sparks)" -gt 0 ] && [ "$(effects "$f" 1 sparks lit)" -gt 0 ] &&
    [ "$(effects "$f" 2 sparks live)" = 0/128 ] && [ "$(effects "$f" 2 sparks lit)" = 0 ] &&
    [ "$(effects "$f" 2 wake)" = 0 ] ||
    fail "x-fx-sparks: the burst read $(effects "$f" 1 sparks), then $(effects "$f" 2 sparks) wake=$(effects "$f" 2 wake)"

# x-fx-drag: a press on the stage bursts sparks at the pointer, a drag
# sprays more, and the spray stops at the release (no spark dies within
# 250 ms). Catches a drag that emits nothing and a spray outliving it.
f=$out/x-fx-drag.txt
show x-fx-drag --page 17 --pointer stage --press --advance 16 --receipt --pointer @60,0 \
    --advance 50 --receipt --release --pointer @60,0 --advance 50 --receipt --advance 2000 \
    --receipt || fail "x-fx-drag did not run"
[ "$(live "$f" 1 sparks)" -gt 0 ] && [ "$(live "$f" 2 sparks)" -gt "$(live "$f" 1 sparks)" ] &&
    [ "$(live "$f" 3 sparks)" = "$(live "$f" 2 sparks)" ] &&
    [ "$(live "$f" 4 sparks)" = 0 ] && [ "$(effects "$f" 4 wake)" = 0 ] ||
    fail "x-fx-drag: press, drag, release and rest left $(live "$f" 1 sparks), $(live "$f" 2 sparks), $(live "$f" 3 sparks), $(live "$f" 4 sparks) sparks"

# x-fx-trail: with Trail on, pointer moves drop dots that fade; with it off
# they drop none. Catches a trail that ignores its toggle or never fades.
f=$out/x-fx-trail.txt
show x-fx-trail --page 17 --click trail --pointer stage --advance 16 --pointer @40,0 \
    --advance 16 --pointer @40,0 --advance 16 --receipt --advance 2000 --receipt \
    --click trail --pointer stage --advance 16 --pointer @40,0 --advance 16 --receipt ||
    fail "x-fx-trail did not run"
[ "$(live "$f" 1 trail)" -gt 0 ] && [ "$(live "$f" 2 trail)" = 0 ] &&
    [ "$(effects "$f" 2 wake)" = 0 ] && [ "$(live "$f" 3 trail)" = 0 ] ||
    fail "x-fx-trail: on, rested and off read $(live "$f" 1 trail), $(live "$f" 2 trail), $(live "$f" 3 trail) dots"

# x-fx-partition: one script (a burst, a trail and a drag spray, whose
# emitters fire on the clock) with its last advance split two ways paints
# the same bytes, the first split inside the emitters' window. Catches
# emission per frame or per call, and integrators without fixed substeps.
fx_script="--page 17 --click trail --click confetti --pointer stage --press --advance 10
    --pointer @40,0 --advance 7 --pointer @40,10"
for split in "150:30 120" "3000:1234 1766"; do
    whole=${split%%:*}
    parts=${split#*:}
    # shellcheck disable=SC2046
    set -- $(for ms in $parts; do printf -- '--advance %s ' "$ms"; done)
    # shellcheck disable=SC2086
    show x-fx-partition-a $fx_script --advance "$whole" --sheet "$out/fx-part-a.raw" &&
        show x-fx-partition-b $fx_script "$@" --sheet "$out/fx-part-b.raw" ||
        fail "x-fx-partition did not run"
    cmp -s "$out/fx-part-a.raw" "$out/fx-part-b.raw" ||
        fail "x-fx-partition: --advance $whole and --advance $parts paint different sheets"
done
rm -f "$out"/fx-part-*.raw

# x-fx-clip: mid-burst, confetti has flown outside the page body, and no
# pixel outside the body differs from the same run once every particle is
# gone. Catches particles painted outside the page body.
f=$out/x-fx-clip.txt
show x-fx-clip --page 17 --click confetti --advance 250 --receipt --sheet "$out/clip-1.raw" \
    --advance 6000 --sheet "$out/clip-0.raw" || fail "x-fx-clip did not run"
[ "$(effects "$f" 1 confetti out)" -gt 0 ] ||
    fail "x-fx-clip: no confetti left the page body, so the clip is untested"
{ cmp -l "$out/clip-0.raw" "$out/clip-1.raw" || true; } |
    awk -v w=1180 -v x0="$body_x" -v y0="$body_y" -v bw="$body_w" -v bh="$body_h" '
        { p = int(($1 - 1) / 4); x = p % w; y = int(p / w); ++changed
          if (x < x0 || y < y0 || x >= x0 + bw || y >= y0 + bh) { print x "," y; bad = 1; exit } }
        END { exit bad || changed == 0 ? 1 : 0 }' > "$out/clip-outside.txt" ||
    fail "x-fx-clip: a particle painted outside the page body (at $(cat "$out/clip-outside.txt"))"
rm -f "$out"/clip-*.raw

# x-fx-parallax: with the pointer at rest the near stars sit twice as far
# along as the far ones, both follow the pointer, and the springs settle.
# Catches single-depth and static parallax.
for side in -150,0 150,40; do
    show "x-fx-parallax-${side%%,*}" --page 17 --pointer stage --pointer "@$side" --advance 2000 \
        --receipt || fail "x-fx-parallax did not run"
done
pa=$out/x-fx-parallax--150.txt
pb=$out/x-fx-parallax-150.txt
for p in "$pa" "$pb"; do
    # shellcheck disable=SC2046
    set -- $(effects "$p" 1 parallax far | tr ',' ' ') $(effects "$p" 1 parallax near | tr ',' ' ')
    [ "$#" = 4 ] && [ $(($3 - 2 * $1)) -ge 0 ] && [ $(($3 - 2 * $1)) -le 1 ] &&
        [ $(($4 - 2 * $2)) -ge 0 ] && [ $(($4 - 2 * $2)) -le 1 ] &&
        [ "$(effects "$p" 1 wake)" = 0 ] ||
        fail "x-fx-parallax: far $1,$2 and near $3,$4 are not one depth and twice it, or the springs did not settle"
done
[ "$(effects "$pa" 1 parallax far)" != "$(effects "$pb" 1 parallax far)" ] ||
    fail "x-fx-parallax: the far stars did not follow the pointer"

# x-fx-scheme: the backdrop's base palette starts at the scheme's surface
# colour, under two schemes, and a scheme picked while the page shows paints
# what entering the page under it paints. Catches hard-coded backdrop
# colours and a backdrop cache that ignores a scheme change.
for scheme in gruvbox-dark solarized-light; do
    show "x-fx-scheme-$scheme" --scheme "$scheme" --page 17 --receipt ||
        fail "x-fx-scheme did not run"
    p=$out/x-fx-scheme-$scheme.txt
    [ -n "$(effects "$p" 1 stop0)" ] && [ "$(effects "$p" 1 stop0)" = "$(effects "$p" 1 surface)" ] ||
        fail "x-fx-scheme: under $scheme stop0 $(effects "$p" 1 stop0) is not the surface $(effects "$p" 1 surface)"
done
[ "$(effects "$out/x-fx-scheme-gruvbox-dark.txt" 1 stop0)" != \
    "$(effects "$out/x-fx-scheme-solarized-light.txt" 1 stop0)" ] ||
    fail "x-fx-scheme: two schemes built the same backdrop palette"
show x-fx-scheme-entered --scheme solarized-light --page 17 --sheet "$out/scheme-entered.raw" &&
    show x-fx-scheme-switched --page 17 --scheme solarized-light --sheet "$out/scheme-switched.raw" ||
    fail "x-fx-scheme did not run"
cmp -s "$out/scheme-entered.raw" "$out/scheme-switched.raw" ||
    fail "x-fx-scheme: a scheme picked on the page paints another backdrop than entering under it"
rm -f "$out"/scheme-entered.raw "$out"/scheme-switched.raw

# x-fx-lifecycle: leaving EFFECTS frees its backdrop cache and star tiles.
show x-fx-lifecycle --page 17 --page 0 --receipt || fail "x-fx-lifecycle did not run"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_fb_free pages=([A-Z_]+,)*EFFECTS(,|$)' \
    "$out/x-fx-lifecycle.txt" ||
    fail "x-fx-lifecycle: leaving EFFECTS did not free its framebuffers"
# Every built-in colour scheme, picked from the Settings window's Colour
# scheme dropdown on the DROPDOWN page (after `--scheme` has applied the last
# one): each receipt names it, every specimen still paints the colour the
# recoloured declaration assigns, and the sheet's background differs between
# every two schemes. A colour edit afterwards is reported as a modified
# scheme, and an unknown `--scheme` name is refused.
f=$out/x-scheme.txt
schemes=$(enum_members RMGUI_STYLE_SCHEME_DEFAULT | grep -v '_COUNT$')
scheme_count=$(printf '%s\n' "$schemes" | wc -l | tr -d ' ')
[ "$scheme_count" -gt 1 ] || fail "x-scheme: fewer than two colour schemes in the header"
# rmgui_style_scheme_name spells RMGUI_STYLE_SCHEME_GRUVBOX_DARK gruvbox-dark.
scheme_name() {
    printf '%s\n' "${1#RMGUI_STYLE_SCHEME_}" | tr 'A-Z_' 'a-z-'
}
last_scheme=$(scheme_name "$(printf '%s\n' "$schemes" | tail -n 1)")
color_var=$(awk '$2 == "VAR" && / kind=color / { sub(/^index=/, "", $3); print $3; exit }' \
    "$out/settings-1.txt")
[ -n "$color_var" ] || fail "x-scheme: the DROPDOWN page's Settings window shows no colour control"
set -- --page 1 --scheme "$last_scheme" --receipt --click settings
n=0
for scheme in $schemes; do
    set -- "$@" --click scheme --click "scheme-option:$n" --receipt \
        --sheet "$out/scheme-$n.raw"
    n=$((n + 1))
done
set -- "$@" --var "$color_var,3,254" --receipt
show x-scheme "$@" || fail "x-scheme did not run"
receipt_has "$f" 1 "^rmgui-showcase: STYLE scheme=$last_scheme modified=0\$" ||
    fail "x-scheme: --scheme $last_scheme did not recolour the sheet"
n=0
for scheme in $schemes; do
    receipt_has "$f" $((n + 2)) \
        "^rmgui-showcase: STYLE scheme=$(scheme_name "$scheme") modified=0\$" ||
        fail "x-scheme: option $n of the Colour scheme dropdown did not apply $(scheme_name "$scheme")"
    n=$((n + 1))
done
receipt_has "$f" $((scheme_count + 2)) \
    "^rmgui-showcase: STYLE scheme=$(scheme_name "$scheme") modified=1\$" ||
    fail "x-scheme: a colour edit after a scheme did not report the scheme as modified"
specs_agree "$f" 1 ||
    fail "x-scheme: a specimen's painted pixel disagrees with a recoloured declaration"
surface=$(sed -n 's/^rmgui-showcase: SETTINGS .* surface=\([0-9]*x[0-9]*\) .*/\1/p' "$f" |
    tail -n 1)
sheet_w=${surface%x*}
sheet_h=${surface#*x}
[ -n "$sheet_w" ] && [ -n "$sheet_h" ] || fail "x-scheme: no surface size in the receipt"
# The bottom-right pixel is sheet background under every page and window.
n=0
: > "$out/scheme-backgrounds.txt"
while [ "$n" -lt "$scheme_count" ]; do
    od -An -tu1 -j $(((sheet_h * sheet_w - 1) * 4)) -N3 "$out/scheme-$n.raw" |
        tr -s ' ' >> "$out/scheme-backgrounds.txt"
    rm -f "$out/scheme-$n.raw"
    n=$((n + 1))
done
distinct=$(sort -u "$out/scheme-backgrounds.txt" | grep -c .)
[ "$distinct" = "$scheme_count" ] ||
    fail "x-scheme: $scheme_count schemes painted only $distinct distinct sheet backgrounds"
# shellcheck disable=SC2086
if $runner --scheme no-such-scheme > "$out/scheme-unknown.txt" 2>&1; then
    fail "x-scheme: --scheme accepted a name no scheme has"
fi

# The DOCUMENT page (page 15): every syntax role the header declares, PLAIN
# aside, has tokens in the listing; every face in assets/fonts loaded (the
# showcase embeds each); the article breaks into more lines on the narrower
# 720x520 pane; the wheel scrolls the listing by notches; the most inked
# pixel of a keyword, at the point the receipt names, is the KEYWORD colour
# of the scheme in force under gruvbox-dark and under solarized-light, and
# the two differ; leaving the page finalizes its faces.
f=$out/x-document.txt
show x-document --page 15 --receipt --pointer doc-code --wheel 3 --receipt \
    --page 0 || fail "x-document did not run"
# doc_field <file> <n> <ERE> <key>: <key>'s value on the DOC line of the
# n-th receipt of <file> that matches <ERE>
doc_field() {
    awk -v n="$2" -v re="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && /^rmgui-showcase: DOC / && $0 ~ re {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) {
                    print substr($i, length(key) + 2)
                    exit
                }
        }' "$1"
}
for role in $(enum_members RMGUI_STYLE_SYNTAX_PLAIN | grep -v '_COUNT$' |
    sed 's/^RMGUI_STYLE_SYNTAX_//'); do
    [ "$role" != PLAIN ] || continue
    tokens=$(doc_field "$f" 1 " role=$role " tokens)
    [ -n "$tokens" ] && [ "$tokens" -gt 0 ] ||
        fail "x-document: the listing has no $role token (${tokens:-no DOC line})"
done
set -- assets/fonts/*.ttf
loaded=$({ doc_field "$f" 1 '^rmgui-showcase: DOC pane=prose ' faces
    doc_field "$f" 1 '^rmgui-showcase: DOC pane=code lines=' faces; } |
    tr ',' '\n' | sort -u | grep -c . || true)
[ "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=prose ' refused)" = 0 ] &&
    [ "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=code lines=' refused)" = 0 ] &&
    [ "$loaded" = $# ] ||
    fail "x-document: the panes draw with $loaded faces of $#, or rmgui_font_init refused one"
show doc-narrow --size 720x520 --page 15 --receipt || fail "x-document: 720x520 did not run"
wide=$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=prose ' lines)
narrow=$(doc_field "$out/doc-narrow.txt" 1 '^rmgui-showcase: DOC pane=prose ' lines)
[ "$(doc_field "$out/doc-narrow.txt" 1 '^rmgui-showcase: DOC pane=prose ' width)" -lt \
    "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=prose ' width)" ] &&
    [ "$narrow" -gt "$wide" ] ||
    fail "x-document: the article did not reflow into more lines at 720x520 ($wide -> $narrow)"
max=$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=code lines=' max)
expected=$((3 * step < max ? 3 * step : max))
[ "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=code lines=' offset)" = 0 ] &&
    [ "$expected" -gt 0 ] &&
    [ "$(doc_field "$f" 2 '^rmgui-showcase: DOC pane=code lines=' offset)" = "$expected" ] ||
    fail "x-document: three notches on doc-code did not scroll the listing to $expected"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_font_fini pages=([A-Z_]+,)*DOCUMENT(,|$)' "$f" ||
    fail "x-document: leaving DOCUMENT did not finalize its faces"
: > "$out/doc-keyword-pixels.txt"
for scheme in gruvbox-dark solarized-light; do
    g=$out/doc-$scheme.txt
    show "doc-$scheme" --scheme "$scheme" --page 15 --receipt \
        --sheet "$out/doc-$scheme.raw" || fail "x-document: --scheme $scheme did not run"
    sample=$(doc_field "$g" 1 ' role=KEYWORD ' sample)
    rgb=$(doc_field "$g" 1 ' role=KEYWORD ' rgb)
    width=$(sed -n 's/^rmgui-showcase: target=[a-z]* size=\([0-9]*\)x.*/\1/p' "$g")
    x=${sample%,*}
    y=${sample#*,}
    [ -n "$width" ] && [ "${x:--1}" -ge 0 ] && [ "${y:--1}" -ge 0 ] ||
        fail "x-document: no keyword painted whole under $scheme"
    pixel=$(od -An -tu1 -j $(((y * width + x) * 4)) -N3 "$out/doc-$scheme.raw" |
        tr -s ' ' '\n' | grep . | paste -sd, -)
    rm -f "$out/doc-$scheme.raw"
    awk -v p="$pixel" -v e="$rgb" 'BEGIN {
        if (split(p, a, ",") != 3 || split(e, b, ",") != 3) exit 1
        for (i = 1; i <= 3; ++i)
            if (a[i] - b[i] > 8 || b[i] - a[i] > 8) exit 1
    }' || fail "x-document: under $scheme the keyword pixel at $sample is $pixel, not KEYWORD's $rgb"
    printf '%s\n' "$pixel" >> "$out/doc-keyword-pixels.txt"
done
[ "$(sort -u "$out/doc-keyword-pixels.txt" | grep -c .)" = 2 ] ||
    fail "x-document: a keyword paints the same pixel under gruvbox-dark and solarized-light"

# The fonts: the interface is set in one generic class, and each class is
# assigned a font of the showcase's table.
# - Every class the Settings window's Interface font dropdown offers (its
#   open popup names them), the last picked from that dropdown and the others
#   set with `--font` while the window is open, then carried across page
#   switches: every receipt names the class in force, and every text node of
#   pages 0, 4, 12 and 15 stays in its box untruncated. The layout follows the
#   class: the Colour scheme caption, laid out at its intrinsic width, takes a
#   different width under each class in the receipt taken right after the
#   switch.
# - Page content follows the assignment, not the interface: at 720x520 the
#   DOCUMENT article breaks into other lines with Noto Sans as the serif font
#   while every sheet text node stays identical, and into the same lines with
#   the interface in mono.
# - A font without a variant falls back to its regular file, and says so:
#   with Noto Serif as the mono font, the mono class's FONT line resolves bold
#   to NotoSerif-Regular.ttf and the code pane loads every face.
# - An unknown class or font, the old face names included, is refused with
#   the surface's diagnostic and changes nothing: the run exits 1 and its
#   next receipt reads the fonts the previous one did.
f=$out/x-font.txt
show x-font --page 0 --click settings --click font --receipt || fail "x-font did not run"
font_classes=$(sed -n 's/^rmgui-showcase: HOT hotspot=font-option .* label="\([a-z-]*\)" .*/\1/p' "$f")
font_class_count=$(printf '%s\n' "$font_classes" | grep -c . || true)
[ "$font_class_count" = 3 ] || fail "x-font: the Interface font dropdown offers $font_class_count classes, not mono, sans-serif and serif"
pages_shown="0 4 12 15"
: > "$out/font-caption-widths.txt"
n=0
for font_class in $font_classes; do
    if [ "$n" = $((font_class_count - 1)) ]; then
        set -- --page 0 --click settings --click font --click "font-option:$n" --receipt
    else
        set -- --page 0 --click settings --font "$font_class" --receipt
    fi
    for page in $pages_shown; do
        [ "$page" = 0 ] || set -- "$@" --page "$page" --receipt
    done
    show "font-$font_class" "$@" || fail "x-font: $font_class did not run"
    g=$out/font-$font_class.txt
    r=1
    for page in $pages_shown; do
        receipt_has "$g" "$r" "^rmgui-showcase: FONT interface=$font_class " ||
            fail "x-font: receipt $r (page $page) does not name $font_class as the interface class"
        r=$((r + 1))
    done
    text_boxed "$g" ||
        fail "x-font: under $font_class a page paints text outside its box, or truncates a name"
    awk '/^rmgui-showcase: target=/ { ++r }
        r == 1 && /^rmgui-showcase: TEXT .* text="Colour scheme"$/ {
            for (i = 3; i <= NF; ++i)
                if ($i ~ /^rect=/) { split(substr($i, 6), a, ","); print a[3]; exit }
        }' "$g" >> "$out/font-caption-widths.txt"
    n=$((n + 1))
done
widths=$(paste -sd' ' "$out/font-caption-widths.txt")
[ "$(sort -u "$out/font-caption-widths.txt" | grep -c .)" = "$font_class_count" ] ||
    fail "x-font: the Colour scheme caption measures $widths px under $(printf '%s\n' "$font_classes" | paste -sd' ' -) (the layout did not follow the class)"
show font-doc-default --size 720x520 --page 15 --receipt &&
    show font-doc-serif-sans --size 720x520 --font-family serif=noto-sans \
        --page 15 --receipt &&
    show font-doc-interface-mono --size 720x520 --font mono --page 15 --receipt ||
    fail "x-font: the 720x520 DOCUMENT runs did not run"
lines_default=$(doc_field "$out/font-doc-default.txt" 1 '^rmgui-showcase: DOC pane=prose ' lines)
lines_serif=$(doc_field "$out/font-doc-serif-sans.txt" 1 '^rmgui-showcase: DOC pane=prose ' lines)
lines_mono=$(doc_field "$out/font-doc-interface-mono.txt" 1 '^rmgui-showcase: DOC pane=prose ' lines)
[ -n "$lines_default" ] && [ -n "$lines_serif" ] && [ "$lines_default" != "$lines_serif" ] ||
    fail "x-font: at 720x520 the DOCUMENT article breaks into ${lines_default:-?} lines with Noto Serif as the serif font and ${lines_serif:-?} with Noto Sans (the article did not follow the assignment)"
sed -n '/^rmgui-showcase: TEXT /p' "$out/font-doc-default.txt" > "$out/font-doc-default.text"
sed -n '/^rmgui-showcase: TEXT /p' "$out/font-doc-serif-sans.txt" > "$out/font-doc-serif-sans.text"
[ -s "$out/font-doc-default.text" ] &&
    cmp -s "$out/font-doc-default.text" "$out/font-doc-serif-sans.text" ||
    fail "x-font: assigning the serif font changed the interface's text nodes"
[ "$lines_default" = "$lines_mono" ] ||
    fail "x-font: at 720x520 the DOCUMENT article breaks into $lines_default lines under the sans-serif interface and ${lines_mono:-?} under mono (the article followed the interface)"
show font-fallback --font-family mono=noto-serif --page 15 --receipt ||
    fail "x-font: mono=noto-serif did not run"
g=$out/font-fallback.txt
grep -q '^rmgui-showcase: FONT class=mono font=noto-sans-mono .* bold=NotoSansMono-Bold.ttf .* fallback=italic$' "$f" &&
    grep -q '^rmgui-showcase: FONT class=mono font=noto-serif regular=NotoSerif-Regular.ttf bold=NotoSerif-Regular.ttf italic=NotoSerif-Italic.ttf fallback=bold$' "$g" &&
    [ "$(doc_field "$g" 1 '^rmgui-showcase: DOC pane=code lines=' refused)" = 0 ] ||
    fail "x-font: with Noto Serif as the mono font, the mono FONT line does not resolve bold to its regular file, or the code pane refused a face"
rc=0
# shellcheck disable=SC2086
$runner --receipt --font noto-sans-mono --font no-such-class \
    --font-family serif=no-such-font --font-family no-such-class=noto-sans \
    --receipt > "$out/font-unknown.txt" 2> "$out/font-unknown.err" || rc=$?
refusals=$(grep -c '^rmgui-showcase: REFUSED -- --font\(-family\)\{0,1\}: no such font' "$out/font-unknown.err" || true)
before=$(awk '/^rmgui-showcase: target=/ { ++r } r == 1 && /^rmgui-showcase: FONT /' "$out/font-unknown.txt")
after=$(awk '/^rmgui-showcase: target=/ { ++r } r == 2 && /^rmgui-showcase: FONT /' "$out/font-unknown.txt")
[ "$rc" = 1 ] && [ "$refusals" = 4 ] && [ -n "$before" ] && [ "$before" = "$after" ] ||
    fail "x-font: unknown font names exited $rc with $refusals of 4 refusals, or changed the fonts"

# The navigation banks: a two-tab bank strip beside a page strip holding the
# live bank's pages, ELEMENTS being the class pages. RIGHT on ELEMENTS' last
# page tab steps into LIBRARY and LEFT steps back; a click on a bank tab
# selects that bank's first page, and RIGHT on the bank tab a second click
# focused (the selected tab is the strip's focus stop) the other bank; RIGHT
# on the last page wraps to page 0; the pointer moved relatively
# (@DX,DY) from one bank tab onto the other selects it (read as sheet pixels
# it would land above the strip); at 720x520 the paged strip's `>` crosses
# banks. Every receipt publishes both bank tabs and at most RMGUI_TAB_MAX
# page tabs, each of the live page's bank.
f=$out/x-bank.txt
tab_max=$(sed -n 's/^#define RMGUI_TAB_MAX \([0-9]*\).*/\1/p' rmgui/elements/tab.h)
[ -n "$tab_max" ] || fail "x-bank: could not read RMGUI_TAB_MAX from rmgui/elements/tab.h"
# center_of <file> <ERE>: "x y" of the first HOT line of <file> matching <ERE>
center_of() {
    sed -n "s/^rmgui-showcase: HOT $2 .*center=\([0-9]*\),\([0-9]*\)\$/\1 \2/p" "$1" |
        head -n 1
}
# shellcheck disable=SC2046
set -- $(center_of "$out/receipt-0.txt" 'hotspot=bank-tab page=0') \
    $(center_of "$out/receipt-0.txt" 'hotspot=bank-tab page=1')
[ "$#" = 4 ] || fail "x-bank: page 0 publishes no two bank-tab hotspots"
show x-bank --page 7 --click page:7 --key right --receipt --key left --receipt \
    --click bank:1 --receipt --click bank:0 --click bank:0 --key right --receipt \
    --page $((pages - 1)) --click "page:$((pages - 1 - 8))" --key right --receipt \
    --pointer bank:0 --pointer "@$(($3 - $1)),$(($4 - $2))" --press --release --receipt \
    --resize 720x520 --page 7 --click strip-next --receipt || fail "x-bank did not run"
n=1
for expected in 8 7 8 8 0 8 8; do
    receipt_has "$f" "$n" "^rmgui-showcase: target=[a-z]* .* page=$expected label=" ||
        fail "x-bank: receipt $n is not on page $expected"
    n=$((n + 1))
done
awk -v max="$tab_max" '
    function value(key,    i) {
        for (i = 3; i <= NF; ++i)
            if (index($i, key "=") == 1) return substr($i, length(key) + 2)
        return ""
    }
    function finish(    i) {
        if (r == 0) return
        if (banks != 2 || tabs < 1 || tabs > max) {
            printf("receipt %d: %d bank tabs, %d page tabs\n", r, banks, tabs); bad = 1
        }
        for (i = 1; i <= tabs; ++i)
            if ((kind[tab[i]] == "class") != (kind[live] == "class")) {
                printf("receipt %d: page tab %s is not in the bank of page %s\n", r, tab[i], live)
                bad = 1
            }
    }
    /^rmgui-showcase: target=/ { finish(); ++r; banks = 0; tabs = 0; live = value("page") }
    /^rmgui-showcase: PAGE / { kind[value("page")] = value("kind") }
    /^rmgui-showcase: HOT hotspot=bank-tab / { ++banks }
    /^rmgui-showcase: HOT hotspot=page-tab / { tab[++tabs] = value("page") }
    END { finish(); exit bad ? 1 : 0 }' "$f" ||
    fail "x-bank: a receipt does not publish both bank tabs and only the live bank's page tabs"

# The showcase clock. A focused field's caret blinks on 500 ms phases of the
# clock, never the frame count: shown at clock 0, hidden at 600, shown again
# at 1000, and an edit restarts the phase shown (wake 500 where the old phase
# had 400 left); the wake counts down to the next phase. The sheet follows
# the phase: clock 0 and clock 1000 paint the same bytes after a different
# number of frames, clock 600 differs. Leaving the field idles the host.
f=$out/x-clock.txt
show x-clock --page 4 --click live --receipt --sheet "$out/clock-0.raw" \
    --advance 600 --receipt --sheet "$out/clock-600.raw" \
    --advance 400 --receipt --sheet "$out/clock-1000.raw" \
    --advance 100 --text x --receipt --advance 499 --receipt --advance 1 --receipt \
    --page 0 --receipt || fail "x-clock did not run"
n=1
for expected in 0,500,SHOWN 600,400,HIDDEN 1000,500,SHOWN 1100,500,SHOWN \
    1599,1,SHOWN 1600,500,HIDDEN; do
    clock=${expected%%,*}
    rest=${expected#*,}
    receipt_has "$f" "$n" "^rmgui-showcase: CLOCK clock=$clock wake=${rest%,*} " &&
        receipt_has "$f" "$n" "^rmgui-showcase: ENTRY page=4 .* caret=${rest#*,} " ||
        fail "x-clock: receipt $n does not read clock=$clock wake=${rest%,*} caret=${rest#*,}"
    n=$((n + 1))
done
receipt_has "$f" "$n" '^rmgui-showcase: CLOCK clock=1600 wake=0 ' ||
    fail "x-clock: leaving the field did not idle the host"
cmp -s "$out/clock-0.raw" "$out/clock-1000.raw" &&
    ! cmp -s "$out/clock-0.raw" "$out/clock-600.raw" ||
    fail "x-clock: the sheet does not follow the caret's phase on the clock"
rm -f "$out"/clock-*.raw

# x-idle: at rest, with nothing focused, no page wakes the host.
for page in $(seq 0 $((pages - 1))); do
    grep -q '^rmgui-showcase: CLOCK clock=0 wake=0 ' "$out/receipt-$page.txt" ||
        fail "x-idle: page $page at rest wakes the host ($(sed -n 's/^rmgui-showcase: CLOCK //p' "$out/receipt-$page.txt"))"
done
# x-idle on EFFECTS: Drift scrolls the stars on the clock (the near tile
# twice as fast) and wakes every frame while on; off, with the pointer at
# rest, the page idles and the stars stay where drift left them. Catches a
# drift that never stops waking the host and one that runs while off.
f=$out/x-idle-drift.txt
show x-idle-drift --page 17 --pointer drift --advance 2000 --receipt --press --release \
    --advance 800 --receipt --press --release --advance 2000 --receipt ||
    fail "x-idle-drift did not run"
# shellcheck disable=SC2046
set -- $(effects "$f" 1 parallax far | tr ',' ' ') $(effects "$f" 2 parallax far | tr ',' ' ') \
    $(effects "$f" 1 parallax near | tr ',' ' ') $(effects "$f" 2 parallax near | tr ',' ' ')
[ "$#" = 8 ] && [ "$(effects "$f" 1 wake)" = 0 ] && [ "$(effects "$f" 2 wake)" = 1 ] &&
    [ "$3" -gt "$1" ] && [ $(($7 - $5)) -eq $((2 * ($3 - $1))) ] &&
    [ "$(effects "$f" 3 moving)" = 0 ] && [ "$(effects "$f" 3 wake)" = 0 ] &&
    [ "$(effects "$f" 3 parallax far)" = "$(effects "$f" 2 parallax far)" ] ||
    fail "x-idle-drift: drift on/off read far $1,$2 -> $3,$4 near $5,$6 -> $7,$8, wakes $(effects "$f" 1 wake) $(effects "$f" 2 wake) $(effects "$f" 3 wake)"

# x-scale: the UI scale. Every page of $scale_pages at --scale 200 on a
# 2360x1520 sheet (1180x760 logical, the default) against scale 100 on
# 1180x760: with the Settings window closed it arranges as many nodes and
# every TEXT line boxed at 100 (inside=1 truncated=0) is boxed at 200; with
# the window open every TEXT line is boxed and the window pages at least as
# many inspector rows (a line box at 2x font is up to 2 px short of 2x, so
# the measured row budget may admit one more); in both the chrome is twice
# the size within a pixel: the page-tab strip's y and height, the status
# band's height and bottom gap, and the published margin. Catches a length
# left unscaled — a fixed height that now clips or ellipsizes its 2x text, a
# strip or band still 1x — and a font scaled without its box. The same sheet
# reached by --resize 2360x1520@200 from scale 100 matches the fresh one:
# catches a rescale that keeps device-pixel state (the Settings frame, the
# pointer, a page's own) from the old scale. A page joins the list once its
# own lengths go through dpx().
# Pages converted later list themselves in tests/showcase.d/*.pages.
scale_pages="0 1 2 3 4 5 6 7 8 $(cat tests/showcase.d/*.pages 2>/dev/null | tr '\n' ' ')"
# boxed_at <file-100> <file-200>: every TEXT index boxed in the first is
# boxed in the second, and both list the same TEXT indices
boxed_at() {
    awk '
        function boxed(line) { return line ~ / inside=1 / && line ~ / truncated=0 / }
        /^rmgui-showcase: TEXT / {
            split($3, kv, "=")
            if (FNR == NR) { one[kv[2]] = boxed($0); next }
            if (!(kv[2] in one)) { print "extra " $0; bad = 1; next }
            if (one[kv[2]] && !boxed($0)) { print; bad = 1 }
            two[kv[2]] = 1
        }
        END {
            for (i in one) if (!(i in two)) { print "missing TEXT index=" i; bad = 1 }
            exit bad ? 1 : 0
        }' "$1" "$2"
}
# chrome_of <file>: "tab_y tab_h status_gap status_h margin" of its receipt
chrome_of() {
    awk '
        /^rmgui-showcase: HOT hotspot=page-tab / && tab == "" {
            for (i = 3; i <= NF; ++i)
                if ($i ~ /^rect=/) { split(substr($i, 6), r, ","); tab = r[2] " " r[4] }
        }
        /^rmgui-showcase: LAYOUT / {
            for (i = 3; i <= NF; ++i) {
                split($i, kv, "=")
                v[kv[1]] = kv[2]
            }
            split(v["size"], size, "x")
            split(v["status"], s, ",")
            layout = (size[2] - s[2] - s[4]) " " s[4] " " v["margin"]
        }
        END { print tab " " layout }' "$1"
}
# rects_2x <file-100> <file-200>: each HOT rect (by hotspot, page and
# label), SPEC rect (by order) and single-line TEXT rect (flow=0, by text)
# of the first that the second also has is 1.75x..2.25x as large on each
# axis there, 2 px of slack: text measures are hinted, so a 2x label is not
# exactly 2x wide, but a length left at 1x reads 1x. The scroll and
# document thumbs are library-sized (RMGUI_SCROLL_BAR_WIDTH wide and
# RMGUI_SCROLL_MIN_THUMB tall), so their rects are not compared.
rects_2x() {
    awk '
        function rect_of(    i) {
            for (i = 3; i <= NF; ++i) if ($i ~ /^rect=/) return substr($i, 6)
            return ""
        }
        function key(    k) {
            if ($2 == "HOT")
                return ($3 == "hotspot=scroll-thumb" || $3 == "hotspot=doc-thumb") ? "" : substr($0, 1, index($0, " rect="))
            if ($2 == "SPEC") return "SPEC " (++spec[FILENAME])
            if ($2 != "TEXT" || $0 !~ / flow=0 /) return ""
            k = substr($0, index($0, " text="))
            return k " #" (++seen[FILENAME, k])
        }
        FNR == NR { k = key(); if (k != "") one[k] = rect_of(); next }
        {
            k = key()
            if (k == "" || !(k in one)) next
            split(one[k], a, ","); split(rect_of(), b, ",")
            for (i = 3; i <= 4; ++i)
                if (b[i] < 1.75 * a[i] - 2 || b[i] > 2.25 * a[i] + 2) {
                    print "was " one[k] ": " $0; bad = 1; break
                }
        }
        END { exit bad ? 1 : 0 }' "$1" "$2"
}
for page in $scale_pages; do
    show "x-scale-$page" --size 2360x1520 --scale 200 --page "$page" --receipt ||
        fail "x-scale: page $page did not render at --scale 200"
    show "x-scale-settings-$page" --size 2360x1520 --scale 200 --page "$page" \
        --click settings --receipt ||
        fail "x-scale: page $page did not open the Settings window at --scale 200"
    receipt_has "$out/x-scale-$page.txt" 1 '^rmgui-showcase: SCALE percent=200 logical=1180x760 ' ||
        fail "x-scale: page $page does not report scale 200 at 1180x760 logical"
    one=$out/receipt-$page.txt
    two=$out/x-scale-$page.txt
    [ "$(nodes_of "$one")" = "$(nodes_of "$two")" ] ||
        fail "x-scale: page $page arranges $(nodes_of "$one") nodes at scale 100, $(nodes_of "$two") at 200"
    if [ "$(kind_of "$page")" != exhibit ]; then
        specs_agree "$two" "$page" ||
            fail "x-scale: a specimen's painted pixel disagrees with the declaration at scale 200 (page $page)"
    fi
    rects_2x "$one" "$two" &&
        rects_2x "$out/settings-$page.txt" "$out/x-scale-settings-$page.txt" ||
        fail "x-scale: page $page has a target, specimen or label that is not 2x at scale 200"
    boxed_at "$one" "$two" ||
        fail "x-scale: page $page leaves a text box at scale 200 that is boxed at 100"
    rows_one=$(field_of "$out/settings-$page.txt" SETTINGS 1 rows)
    rows_two=$(field_of "$out/x-scale-settings-$page.txt" SETTINGS 1 rows)
    [ -n "$rows_one" ] && [ -n "$rows_two" ] && [ "$rows_two" -ge "$rows_one" ] ||
        fail "x-scale: page $page Settings window pages $rows_two inspector rows at scale 200, $rows_one at 100"
    text_boxed "$out/x-scale-settings-$page.txt" ||
        fail "x-scale: page $page with the Settings window paints text outside its box at scale 200"
    for pair in "receipt-$page x-scale-$page" "settings-$page x-scale-settings-$page"; do
        # shellcheck disable=SC2046
        set -- $(chrome_of "$out/${pair% *}.txt") $(chrome_of "$out/${pair#* }.txt")
        [ "$#" = 10 ] || fail "x-scale: page $page publishes no page-tab or LAYOUT geometry"
        awk -v a="$1 $2 $3 $4 $5" -v b="$6 $7 $8 $9 ${10}" 'BEGIN {
            n = split(a, x, " "); split(b, y, " ")
            for (i = 1; i <= n; ++i) if (y[i] - 2 * x[i] > 1 || 2 * x[i] - y[i] > 1) exit 1
        }' || fail "x-scale: page $page chrome (tab y h, status gap h, margin) $1 $2 $3 $4 $5 at 100 is $6 $7 $8 $9 ${10} at 200, not 2x (${pair#* })"
    done
done
show x-scale-fresh --size 2360x1520 --scale 200 --page 0 --click settings \
    --pointer live --receipt || fail "x-scale: page 0 did not hover its live element at --scale 200"
show x-scale-rescaled --page 0 --click settings --pointer live \
    --resize 2360x1520@200 --receipt || fail "x-scale: --resize 2360x1520@200 did not re-arrange"
for key in LAYOUT SETTINGS SCALE LIVE; do
    a=$(grep "^rmgui-showcase: $key " "$out/x-scale-fresh.txt")
    b=$(grep "^rmgui-showcase: $key " "$out/x-scale-rescaled.txt")
    [ -n "$a" ] && [ "$a" = "$b" ] ||
        fail "x-scale: rescaled from 100, $key reads '$b'; fresh at 200 it reads '$a'"
done

set -- "$out"/x-*.txt
scripted=$#

# ---------------------------------------------- 3b. the per-area gates
# Every tests/showcase.d/*.sh, in name order, with the helpers above.
for gate in tests/showcase.d/*.sh; do
    [ -e "$gate" ] || continue
    # shellcheck disable=SC1090
    . "./$gate"
done

# ------------------------------------------------- 4. the public surface
# A full record drops identifiers, which would otherwise surface below as
# unexhibited names without their cause.
overflowed=$(grep -l '^rmgui-showcase: EXHIBITS recorded=[0-9]* dropped=[1-9]' "$out"/*.txt || true)
[ -z "$overflowed" ] || fail "the exhibit record dropped identifiers in: $(echo $overflowed)"
sort -u "$out"/surface-*.txt > "$out/surface.txt"
sed -n 's/^rmgui-showcase: EXHIBIT name=\([A-Za-z0-9_]*\) .*/\1/p' "$out"/*.txt |
    sort -u > "$out/exhibited.txt"
missing=$(comm -23 "$out/surface.txt" "$out/exhibited.txt")
[ -z "$missing" ] || fail "public identifiers no page exhibited: $(echo $missing)"
unknown=$(comm -13 "$out/surface.txt" "$out/exhibited.txt")
[ -z "$unknown" ] || fail "EXHIBIT names that are not public identifiers: $(echo $unknown)"
# The objects of the showcase sources that exist, so an object left behind
# by a removed source cannot answer for it.
objects=
for src in showcase/*.c; do
    object=$target/showcase/$(basename "$src" .c).o
    [ -f "$object" ] || fail "no object $object for $src"
    objects="$objects $object"
done
# shellcheck disable=SC2086
$nm -u $objects > "$out/showcase-undefined-symbols.txt" ||
    fail "could not read the showcase objects' undefined symbols"
awk 'NF == 2 && $1 == "U" { print $2 }' "$out/showcase-undefined-symbols.txt" |
    sort -u > "$out/showcase-undefined.txt"
uncalled=$(comm -23 "$out/surface-functions.txt" "$out/showcase-undefined.txt")
[ -z "$uncalled" ] || fail "public functions the showcase objects never reference: $(echo $uncalled)"
functions=$(wc -l < "$out/surface-functions.txt" | tr -d ' ')
enums=$(wc -l < "$out/surface-enums.txt" | tr -d ' ')
macros=$(wc -l < "$out/surface-macros.txt" | tr -d ' ')
surface=$(wc -l < "$out/surface.txt" | tr -d ' ')

printf 'showcase: PASS %s pages (%s class) hosting %s classes, one live element each; %s node kinds demonstrated; %s state flags reachable by pointer and keyboard; busiest page %s (%s with the Settings window open) of RMGUI_LAYOUT_MAX_NODES=%s nodes; %s scripted interactions; surface %s functions, %s enum constants, %s macros: %s exhibited, 0 unexhibited\n' \
    "$pages" "$class_page_count" "$class_count" "$kind_count" "$state_count" \
    "$max_nodes" "$max_open" "$NODE_CAP" "$scripted" "$functions" "$enums" "$macros" \
    "$surface"
