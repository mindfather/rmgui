#!/bin/sh
# showcase.sh — the showcase host (showcase/), driven through its CLI receipts.
#
#   1. every page renders under RMGUI_SHOWCASE_NODE_CAPACITY with the Settings
#      window closed and open, every sampled specimen pixel of a class or
#      kernel page is the colour the installed declaration assigns (face and
#      stroke), no text leaves the box that bounds it, no control name or
#      specimen content box is cut, the open window is MODELESS and inside the
#      surface, every style class has one owning page (Desktop Environment also consumes
#      WINDOW), every class page has one live element, and every node kind is demonstrated;
#   2. on every class page the live element's state SET follows hover, press,
#      focus, selection and the DISABLED toggle, its pixels follow each set,
#      and Tab alone reaches it;
#   3. the scripted interactions (x-*) reach every behaviour a static page
#      cannot show, each with the receipt it must produce, and a pointer move
#      the surface reports quiet repaints nothing, whether its frame is
#      painted or skipped;
#   4. every public function, enum constant and value macro of the target —
#      read from its archive and its preprocessed umbrella header, never
#      listed here — is named by an EXHIBIT line of some run, every EXHIBIT
#      name is public, and no page source is still a skeleton.
#
# The class, state-flag and node-kind vocabularies and the node cap are read
# from the library sources at run time: a class, flag or kind added without a
# specimen is red by construction, as is a public identifier without an
# exhibit.
#
# Run from the repository root: fixture and assets/fonts/ paths below are
# relative to it.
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
# settings_inside <file>: one open MODELESS Settings frame inside the surface.
settings_inside() {
    awk '
        /^rmgui-showcase: SETTINGS / {
            for (i = 3; i <= NF; ++i) {
                split($i, kv, "="); v[kv[1]] = kv[2]
            }
            split(v["frame"], f, ","); split(v["surface"], s, "x")
            if (v["open"] != "1" || v["minimized"] != "0" || v["layer"] != "MODELESS" ||
                f[3] <= 0 || f[4] <= 0 || f[1] < 0 || f[2] < 0 ||
                f[1] + f[3] > s[1] + 0 || f[2] + f[4] > s[2] + 0) { print; bad = 1 }
            ++seen
        }
        END { exit bad || seen != 1 ? 1 : 0 }' "$1"
}


# specs_agree <file> <page>: every sampled specimen pixel of <file> is the
# colour the installed declaration assigns. `rgb`/`edge_rgb` are
# declaration-derived, `painted`/`edge_painted` are what the painters left
# there. `sampled=0` means the kernel clipped the specimen out of its
# viewport: reported, never compared. Exhibits may publish class specimens.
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

CLASSES=$(sed -n '/RMGUI_STYLE_CLASS_BUTTON/,/RMGUI_STYLE_CLASS_COUNT/p' rmgui/core/style/style.h |
    grep -o 'RMGUI_STYLE_CLASS_[A-Z_]*' | grep -v '^RMGUI_STYLE_CLASS_COUNT$' |
    sed 's/^RMGUI_STYLE_CLASS_//')
# The flag names every receipt's `names=` field is spelled from.
STATES=$(sed -n '/const char \*const FLAGS\[RMGUI_STYLE_STATE_FLAG_COUNT\]/,/};/p' \
    rmgui/core/style/style_resolve.c | grep -o '"[A-Z_]*"' | tr -d '"')
KINDS=$(sed -n '/typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED/,/RMGUI_LAYOUT_NODE_KIND_COUNT/p' \
    rmgui/core/layout/layout.h | grep -o 'RMGUI_LAYOUT_NODE_KIND_[A-Z_]*' |
    sed 's/^RMGUI_LAYOUT_NODE_KIND_//' | grep -v '^COUNT$')
NODE_CAP=$(sed -n 's/^#define RMGUI_SHOWCASE_NODE_CAPACITY \([0-9]*\).*/\1/p' showcase/rmgui_showcase.h)
class_count=$(printf '%s\n' "$CLASSES" | wc -l | tr -d ' ')
state_count=$(printf '%s\n' "$STATES" | wc -l | tr -d ' ')
kind_count=$(printf '%s\n' "$KINDS" | wc -l | tr -d ' ')
[ "$class_count" -gt 0 ] && [ "$state_count" -gt 0 ] && [ "$kind_count" -gt 0 ] &&
    [ -n "$NODE_CAP" ] ||
    fail "could not extract the style/kernel vocabularies from rmgui/"

# The CPU showcase's public surface excludes host-pass GPU APIs: archive text
# symbols, header functions (including inlines), umbrella enumerators/macros.
lib=$target/librmgui.a
inc=$target/include
# shellcheck disable=SC2086
$nm -g --defined-only "$lib" > "$out/archive-symbols.txt" ||
    fail "could not read the symbols of $lib"
awk '$2 == "T" && $3 ~ /^rmgui_[^_]/ && $3 !~ /^rmgui_(gpu|native)_/ { print $3 }' "$out/archive-symbols.txt" |
    sort -u > "$out/archive-functions.txt"
# shellcheck disable=SC2086
printf '#include <rmgui/rmgui.h>\n' | $cc -std=c11 -E -P -I"$inc" -x c - \
    > "$out/umbrella.i" || fail "could not preprocess <rmgui/rmgui.h>"
tr '\n' ' ' < "$out/umbrella.i" > "$out/umbrella.txt"
grep -o 'rmgui_[A-Za-z0-9_]*[[:space:]]*(' "$out/umbrella.txt" |
    sed 's/[[:space:]]*(//' > "$out/header-functions.txt"
sort -u "$out/archive-functions.txt" "$out/header-functions.txt" > "$out/surface-functions.txt"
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
# page_of <LABEL>: the unique page number published by the host.
page_of() {
    awk -v label="$1" '
        $2 == "PAGE" {
            name = $0; sub(/^.* label=/, "", name); sub(/ [a-z0-9_]+=.*/, "", name)
            if (name != label) next
            split($3, page, "="); value = page[2]; ++seen
        }
        END { if (seen == 1) print value; else exit 1 }' "$out/receipt-boot.txt" ||
        fail "no unique PAGE receipt for $1"
}
[ "$pages" = 36 ] || fail "expected 36 showcase pages, got $pages"
page=0
while IFS= read -r label; do
    [ "$(page_of "$label")" = "$page" ] ||
        fail "$label is not at the published position $page"
    page=$((page + 1))
done <<'LABELS'
BUTTON
DROPDOWN
SLIDER
CHOICE
TEXT_FIELD
TAB
WINDOW
CONTEXT_MENU
CHARTS
DOCKING
IMAGES
SCROLL
OVERLAY
PROGRESS
SKINS
KERNEL
DRAW
TEXT
LAYOUT
MOTION
EFFECTS
BACKDROPS
ABOUT
Desktop Environment
INPUT
Image formats
Layout storage / damage
Style config
Accessibility
Motion tracks
Widgets
SHAPING
Models
Controls
Authored examples
Recipes
LABELS
elements=$(( $(page_of SKINS) + 1 ))
library=$((pages - elements))
[ "$elements" = 15 ] && [ "$library" = 21 ] ||
    fail "expected 15 ELEMENTS and 21 LIBRARY pages"
selected_views="$(page_of BUTTON):1 $(page_of BUTTON):2 $(page_of BUTTON):3 $(page_of DRAW):1 $(page_of DRAW):2 $(page_of DRAW):3 $(page_of DRAW):4 $(page_of TEXT):1 $(page_of TEXT):2 $(page_of EFFECTS):1 $(page_of EFFECTS):2 $(page_of BACKDROPS):1"
awk '
    $2 == "PAGE" {
        for (i = 3; i <= NF; ++i) { split($i, kv, "="); v[kv[1]] = kv[2] }
        v["label"] = $0; sub(/^.* label=/, "", v["label"]); sub(/ [a-z0-9_]+=.*/, "", v["label"])
        if (v["kind"] == "class") ++classes
        else if (v["kind"] == "kernel") {
            ++kernels
            if (v["label"] != "KERNEL" || v["kernel"] != 1) bad = 1
        } else if (v["kind"] == "exhibit") ++exhibits
        else bad = 1
        if ((v["kernel"] == 1) != (v["kind"] == "kernel")) bad = 1
        if (v["label"] == "CHARTS" &&
            (v["kind"] != "exhibit" || v["classes"] != 1 || v["class0"] != "CHART")) bad = 1
        if (v["label"] == "PROGRESS" &&
            (v["kind"] != "exhibit" || v["classes"] != 1 || v["class0"] != "PROGRESS")) bad = 1
        if (v["label"] == "SCROLL" &&
            (v["kind"] != "exhibit" || v["classes"] != 1 || v["class0"] != "SCROLLBAR")) bad = 1
        if (v["label"] == "SKINS" && (v["kind"] != "exhibit" || v["classes"] != 0)) bad = 1
        if ((v["label"] == "INPUT" || v["label"] == "Image formats" ||
             v["label"] == "Layout storage / damage" || v["label"] == "Style config" ||
             v["label"] == "Accessibility" || v["label"] == "Motion tracks" ||
             v["label"] == "Widgets" || v["label"] == "SHAPING" ||
             v["label"] == "Models" || v["label"] == "Controls" ||
             v["label"] == "Authored examples" || v["label"] == "Recipes") &&
            (v["kind"] != "exhibit" || v["classes"] != 0)) bad = 1
        if (v["label"] == "Desktop Environment" &&
            (v["kind"] != "exhibit" || v["classes"] != 1 || v["class0"] != "WINDOW")) bad = 1
    }
    END { exit bad || classes != 8 || kernels != 1 || exhibits != 27 ? 1 : 0 }
' "$out/receipt-boot.txt" ||
    fail "page kinds or exhibit style ownership changed"
kind_of() {
    sed -n "s/^rmgui-showcase: PAGE page=$1 .* kind=\([a-z]*\)\$/\1/p" \
        "$out/receipt-boot.txt"
}
class_pages=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) .* kind=class$/\1/p' \
    "$out/receipt-boot.txt")
class_page_count=$(printf '%s\n' "$class_pages" | grep -c . || true)
max_nodes=0
max_open=0
for run in $(seq 0 $((pages - 1))) $selected_views; do
    page=${run%%:*}
    view=${run#*:}
    set -- --page "$page"
    [ "$view" = "$run" ] || set -- "$@" --click "page-view:$view"
    kind=$(kind_of "$page")
    case $kind in
    class | kernel | exhibit) ;;
    *) fail "page $page publishes no kind (class, kernel or exhibit)" ;;
    esac
    show "receipt-$run" "$@" --receipt || fail "page/view $run did not render"
    nodes=$(nodes_of "$out/receipt-$run.txt")
    if [ "$view" != "$run" ]; then
        case "$run" in
        "$(page_of BUTTON):1") expected_view=SHAPES ;;
        "$(page_of BUTTON):2") expected_view=IMAGE ;;
        "$(page_of BUTTON):3") expected_view=RELIEF ;;
        "$(page_of DRAW):1") expected_view=GRADIENTS ;;
        "$(page_of DRAW):2") expected_view=STROKES ;;
        "$(page_of DRAW):3") expected_view='SKIN FILLS' ;;
        "$(page_of DRAW):4") expected_view=PATHS ;;
        "$(page_of TEXT):1") expected_view=DOCUMENT ;;
        "$(page_of TEXT):2") expected_view=FACES ;;
        "$(page_of EFFECTS):1") expected_view=RELIEF ;;
        "$(page_of EFFECTS):2") expected_view=TARGET ;;
        "$(page_of BACKDROPS):1") expected_view=TEXTURES ;;
        esac
        receipt_has "$out/receipt-$run.txt" 1 " label=[A-Z_]* view=$expected_view " ||
            fail "page/view $run did not select $expected_view through its hotspot"
    fi
    [ -n "$nodes" ] || fail "page $page emitted no node count"
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "page $page arranged $nodes nodes, at or over RMGUI_SHOWCASE_NODE_CAPACITY=$NODE_CAP"
    [ "$nodes" -le "$max_nodes" ] || max_nodes=$nodes
    if [ "$kind" != exhibit ] || grep -q '^rmgui-showcase: SPEC ' "$out/receipt-$run.txt"; then
        specs_agree "$out/receipt-$run.txt" "$page" ||
            fail "a specimen's painted pixel disagrees with the installed declaration (page $page)"
    fi
    text_boxed "$out/receipt-$run.txt" ||
        fail "page $page paints text or specimen content outside its box, or truncates a name"

    # The same page with the Settings window open over it.
    show "settings-$run" "$@" --click settings --receipt ||
        fail "page/view $run did not open the Settings window"
    nodes=$(nodes_of "$out/settings-$run.txt")
    [ -n "$nodes" ] || fail "page/view $run with the Settings window emitted no node count"
    [ "$nodes" -lt "$NODE_CAP" ] ||
        fail "page $page with the Settings window arranged $nodes nodes, at or over RMGUI_SHOWCASE_NODE_CAPACITY=$NODE_CAP"
    [ "$nodes" -le "$max_open" ] || max_open=$nodes
    settings_inside "$out/settings-$run.txt" ||
        fail "page $page: the Settings window is not an open MODELESS layer inside the surface"
    text_boxed "$out/settings-$run.txt" ||
        fail "page $page with the Settings window paints text outside its box, or truncates a name"
done

# Class ownership and live counts use only the default topic of each page.
for page in $(seq 0 $((pages - 1))); do
    cat "$out/receipt-$page.txt"
done > "$out/receipts.txt"
for class in $CLASSES; do
    hosts=$(grep -c "^rmgui-showcase: PAGE .*class[0-9]*=$class\( \|$\)" \
        "$out/receipt-0.txt" || true)
    expected_hosts=1
    [ "$class" != WINDOW ] || expected_hosts=2
    [ "$hosts" = "$expected_hosts" ] ||
        fail "RMGUI_STYLE_CLASS_$class appears on $hosts pages of the page table, expected $expected_hosts"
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
    label=$(sed -n "s/^rmgui-showcase: target=[a-z]* .*page=$page label=\([A-Z_]*\) .*nodes.*/\1/p" \
        "$out/receipt-$page.txt")
    # Seven observations in one process: hover; hover+pressed;
    # hover+focused+selected; focused+selected (pointer left); focused
    # (clicked again, selection cleared); disabled+selected; and
    # disabled+selected again after two clicks on the DISABLED element, which
    # neither focus it nor toggle SELECTED.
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
    # so FOCUSED is absent while it is open.
    if [ "$label" = "DROPDOWN" ]; then
        sequence='1 3 17 16 0 24 24'
    else
        sequence='1 3 21 20 4 24 24'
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

# x-corners: a hover glow and a drag lift take the corners their element is
# painted with. Under the square builtin skin the BUTTON glow's radius is 0;
# under lion the same glow, and the Settings window's lift shadow, carry the
# skin art's nonzero radius. A host that leaves the radius to the layout node
# (which declares none) reports 0 in all of them.
f=$out/x-corners.txt
show x-corners --page 0 --skin none --pointer live --advance 400 --receipt \
    --skin lion --pointer 1,1 --pointer live --advance 400 --receipt ||
    fail "x-corners did not run"
receipt_has "$f" 1 '^rmgui-showcase: ANIM .* class=BUTTON .* shadow=add:[1-9][0-9]* .* radius=0$' &&
    receipt_has "$f" 2 '^rmgui-showcase: ANIM .* class=BUTTON .* shadow=add:[1-9][0-9]* .* radius=[1-9][0-9]*$' ||
    fail "x-corners: the BUTTON glow's radius is not the face's: $(grep ': ANIM ' "$f" | tr '\n' '|')"
show x-corners-lift --page 0 --skin lion --click settings --advance 300 \
    --pointer settings-part:MOVE --press --advance 150 --pointer @-120,60 \
    --advance 150 --receipt ||
    fail "x-corners-lift did not run"
receipt_has "$out/x-corners-lift.txt" 1 \
    '^rmgui-showcase: ANIM .* class=WINDOW .* shadow=over:[1-9][0-9]* .* radius=[1-9][0-9]*$' ||
    fail "x-corners-lift: the lifted Settings window's shadow has no corner radius: $(grep ': ANIM ' "$out/x-corners-lift.txt" | tr '\n' '|')"

# x-disabled: a DISABLED live BUTTON is not clickable. A click on it leaves
# its state set DISABLED alone (no FOCUSED, no SELECTED), activates nothing
# and still shakes for the refused press; once Tab alone has focused it,
# SPACE and then ENTER leave it FOCUSED+DISABLED and activate nothing.
# Catches a host that focuses the element or toggles SELECTED after a
# refused press (the click), or on a disabled element's SPACE (the key).
f=$out/x-disabled.txt
show x-disabled --page 0 --click disabled-toggle --leave --receipt \
    --click live --leave --advance 30 --receipt || fail "x-disabled did not run"
set -- --page 0 --click disabled-toggle --leave
tab=0
while [ "$tab" -lt 24 ]; do
    set -- "$@" --key tab --receipt
    tab=$((tab + 1))
done
show x-disabled-tabs "$@" || fail "x-disabled: the Tab walk did not run"
tabs=$(awk '/^rmgui-showcase: target=/ { ++r }
    /^rmgui-showcase: LIVE .* names=FOCUSED\+DISABLED / { print r; exit }' \
    "$out/x-disabled-tabs.txt")
[ -n "$tabs" ] || fail "x-disabled: Tab never focused the DISABLED live element"
set -- --page 0 --click disabled-toggle --leave
tab=0
while [ "$tab" -lt "$tabs" ]; do
    set -- "$@" --key tab
    tab=$((tab + 1))
done
g=$out/x-disabled-keys.txt
show x-disabled-keys "$@" --key space --receipt --key enter --receipt ||
    fail "x-disabled: the keys did not run"
disabled_live=' names=DISABLED .* activations=0$'
focused_live=' names=FOCUSED\+DISABLED .* activations=0$'
receipt_has "$f" 1 "^rmgui-showcase: LIVE .*$disabled_live" &&
    receipt_has "$f" 2 "^rmgui-showcase: LIVE .*$disabled_live" &&
    receipt_has "$f" 2 '^rmgui-showcase: ANIM .* role=specimen .* dx=-?[1-9]' &&
    receipt_has "$g" 1 "^rmgui-showcase: LIVE .*$focused_live" &&
    receipt_has "$g" 2 "^rmgui-showcase: LIVE .*$focused_live" &&
    ! grep -q '^rmgui-showcase: EMIT .* event=activate ' "$f" "$g" ||
    fail "x-disabled: a click or SPACE/ENTER on the DISABLED button changed its state set or activated it: $(grep -E ': (LIVE|INPUT|EMIT) ' "$f" "$g" | tr '\n' '|')"

# Each composed selector is a normal focus stop. Walk its exact bounded row
# in both directions, activating the landed button to identify the focus;
# one more Tab and ENTER must act outside the row, not reactivate its end.
# A view label's space is written _ in the lists below.
for label in BUTTON DRAW TEXT EFFECTS BACKDROPS; do
    page=$(page_of "$label")
    case $label in
    BUTTON) views='STYLE SHAPES IMAGE RELIEF' ;;
    DRAW) views='BASICS GRADIENTS STROKES SKIN_FILLS PATHS' ;;
    TEXT) views='METRICS DOCUMENT FACES' ;;
    EFFECTS) views='PARTICLES RELIEF TARGET' ;;
    BACKDROPS) views='SCENES TEXTURES' ;;
    esac
    reverse_views=''
    count=0
    for view in $views; do
        reverse_views="$view $reverse_views"
        count=$((count + 1))
    done
    for direction in next previous; do
        if [ "$direction" = next ]; then
            expected=$views start=0 key=tab
        else
            expected=$reverse_views start=$((count - 1)) key=shift_tab
        fi
        set -- --page "$page" --click "page-view:$start" --leave
        n=0
        for view in $expected; do
            [ "$n" -eq 0 ] || set -- "$@" --key "$key"
            set -- "$@" --key enter --receipt
            n=$((n + 1))
        done
        set -- "$@" --key "$key" --key enter --receipt
        name=x-view-focus-$label-$direction
        show "$name" "$@" || fail "$name did not run"
        f=$out/$name.txt
        n=0
        for view in $expected; do
            n=$((n + 1))
            shown=$(printf '%s' "$view" | tr _ ' ')
            receipt_has "$f" "$n" " label=$label view=$shown " &&
                receipt_has "$f" "$n" '^rmgui-showcase: INPUT event=KEY key=ENTER .*target=page-view result=ACTIVATE ' ||
                fail "$name: $key did not land on $shown"
        done
        ! receipt_has "$f" "$((count + 1))" '^rmgui-showcase: INPUT .*target=page-view result=ACTIVATE ' ||
            fail "$name: $key could not leave the selector row"
    done
done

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

# entry <file> <n> <key>: <key>= of the n-th ENTRY line (the live field)
entry() {
    field_of "$1" ENTRY "$2" "$3"
}
# entry_text <file> <n>: the live field's text in the n-th ENTRY line, a line
# break printed as \n
entry_text() {
    sed -n 's/^rmgui-showcase: ENTRY .* text="\(.*\)"$/\1/p' "$1" | sed -n "$2p"
}
# field_ink <raw> <width> <x> <y> <w> <h> <r,g,b>: the pixels of the box
# x,y,w,h of a <width>-wide sheet that are exactly r,g,b
field_ink() {
    od -An -tu1 -v -j $(($4 * $2 * 4)) -N $(($6 * $2 * 4)) "$1" |
        awk -v w="$2" -v x0="$3" -v x1="$(($3 + $5))" -v want="$7" '
            { for (i = 1; i <= NF; ++i) b[n++] = $i }
            END {
                for (p = 0; 4 * p < n; ++p)
                    if (p % w >= x0 && p % w < x1 &&
                        b[4 * p] "," b[4 * p + 1] "," b[4 * p + 2] == want) ++hits
                print hits + 0
            }'
}

# x-field: the live field is a multiline composer. Typing, deletion and the
# modified keys edit it; ENTER breaks the line -- a CHANGE, never a SUBMIT.
f=$out/x-field.txt
show x-field --page 4 --click live --key end --text xy --key backspace --key home \
    --key delete --key shift+right --key shift+right --key ctrl+end --receipt \
    --click field-adopt --pointer live --wheel 2 --click live --key enter --receipt ||
    fail "x-field did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=END mods=CTRL target=TEXT_FIELD' &&
    receipt_has "$f" 1 '^rmgui-showcase: EMIT n=0 event=change value=text="ype herex"$' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=KEY key=ENTER .*target=TEXT_FIELD result=CHANGE' &&
    case "$(entry_text "$f" 2)" in A*'\n'*grows.) true ;; *) false ;; esac &&
    ! grep -q '^rmgui-showcase: EMIT .* event=submit ' "$f" ||
    fail "x-field: typing, deletion, the modified keys or ENTER's line break in the adopted text did not land: $(entry_text "$f" 2)"

# x-field-rows: UP/DOWN move the caret between rows at the column the first
# vertical move took (the end of row 2 is the end of row 1 above it, and an
# empty row between keeps the column), UP from the first row goes to the text
# start; each insertion shows where the caret landed.
f=$out/x-field-rows.txt
show x-field-rows --page 4 --click live --key end --key enter --text "type here" --key up \
    --text X --receipt --key down --text Y --receipt --key up --key up --key up --text Z \
    --receipt --key end --key shift+home --key backspace --text ab --key enter --key enter \
    --text ab --key up --key up --text Q --receipt || fail "x-field-rows did not run"
[ "$(entry_text "$f" 1)" = 'type hereX\ntype here' ] &&
    [ "$(entry_text "$f" 2)" = 'type hereX\ntype hereY' ] &&
    [ "$(entry_text "$f" 3)" = 'Ztype hereX\ntype hereY' ] &&
    [ "$(entry_text "$f" 4)" = 'abQ\n\nab' ] ||
    fail "x-field-rows: UP/DOWN did not keep the column across rows: $(entry_text "$f" 1) | $(entry_text "$f" 2) | $(entry_text "$f" 3) | $(entry_text "$f" 4)"

# x-field-hold: BACKSPACE held at a 40 ms repeat under either glyph mode.
# Each repeat's ghost retires the previous one's, so the receipt after every
# repeat counts exactly one animating edit while the glyphs still move (a
# ghost per repeat would count 1, 2, 3, 3); the text loses one byte a repeat.
for toggle in "" "--click field-glyphs"; do
    f=$out/x-field-hold.txt
    set --
    n=0
    while [ "$n" -lt 4 ]; do
        set -- "$@" --key backspace --advance 40 --receipt
        n=$((n + 1))
    done
    # shellcheck disable=SC2086
    show x-field-hold --page 4 $toggle --click live --key end --advance 600 "$@" ||
        fail "x-field-hold did not run"
    hold_mode=$(entry "$f" 1 glyphs)
    counts="$(entry "$f" 1 animating),$(entry "$f" 2 animating),$(entry "$f" 3 animating),$(entry "$f" 4 animating)"
    moving="$(entry "$f" 1 moving)$(entry "$f" 2 moving)$(entry "$f" 3 moving)$(entry "$f" 4 moving)"
    [ "$counts" = 1,1,1,1 ] && [ "$moving" = 1111 ] && [ "$(entry_text "$f" 4)" = 'type ' ] &&
        case "$toggle" in '') [ "$hold_mode" = WIPE ] ;; *) [ "$hold_mode" = LAND ] ;; esac ||
        fail "x-field-hold ($hold_mode): held BACKSPACE animated $counts edits (moving $moving) and left \"$(entry_text "$f" 4)\""
done

# x-field-actions: :) inserts at the caret (the text start after HOME), +
# reports its action, SEND submits the text.
f=$out/x-field-actions.txt
show x-field-actions --page 4 --click live --key home --click field-action:0 --receipt \
    --click field-action:1 --receipt --click field-action:2 --receipt ||
    fail "x-field-actions did not run"
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=TEXT_FIELD result=ACTION value=0$' &&
    receipt_has "$f" 1 '^rmgui-showcase: EMIT n=0 event=change value=text=":[)] type here"$' &&
    receipt_has "$f" 2 '^rmgui-showcase: EMIT n=0 event=action value=value=1 label="[+]"$' &&
    receipt_has "$f" 3 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=TEXT_FIELD result=ACTION value=2$' &&
    receipt_has "$f" 3 '^rmgui-showcase: EMIT n=0 event=submit value=text=":[)] type here"$' ||
    fail "x-field-actions: :) did not insert at the caret, + did not report, or SEND did not submit"

# x-field-empty: an empty field has no SEND -- a click where it stood is a
# press on the text (no ACTION, no submit) -- and paints its hint on the
# first row in the placeholder colour, which is not the text colour; the
# same row of the field holding text has no pixel of it.
send=$(sed -n 's/^rmgui-showcase: HOT hotspot=field-action .* label="SEND" .* center=\([0-9]*,[0-9]*\)$/\1/p' "$f" | sed -n 1p)
[ -n "$send" ] || fail "x-field-empty: the field holding text publishes no SEND"
f=$out/x-field-empty.txt
show x-field-empty --page 4 --receipt --sheet "$out/field-text.raw" --click live --key end \
    --key shift+home --key backspace --leave --advance 400 --receipt \
    --sheet "$out/field-empty.raw" --click "$send" --receipt || fail "x-field-empty did not run"
! receipt_has "$f" 2 '^rmgui-showcase: HOT hotspot=field-action .* label="SEND" ' &&
    receipt_has "$f" 3 '^rmgui-showcase: INPUT event=POINTER_RELEASE .*target=TEXT_FIELD result=NONE ' &&
    ! grep -q '^rmgui-showcase: EMIT .* event=submit ' "$f" ||
    fail "x-field-empty: SEND exists or acts while the field is empty"
width=$(sed -n 's/^rmgui-showcase: target=[a-z]* size=\([0-9]*\)x.*/\1/p' "$f" | sed -n 1p)
hint=$(entry "$f" 2 placeholder_rgb)
ink=$(entry "$f" 2 text_rgb)
# shellcheck disable=SC2046
set -- $(entry "$f" 2 content | tr ',' ' ')
row_h=$(($4 / $(entry "$f" 2 visible)))
[ -n "$hint" ] && [ "$hint" != "$ink" ] &&
    [ "$(field_ink "$out/field-empty.raw" "$width" "$1" "$2" "$3" "$row_h" "$hint")" -gt 0 ] &&
    [ "$(field_ink "$out/field-text.raw" "$width" "$1" "$2" "$3" "$row_h" "$hint")" = 0 ] ||
    fail "x-field-empty: no hint in the placeholder colour $hint (text $ink) on the empty field's first row, or one beside its text"
rm -f "$out"/field-*.raw

# x-field-grow: the field is FIELD_MIN_ROWS rows high until its text takes
# more, grows a row per row up to FIELD_MAX_ROWS, then scrolls; emptied, it is
# back to its first height.
f=$out/x-field-grow.txt
show x-field-grow --page 4 --click live --key end --receipt --key enter --key enter --receipt \
    --key enter --key enter --key enter --key enter --key enter --receipt \
    --key shift+home --key backspace --receipt || fail "x-field-grow did not run"
h1=$(entry "$f" 1 rect) h2=$(entry "$f" 2 rect) h3=$(entry "$f" 3 rect) h4=$(entry "$f" 4 rect)
h1=${h1##*,} h2=${h2##*,} h3=${h3##*,} h4=${h4##*,}
row_h=$((${h2:-0} - ${h1:-0}))
[ "$(entry "$f" 1 visible)" = 2 ] && [ "$(entry "$f" 2 rows)" = 3 ] &&
    [ "$(entry "$f" 2 visible)" = 3 ] && [ "$row_h" -gt 0 ] &&
    [ "$(entry "$f" 3 rows)" = 8 ] && [ "$(entry "$f" 3 visible)" = 6 ] &&
    [ "$(entry "$f" 3 overflow)" = 1 ] && [ "$h3" = $((h1 + 4 * row_h)) ] &&
    [ "$h4" = "$h1" ] ||
    fail "x-field-grow: heights $h1 $h2 $h3 $h4 do not follow 2, 3, then at most 6 rows, then 2 again"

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
receipt_has "$f" 1 "^rmgui-showcase: INPUT .*target=WINDOW result=ACTION value=$minimize\$" &&
    receipt_has "$f" 1 '^rmgui-showcase: EMIT n=0 event=activate value=control=minimize minimized=1$' &&
    receipt_has "$f" 2 "^rmgui-showcase: INPUT .*target=WINDOW result=ACTION value=$close\$" &&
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
show x-scroll --page "$(page_of SCROLL)" --pointer scroll-y --wheel 2 --pointer scroll-x --wheel 3,0 \
    --pointer scroll-both --wheel 1,1 --receipt --drag scroll-thumb-y:0 @0,40 \
    --click pane-bottom --click pane-top --receipt \
    --drag scroll-both @-200,0 --receipt || fail "x-scroll did not run"
receipt_has "$f" 1 "^rmgui-showcase: INPUT event=WHEEL .*target=scroll-both result=CHANGE value=$step\$" &&
    receipt_has "$f" 2 "^rmgui-showcase: HOT hotspot=scroll-x .* offset=$((3 * step)),0 " &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT .*target=pane-top result=ACTIVATE' ||
    fail "x-scroll: one notch did not move by RMGUI_SCROLL_WHEEL_STEP=$step, or the X pane or the host pane did not scroll"
receipt_has "$f" 2 "^rmgui-showcase: HOT hotspot=scroll-both .* offset=$step,$step max=[1-9][0-9]*," &&
    receipt_has "$f" 3 "^rmgui-showcase: HOT hotspot=scroll-both .* offset=$((200 + step)),$step " ||
    fail "x-scroll: dragging BOTH content 200 px left did not add 200 to its x-wheel offset"

f=$out/x-overlay.txt
places=$(enum_members RMGUI_LAYOUT_PLACE_BELOW | sed 's/^RMGUI_LAYOUT_PLACE_//')
set -- --page "$(page_of OVERLAY)"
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
show x-kernel --page "$(page_of KERNEL)" --pointer 400,300 --receipt --click settings \
    --pointer settings-content --receipt || fail "x-kernel did not run"
receipt_has "$f" 1 '^rmgui-showcase: KERNEL .*demo=pointer .* hit=1 .* contains=1 settings=0$' &&
    receipt_has "$f" 2 '^rmgui-showcase: KERNEL .*demo=pointer .* hit=1 .* contains=1 settings=1$' ||
    fail "x-kernel: the pointer probe did not hit the page, then the Settings window"

f=$out/x-layout.txt
show x-layout --page "$(page_of LAYOUT)" --click layout-grow --receipt || fail "x-layout did not run"
clip_w() {
    sed -n 's/^rmgui-showcase: TEXT .* text="CLIP, \([0-9]*\) px"$/\1/p' "$1"
}
before=$(clip_w "$out/receipt-$(page_of LAYOUT).txt")
after=$(clip_w "$f")
[ -n "$before" ] && [ -n "$after" ] && [ "$before" != "$after" ] &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=layout-grow result=ACTIVATE' ||
    fail "x-layout: the grow button did not update the CLIP box ($before -> $after)"
receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=layout-scroll .* label="axes=X content=[0-9]*x[0-9]* max=[1-9][0-9]*,0"' &&
    receipt_has "$f" 1 '^rmgui-showcase: HOT hotspot=layout-scroll .* label="axes=BOTH content=[0-9]*x[0-9]* max=[1-9][0-9]*,[1-9][0-9]*"' ||
    fail "x-layout: the SCROLL_X box does not overflow x, or the SCROLL_BOTH box does not overflow both axes"

f=$out/x-draw.txt
show x-draw --page "$(page_of DRAW)" --click draw-resize --receipt || fail "x-draw did not run"
scratch() {
    sed -n 's/^rmgui-showcase: TEXT .* text="scratch \([0-9]*x[0-9]*\),.*/\1/p' "$1"
}
before=$(scratch "$out/receipt-$(page_of DRAW).txt")
after=$(scratch "$f")
[ -n "$before" ] && [ -n "$after" ] && [ "$before" != "$after" ] &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT .*target=draw-resize result=ACTIVATE' ||
    fail "x-draw: the resize button did not resize the scratch framebuffer ($before -> $after)"

f=$out/x-paths.txt
show x-paths --damage-check --quiet-check --page "$(page_of DRAW)" --click page-view:4 \
    --click path-cap --click path-join --click path-dash --click path-width --click path-fill-rule \
    --drag path-control @60,20 --key right --receipt \
    --pointer paths-scroll --wheel 5 --receipt --damage-counts ||
    fail "x-paths: stroke controls, handle dragging or scrolling failed"
receipt_has "$f" 1 '^rmgui-showcase: EMIT .*event=paths value=cap=RMGUI_PATH_CAP_ROUND join=RMGUI_PATH_JOIN_ROUND dash=1 width=10 fill=EVEN_ODD$' &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=RIGHT .*target=path-control result=CHANGE ' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=WHEEL .*target=paths-scroll result=CHANGE ' &&
    ! grep -Eq 'diagnostic="[^"]+"' "$f" ||
    fail "x-paths: the playground did not retain its edits, move its control or scroll its swatches"

f=$out/x-lifecycle.txt
show x-lifecycle --page "$(page_of DRAW)" --page "$(page_of TEXT)" --page "$(page_of MOTION)" --page 0 --receipt || fail "x-lifecycle did not run"
grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_fb_free pages=([A-Z_]+,)*DRAW(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_font_fini pages=([A-Z_]+,)*TEXT(,|$)' "$f" &&
    grep -Eq '^rmgui-showcase: EXHIBIT name=rmgui_layer_free pages=([A-Z_]+,)*MOTION(,|$)' "$f" ||
    fail "x-lifecycle: leaving DRAW did not free its framebuffer, leaving TEXT did not finalize its font, or leaving MOTION did not free its layers"

# x-text-narrow: the TEXT page reflows instead of ellipsizing at a narrow
# sheet (#8): at 720x520 its panels stack inside the page's scrolling
# viewport, every text line of the page stays in its box untruncated, a
# readout spans most of the sheet's width (three columns side by side
# would be a third of it), and a wheel over the page scrolls the viewport.
# Catches a page that keeps three narrow columns and cuts their readouts.
f=$out/x-text-narrow.txt
show x-text-narrow --size 720x520 --page "$(page_of TEXT)" --receipt || fail "x-text-narrow did not run"
text_boxed "$f" ||
    fail "x-text-narrow: the TEXT page truncates or clips text at 720x520"
widest=$(awk '/^rmgui-showcase: TEXT / {
        split(substr($4, 6), r, ",")
        if (r[3] > w) w = r[3]
    } END { print w + 0 }' "$f")
[ "$widest" -ge 500 ] ||
    fail "x-text-narrow: the widest TEXT line is ${widest:-0} px at 720x520, so the panels did not stack"
show x-text-scroll --size 720x520 --page "$(page_of TEXT)" --pointer 12,150 --wheel 0,3 --receipt ||
    fail "x-text-narrow: the wheeled page did not run"
receipt_has "$out/x-text-scroll.txt" 1 \
    '^rmgui-showcase: INPUT event=WHEEL .*target=text-viewport result=CHANGE ' ||
    fail "x-text-narrow: a wheel over the page did not scroll its viewport"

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
# The MOTION page. motion <file> <n> <group> [<key>]: record of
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
show x-motion-shake --page "$(page_of MOTION)" --click shake --leave --advance 2000 --receipt \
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
show x-motion-refuse --page "$(page_of MOTION)" --click locked --advance 60 --receipt --advance 2000 \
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
lift_script="--page $(page_of MOTION) --pointer card --press --advance 100 --pointer @40,0 --advance 16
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
    "$out/receipt-$(page_of MOTION).txt") $(motion "$f" 1 card rect | tr ',' ' ')
[ "$#" = 8 ] || fail "x-motion-lift: no slot-b hotspot or card rect"
slot_x=$1 slot_y=$2 slot_w=$3 slot_h=$4 card_y=$6 card_h=$8
show x-motion-rest --page "$(page_of MOTION)" --sheet "$out/lift-0.raw" || fail "x-motion-lift: the resting sheet did not render"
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

# x-motion-pop: the badge overshoots and settles at its authored visible
# BUTTON press-pop scale, rather than a fixed host-selected endpoint.
f=$out/x-motion-pop.txt
show x-motion-pop --page "$(page_of MOTION)" --click pop --advance 120 --receipt --advance 120 --receipt \
    --advance 400 --receipt || fail "x-motion-pop did not run"
s1=$(motion "$f" 1 pop scale)
s2=$(motion "$f" 2 pop scale)
settled=$(motion "$f" 3 pop scale)
[ "$s1" -gt 0 ] && [ "$s2" -gt "$settled" ] &&
    [ "$settled" -gt 65536 ] && [ "$(motion "$f" 3 pop opacity)" = 255 ] &&
    [ "$(motion "$f" 3 moving)" = 0 ] ||
    fail "x-motion-pop: the badge did not overshoot ($s1, $s2), then settle at its authored scale $settled"

# x-motion-score: 0 -> 1250 on a linear 1000 ms tween reads 313 at 250 ms
# (the round-half-up mix of 0..1250 at 16384) and 1250 from 1000 ms. Catches
# a wrong mix rounding and a tween that does not saturate.
f=$out/x-motion-score.txt
show x-motion-score --page "$(page_of MOTION)" --click score --advance 250 --receipt --advance 750 \
    --receipt || fail "x-motion-score did not run"
[ "$(motion "$f" 1 score)" = 313/1250 ] && [ "$(motion "$f" 2 score)" = 1250/1250 ] ||
    fail "x-motion-score: the count-up read $(motion "$f" 1 score) and $(motion "$f" 2 score)"

# x-motion-flash: the flash covers the sheet's background, then is gone
# from it. Catches a flash that sticks.
f=$out/x-motion-flash.txt
show x-motion-flash --page "$(page_of MOTION)" --click flash --receipt --sheet "$out/flash-1.raw" \
    --advance 260 --receipt --sheet "$out/flash-2.raw" || fail "x-motion-flash did not run"
show x-motion-flash-bg --page "$(page_of MOTION)" --sheet "$out/flash-0.raw" || fail "x-motion-flash did not run"
bg=$(pixel "$out/flash-0.raw" 1180 1179 759)
[ "$(motion "$f" 1 flash alpha)" = 200 ] && [ "$(pixel "$out/flash-1.raw" 1180 1179 759)" != "$bg" ] &&
    [ "$(motion "$f" 2 flash alpha)" = 0 ] && [ "$(pixel "$out/flash-2.raw" 1180 1179 759)" = "$bg" ] ||
    fail "x-motion-flash: the flash did not cover the background, or did not leave it"
rm -f "$out"/flash-*.raw

# x-motion-identity: a button through rmgui_layer_begin with
# RMGUI_LAYER_IDENTITY leaves the bytes plain painting leaves. Catches the
# identity routed through the surface.
[ "$(motion "$out/receipt-$(page_of MOTION).txt" 1 identity_equal)" = 1 ] ||
    fail "x-motion-identity: the identity layer did not paint what plain painting paints"

# Every built-in colour scheme, picked from the Settings window's INTERFACE
# tab on the DROPDOWN page (after `--scheme` has applied the last one): each
# receipt names it, every specimen still paints the colour the
# recoloured declaration assigns, and each sheet background equals that
# scheme's exact BACKGROUND role. Editing a SHARED palette token reports a
# modified scheme; editing a literal template role does not.
f=$out/x-scheme.txt
schemes=$(enum_members RMGUI_STYLE_SCHEME_DEFAULT | grep -v '_COUNT$')
scheme_count=$(printf '%s\n' "$schemes" | wc -l | tr -d ' ')
[ "$scheme_count" -gt 1 ] || fail "x-scheme: fewer than two colour schemes in the header"
# rmgui_style_scheme_name spells RMGUI_STYLE_SCHEME_GRUVBOX_DARK gruvbox-dark.
scheme_name() {
    printf '%s\n' "${1#RMGUI_STYLE_SCHEME_}" | tr 'A-Z_' 'a-z-'
}
last_scheme=$(scheme_name "$(printf '%s\n' "$schemes" | tail -n 1)")
show x-scheme-token --page 1 --click settings --click group-tab:0 --receipt ||
    fail "x-scheme: could not inspect shared palette tokens"
color_var=$(awk '$2 == "VAR" && /field=colors.background / {
    sub(/^index=/, "", $3); print $3; exit }' "$out/x-scheme-token.txt")
[ -n "$color_var" ] || fail "x-scheme: no shared background token control"
set -- --page 1 --scheme "$last_scheme" --receipt --click settings --click interface-tab
n=0
for scheme in $schemes; do
    set -- "$@" --click scheme --click "scheme-option:$n" --receipt \
        --sheet "$out/scheme-$n.raw"
    n=$((n + 1))
done
set -- "$@" --click group-tab:0 --var "$color_var,0,254" --receipt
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
    fail "x-scheme: a shared palette edit did not report the scheme as modified"
specs_agree "$f" 1 ||
    fail "x-scheme: a specimen's painted pixel disagrees with a recoloured declaration"
surface=$(sed -n 's/^rmgui-showcase: SETTINGS .* surface=\([0-9]*x[0-9]*\) .*/\1/p' "$f" |
    tail -n 1)
sheet_w=${surface%x*}
sheet_h=${surface#*x}
[ -n "$sheet_w" ] && [ -n "$sheet_h" ] || fail "x-scheme: no surface size in the receipt"
# The bottom-right pixel must equal each declaration's BACKGROUND. Distinct
# schemes may intentionally share white content (Aqua/Aero), not all roles.
set -- --page 1 --click settings --click group-tab:0
for scheme in $schemes; do
    set -- "$@" --scheme "$(scheme_name "$scheme")" --receipt
done
show x-scheme-roles "$@" || fail "x-scheme: could not inspect background roles"
n=0
while [ "$n" -lt "$scheme_count" ]; do
    actual=$(od -An -tu1 -j $(((sheet_h * sheet_w - 1) * 4)) -N3 "$out/scheme-$n.raw" |
        xargs | tr ' ' ',')
    expected=$(awk -v n="$((n + 1))" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "VAR" && /field=colors.background / {
            for (i = 3; i <= NF; ++i) if ($i ~ /^rgba=/) {
                sub(/^rgba=/, "", $i); sub(/,[0-9]+$/, "", $i); print $i; exit
            }
        }' "$out/x-scheme-roles.txt")
    [ -n "$expected" ] && [ "$actual" = "$expected" ] ||
        fail "x-scheme: option $n background $actual differs from role $expected"
    rm -f "$out/scheme-$n.raw"
    n=$((n + 1))
done
# shellcheck disable=SC2086
if $runner --scheme no-such-scheme > "$out/scheme-unknown.txt" 2>&1; then
    fail "x-scheme: --scheme accepted a name no scheme has"
fi

# Global skins retain declared content roles. Period geometry is intentional;
# same-skin round trips must preserve every published rectangle exactly.
# The status band is excluded from raster equality, not from geometry checks.
skin_geometry() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "LAYOUT" { print; next }
        r == n && ($2 == "SPEC" || $2 == "HOT" || $2 == "SETTINGS") {
            printf "%s", $2
            for (i = 3; i <= NF; ++i)
                if ($i ~ /^(hotspot|page|vocabulary|rect|content|boxed|center|frame|min|surface|layer|open|minimized|rows)=/)
                    printf " %s", $i
            print ""
        }' "$1"
}
skin_raster() {
    dd if="$1" of="$2" bs=4 count="$skin_pixel_count" 2>/dev/null
}
# Match the generation in the source record instead of masking status pixels.
# Reapplying a scheme installs one generation without changing its roles.
skin_generation_of() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ && ++r == n {
            for (i = 1; i <= NF; ++i)
                if ($i ~ /^style-generation=/) { sub(/^style-generation=/, "", $i); print $i; exit }
        }' "$1"
}
skin_none_raster_equal() {
    skin_actual=$1
    skin_generation=$(skin_generation_of "$2" "$3")
    case "$skin_generation" in ''|*[!0-9]*) return 1;; esac
    [ "$skin_generation" -gt 1 ] && [ "$skin_generation" -le 64 ] || return 1
    set -- --page "$skin_page" --skin none
    skin_step=1
    while [ "$skin_step" -lt "$skin_generation" ]; do
        set -- "$@" --scheme gruvbox-dark
        skin_step=$((skin_step + 1))
    done
    show x-global-skin-none-generation "$@" --leave --advance 2000 --receipt \
        --sheet "$out/global-skin-none-generation.raw" || return 1
    [ "$(skin_generation_of "$out/x-global-skin-none-generation.txt" 1)" = "$skin_generation" ] &&
        cmp -s "$out/global-skin-none-generation.raw" "$skin_actual"
}
global_skins='bevel-classic flat-hairline pixel-retro experience lion remix'
skin_page=$(page_of BUTTON)
show x-global-skin-none --page "$skin_page" --scheme gruvbox-dark --skin none \
    --leave --advance 2000 --receipt --sheet "$out/global-skin-none.raw" ||
    fail "global skins: explicit none did not run"
skin_size=$(field_of "$out/x-global-skin-none.txt" LAYOUT 1 size)
skin_status=$(field_of "$out/x-global-skin-none.txt" LAYOUT 1 status)
skin_width=${skin_size%x*}
skin_status_y=${skin_status#*,}
skin_status_y=${skin_status_y%%,*}
[ -n "$skin_width" ] && [ -n "$skin_status_y" ] && [ "$skin_status_y" -gt 0 ] ||
    fail "global skins: no raster extent above the status band"
skin_pixel_count=$((skin_width * skin_status_y))
skin_raster "$out/global-skin-none.raw" "$out/global-skin-none.pixels"
receipt_has "$out/x-global-skin-none.txt" 1 \
    '^rmgui-showcase: STYLE scheme=gruvbox-dark modified=0$' ||
    fail "global skins: none changed the legacy STYLE receipt"

for skin in $global_skins; do
    f=$out/x-global-skin-$skin.txt
    show "x-global-skin-$skin" --page "$skin_page" \
        --skin "$skin" --scheme gruvbox-dark --leave --advance 2000 --receipt --sheet "$out/global-skin-a.raw" \
        --skin none --scheme gruvbox-dark --receipt --sheet "$out/global-skin-b.raw" \
        --skin "$skin" --scheme gruvbox-dark --receipt --sheet "$out/global-skin-c.raw" \
        --export --export-text "$out/global-skin-$skin.kdl" \
        --style "$out/global-skin-$skin.kdl" --receipt --sheet "$out/global-skin-d.raw" \
        --reset --scheme gruvbox-dark --receipt --sheet "$out/global-skin-e.raw" ||
        fail "global skins: $skin selection, export/import or RESET did not run"
    for n in 1 3; do
        receipt_has "$f" "$n" \
            "^rmgui-showcase: STYLE scheme=gruvbox-dark modified=0 skin=$skin\$" &&
            receipt_has "$f" "$n" '^rmgui-showcase: PALETTE .* skins=[1-9][0-9]* bound=1$' ||
            fail "global skins: $skin receipt $n did not install bound declarations"
    done
    for n in 2 5; do
        receipt_has "$f" "$n" '^rmgui-showcase: STYLE scheme=gruvbox-dark modified=0$' &&
            receipt_has "$f" "$n" '^rmgui-showcase: PALETTE .* skins=0 bound=0$' ||
            fail "global skins: none/RESET left $skin selected or bound"
    done
    receipt_has "$f" 4 '^rmgui-showcase: PALETTE .* skins=[1-9][0-9]* bound=1$' &&
        receipt_has "$f" 4 '^rmgui-showcase: PLAY .* edits=0 .*diagnostic=""$' ||
        fail "global skins: importing $skin did not rebind its retained registered sheet"
    bytes=$(sed -n 's/^rmgui-showcase: export serial=[0-9]* ok=1 bytes=\([0-9]*\) .*/\1/p' "$f")
    [ -n "$bytes" ] && [ "$bytes" -eq "$(wc -c < "$out/global-skin-$skin.kdl")" ] ||
        fail "global skins: $skin export did not verify and write its complete declaration"
    for shot in a b c d e; do
        skin_raster "$out/global-skin-$shot.raw" "$out/global-skin-$shot.pixels"
    done
    if cmp -s "$out/global-skin-a.pixels" "$out/global-skin-none.pixels"; then
        fail "global skins: $skin painted none's pixels"
    fi
    cmp -s "$out/global-skin-a.pixels" "$out/global-skin-c.pixels" ||
        fail "global skins: selecting $skin twice painted different pixels"
    cmp -s "$out/global-skin-none.pixels" "$out/global-skin-b.pixels" &&
        cmp -s "$out/global-skin-none.pixels" "$out/global-skin-e.pixels" ||
        fail "global skins: none/RESET did not restore the exact unskinned pixels after $skin"
    skin_none_raster_equal "$out/global-skin-b.raw" "$f" 2 &&
        skin_none_raster_equal "$out/global-skin-e.raw" "$f" 5 ||
        fail "global skins: none/RESET after $skin changed the full generation-matched original raster"
    cmp -s "$out/global-skin-a.pixels" "$out/global-skin-d.pixels" ||
        fail "global skins: $skin export/import changed pixels instead of rebinding the retained sheet"
    cp "$out/global-skin-a.pixels" "$out/global-skin-$skin.pixels"

    # Loading that same document in a fresh host must resolve its named builtin
    # sheet too, rather than succeeding only because selection registered it.
    show "x-global-skin-fresh-$skin" --page "$skin_page" \
        --style "$out/global-skin-$skin.kdl" --leave --advance 2000 --receipt \
        --sheet "$out/global-skin.raw" ||
        fail "global skins: fresh $skin import did not run"
    receipt_has "$out/x-global-skin-fresh-$skin.txt" 1 \
        '^rmgui-showcase: PALETTE .* skins=[1-9][0-9]* bound=1$' ||
        fail "global skins: fresh $skin import left its builtin sheet unbound"
    skin_raster "$out/global-skin.raw" "$out/global-skin-a.pixels"
    cmp -s "$out/global-skin-$skin.pixels" "$out/global-skin-a.pixels" ||
        fail "global skins: fresh $skin import changed its exported pixels"

    for scheme in default gruvbox-dark solarized-light catppuccin-latte; do
        # A changed skin applies its preference once; selecting it again must
        # preserve a later explicit scheme. The two final states are identical.
        preferred=$scheme
        case "$skin" in lion) preferred=aqua;; experience) preferred=aero;; esac
        show x-global-skin-order-a --page "$skin_page" --skin "$skin" --scheme "$scheme" \
            --skin "$skin" --leave --advance 2000 --receipt --sheet "$out/global-skin-a.raw" &&
            show x-global-skin-order-b --page "$skin_page" --scheme "$scheme" --skin "$skin" \
                --receipt --scheme "$scheme" --skin "$skin" --leave --advance 2000 \
                --receipt --sheet "$out/global-skin-b.raw" ||
            fail "global skins: $skin/$scheme ordered selection did not run"
        receipt_has "$out/x-global-skin-order-a.txt" 1 \
            "^rmgui-showcase: STYLE scheme=$scheme modified=0 skin=$skin\$" &&
            receipt_has "$out/x-global-skin-order-b.txt" 1 \
                "^rmgui-showcase: STYLE scheme=$preferred modified=0 skin=$skin\$" &&
            receipt_has "$out/x-global-skin-order-b.txt" 2 \
                "^rmgui-showcase: STYLE scheme=$scheme modified=0 skin=$skin\$" ||
            fail "global skins: $skin preference or later scheme persistence disagrees"
        skin_raster "$out/global-skin-a.raw" "$out/global-skin-a.pixels"
        skin_raster "$out/global-skin-b.raw" "$out/global-skin-b.pixels"
        skin_geometry "$out/x-global-skin-order-a.txt" 1 > "$out/global-skin-a.geometry"
        skin_geometry "$out/x-global-skin-order-b.txt" 2 > "$out/global-skin-b.geometry"
        cmp -s "$out/global-skin-a.pixels" "$out/global-skin-b.pixels" &&
            cmp -s "$out/global-skin-a.geometry" "$out/global-skin-b.geometry" ||
            fail "global skins: $skin/$scheme ordered selection changed equivalent output"
        show x-global-skin-roundtrip --page "$skin_page" --scheme "$scheme" --skin none \
            --leave --advance 2000 --receipt --sheet "$out/global-skin-baseline.raw" \
            --skin "$skin" --scheme "$scheme" --receipt --sheet "$out/global-skin-before.raw" \
            --export --export-text "$out/global-skin-roundtrip.kdl" \
            --style "$out/global-skin-roundtrip.kdl" --receipt --sheet "$out/global-skin-import.raw" \
            --reset --receipt --sheet "$out/global-skin-reset.raw" ||
            fail "global skins: $skin/$scheme export/import/reset did not run"
        f=$out/x-global-skin-roundtrip.txt
        for receipt in 2 3; do
            receipt_has "$f" "$receipt" '^rmgui-showcase: PALETTE .* skins=[1-9][0-9]* bound=1$' ||
                fail "global skins: $skin/$scheme roundtrip receipt$receipt has no bound art"
        done
        receipt_has "$f" 4 "^rmgui-showcase: STYLE scheme=$scheme modified=0\$" &&
            receipt_has "$f" 4 '^rmgui-showcase: PALETTE .* skins=0 bound=0$' ||
            fail "global skins: $skin/$scheme RESET lost palette or retained art"
        for shot in baseline before import reset; do
            skin_raster "$out/global-skin-$shot.raw" "$out/global-skin-$shot.pixels"
        done
        cmp -s "$out/global-skin-before.pixels" "$out/global-skin-import.pixels" &&
            cmp -s "$out/global-skin-baseline.pixels" "$out/global-skin-reset.pixels" ||
            fail "global skins: $skin/$scheme roundtrip or reset changed pixels"
        show x-global-skin-roundtrip-fresh --page "$skin_page" \
            --style "$out/global-skin-roundtrip.kdl" --leave --advance 2000 --receipt \
            --sheet "$out/global-skin-fresh.raw" ||
            fail "global skins: $skin/$scheme fresh import did not run"
        skin_raster "$out/global-skin-fresh.raw" "$out/global-skin-fresh.pixels"
        cmp -s "$out/global-skin-before.pixels" "$out/global-skin-fresh.pixels" ||
            fail "global skins: $skin/$scheme fresh import did not reproduce pixels"
    done

    # Closed period pages retain geometry across none/skin round trips. An open
    # Settings frame can grow to a different chrome minimum, so its period
    # geometry is invariant under same-skin selection, not an unskinned detour.
    page=0
    while [ "$page" -lt "$pages" ]; do
        case "$skin" in
        experience|lion)
            show x-global-skin-geometry --page "$page" --skin "$skin" --receipt \
                --skin none --skin "$skin" --receipt \
                --click settings --click interface-tab --leave --receipt \
                --skin "$skin" --receipt ;;
        *)
            show x-global-skin-geometry --page "$page" --receipt --skin "$skin" --receipt \
                --skin none --click settings --click interface-tab --leave --receipt \
                --skin "$skin" --receipt ;;
        esac ||
            fail "global skins: $skin geometry on page $page did not run"
        for pair in '1 2' '3 4'; do
            set -- $pair
            skin_geometry "$out/x-global-skin-geometry.txt" "$1" > "$out/global-skin-a.geometry"
            skin_geometry "$out/x-global-skin-geometry.txt" "$2" > "$out/global-skin-b.geometry"
            cmp -s "$out/global-skin-a.geometry" "$out/global-skin-b.geometry" ||
                fail "global skins: $skin moved page $page or Settings geometry ($pair)"
        done
        text_boxed "$out/x-global-skin-geometry.txt" ||
            fail "global skins: $skin clipped page $page or Settings text"
        page=$((page + 1))
    done

    # Same-skin selection and none preserve edits made after skin selection.
    show x-global-skin-edit --page 1 --skin "$skin" --scheme gruvbox-dark --click settings \
        --click group-tab:0 --var "$color_var,0,254" --receipt \
        --skin "$skin" --receipt --skin none --receipt ||
        fail "global skins: $skin token-edit preservation did not run"
    for n in 1 2 3; do
        receipt_has "$out/x-global-skin-edit.txt" "$n" \
            '^rmgui-showcase: VAR .*field=colors.background .*rgba=254,' &&
            receipt_has "$out/x-global-skin-edit.txt" "$n" '^rmgui-showcase: PLAY .* edits=1 ' ||
            fail "global skins: $skin selection discarded the palette edit in receipt $n"
    done
done
for left in $global_skins; do
    for right in $global_skins; do
        [ "$left" != "$right" ] || continue
        if cmp -s "$out/global-skin-$left.pixels" "$out/global-skin-$right.pixels"; then
            fail "global skins: $left and $right painted identical builtin pixels"
        fi
    done
done

# Prefit the modeless frame to the wider period chrome before the reference.
# Return to the original explicit scheme, then compare exact open-window pixels.
f=$out/x-global-skin-choice.txt
set -- --page "$skin_page" --scheme gruvbox-dark --click settings \
    --click interface-tab --skin experience --scheme gruvbox-dark --skin none \
    --scheme gruvbox-dark --click skin --click skin-option:0 --leave --advance 2000 \
    --receipt --sheet "$out/global-skin-a.raw"
n=1
for skin in $global_skins; do
    set -- "$@" --click skin --click "skin-option:$n" --leave --advance 2000 --receipt \
        --scheme gruvbox-dark
    n=$((n + 1))
done
set -- "$@" --click skin --click skin-option:0 --scheme gruvbox-dark --leave --advance 2000 --receipt \
    --sheet "$out/global-skin-b.raw"
show x-global-skin-choice "$@" || fail "global skins: Settings pointer choice did not run"
n=2
for skin in $global_skins; do
    preferred=gruvbox-dark
    case "$skin" in lion) preferred=aqua;; experience) preferred=aero;; esac
    receipt_has "$f" "$n" "^rmgui-showcase: STYLE scheme=$preferred modified=0 skin=$skin\$" ||
        fail "global skins: Settings option $((n - 1)) did not select $skin"
    n=$((n + 1))
done
receipt_has "$f" $((n)) '^rmgui-showcase: STYLE scheme=gruvbox-dark modified=0$' ||
    fail "global skins: Settings option 0 did not return to none"
skin_raster "$out/global-skin-a.raw" "$out/global-skin-a.pixels"
skin_raster "$out/global-skin-b.raw" "$out/global-skin-b.pixels"
cmp -s "$out/global-skin-a.pixels" "$out/global-skin-b.pixels" ||
    fail "global skins: Settings none did not restore the exact open-window pixels"
# shellcheck disable=SC2086
if $runner --skin no-such-skin > "$out/global-skin-unknown.txt" 2>&1; then
    fail "global skins: --skin accepted an unknown builtin"
fi
# Page-local comparison bindings must ignore the host skin on both sides.
show x-global-skin-exhibit --page "$(page_of SKINS)" --receipt \
    --sheet "$out/global-skin-a.raw" --skin experience --scheme default --receipt \
    --sheet "$out/global-skin-b.raw" ||
    fail "global skins: the page-local comparison did not render"
samples=$(awk '
    /^rmgui-showcase: target=/ { ++r }
    r == 1 && / HOT hotspot=skins-sample / {
        for (i=3; i<=NF; ++i) if ($i ~ /^center=/) print substr($i,8)
    }' "$out/x-global-skin-exhibit.txt")
count=0
for sample in $samples; do
    x=${sample%,*} y=${sample#*,}
    [ "$(pixel "$out/global-skin-a.raw" 1180 "$x" "$y")" = \
      "$(pixel "$out/global-skin-b.raw" 1180 "$x" "$y")" ] ||
        fail "global skins: the host binding leaked into a page-local sample"
    count=$((count + 1))
done
[ "$count" = 4 ] || fail "global skins: missing page-local comparison samples"

# The segment painter and its four explicit positions are part of the same
# public-surface census, exercised on the standalone and joined TAB specimens.
show x-tab-segments --page "$(page_of TAB)" --skin lion --leave --receipt ||
    fail "tab segments: the single and joined specimens did not render"
for symbol in rmgui_tab_paint_segment_to RMGUI_TAB_SEGMENT_SINGLE \
    RMGUI_TAB_SEGMENT_FIRST RMGUI_TAB_SEGMENT_MIDDLE RMGUI_TAB_SEGMENT_LAST; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$out/x-tab-segments.txt" ||
        fail "tab segments: $symbol was not exhibited"
done

# WINDOW's explicit demo must never leak into Desktop Environment or Settings geometry.
for skin in lion experience; do
    demo=desk-lion
    [ "$skin" != lion ] || demo=desk-experience
    show "x-caption-isolation-$skin" --page "$(page_of WINDOW)" --skin "$skin" \
        --click "$demo" --receipt --page "$(page_of 'Desktop Environment')" --receipt \
        --click settings --receipt ||
        fail "caption isolation: $skin sequence did not run"
    awk -v skin="$skin" '
        function value(key, i) {
            for (i = 3; i <= NF; ++i)
                if (index($i, key "=") == 1) return substr($i, length(key) + 2)
            return ""
        }
        function caption(frame, close_rect, tiger, f, c) {
            split(frame, f, ","); split(close_rect, c, ",")
            if (tiger) return c[1] == f[1] + 8 && c[2] == f[2] + (24 - c[4]) / 2 && c[3] == 14 && c[4] == 14
            return c[1] == f[1] + f[3] - 6 - 42 && c[2] == f[2] && c[3] == 42 && c[4] == 18
        }
        /^rmgui-showcase: target=/ { ++r }
        $2 == "DESK" && ((r == 1 && value("window") == "notes") ||
                         (r == 2 && value("window") == "volume")) {
            tiger = r == 1 ? skin != "lion" : skin == "lion"
            if (!caption(value("frame"), value("close"), tiger)) { print; bad = 1 }
            ++seen
        }
        r == 3 && $2 == "SETTINGS" { settings = value("frame") }
        r == 3 && $2 == "HOT" && value("hotspot") == "settings-close" {
            close_rect = value("rect"); ++settings_seen
        }
        END { exit bad || seen != 2 || settings_seen != 1 ||
            !caption(settings, close_rect, skin == "lion") ? 1 : 0 }
    ' "$out/x-caption-isolation-$skin.txt" ||
        fail "caption isolation: $skin used stale demo or square caption geometry"
done
rm -f "$out"/global-skin*.raw "$out"/global-skin*.pixels "$out"/global-skin*.geometry

# x-token-link: typing a SHARED token's name into a role row's value entry
# links the row to that token through rmgui_style_field_set_reference: the
# receipt names it in reference= and the row's colour becomes the token's.
# Typing a literal colour afterwards unlinks the row (reference=-, the
# literal's rgba). Catches a link that copies the colour without the
# reference, or an unlink that keeps the token attached.
show x-token-probe --page 0 --click settings --click group-tab:1 --receipt ||
    fail "x-token-link: the BUTTON group's rows could not be read"
# shellcheck disable=SC2046
set -- $(awk '/^rmgui-showcase: VAR/ && /kind=color/ {
    for (i = 1; i <= NF; ++i) if ($i ~ /^value_rect=/) {
        split(substr($i, 12), r, ",")
        print (r[1] + r[3] / 2) "," (r[2] + r[4] / 2); exit } }' \
    "$out/x-token-probe.txt")
[ -n "$1" ] || fail "x-token-link: the BUTTON group shows no colour row"
f=$out/x-token-link.txt
show x-token-link --page 0 --click settings --click group-tab:1 \
    --click "$1" --text background --key enter --receipt \
    --text "10,20,30" --key enter --receipt ||
    fail "x-token-link did not run"
receipt_has "$f" 1 'reference=background ' ||
    fail "x-token-link: the typed token name did not link the row"
receipt_has "$f" 1 'kind=color rgba=9,11,16,255 ' ||
    fail "x-token-link: the linked row did not take the token's colour"
receipt_has "$f" 2 'kind=color rgba=10,20,30,255 .*reference=- ' ||
    fail "x-token-link: the typed literal did not unlink the row"

# The DOCUMENT view: every syntax role the header declares, PLAIN
# aside, has tokens in the listing; every face in assets/fonts loaded (the
# showcase embeds each); the article breaks into more lines on the narrower
# 720x520 pane; the wheel scrolls the listing by notches; the most inked
# pixel of a keyword, at the point the receipt names, is the KEYWORD colour
# of the scheme in force under gruvbox-dark and under solarized-light, and
# the two differ; leaving the page finalizes its faces.
f=$out/x-document.txt
show x-document --page "$(page_of TEXT)" --click page-view:1 --receipt --pointer doc-code --wheel 3 --receipt \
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
show doc-narrow --size 720x520 --page "$(page_of TEXT)" --click page-view:1 --receipt || fail "x-document: 720x520 did not run"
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
: > "$out/doc-keyword-pixels.txt"
for scheme in gruvbox-dark solarized-light; do
    g=$out/doc-$scheme.txt
    show "doc-$scheme" --scheme "$scheme" --page "$(page_of TEXT)" --click page-view:1 --receipt \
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

# x-document-select: selections on the prose pane must never make the
# painter measure past a fragment's text. The crash the macOS window host
# reported (bus error) fired when a selection ended inside an early fragment
# of a multi-fragment line — a mixed-face line — and `end - f->at`
# underflowed for every later fragment. Walk the article's rows with small
# selections (they cross fragment boundaries somewhere), then one selection
# dragged far outside every edge (the reported drag).
f=$out/x-document-select.txt
set -- --page "$(page_of TEXT)" --click page-view:1
dy=-240
while [ "$dy" -le 240 ]; do
    set -- "$@" --pointer doc-prose --pointer "@0,$dy" --press --pointer @40,0 \
        --release
    dy=$((dy + 40))
done
set -- "$@" --pointer doc-prose --press --pointer @40,0 --pointer @-3000,2500 \
    --pointer @2500,-3000 --pointer @0,6000 --release --receipt
show x-document-select "$@" || fail "x-document-select did not run"
receipt_has "$f" 1 '^rmgui-showcase: DOC pane=prose lines=[1-9][0-9]* ' ||
    fail "x-document-select: the selections did not leave a whole prose pane"

# The fonts: the interface is set in one generic class, and each class is
# assigned a font of the showcase's table.
# - Every class the Settings window's Interface font dropdown offers (its
#   open popup names them), the last picked from that dropdown and the others
#   set with `--font` while the window is open, then carried across page
#   switches: every receipt names the class in force, and every text node of
#   pages 0, 4, 12 and DRAW stays in its box untruncated. The layout follows the
#   class: the Colour scheme caption of the Settings window's INTERFACE tab,
#   laid out at its intrinsic width, takes a different width under each class
#   in the receipt taken right after the switch.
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
show x-font --page 0 --click settings --click interface-tab --click font --receipt ||
    fail "x-font did not run"
font_classes=$(sed -n 's/^rmgui-showcase: HOT hotspot=font-option .* label="\([a-z-]*\)" .*/\1/p' "$f")
font_class_count=$(printf '%s\n' "$font_classes" | grep -c . || true)
[ "$font_class_count" = 3 ] || fail "x-font: the Interface font dropdown offers $font_class_count classes, not mono, sans-serif and serif"
pages_shown="0 4 12 $(page_of DRAW)"
: > "$out/font-caption-widths.txt"
n=0
for font_class in $font_classes; do
    if [ "$n" = $((font_class_count - 1)) ]; then
        set -- --page 0 --click settings --click interface-tab --click font \
            --click "font-option:$n" --receipt
    else
        set -- --page 0 --click settings --click interface-tab --font "$font_class" \
            --receipt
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
show font-doc-default --size 720x520 --page "$(page_of TEXT)" --click page-view:1 --receipt &&
    show font-doc-serif-sans --size 720x520 --font-family serif=noto-sans \
        --page "$(page_of TEXT)" --click page-view:1 --receipt &&
    show font-doc-interface-mono --size 720x520 --font mono --page "$(page_of TEXT)" --click page-view:1 --receipt ||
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
show font-fallback --font-family mono=noto-serif --page "$(page_of TEXT)" --click page-view:1 --receipt ||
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
# live bank's pages, ELEMENTS ending at SKINS. RIGHT on ELEMENTS' last
# page tab steps into LIBRARY and LEFT steps back; a click on a bank tab
# selects that bank's first page, and RIGHT on the bank tab a second click
# focused (the selected tab is the strip's focus stop) the other bank; RIGHT
# on the last page wraps to page 0; the pointer moved relatively
# (@DX,DY) from one bank tab onto the other selects it (read as sheet pixels
# it would land above the strip); at 720x520 the paged strip's `>` crosses
# banks. Every receipt publishes both bank tabs and at most SHOWCASE_TAB_CAPACITY
# page tabs, each of the live page's bank.
f=$out/x-bank.txt
tab_max=$(sed -n 's/^#define SHOWCASE_TAB_CAPACITY \([0-9]*\).*/\1/p' showcase/rmgui_showcase_internal.h)
[ -n "$tab_max" ] || fail "x-bank: could not read SHOWCASE_TAB_CAPACITY from showcase/rmgui_showcase_internal.h"
# center_of <file> <ERE>: "x y" of the first HOT line of <file> matching <ERE>
center_of() {
    sed -n "s/^rmgui-showcase: HOT $2 .*center=\([0-9]*\),\([0-9]*\)\$/\1 \2/p" "$1" |
        head -n 1
}
# shellcheck disable=SC2046
set -- $(center_of "$out/receipt-0.txt" 'hotspot=bank-tab page=0') \
    $(center_of "$out/receipt-0.txt" 'hotspot=bank-tab page=1')
[ "$#" = 4 ] || fail "x-bank: page 0 publishes no two bank-tab hotspots"
show x-bank --page "$(page_of SKINS)" --click page --key end --key right --receipt --key left --receipt \
    --click bank:1 --receipt --click bank:0 --click bank:0 --key right --receipt \
    --page $((pages - 1)) --click page:0 --key end --key right --receipt \
    --pointer bank:0 --pointer "@$(($3 - $1)),$(($4 - $2))" --press --release --receipt \
    --resize 720x520 --page "$(page_of SKINS)" --click strip-next --receipt || fail "x-bank did not run"
n=1
for expected in 15 14 15 15 0 15 15; do
    receipt_has "$f" "$n" "^rmgui-showcase: target=[a-z]* .* page=$expected label=" ||
        fail "x-bank: receipt $n is not on page $expected"
    n=$((n + 1))
done
awk -v max="$tab_max" -v first="$(page_of KERNEL)" '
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
            if ((tab[i] < first) != (live < first)) {
                printf("receipt %d: page tab %s is not in the bank of page %s\n", r, tab[i], live)
                bad = 1
            }
    }
    /^rmgui-showcase: target=/ { finish(); ++r; banks = 0; tabs = 0; live = value("page") + 0 }
    /^rmgui-showcase: HOT hotspot=bank-tab / { ++banks }
    /^rmgui-showcase: HOT hotspot=page-tab / { tab[++tabs] = value("page") + 0 }
    END { finish(); exit bad ? 1 : 0 }' "$out/receipts.txt" "$f" ||
    fail "x-bank: a receipt does not publish both bank tabs and only the live bank's page tabs"

# The showcase clock. A focused field's caret blinks on 500 ms phases of the
# clock, never the frame count: shown at clock 0, hidden at 600, shown again
# at 1000, and an edit restarts the phase shown: the typed glyph's motion
# wakes every frame (wake 1) until it settles, and 200 ms after the edit the
# phase has 300 left where the old phase had 200; the wake counts down to the
# next phase. The sheet follows the phase: clock 0 and clock 1000 paint the
# same bytes after a different number of frames, clock 600 differs. Leaving
# the field idles the host. The pointer leaves the sheet before the clock
# runs, so the field's hover motion (which wakes every frame while it moves)
# never starts.
f=$out/x-clock.txt
show x-clock --page 4 --click live --leave --receipt --sheet "$out/clock-0.raw" \
    --advance 600 --receipt --sheet "$out/clock-600.raw" \
    --advance 400 --receipt --sheet "$out/clock-1000.raw" \
    --advance 100 --text x --receipt --advance 200 --receipt --advance 299 --receipt \
    --advance 1 --receipt --page 0 --receipt || fail "x-clock did not run"
n=1
for expected in 0,500,SHOWN 600,400,HIDDEN 1000,500,SHOWN 1100,1,SHOWN 1300,300,SHOWN \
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

# x-idle: only PROGRESS's default animation wakes an unfocused page.
progress_page=$(page_of PROGRESS)
for page in $(seq 0 $((pages - 1))); do
    wake=0
    [ "$page" != "$progress_page" ] || wake=1
    grep -q "^rmgui-showcase: CLOCK clock=0 wake=$wake " "$out/receipt-$page.txt" ||
        fail "x-idle: page $page at rest expected wake=$wake ($(sed -n 's/^rmgui-showcase: CLOCK //p' "$out/receipt-$page.txt"))"
done
show x-idle-progress-reduced --page "$progress_page" --click progress-reduce \
    --leave --advance 2000 --receipt ||
    fail "x-idle: PROGRESS Reduce motion did not run"
receipt_has "$out/x-idle-progress-reduced.txt" 1 '^rmgui-showcase: CLOCK clock=2000 wake=0 ' ||
    fail "x-idle: PROGRESS with Reduce motion still wakes the host"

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
# pointer, a page's own) from the old scale. Manifests remain numeric lists
# consumed by this gate; selected topics are exercised explicitly.
scale_pages=$({ seq 0 $((pages - 1)); cat tests/showcase.d/*.pages; } | tr ' ' '\n' | sort -nu)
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
                return ($3 ~ /^hotspot=scroll-thumb/ || $3 == "hotspot=doc-thumb") ? "" : substr($0, 1, index($0, " rect="))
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
for run in $scale_pages $selected_views; do
    page=${run%%:*}
    view=${run#*:}
    set -- --page "$page"
    [ "$view" = "$run" ] || set -- "$@" --click "page-view:$view"
    show "x-scale-$run" --size 2360x1520 --scale 200 "$@" --receipt ||
        fail "x-scale: page/view $run did not render at --scale 200"
    show "x-scale-settings-$run" --size 2360x1520 --scale 200 "$@" \
        --click settings --receipt ||
        fail "x-scale: page/view $run did not open the Settings window at --scale 200"
    receipt_has "$out/x-scale-$run.txt" 1 '^rmgui-showcase: SCALE percent=200 logical=1180x760 ' ||
        fail "x-scale: page/view $run does not report scale 200 at 1180x760 logical"
    one=$out/receipt-$run.txt
    two=$out/x-scale-$run.txt
    for f in "$two" "$out/x-scale-settings-$run.txt"; do
        nodes=$(nodes_of "$f")
        [ -n "$nodes" ] && [ "$nodes" -lt "$NODE_CAP" ] && text_boxed "$f" ||
            fail "x-scale: page/view $run exceeds node/text/content bounds at scale 200"
    done
    settings_inside "$out/x-scale-settings-$run.txt" ||
        fail "x-scale: page/view $run Settings frame leaves the surface at scale 200"
    [ "$(nodes_of "$one")" = "$(nodes_of "$two")" ] ||
        fail "x-scale: page $page arranges $(nodes_of "$one") nodes at scale 100, $(nodes_of "$two") at 200"
    if [ "$(kind_of "$page")" != exhibit ] || grep -q '^rmgui-showcase: SPEC ' "$two"; then
        specs_agree "$two" "$page" ||
            fail "x-scale: a specimen's painted pixel disagrees with the declaration at scale 200 (page $page)"
    fi
    rects_2x "$one" "$two" &&
        rects_2x "$out/settings-$run.txt" "$out/x-scale-settings-$run.txt" ||
        fail "x-scale: page $page has a target, specimen or label that is not 2x at scale 200"
    boxed_at "$one" "$two" ||
        fail "x-scale: page $page leaves a text box at scale 200 that is boxed at 100"
    rows_one=$(field_of "$out/settings-$run.txt" SETTINGS 1 rows)
    rows_two=$(field_of "$out/x-scale-settings-$run.txt" SETTINGS 1 rows)
    [ -n "$rows_one" ] && [ "$rows_one" = "$rows_two" ] ||
        fail "x-scale: page $page Settings tab holds $rows_two rows at scale 200, $rows_one at 100 (the tab changed its rows)"
    text_boxed "$out/x-scale-settings-$run.txt" ||
        fail "x-scale: page $page with the Settings window paints text outside its box at scale 200"
    for pair in "receipt-$run x-scale-$run" "settings-$run x-scale-settings-$run"; do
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
# Minimum surface, default and selected topics, with Settings closed/open.
for run in $scale_pages $selected_views; do
    page=${run%%:*}
    view=${run#*:}
    for state in closed open; do
        set -- --size 720x520 --page "$page"
        [ "$view" = "$run" ] || set -- "$@" --click "page-view:$view"
        [ "$state" = closed ] || set -- "$@" --click settings
        show "minimum-$run-$state" "$@" --receipt ||
            fail "minimum: page/view $run ($state) did not render"
        f=$out/minimum-$run-$state.txt
        nodes=$(nodes_of "$f")
        [ -n "$nodes" ] && [ "$nodes" -lt "$NODE_CAP" ] && text_boxed "$f" ||
            fail "minimum: page/view $run ($state) exceeds node/text/content bounds"
        [ "$state" = closed ] || settings_inside "$f" ||
            fail "minimum: page/view $run Settings frame leaves the surface"
    done
done

# A selected topic survives a scale transition with the fresh topic's
# geometry and pixels; both paths select through real page-view input.
for run in $selected_views; do
    page=${run%%:*}
    view=${run#*:}
    for state in closed open; do
        set -- --page "$page" --click "page-view:$view"
        [ "$state" = closed ] || set -- "$@" --click settings
        show "view-fresh-$run-$state" --size 2360x1520 --scale 200 "$@" \
            --leave --advance 2000 --receipt --sheet "$out/view-fresh-$run-$state.raw" ||
            fail "selected rescale: fresh $run ($state) failed"
        show "view-rescaled-$run-$state" "$@" --resize 2360x1520@200 \
            --leave --advance 2000 --receipt --sheet "$out/view-rescaled-$run-$state.raw" ||
            fail "selected rescale: resized $run ($state) failed"
        for key in LAYOUT SETTINGS SCALE HOT TEXT SPEC; do
            grep "^rmgui-showcase: $key " "$out/view-fresh-$run-$state.txt" > "$out/view-fresh.lines" || true
            grep "^rmgui-showcase: $key " "$out/view-rescaled-$run-$state.txt" > "$out/view-rescaled.lines" || true
            cmp -s "$out/view-fresh.lines" "$out/view-rescaled.lines" ||
                fail "selected rescale: $run ($state) retains old-scale $key state"
        done
        a=$(sed -n 's/^rmgui-showcase: target=.* label=\([^ ]* view=.*\) nodes=[0-9]* .*/\1/p' "$out/view-fresh-$run-$state.txt")
        b=$(sed -n 's/^rmgui-showcase: target=.* label=\([^ ]* view=.*\) nodes=[0-9]* .*/\1/p' "$out/view-rescaled-$run-$state.txt")
        [ -n "$a" ] && [ "$a" = "$b" ] ||
            fail "selected rescale: $run ($state) lost its selected topic"
        cmp -s "$out/view-fresh-$run-$state.raw" "$out/view-rescaled-$run-$state.raw" ||
            fail "selected rescale: $run ($state) paints unlike its fresh selected-scale sheet"
        rm -f "$out/view-fresh-$run-$state.raw" "$out/view-rescaled-$run-$state.raw"
    done
done


# Docking is a real retained tree: assert the reported membership and
# placement, not just that a pointer gesture painted something.
dock_page=$(page_of DOCKING)
show x-dock-boot --page "$dock_page" --receipt ||
    fail "x-dock: initial page failed"
awk '
    /^rmgui-showcase: DOCK window=/ {
        split($3, name, "="); split($4, present, "=");
        split($5, group, "="); split($6, position, "=");
        split($7, active, "="); split($8, floating, "=");
        seen[name[2]]++;
        if (present[2] != 1) bad = 1;
        if (name[2] == "project") p = group[2];
        if (name[2] == "editor") { e = group[2]; if (position[2] != 0 || active[2] != 1) bad = 1 }
        if (name[2] == "console") { c = group[2]; if (position[2] != 1 || active[2] != 0) bad = 1 }
        if (name[2] == "inspector") { f = floating[2]; if (group[2] == e) bad = 1 }
    }
    END { exit (bad || seen["project"] != 1 || seen["editor"] != 1 ||
                seen["console"] != 1 || seen["inspector"] != 1 ||
                p == e || e != c || f != 1) ? 1 : 0 }
' "$out/x-dock-boot.txt" || fail "x-dock: initial groups, order or active tab"
# dock_headers <file>: in a one-receipt file every group shows one sole
# header - a lone panel only its WINDOW title, several panels only TAB
# faces - with the allocated content and the client starting right under
# it, and the hotspots naming that same header kind.
dock_headers() {
    awk '
        function get(key, out,   i) {
            for (i = 1; i <= NF; i++) if (index($i, key "=") == 1) {
                split(substr($i, length(key) + 2), out, ","); return 1
            }
            return 0
        }
        /^rmgui-showcase: HOT hotspot=dock-(tab|title)-/ { split($3, kind, "="); hot[kind[2]] = 1 }
        /^rmgui-showcase: DOCK window=/ && $4 == "present=1" {
            split($3, a, "="); split($5, b, "=")
            k = ++n; name[k] = a[2]; grp[k] = b[2]; members[b[2]]++
            get("header", r); hy[k] = r[2]; hb[k] = r[2] + r[4]
            get("title", r); tw[k] = r[3]; ty[k] = r[2]; th[k] = r[4]
            get("tab", r); bw[k] = r[3]; by[k] = r[2]; bh[k] = r[4]
            get("content", r); cy[k] = r[2]
            get("client", r); ly[k] = r[2]; lh[k] = r[4]
        }
        END {
            for (k = 1; k <= n; k++) {
                lone = members[grp[k]] == 1
                if (lone != (tw[k] > 0) || lone == (bw[k] > 0)) bad = 1
                if (lone != (("dock-title-" name[k]) in hot)) bad = 1
                if (lone == (("dock-tab-" name[k]) in hot)) bad = 1
                y = lone ? ty[k] : by[k]; h = lone ? th[k] : bh[k]
                if (y < hy[k] || y + h > hb[k] || cy[k] != hb[k]) bad = 1
                if (lh[k] > 0 && ly[k] != cy[k]) bad = 1
            }
            exit (bad || n == 0) ? 1 : 0
        }' "$1"
}
# dock_fits <file>...: every present panel's fitted viewport lies in its
# client; a locked panel's is the largest whole multiple of its reduced
# ratio, centred with offsets rounded down (0x0 when no pair fits); an
# unlocked panel's is the whole client.
dock_fits() {
    awk '
        function get(key, out,   i) {
            for (i = 1; i <= NF; i++) if (index($i, key "=") == 1) {
                split(substr($i, length(key) + 2), out, ","); return 1
            }
            return 0
        }
        function gcd(a, b,   t) { while (b) { t = a % b; a = b; b = t } return a }
        /^rmgui-showcase: DOCK window=/ && $4 == "present=1" {
            ++seen
            get("client", c); get("fit", f)
            for (i = 1; i <= NF; i++) if ($i ~ /^aspect=/) ratio = substr($i, 8)
            if (ratio == "-") {
                if (f[1] != c[1] || f[2] != c[2] || f[3] != c[3] || f[4] != c[4]) bad = 1
                next
            }
            ++locked
            split(ratio, r, ":"); d = gcd(r[1], r[2]); w = r[1] / d; h = r[2] / d
            u = int(c[3] / w); if (int(c[4] / h) < u) u = int(c[4] / h)
            if (f[3] != u * w || f[4] != u * h ||
                f[1] != c[1] + int((c[3] - f[3]) / 2) ||
                f[2] != c[2] + int((c[4] - f[4]) / 2)) bad = 1
        }
        END { exit (bad || !seen || !locked) ? 1 : 0 }' "$@"
}
dock_headers "$out/x-dock-boot.txt" ||
    fail "x-dock: a group shows a header other than its one title or one TAB strip"
grep -Eq '^rmgui-showcase: DOCK window=editor .* aspect=3:4( |$)' "$out/x-dock-boot.txt" &&
    grep -Eq '^rmgui-showcase: DOCK window=inspector .* aspect=1:1( |$)' "$out/x-dock-boot.txt" &&
    grep -Eq '^rmgui-showcase: DOCK window=project .* aspect=-( |$)' "$out/x-dock-boot.txt" ||
    fail "x-dock: the sample content locks are not Editor 3:4, Inspector 1:1, Project unlocked"
show x-dock-fit-small --size 720x520 --page "$dock_page" --receipt ||
    fail "x-dock: 720x520 page failed"
show x-dock-fit-scaled --size 2360x1520 --scale 200 --page "$dock_page" --receipt ||
    fail "x-dock: scale 200 page failed"
for f in x-dock-fit-small x-dock-fit-scaled; do
    dock_headers "$out/$f.txt" || fail "x-dock: $f headers are not one title or one TAB strip"
done
# Clicking an inactive tab only selects it, with or without Ctrl: Ctrl
# arms a drag only on a tab that is already active.
for mods in none ctrl; do
    show "x-dock-tab-$mods" --page "$dock_page" --mods "$mods" \
        --drag dock-tab-console dock-title-project --receipt ||
        fail "x-dock: $mods tab gesture failed"
    awk '
        /^rmgui-showcase: DOCK canvas=/ { if ($0 !~ / drag=- preview=- /) bad=1 }
        /^rmgui-showcase: DOCK window=project / { split($5, a, "="); p=a[2] }
        /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e=a[2]; if ($6!="index=0" || $7!="active=0") bad=1 }
        /^rmgui-showcase: DOCK window=console / { split($5, a, "="); c=a[2]; if ($6!="index=1" || $7!="active=1") bad=1 }
        END { exit (!bad && p!="" && e!="" && p!=e && e==c) ? 0 : 1 }
    ' "$out/x-dock-tab-$mods.txt" ||
        fail "x-dock: $mods drag of an inactive tab docked instead of only selecting"
done
show x-dock-tab-move --page "$dock_page" --mods ctrl \
    --drag dock-tab-editor dock-title-project --receipt ||
    fail "x-dock: Ctrl drag of the active tab failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ { if ($0 !~ / last=commit:editor:dock$/) bad=1 }
    /^rmgui-showcase: DOCK window=project / { split($5, a, "="); p=a[2]; if ($6!="index=0") bad=1 }
    /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e=a[2]; if ($6!="index=1" || $7!="active=1") bad=1 }
    /^rmgui-showcase: DOCK window=console / { split($5, a, "="); c=a[2]; if ($6!="index=0" || $8!="floating=0") bad=1 }
    END { exit (!bad && p!="" && p==e && c!=e) ? 0 : 1 }
' "$out/x-dock-tab-move.txt" ||
    fail "x-dock: Ctrl drag of the active tab did not move that tab alone onto the title"
dock_headers "$out/x-dock-tab-move.txt" ||
    fail "x-dock: moving one tab left a stale title or tab row"

# Ctrl on the empty strip moves the whole group: members, order and the
# active panel survive, the marker is the boundary the commit inserts at,
# and the group over its own strip is an exact no-op.
show x-dock-block-merge --page "$dock_page" --mods ctrl \
    --pointer dock-strip-editor --press --pointer dock-title-project \
    --receipt --release --receipt ||
    fail "x-dock: whole-group merge gesture failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ {
        ++receipt
        if (receipt==1) {
            if ($0 !~ / drag=block:editor preview=TAB target=project index=1 /) bad=1
            for (i=1;i<=NF;i++) if ($i~/^prect=/) { split(substr($i,7), m, ","); marker_right=m[1]+m[3] }
        }
        if (receipt==2 && ($0 !~ / last=commit:editor:dock$/ || $0 !~ / groups=1 floats=1 /)) bad=1
    }
    /^rmgui-showcase: DOCK window=project / {
        if (receipt==1) for (i=1;i<=NF;i++) if ($i~/^title=/) { split(substr($i,7), t, ","); title_right=t[1]+t[3] }
        if (receipt==2) { split($5, a, "="); p=a[2]; if ($6!="index=0" || $7!="active=0") bad=1 }
    }
    /^rmgui-showcase: DOCK window=editor / && receipt==2 { split($5, a, "="); e=a[2]; if ($6!="index=1" || $7!="active=1") bad=1 }
    /^rmgui-showcase: DOCK window=console / && receipt==2 { split($5, a, "="); c=a[2]; if ($6!="index=2" || $7!="active=0") bad=1 }
    END { exit (!bad && receipt==2 && title_right>0 && marker_right==title_right && p==e && e==c) ? 0 : 1 }
' "$out/x-dock-block-merge.txt" ||
    fail "x-dock: whole-group merge marker, order or active panel disagree with the commit"
show x-dock-block-float --page "$dock_page" --mods ctrl \
    --drag dock-strip-editor -20,400 --receipt ||
    fail "x-dock: whole-group float gesture failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ { if ($0 !~ / floats=2 / || $0 !~ / last=commit:editor:float$/) bad=1 }
    /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e=a[2]; if ($6!="index=0" || $7!="active=1" || $8!="floating=1") bad=1 }
    /^rmgui-showcase: DOCK window=console / { split($5, a, "="); c=a[2]; if ($6!="index=1" || $8!="floating=1") bad=1 }
    END { exit (!bad && e!="" && e==c) ? 0 : 1 }
' "$out/x-dock-block-float.txt" ||
    fail "x-dock: whole-group float did not carry both tabs in order with editor active"
dock_headers "$out/x-dock-block-float.txt" ||
    fail "x-dock: the floated group grew a title row over its TAB strip"
show x-dock-block-self --page "$dock_page" --mods ctrl \
    --pointer dock-strip-editor --press --pointer @-6,0 --receipt --release --receipt ||
    fail "x-dock: whole-group own-strip gesture failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ {
        ++receipt
        for (i=1;i<=NF;i++) if ($i~/^generation=/) generation[receipt]=$i
        if (receipt==1 && $0 !~ / drag=block:editor preview=TAB target=editor /) bad=1
        if (receipt==2 && $0 !~ / last=commit:editor:dock$/) bad=1
    }
    /^rmgui-showcase: DOCK window=editor / && receipt==2 { split($5, a, "="); e=a[2]; if ($6!="index=0" || $7!="active=1") bad=1 }
    /^rmgui-showcase: DOCK window=console / && receipt==2 { split($5, a, "="); c=a[2]; if ($6!="index=1" || $7!="active=0") bad=1 }
    END { exit (!bad && receipt==2 && generation[1]!="" && generation[1]==generation[2] && e==c) ? 0 : 1 }
' "$out/x-dock-block-self.txt" ||
    fail "x-dock: a whole group dropped on its own strip was not an exact no-op"
show x-dock-unmerge --page "$dock_page" --click dock-tab-console --key delete --receipt ||
    fail "x-dock: deleting a tab failed"
dock_headers "$out/x-dock-unmerge.txt" &&
    grep -Eq '^rmgui-showcase: HOT hotspot=dock-title-editor ' "$out/x-dock-unmerge.txt" ||
    fail "x-dock: a group left with one panel did not trade its TAB strip for a title"

# The visible content takes the wheel only inside its fitted viewport, and
# only the topmost pane: the floating inspector covers the editor's centre.
editor_corner=$(awk '
    /^rmgui-showcase: DOCK window=editor / {
        for (i = 1; i <= NF; i++) if ($i ~ /^fit=/) {
            split(substr($i, 5), r, ","); print r[1] + 8 "," r[2] + 8; exit
        }
    }' "$out/x-dock-boot.txt")
show x-dock-wheel --page "$dock_page" --pointer "$editor_corner" --wheel 3 --receipt \
    --pointer dock-content-editor --wheel 3 --receipt \
    --pointer dock-title-project --wheel 3 --receipt ||
    fail "x-dock: content wheel failed"
receipt_has "$out/x-dock-wheel.txt" 1 '^rmgui-showcase: INPUT event=WHEEL .*target=dock-content-editor result=CHANGE ' &&
    receipt_has "$out/x-dock-wheel.txt" 1 '^rmgui-showcase: DOCK window=editor .* scroll_y=[1-9][0-9]*/' &&
    receipt_has "$out/x-dock-wheel.txt" 2 '^rmgui-showcase: INPUT event=WHEEL .*target=dock-content-inspector ' &&
    ! receipt_has "$out/x-dock-wheel.txt" 3 '^rmgui-showcase: INPUT event=WHEEL .*target=dock-content-' ||
    fail "x-dock: the wheel missed the editor's fitted content, passed under the float, or reached content from a title"
show x-dock-plain-title --page "$dock_page" \
    --drag dock-title-project dock-tab-editor --receipt ||
    fail "x-dock: unmodified title gesture failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* drag=- preview=- ' \
    "$out/x-dock-plain-title.txt" ||
    fail "x-dock: docked title armed without Ctrl"
show x-dock-ctrl-release --page "$dock_page" --mods ctrl \
    --pointer dock-title-project --press --pointer dock-tab-editor \
    --mods none --release --receipt ||
    fail "x-dock: Ctrl release cancellation failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* drag=- preview=- last=cancel:ctrl-release' \
    "$out/x-dock-ctrl-release.txt" ||
    fail "x-dock: releasing Ctrl did not cancel the armed token"
awk '
    /^rmgui-showcase: DOCK window=project / { split($5, a, "="); p=a[2] }
    /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e=a[2] }
    END { exit (p!="" && e!="" && p!=e) ? 0 : 1 }
' "$out/x-dock-ctrl-release.txt" ||
    fail "x-dock: Ctrl release committed a dock"
show x-dock-chord-release --page "$dock_page" --mods shift+ctrl \
    --pointer dock-title-project --press --pointer dock-tab-editor \
    --mods shift --release --receipt ||
    fail "x-dock: chorded Ctrl release failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* drag=- preview=- last=cancel:ctrl-release' \
    "$out/x-dock-chord-release.txt" ||
    fail "x-dock: keeping Shift did not cancel the dock after Ctrl release"
awk '
    /^rmgui-showcase: DOCK window=project / { split($5, a, "="); p=a[2] }
    /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e=a[2] }
    END { exit (p!="" && e!="" && p!=e) ? 0 : 1 }
' "$out/x-dock-chord-release.txt" ||
    fail "x-dock: chorded Ctrl release committed a dock"
awk '
    /^tab \{/ { tab=1 }
    tab && /^    padding-y 5$/ { print "    padding-y 16"; next }
    tab && /^    gap 4$/ { print "    gap 10"; next }
    tab && /^}$/ { tab=0 }
    { print }
' tests/fixtures/wysiwym-conformance/style.kdl > "$out/x-dock-large-tab.kdl"
show x-dock-style-base --style tests/fixtures/wysiwym-conformance/style.kdl \
    --page "$dock_page" --receipt ||
    fail "x-dock: tab style baseline failed"
show x-dock-style-tall --style "$out/x-dock-large-tab.kdl" \
    --page "$dock_page" --receipt ||
    fail "x-dock: enlarged tab style failed"
awk '
    /^rmgui-showcase: DOCK window=editor / {
        for (i=1;i<=NF;i++) if ($i~/^tab=/) {
            split(substr($i,5), r, ","); editor_x=r[1]; editor_w=r[3]; tab_h=r[4]
        }
    }
    /^rmgui-showcase: DOCK window=console / {
        for (i=1;i<=NF;i++) if ($i~/^tab=/) {
            split(substr($i,5), r, ","); gap=r[1]-editor_x-editor_w
        }
    }
    FNR == NR { base_h=tab_h; base_gap=gap; next }
    END { exit (base_h>0 && tab_h-base_h==22 && base_gap==4 && gap==10) ? 0 : 1 }
' "$out/x-dock-style-base.txt" "$out/x-dock-style-tall.txt" ||
    fail "x-dock: TAB padding and gap did not change visible/hit geometry together"
show x-dock-style-drop --style "$out/x-dock-large-tab.kdl" \
    --page "$dock_page" --mods ctrl \
    --drag dock-title-project dock-tab-console --receipt ||
    fail "x-dock: enlarged TAB drop failed"
grep -Eq '^rmgui-showcase: DOCK window=project present=1 group=[0-9]+ index=2 active=1 floating=0 ' \
    "$out/x-dock-style-drop.txt" ||
    fail "x-dock: styled tab hit and model insertion index disagree"

show x-dock-font-first --font serif --page "$dock_page" --receipt ||
    fail "x-dock: serif font before page failed"
show x-dock-font-after --page "$dock_page" --font serif --receipt ||
    fail "x-dock: serif font after page failed"
awk -v boot="$out/x-dock-boot.txt" -v first="$out/x-dock-font-first.txt" '
    /^rmgui-showcase: DOCK window=editor / {
        for (i=1;i<=NF;i++) if ($i~/^tab=/) {
            split(substr($i,5), tab, ",")
            if (FILENAME==boot) default_w=tab[3]
            else if (FILENAME==first) first_w=tab[3]
            else after_w=tab[3]
        }
    }
    END { exit (default_w>0 && first_w>0 && first_w!=default_w &&
                first_w==after_w) ? 0 : 1 }
' "$out/x-dock-boot.txt" "$out/x-dock-font-first.txt" \
    "$out/x-dock-font-after.txt" ||
    fail "x-dock: switching interface font after entering left TAB metrics stale"
show x-dock-reorder-preview --page "$dock_page" --mods ctrl \
    --pointer dock-tab-editor --press --pointer dock-tab-console \
    --receipt --release --receipt ||
    fail "x-dock: same-group rightward reorder gesture failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ {
        ++receipt
        if (receipt==1) {
            if ($0 !~ / drag=tab:editor preview=TAB / || $0 !~ / index=1 /) bad=1
            for (i=1;i<=NF;i++) if ($i~/^prect=/) {
                split(substr($i,7), marker, ","); marker_x=marker[1]
            }
        }
        if (receipt==2 && $0 !~ / last=commit:editor:dock$/) bad=1
    }
    /^rmgui-showcase: DOCK window=console / {
        if (receipt==1)
            for (i=1;i<=NF;i++) if ($i~/^tab=/) {
                split(substr($i,5), tab, ","); console_right=tab[1]+tab[3]
            }
        if (receipt==2 && $6!="index=0") bad=1
    }
    /^rmgui-showcase: DOCK window=editor / {
        if (receipt==2 && $6!="index=1") bad=1
    }
    END { exit (!bad && receipt==2 && marker_x==console_right) ? 0 : 1 }
' "$out/x-dock-reorder-preview.txt" ||
    fail "x-dock: rightward insertion marker disagrees with committed order"

show x-dock-preview --page "$dock_page" --mods ctrl --pointer dock-title-project --press \
    --pointer dock-tab-editor --receipt ||
    fail "x-dock: preview failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* drag=block:project preview=TAB target=editor index=1 prect=[0-9]+,[0-9]+,[0-9]+,[0-9]+' \
    "$out/x-dock-preview.txt" ||
    fail "x-dock: hovered editor tab did not preview insertion at index 1"
show x-dock-cancel --page "$dock_page" --mods ctrl --pointer dock-title-project --press \
    --pointer dock-tab-editor --key escape --release --receipt ||
    fail "x-dock: cancel failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* drag=- preview=- last=cancel' "$out/x-dock-cancel.txt" ||
    fail "x-dock: ESC left a drag in flight"
awk '
    /^rmgui-showcase: DOCK window=project / { split($5, a, "="); p = a[2] }
    /^rmgui-showcase: DOCK window=editor / { split($5, a, "="); e = a[2] }
    END { exit (p != "" && e != "" && p != e) ? 0 : 1 }
' "$out/x-dock-cancel.txt" || fail "x-dock: canceled drag changed groups"

show x-dock-detach --page "$dock_page" --mods ctrl --drag dock-title-project -20,400 --receipt ||
    fail "x-dock: detach outside canvas failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* windows=4 .* floats=2 ' \
    "$out/x-dock-detach.txt" ||
    fail "x-dock: detaching project did not create a second floating group"
awk '
    FNR == NR && /^rmgui-showcase: DOCK canvas=/ {
        split(substr($3, 8), c, ","); cx=c[1]; cy=c[2]; cw=c[3]; ch=c[4]
    }
    FNR == NR && /^rmgui-showcase: HOT hotspot=dock-group-project / {
        for (i=1; i<=NF; i++) if ($i ~ /^rect=/) {
            split(substr($i, 6), group, ","); source_w=group[3]
        }
    }
    FNR != NR && /^rmgui-showcase: DOCK window=project / {
        if ($8 != "floating=1" || $7 != "active=1") exit 1
        for (i=1; i<=NF; i++) if ($i ~ /^frame=/) {
            split(substr($i, 7), f, ",");
            w=int((source_w+80)/2);
            if (w>cw) w=cw
            found = source_w>0 && f[1]==cx && f[3]==w &&
                    f[2]>=cy && f[2]+f[4]<=cy+ch &&
                    f[4]>0 && f[4]<=ch
        }
    }
    END { exit found ? 0 : 1 }
' "$out/x-dock-boot.txt" "$out/x-dock-detach.txt" ||
    fail "x-dock: outside drop did not clamp a source-derived frame inside the canvas"

show x-dock-chrome --page "$dock_page" --mods ctrl --drag dock-title-project dock-title-inspector --receipt ||
    fail "x-dock: chrome drop failed"
awk '
    /^rmgui-showcase: DOCK window=project / {
        split($5, p, "="); if ($8!="floating=1") bad=1
    }
    /^rmgui-showcase: DOCK window=inspector / {
        split($5, f, "="); if ($8!="floating=1") bad=1
    }
    END { exit (!bad && p[2]!="" && p[2]==f[2]) ? 0 : 1 }
' "$out/x-dock-chrome.txt" ||
    fail "x-dock: floating chrome exposed a hidden docked target"

empty_point=$(awk '
    /^rmgui-showcase: DOCK canvas=/ {
        split(substr($3, 8), c, ","); print c[1]+12 "," c[2]+40; exit
    }' "$out/x-dock-boot.txt")
show x-dock-empty-root --page "$dock_page" --click dock-title-project --key delete \
    --click dock-tab-editor --key delete --click dock-title-console --key delete \
    --mods ctrl --drag dock-title-inspector "$empty_point" --receipt ||
    fail "x-dock: float-only root redock failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* windows=1 root=[0-9]+ groups=1 floats=0 ' \
    "$out/x-dock-empty-root.txt" &&
    grep -Eq '^rmgui-showcase: DOCK window=inspector present=1 group=[0-9]+ index=0 active=1 floating=0 ' \
        "$out/x-dock-empty-root.txt" ||
    fail "x-dock: blank empty root did not accept floating inspector"

show x-dock-merge --page "$dock_page" --mods ctrl --drag dock-title-project dock-tab-editor --receipt ||
    fail "x-dock: merge failed"
awk '
    /^rmgui-showcase: DOCK window=/ {
        split($3, name, "="); split($5, group, "=");
        split($6, position, "="); split($7, active, "=");
        if (name[2] == "project") { p = group[2]; pi = position[2]; pa = active[2] }
        if (name[2] == "editor") { e = group[2]; ei = position[2] }
        if (name[2] == "console") { c = group[2]; ci = position[2] }
    }
    END { exit (p != "" && p == e && e == c && ei == 0 && pi == 1 &&
                ci == 2 && pa == 1) ? 0 : 1 }
' "$out/x-dock-merge.txt" ||
    fail "x-dock: merge did not preserve editor/project/console ordering and active project"
show x-dock-reorder --page "$dock_page" --mods ctrl --drag dock-title-project dock-tab-editor \
    --key ctrl+left --receipt ||
    fail "x-dock: keyboard reorder failed"
grep -Eq '^rmgui-showcase: DOCK window=project present=1 group=[0-9]+ index=0 active=1 floating=0 ' \
    "$out/x-dock-reorder.txt" &&
    grep -Eq '^rmgui-showcase: DOCK window=editor present=1 group=[0-9]+ index=1 active=0 floating=0 ' \
        "$out/x-dock-reorder.txt" ||
    fail "x-dock: ctrl+left did not reorder the active project tab ahead of editor"


show x-dock-redock --page "$dock_page" --mods ctrl --drag dock-title-inspector dock-tab-editor --receipt ||
    fail "x-dock: floating redock failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* windows=4 .* floats=0 ' \
    "$out/x-dock-redock.txt" ||
    fail "x-dock: redock did not remove the empty floating group"
grep -Eq '^rmgui-showcase: DOCK window=inspector present=1 group=[0-9]+ index=[0-9]+ active=1 floating=0 ' \
    "$out/x-dock-redock.txt" ||
    fail "x-dock: inspector did not become the active docked tab"

show x-dock-keytab --page "$dock_page" --click dock-tab-console --key left --receipt ||
    fail "x-dock: keyboard tab activation failed"
grep -Eq '^rmgui-showcase: DOCK window=editor present=1 group=[0-9]+ index=0 active=1 floating=0 ' \
    "$out/x-dock-keytab.txt" &&
    grep -Eq '^rmgui-showcase: DOCK window=console present=1 group=[0-9]+ index=1 active=0 floating=0 ' \
        "$out/x-dock-keytab.txt" ||
    fail "x-dock: LEFT did not activate preceding tab through tab input"

top_point=$(awk '
    /^rmgui-showcase: DOCK window=project / {
        for (i = 1; i <= NF; i++) if ($i ~ /^content=/) {
            split(substr($i, 9), r, ","); print r[1] + int(r[3]/2) "," r[2] + 1; exit
        }
    }' "$out/x-dock-boot.txt")
[ -n "$top_point" ] || fail "x-dock: no target content for top split"
show x-dock-top --page "$dock_page" --mods ctrl --drag dock-title-inspector "$top_point" --receipt ||
    fail "x-dock: top placement failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* groups=3 floats=0 ' \
    "$out/x-dock-top.txt" ||
    fail "x-dock: top placement did not create the third docked group"
awk '
    /^rmgui-showcase: DOCK window=project / {
        for (i = 1; i <= NF; i++) if ($i ~ /^header=/) {
            split(substr($i, 8), r, ","); project_y = r[2]
        }
    }
    /^rmgui-showcase: DOCK window=inspector / {
        for (i = 1; i <= NF; i++) if ($i ~ /^header=/) {
            split(substr($i, 8), r, ","); inspector_y = r[2]
        }
    }
    END { exit inspector_y < project_y ? 0 : 1 }
' "$out/x-dock-top.txt" ||
    fail "x-dock: inspector did not take the top half above project"

show x-dock-restore --page "$dock_page" --click dock-title-project --key delete \
    --context dock-canvas --receipt ||
    fail "x-dock: delete/restore failed"
grep -Eq '^rmgui-showcase: DOCK window=project present=1 group=[0-9]+ index=0 active=1 floating=0 ' \
    "$out/x-dock-restore.txt" &&
    grep -Eq '^rmgui-showcase: DOCK canvas=.* windows=4 .* last=restore' \
        "$out/x-dock-restore.txt" ||
    fail "x-dock: secondary click did not re-add the removed project group"
show x-dock-restore-lock --page "$dock_page" --click dock-tab-editor --key delete \
    --context dock-canvas --receipt ||
    fail "x-dock: editor delete/restore failed"
grep -Eq '^rmgui-showcase: DOCK window=editor present=1 .* aspect=3:4( |$)' \
    "$out/x-dock-restore-lock.txt" ||
    fail "x-dock: a restored editor lost its 3:4 content lock"

show x-dock-split --page "$dock_page" --drag dock-split-2 @-500,0 --receipt ||
    fail "x-dock: splitter drag failed"
awk '
    /^rmgui-showcase: HOT hotspot=dock-group-project / {
        for (i = 1; i <= NF; i++) if ($i ~ /^rect=/) {
            split(substr($i, 6), group, ","); group_seen = 1
        }
    }
    /^rmgui-showcase: DOCK window=project / {
        for (i = 1; i <= NF; i++) if ($i ~ /^content=/) {
            split(substr($i, 9), content, ","); content_seen = 1
        }
    }
    END {
        ok = group_seen && content_seen && group[3] == 80 &&
             content[3] > 0 && content[4] > 0 &&
             content[1] >= group[1] && content[1] + content[3] <= group[1] + group[3] &&
             content[2] > group[2] && content[2] + content[4] <= group[2] + group[4]
        exit ok ? 0 : 1
    }
' "$out/x-dock-split.txt" ||
    fail "x-dock: splitter did not clamp group to its minimum with content inside"

show x-dock-split-cancel --page "$dock_page" --pointer dock-split-2 --press \
    --pointer @-500,0 --key escape --release --receipt ||
    fail "x-dock: splitter cancellation failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* last=split-cancel' \
    "$out/x-dock-split-cancel.txt" ||
    fail "x-dock: ESC did not cancel the held splitter"
awk '
    FNR == NR && /^rmgui-showcase: DOCK window=project / {
        for (i=1;i<=NF;i++) if ($i~/^content=/) baseline=$i
    }
    FNR != NR && /^rmgui-showcase: DOCK window=project / {
        for (i=1;i<=NF;i++) if ($i~/^content=/) restored=$i
    }
    END { exit baseline!="" && baseline==restored ? 0 : 1 }
' "$out/x-dock-boot.txt" "$out/x-dock-split-cancel.txt" ||
    fail "x-dock: ESC did not restore the original splitter ratio/geometry"

show x-dock-float-frame --page "$dock_page" --drag dock-title-inspector @42,28 \
    --drag dock-resize-inspector @40,35 --receipt ||
    fail "x-dock: floating frame move/resize failed"
awk '
    /^rmgui-showcase: DOCK window=inspector / {
        for (i = 1; i <= NF; i++) if ($i ~ /^frame=/) {
            split(substr($i, 7), r, ","); if (r[3] >= 320 && r[4] >= 245) ok = 1
        }
    }
    END { exit ok ? 0 : 1 }
' "$out/x-dock-float-frame.txt" ||
    fail "x-dock: floating frame did not move and grow by the scripted drag"
show x-dock-ctrl-corner --page "$dock_page" --mods ctrl \
    --drag dock-resize-inspector @40,35 --receipt ||
    fail "x-dock: Ctrl resize gesture failed"
awk '
    /^rmgui-showcase: DOCK canvas=/ { if ($0 ~ / drag=/ && $0 !~ / drag=- preview=- /) bad=1 }
    /^rmgui-showcase: DOCK window=inspector / {
        for (i=1;i<=NF;i++) if ($i~/^frame=/) {
            split(substr($i,7), r, ","); grown=r[3]>=320 && r[4]>=245
        }
    }
    END { exit (!bad && grown) ? 0 : 1 }
' "$out/x-dock-ctrl-corner.txt" ||
    fail "x-dock: Ctrl corner should resize, not arm docking"
show x-dock-chorded-title --page "$dock_page" --mods shift+ctrl \
    --drag dock-title-project dock-tab-editor --receipt ||
    fail "x-dock: chorded title gesture failed"
grep -Eq '^rmgui-showcase: DOCK canvas=.* last=commit:project:dock' \
    "$out/x-dock-chorded-title.txt" ||
    fail "x-dock: Ctrl+Shift title drag did not dock"
# x-dock-reflow: a panel's content record is a function of its current
# viewport and font, not of the layouts it passed through. The inspector is
# shortened and the canvas widened (receipt 1), then the interface font goes
# to mono and back (receipt 2): with the same font, editor header, tab,
# allocation, client and fit and the same inspector fit, the inspector must
# report the same content extent and scroll maximum. Catches content measured
# from a stale earlier flow.
show x-dock-reflow --page "$dock_page" --drag dock-resize-inspector @0,-30 \
    --click dock-tab-editor --resize 4200x760 --receipt \
    --font mono --font sans-serif --receipt ||
    fail "x-dock: reflow sequence failed"
awk '
    function get(key,   i) {
        for (i = 1; i <= NF; i++) if (index($i, key "=") == 1)
            return substr($i, length(key) + 2)
        return ""
    }
    /^rmgui-showcase: target=/ { ++receipt }
    /^rmgui-showcase: DOCK window=editor present=1 / {
        editor[receipt] = get("header") " " get("tab") " " get("content") " " \
                          get("client") " " get("fit")
    }
    /^rmgui-showcase: DOCK window=inspector present=1 / {
        fit[receipt] = get("fit"); extent[receipt] = get("extent")
        max[receipt] = get("scroll_y"); sub(/^[^\/]*\//, "", max[receipt])
    }
    END {
        exit (receipt == 2 && editor[1] != "" && editor[1] == editor[2] &&
              fit[1] != "" && fit[1] == fit[2] &&
              extent[1] != "" && extent[1] == extent[2] &&
              max[1] != "" && max[1] == max[2]) ? 0 : 1
    }' "$out/x-dock-reflow.txt" ||
    fail "x-dock: same viewport and font gave a different inspector extent or scroll maximum after a reflow"
for f in x-dock-boot x-dock-fit-small x-dock-fit-scaled x-dock-tab-ctrl \
    x-dock-tab-move x-dock-block-merge x-dock-block-float x-dock-keytab \
    x-dock-split x-dock-float-frame x-dock-redock x-dock-top x-dock-restore-lock; do
    dock_fits "$out/$f.txt" ||
        fail "x-dock: $f content is stretched, off-centre or outside its client"
done

set -- "$out"/x-*.txt
scripted=$#

# ---------------------------------------------- 3b. the per-area gates
# Every tests/showcase.d/*.sh, in name order, with the helpers above; then
# the five Wave 2 gates, each sourced by name in this order: a missing one
# is a failure, not a skipped gate.
wave2_gates='palette progress windowparts scrollparts skins'
for gate in tests/showcase.d/*.sh; do
    [ -e "$gate" ] || continue
    name=${gate##*/}
    case " $wave2_gates " in *" ${name%.sh} "*) continue ;; esac
    # shellcheck disable=SC1090
    . "./$gate"
done
for name in $wave2_gates; do
    gate=tests/showcase.d/$name.sh
    [ -e "$gate" ] || fail "the per-area gate $gate does not exist"
    # shellcheck disable=SC1090
    . "./$gate"
done

# ---------------------------------------------- 3c. quiet pointer moves
# A pointer move the surface reports quiet must repaint nothing, and a
# host that skips its frame must end where one that painted it does. Every
# page at scales 100 and 200 takes a pointer sweep over the sheet (a grid;
# a Tab step in the middle of every other row, so the moves after it rest
# on the element the key found them over, and the clock between rows)
# twice: with --quiet-check, which paints each quiet move's frame and fails
# unless the sheet's bytes are unchanged, and with --quiet-skip, which
# paints none of them, as the browser does; the two runs' receipts, their
# sheets after every Tab step and their final sheets must be identical. So
# do four held states, swept without Tab steps (a Tab would end them) and
# still held when the sweep ends: an open dropdown (page 1), an open
# context menu (page 7), a focused text field with its caret (page 4) and
# the open Settings window (page 0). Catches a quiet verdict on a move that
# changed a hover, an element's state, the input line or a
# pointer-following painter (a stale frame), and a skipped frame the next
# event can tell from a painted one (the input line's trail). The runs
# follow the scripted interactions' runner, so --quiet-check there holds
# every scripted pointer move (--pointer, --click, --context, --drag) to
# the same check.
# sweep_args <width> <height> <step> <sheet-prefix> <tabs>: the sweep's
# arguments; Tab steps when <tabs> is 1
sweep_args() {
    awk -v w="$1" -v h="$2" -v step="$3" -v sheet="$4" -v with_tabs="$5" 'BEGIN {
        row = 0
        tabs = 0
        for (y = step / 2; y < h; y += step) {
            for (x = step / 4; x < w; x += step / 2) {
                printf(" --pointer %d,%d", x, y)
                if (with_tabs && row % 2 == 1 && x < w / 2 && x + step / 2 >= w / 2)
                    printf(" --key tab --sheet %s-%d.raw", sheet, ++tabs)
            }
            printf(" --advance 40")
            ++row
        }
        printf(" --receipt --sheet %s-end.raw --quiet-counts", sheet)
    }'
}
quiet_moves=0
quiet_skipped=0
selected_sweeps=$(
    for topic in $selected_views; do
        for scale in 100 200; do
            printf '%s:%s:view%s %s:%s:view%s-settings\n' \
                "${topic%:*}" "$scale" "${topic#*:}" "${topic%:*}" "$scale" "${topic#*:}"
        done
        printf '%s:100:view%s-minimum %s:100:view%s-minimum-settings\n' \
            "${topic%:*}" "${topic#*:}" "${topic%:*}" "${topic#*:}"
    done
)
for run in $(seq 0 $((pages - 1)) | sed 's/$/:100:page/') \
    $(seq 0 $((pages - 1)) | sed 's/$/:200:page/') \
    1:100:dropdown 7:100:menu 4:100:field 0:100:settings $selected_sweeps; do
    page=${run%%:*}
    scale=${run#*:}
    state=${scale#*:}
    scale=${scale%:*}
    case $state in
    page) setup='' held='' tabs=1 ;;
    dropdown) setup='--click live' held='^rmgui-showcase: LIVE .* open=1 ' tabs=0 ;;
    menu) setup='--context 500,400' held='^rmgui-showcase: SPEC .* rect=500,400,' tabs=0 ;;
    field) setup='--click live' held='^rmgui-showcase: LIVE .* names=[A-Z+]*FOCUSED' tabs=0 ;;
    settings) setup='--click settings' held='^rmgui-showcase: SETTINGS open=1 ' tabs=0 ;;
    view*)
        view=${state#view}
        view=${view%%-*}
        setup="--click page-view:$view"
        held='' tabs=1
        case $state in
        *-settings)
            setup="$setup --click settings"
            held='^rmgui-showcase: SETTINGS open=1 ' tabs=0 ;;
        esac
        ;;
    esac
    w=$((1180 * scale / 100))
    h=$((760 * scale / 100))
    case $state in *-minimum*) w=720 h=520 ;; esac
    name=q-$page-$scale-$state
    for mode in check skip; do
        # shellcheck disable=SC2046,SC2086
        $runner --size "${w}x$h" --scale "$scale" --page "$page" "--quiet-$mode" --damage-check $setup \
            $(sweep_args "$w" "$h" $((80 * scale / 100)) "$out/$name-$mode" "$tabs") \
            > "$out/$name-$mode.txt" ||
            fail "quiet: page $page at $scale ($state): the --quiet-$mode run failed (a quiet move repainted the sheet?)"
    done
    [ -z "$held" ] || grep -Eq "$held" "$out/$name-check.txt" ||
        fail "quiet: page $page at $scale: the sweep ended the $state state it was to hold"
    counts=$(sed -n 's/^rmgui-showcase: QUIET mode=check moves=\([0-9]*\) quiet=\([0-9]*\) checked=\([0-9]*\)$/\1 \2 \3/p' \
        "$out/$name-check.txt")
    # shellcheck disable=SC2086
    set -- $counts
    [ "$#" = 3 ] && [ "$2" = "$3" ] ||
        fail "quiet: page $page at $scale ($state): the check run verified '$counts' (moves quiet checked)"
    grep -q "^rmgui-showcase: QUIET mode=skip moves=$1 quiet=$2 checked=0\$" "$out/$name-skip.txt" &&
        [ "$(grep -v '^rmgui-showcase: QUIET ' "$out/$name-check.txt")" = \
          "$(grep -v '^rmgui-showcase: QUIET ' "$out/$name-skip.txt")" ] ||
        fail "quiet: page $page at $scale ($state): skipping the quiet frames changed the receipt"
    for sheet in "$out/$name-check-"*.raw; do
        cmp -s "$sheet" "$out/$name-skip-${sheet##*-check-}" ||
            fail "quiet: page $page at $scale ($state): skipping the quiet frames changed sheet ${sheet##*-check-}"
    done
    quiet_moves=$((quiet_moves + $1))
    quiet_skipped=$((quiet_skipped + $2))
    rm -f "$out/$name-check-"*.raw "$out/$name-skip-"*.raw
done
[ "$quiet_skipped" -gt 0 ] || fail "quiet: no pointer move of the sweep was quiet"

# ---------------------------------------------- 3d. damaged frames
# A frame paints only what changed; --damage-check repaints every frame
# whole from the same state and fails the run unless the sheet the frame
# left is byte-identical. Every scripted interaction above runs under it
# (the runner carries it); here every class page at scales 100 and 200
# takes a pointer sweep, a hover and its glow in and out, a press and
# release, keyboard focus and typing (the TEXT_FIELD page), and a glow
# fading while the caret blinks elsewhere, so a narrow frame is checked
# against another rect's damage. Catches a narrowed frame that misses a
# changed pixel (a glow's extent, a readout, the input line, the caret) and
# a damage source that stops narrowing (no narrow frame at all).
damage_narrow=0
damage_frames=0
for scale in 100 200; do
    w=$((1180 * scale / 100))
    h=$((760 * scale / 100))
    page=0
    while [ "$page" -lt 8 ]; do
        set -- --size "${w}x$h" --scale "$scale" --page "$page" --damage-check --advance 16
        for y in 60 180 300 420 540 660; do
            set -- "$@" --pointer "$((w / 5)),$((y * scale / 100))" \
                --pointer "$((w * 3 / 5)),$((y * scale / 100))"
        done
        set -- "$@" --pointer live --advance 16 --advance 16 --advance 16 --advance 200 \
            --press --advance 16 --release --advance 16 --advance 16 --leave \
            --advance 16 --advance 16 --advance 300 \
            --key tab --advance 16 --key shift_tab --advance 16 --advance 600
        [ "$page" != 4 ] || set -- "$@" --click live --text a --advance 16 --text b \
            --advance 16 --key backspace --advance 16 --key left --advance 16 --advance 600
        set -- "$@" --pointer live --advance 16 --advance 16 --pointer @0,$((200 * scale / 100)) \
            --advance 16 --advance 16 --advance 16 --advance 500 --advance 16 --damage-counts
        # shellcheck disable=SC2086
        $runner "$@" > "$out/damage-$page-$scale.txt" ||
            fail "damage: page $page at $scale: a damaged frame differs from the whole repaint"
        counts=$(sed -n 's/^rmgui-showcase: DAMAGE frames=\([0-9]*\) whole=[0-9]* narrow=\([0-9]*\) .*/\1 \2/p' \
            "$out/damage-$page-$scale.txt")
        # shellcheck disable=SC2086
        set -- $counts
        [ "$#" = 2 ] || fail "damage: page $page at $scale printed no DAMAGE line"
        damage_frames=$((damage_frames + $1))
        damage_narrow=$((damage_narrow + $2))
        page=$((page + 1))
    done
done
[ "$damage_narrow" -gt 0 ] || fail "damage: no frame of $damage_frames painted less than the sheet"

# A settled TEXT_FIELD caret changes the field and the caret readout, not
# the controls or status band below them. Check the extra frame's repaint
# area while --damage-check checks both changed pixels against a full paint.
# shellcheck disable=SC2086
$runner --size 1280x1000 --page 4 --damage-check --click live --leave --advance 2000 \
    --damage-counts --advance 500 --damage-counts > "$out/damage-caret.txt" ||
    fail "damage: caret blink differs from the whole repaint"
awk '$2 == "DAMAGE" {
    for(i=3;i<=NF;i++) { split($i,v,"="); a[v[1]]=v[2]+0 }
    if(++seen==1) { whole=a["whole"]; pixels=a["narrow_px"] }
}
END {
    delta=a["narrow_px"]-pixels
    exit !(seen==2 && a["whole"]==whole && delta>0 && delta<1280*1000/2)
}' "$out/damage-caret.txt" || fail "damage: caret blink did not stay near the field and its readout"

# A clocked state an input starts and one advance carries to rest: the
# SLIDER thumb's glide after a key, the TEXT_FIELD glyph motion and caret
# phase after an edit, a DISABLED element's refusal shake, a WINDOW desktop
# lift after a title drag. The input's frame paints the state in flight and
# the advance's frame must paint it at rest. Catches a clock that damages
# the sheet only while its wake after the step says it still moves (the
# glide's advance painting nothing).
n=0
for script in \
    "--page 2 --click live --leave --advance 600 --key right --advance 150" \
    "--page 4 --click live --leave --advance 600 --text a --advance 400 --text b --advance 1000" \
    "--page 0 --click disabled-toggle --leave --advance 600 --click live --leave --advance 2000" \
    "--page 6 --leave --advance 600 --drag desk-title-notes @40,30 --leave --advance 3000"; do
    n=$((n + 1))
    # shellcheck disable=SC2086
    $runner --damage-check $script > "$out/damage-settle-$n.txt" ||
        fail "damage: a state settled inside one advance left a frame unlike the whole repaint ($script)"
done

# The TAB page's panel shelf under a translucent tab border (alpha 96, set
# through the Settings window's TAB group): a panel tab's hover glow damages
# part of the panel node, and the shelf's rule must not blend again over
# pixels the frame did not clear. Catches a shelf painted to its whole strip
# rather than to the frame's damage.
show damage-tab-vars --page 5 --click settings --receipt ||
    fail "damage: the TAB page's Settings rows could not be read"
border=$(sed -n 's/^rmgui-showcase: VAR index=\([0-9]*\) field=tab\.border .*/\1/p' \
    "$out/damage-tab-vars.txt")
[ -n "$border" ] || fail "damage: the TAB group has no tab.border row"
# shellcheck disable=SC2086
$runner --damage-check --page 5 --click settings --var "$border,3,96" --click settings-close \
    --leave --advance 600 --pointer panel-tab --advance 16 --advance 200 --leave --advance 16 \
    --advance 600 > "$out/damage-tab-border.txt" ||
    fail "damage: a frame under a translucent tab border differs from the whole repaint"

# Desktop Environment shares WINDOW's desktop engine, but owns independent windows and
# free-standing system tray meshes and separate text window cells.
taskbar_page=$(page_of 'Desktop Environment')
show x-taskbar-idle --page "$taskbar_page" --receipt ||
    fail "x-taskbar: desktop did not render"
f=$out/x-taskbar-idle.txt
[ "$(desk "$f" 1 desktop z)" = volume,bell,bug,gear ] &&
    [ "$(desk "$f" 1 desktop active)" = gear ] ||
    fail "x-taskbar: initial desktop order or active window mismatch"
taskbar_area=$(desk_rect "$f" 1 desktop area)
for w in volume bell bug gear; do
    # shellcheck disable=SC2046,SC2086
    desk_inside $(desk_rect "$f" 1 "$w" frame) $taskbar_area &&
        [ "$(desk "$f" 1 "$w" state)" = open ] &&
        desk_hot "$f" 1 "desk-title-$w" && desk_hot "$f" 1 "desk-task-$w" &&
        desk_hot "$f" 1 "taskbar-$w" ||
        fail "x-taskbar: $w is not open, inside the desktop and reachable"
done
receipt_has "$f" 1 'HOT hotspot=taskbar-state .*size=56 count=12 ' ||
    fail "x-taskbar: default height or notification count mismatch"
for icon in volume; do
    show "x-taskbar-static-$icon" --page "$taskbar_page" --pointer "taskbar-$icon" \
        --advance 500 --receipt --leave --receipt ||
        fail "x-taskbar: static $icon hover failed"
    receipt_has "$out/x-taskbar-static-$icon.txt" 1 \
        "HOT hotspot=taskbar-state .*active=$icon elapsed=0 result=0 " &&
        receipt_has "$out/x-taskbar-static-$icon.txt" 1 \
        '^rmgui-showcase: CLOCK clock=500 wake=0 ' &&
        receipt_has "$out/x-taskbar-static-$icon.txt" 2 \
        '^rmgui-showcase: CLOCK clock=500 wake=0 ' ||
        fail "x-taskbar: static $icon hover unnecessarily wakes the host"
done
show x-taskbar-globe --page "$taskbar_page" --pointer taskbar-start \
    --advance 500 --receipt --leave --receipt ||
    fail "x-taskbar: globe hover failed"
receipt_has "$out/x-taskbar-globe.txt" 1 \
    'HOT hotspot=taskbar-state .*active=globe elapsed=500 result=0 ' &&
    receipt_has "$out/x-taskbar-globe.txt" 1 \
    '^rmgui-showcase: CLOCK clock=500 wake=1 ' &&
    receipt_has "$out/x-taskbar-globe.txt" 2 \
    '^rmgui-showcase: CLOCK clock=500 wake=0 ' ||
    fail "x-taskbar: globe Hover does not animate or return to idle"

show x-taskbar-drag --page "$taskbar_page" \
    --drag desk-title-volume @30,20 --leave --advance 2000 --receipt ||
    fail "x-taskbar: title drag failed"
f=$out/x-taskbar-drag.txt
# shellcheck disable=SC2046
set -- $(desk_rect "$out/x-taskbar-idle.txt" 1 volume frame) \
    $(desk_rect "$f" 1 volume frame)
[ "$#" = 8 ] && [ "$5" = $(($1 + 30)) ] && [ "$6" = $(($2 + 20)) ] &&
    [ "$7" = "$3" ] && [ "$8" = "$4" ] &&
    [ "$(desk "$f" 1 desktop active)" = volume ] &&
    [ "$(desk "$f" 1 desktop drag)" = - ] ||
    fail "x-taskbar: dragging did not move, retain size and raise Volume"
show x-taskbar-actions --page "$taskbar_page" \
    --click desk-task-volume --receipt --click desk-task-volume --receipt \
    --click desk-task-volume --receipt --click desk-close-volume --receipt \
    --click desk-start --receipt ||
    fail "x-taskbar: raise, minimize, restore, close or reopen failed"
f=$out/x-taskbar-actions.txt
[ "$(desk "$f" 1 desktop active)" = volume ] &&
    [ "$(desk "$f" 2 volume state)" = minimized ] &&
    ! desk_hot "$f" 2 desk-title-volume && desk_hot "$f" 2 desk-task-volume &&
    [ "$(desk "$f" 3 volume state)" = open ] &&
    [ "$(desk "$f" 3 desktop active)" = volume ] &&
    [ "$(desk "$f" 4 volume state)" = closed ] &&
    ! desk_hot "$f" 4 desk-task-volume && desk_hot "$f" 4 taskbar-volume &&
    [ "$(desk "$f" 5 volume state)" = open ] &&
    desk_hot "$f" 5 desk-title-volume && desk_hot "$f" 5 taskbar-volume ||
    fail "x-taskbar: window state and taskbar targets disagreed"
# The WINDOW page must retain its own five-window state after a Desktop Environment visit.
show x-taskbar-independent --page 6 --click desk-minimize-notes \
    --page "$taskbar_page" --click desk-task-volume \
    --click desk-task-volume --page 6 --receipt --page "$taskbar_page" --receipt ||
    fail "x-taskbar: independent desktops failed"
f=$out/x-taskbar-independent.txt
[ "$(desk "$f" 1 notes state)" = minimized ] &&
    [ "$(desk "$f" 2 volume state)" = minimized ] ||
    fail "x-taskbar: switching pages reset or mixed desktop state"

show x-taskbar-count --page "$taskbar_page" --receipt \
    --click taskbar-count-plus --receipt --click taskbar-count-minus --receipt \
    --click taskbar-bell --receipt ||
    fail "x-taskbar: notification input failed"
for observation in 1:12 2:13 3:12 4:12; do
    receipt_has "$out/x-taskbar-count.txt" "${observation%:*}" \
        "HOT hotspot=taskbar-state .* count=${observation#*:} " ||
        fail "x-taskbar: count controls or bell window action changed the wrong state"
done
show x-taskbar-dismiss --page "$taskbar_page" --click desk-notifications \
    --click desk-notifications --receipt ||
    fail "x-taskbar: notification window dismiss target failed"
receipt_has "$out/x-taskbar-dismiss.txt" 1 \
    'HOT hotspot=taskbar-state .* count=10 ' ||
    fail "x-taskbar: notification window did not dismiss exactly two"
for bound in 99 0; do
    set -- --page "$taskbar_page"
    control=taskbar-count-plus
    [ "$bound" != 0 ] || control=taskbar-count-minus
    i=0
    while [ "$i" -lt 100 ]; do
        set -- "$@" --click "$control"
        i=$((i + 1))
    done
    show "x-taskbar-count-$bound" "$@" --receipt ||
        fail "x-taskbar: count bound $bound input failed"
    receipt_has "$out/x-taskbar-count-$bound.txt" 1 \
        "HOT hotspot=taskbar-state .* count=$bound " ||
        fail "x-taskbar: count did not clamp at $bound"
done
for size in 48 56 64; do
    show "x-taskbar-size-$size" --page "$taskbar_page" \
        --click "taskbar-size-$size" --receipt ||
        fail "x-taskbar: size $size input failed"
    f=$out/x-taskbar-size-$size.txt
    receipt_has "$f" 1 "HOT hotspot=taskbar-state .*size=$size " ||
        fail "x-taskbar: size $size did not persist"
    # shellcheck disable=SC2046
    set -- $(desk_rect "$f" 1 desktop taskbar)
    [ "$#" = 4 ] && [ "$4" = "$size" ] ||
        fail "x-taskbar: size $size did not set the desktop taskbar height"
    for icon in volume bell bug gear; do
        # shellcheck disable=SC2046
        desk_inside $(vis_hot "$f" "taskbar-$icon") "$@" ||
            fail "x-taskbar: $icon escaped the $size px taskbar"
    done
    # shellcheck disable=SC2046
    set -- $(desk_rect "$f" 1 desktop taskbar) $(desk_rect "$f" 1 desktop start)
    diameter=$((3 * size / 2))
    [ "$#" = 8 ] && [ "$7" = "$diameter" ] && [ "$8" = "$diameter" ] &&
        [ "$6" = $(($2 + $4 - diameter)) ] &&
        [ "$6" -lt "$2" ] && [ $(($6 + $8)) = $(($2 + $4)) ] ||
        fail "x-taskbar: start must be a bottom-aligned 1.5x globe, not a bar-sized or clipped cell"
    # shellcheck disable=SC2046
    desk_inside $(desk_rect "$f" 1 desktop start) $(desk_rect "$f" 1 desktop desktop) ||
        fail "x-taskbar: enlarged start globe escaped the desktop"
done
for scale in 100 200 300 400; do
    for size in 48 56 64; do
        show "x-taskbar-tray-$size-$scale" --size "$((720 * scale / 100))x$((520 * scale / 100))" --scale "$scale" \
            --page "$taskbar_page" --click "taskbar-size-$size" --leave --receipt ||
            fail "x-taskbar: tray $size/$scale arrangement failed"
        f=$out/x-taskbar-tray-$size-$scale.txt
        tray=$(desk_rect "$f" 1 desktop tray)
        bar=$(desk_rect "$f" 1 desktop taskbar)
        # shellcheck disable=SC2046,SC2086
        desk_inside $tray $bar &&
            desk_inside $(desk_rect "$f" 1 desktop clock) $bar ||
            fail "x-taskbar: tray or clock escaped bar at $size/$scale"
        for icon in volume bell bug gear; do
            # shellcheck disable=SC2046,SC2086
            desk_inside $(desk_rect "$f" 1 "$icon" tray) $tray &&
                [ "$(vis_hot "$f" "taskbar-$icon")" = "$(desk_rect "$f" 1 "$icon" tray)" ] ||
                fail "x-taskbar: $icon not hit-testable in tray at $size/$scale"
        done
    done
done
for icon in volume bell bug gear; do
    show "x-taskbar-tray-action-$icon" --page "$taskbar_page" \
        --click "taskbar-$icon" --receipt --click "taskbar-$icon" --receipt \
        --click "taskbar-$icon" --receipt ||
        fail "x-taskbar: $icon tray activation failed"
    f=$out/x-taskbar-tray-action-$icon.txt
    # Gear starts active; its first click minimizes instead of raising.
    if [ "$icon" = gear ]; then
        [ "$(desk "$f" 1 "$icon" state)" = minimized ] &&
            [ "$(desk "$f" 2 "$icon" state)" = open ] &&
            [ "$(desk "$f" 3 "$icon" state)" = minimized ] ||
            fail "x-taskbar: active gear tray toggle mismatch"
    else
        [ "$(desk "$f" 1 desktop active)" = "$icon" ] &&
            [ "$(desk "$f" 2 "$icon" state)" = minimized ] &&
            [ "$(desk "$f" 3 "$icon" state)" = open ] ||
            fail "x-taskbar: $icon tray raise/minimize/restore mismatch"
    fi
done
for icon in volume bell gear; do
    other=volume
    [ "$icon" != volume ] || other=bell
    show "x-taskbar-tray-reopen-$icon" --page "$taskbar_page" \
        --click "desk-task-$other" --click "taskbar-$icon" \
        --click "desk-close-$icon" --receipt --click "taskbar-$icon" --receipt ||
        fail "x-taskbar: $icon closed tray launcher failed"
    f=$out/x-taskbar-tray-reopen-$icon.txt
    [ "$(desk "$f" 1 "$icon" state)" = closed ] &&
        ! desk_hot "$f" 1 "desk-task-$icon" && desk_hot "$f" 1 "taskbar-$icon" &&
        [ "$(desk "$f" 2 "$icon" state)" = open ] ||
        fail "x-taskbar: $icon persistent tray launcher did not restore closed window"
done
show x-taskbar-minimum --size 720x520 --page "$taskbar_page" \
    --click taskbar-size-64 --pointer taskbar-gear --receipt ||
    fail "x-taskbar: minimum viewport failed"
receipt_has "$out/x-taskbar-minimum.txt" 1 \
    'HOT hotspot=taskbar-state .*size=64 .*selected=gear active=gear .*result=0 ' ||
    fail "x-taskbar: minimum viewport clipped taskbar hit targets"
minimum_sheet=$(awk '$2 == "LAYOUT" {
    for (i = 3; i <= NF; ++i) if ($i ~ /^sheet=/) {
        sub(/^sheet=/, "", $i); gsub(/,/, " ", $i); print $i; exit
    }
}' "$out/x-taskbar-minimum.txt")
# shellcheck disable=SC2046,SC2086
desk_inside $(desk_rect "$out/x-taskbar-minimum.txt" 1 desktop taskbar) $minimum_sheet ||
    fail "x-taskbar: minimum viewport clips the taskbar or its icon baselines"
show x-taskbar-rescale --page "$taskbar_page" --click taskbar-size-64 \
    --resize 2360x1520@200 --pointer taskbar-bug --advance 500 --receipt ||
    fail "x-taskbar: dynamic UI rescale failed"
f=$out/x-taskbar-rescale.txt
# shellcheck disable=SC2046
set -- $(desk_rect "$f" 1 desktop taskbar)
[ "$#" = 4 ] && [ "$4" = 128 ] &&
    receipt_has "$f" 1 \
    'HOT hotspot=taskbar-state .*size=64 count=12 selected=bug active=bug elapsed=500 result=0 ' ||
    fail "x-taskbar: rescale lost retained size, pose or correctly sized scratch"

# Compare mesh pixels at non-tooth-period Hover times: the gear's repeated
# teeth alias at 250/500 ms. Leaving must restore the exact resting pixels.
for icon in bell bug gear; do
    show "x-taskbar-animation-$icon" --page "$taskbar_page" --leave \
        --receipt --sheet "$out/taskbar-$icon-rest.raw" \
        --pointer "taskbar-$icon" --advance 137 --receipt \
        --sheet "$out/taskbar-$icon-early.raw" \
        --advance 246 --receipt --sheet "$out/taskbar-$icon-hover.raw" \
        --leave --receipt --sheet "$out/taskbar-$icon-exit.raw" \
        --advance 2000 --receipt --sheet "$out/taskbar-$icon-idle.raw" ||
        fail "x-taskbar: $icon Hover clip failed"
    f=$out/x-taskbar-animation-$icon.txt
    receipt_has "$f" 2 \
        "HOT hotspot=taskbar-state .*selected=$icon active=$icon elapsed=137 result=0 " &&
        receipt_has "$f" 3 \
        "HOT hotspot=taskbar-state .*selected=$icon active=$icon elapsed=383 result=0 " &&
        receipt_has "$f" 4 \
        "HOT hotspot=taskbar-state .*selected=$icon active=none elapsed=0 result=0 " &&
        receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=137 wake=1 ' &&
        receipt_has "$f" 4 '^rmgui-showcase: CLOCK clock=383 wake=0 ' &&
        receipt_has "$f" 5 '^rmgui-showcase: CLOCK clock=2383 wake=0 ' ||
        fail "x-taskbar: $icon clock, exit pose or idle wake mismatch"
    # shellcheck disable=SC2046
    set -- $(vis_hot "$f" "taskbar-$icon")
    [ "$#" = 4 ] && [ "$3" -gt 0 ] && [ "$4" -gt 0 ] ||
        fail "x-taskbar: missing $icon taskbar geometry"
    for state in rest early hover exit idle; do
        vis_crop "$out/taskbar-$icon-$state.raw" "$@" \
            "$out/taskbar-$icon-$state.crop"
    done
    ! cmp -s "$out/taskbar-$icon-rest.crop" "$out/taskbar-$icon-hover.crop" &&
        ! cmp -s "$out/taskbar-$icon-early.crop" "$out/taskbar-$icon-hover.crop" ||
        fail "x-taskbar: $icon Hover did not change mesh pixels with time"
    cmp "$out/taskbar-$icon-rest.crop" "$out/taskbar-$icon-exit.crop" &&
        cmp "$out/taskbar-$icon-rest.crop" "$out/taskbar-$icon-idle.crop" ||
        fail "x-taskbar: $icon did not restore and retain resting pixels"
done
show x-taskbar-focus --page "$taskbar_page" --click desk-title-volume --leave \
    --key up --key right --key right --key right --advance 500 --receipt \
    --key enter --receipt --key space --receipt --key tab --advance 2000 --receipt ||
    fail "x-taskbar: keyboard taskbar actions failed"
f=$out/x-taskbar-focus.txt
receipt_has "$f" 1 \
    'HOT hotspot=taskbar-state .*selected=bug active=bug elapsed=500 result=0 ' &&
    [ "$(desk "$f" 2 desktop active)" = bug ] &&
    [ "$(desk "$f" 3 bug state)" = minimized ] &&
    receipt_has "$f" 4 '^rmgui-showcase: CLOCK .* wake=0 ' ||
    fail "x-taskbar: keyboard focus, activation or focus-exit wake mismatch"
show x-taskbar-focus-closed --page "$taskbar_page" --click desk-close-gear \
    --click desk-title-volume --leave --key up --key right --key right \
    --key right --key right --advance 500 --receipt --key enter --receipt ||
    fail "x-taskbar: closed slot keyboard traversal failed"
f=$out/x-taskbar-focus-closed.txt
receipt_has "$f" 1 \
    'HOT hotspot=taskbar-state .*selected=gear active=gear elapsed=500 result=0 ' &&
    receipt_has "$f" 1 '^rmgui-showcase: CLOCK .* wake=1 ' &&
    [ "$(desk "$f" 2 gear state)" = open ] ||
    fail "x-taskbar: closed tray launcher lost focus or did not reopen its window"
show x-taskbar-split --page "$taskbar_page" --leave --pointer taskbar-bug \
    --advance 137 --advance 246 --sheet "$out/taskbar-split.raw" ||
    fail "x-taskbar: split animation clock failed"
cmp "$out/taskbar-bug-hover.raw" "$out/taskbar-split.raw" ||
    fail "x-taskbar: splitting the clock changed the rendered frame"

# Edits must reach desktop/window pixels with Settings closed, not just its
# own controls. Read row identities and live badges from Desktop Environment's groups.
for group in 1 2; do
    show "x-taskbar-vars-$group" --page "$taskbar_page" --click settings \
        --click "group-tab:$group" --receipt ||
        fail "x-taskbar: Settings group $group could not be read"
done
for field in desktop.taskbar-button-padding-x desktop.taskbar-text-shadow; do
    receipt_has "$out/x-taskbar-vars-2.txt" 1 "VAR .*field=$field .* live=1 " ||
        fail "x-taskbar: window text cell $field is incorrectly marked unused"
done
if grep -Eq 'VAR .*field=desktop.start-orb-palette-' "$out/x-taskbar-vars-2.txt"; then
    fail "x-taskbar: globe exposes unused palette controls"
fi
for field in desktop.background desktop.taskbar-highlight desktop.taskbar-top \
    desktop.taskbar-middle desktop.taskbar-bottom \
    window.title-top-focused \
    window.title-bottom-focused window.bevel-light window.bevel-dark; do
    group=1
    region=gear
    key=frame
    case $field in
    desktop.*) group=2; region=desktop; key=taskbar ;;
    esac
    [ "$field" != desktop.background ] || key=desktop
    f=$out/x-taskbar-vars-$group.txt
    index=$(awk -v field="$field" '$2 == "VAR" {
        for (i = 3; i <= NF; ++i) {
            if ($i == "field=" field) found = 1
            if ($i ~ /^index=/) idx = substr($i, 7)
        }
        if (found) { print idx; exit }
    }' "$f")
    [ -n "$index" ] &&
        receipt_has "$f" 1 "VAR index=$index field=$field .* live=1 " ||
        fail "x-taskbar: $field is missing or incorrectly declaration-only"
    show "x-taskbar-edit-$field" --page "$taskbar_page" --click settings \
        --click "group-tab:$group" --click settings-close --leave --advance 2000 \
        --receipt --sheet "$out/taskbar-style-before.raw" \
        --click settings --click "group-tab:$group" \
        --var "$index,0,241" --var "$index,1,17" --var "$index,2,193" \
        --var "$index,3,255" --click settings-close --leave --advance 2000 \
        --receipt --sheet "$out/taskbar-style-after.raw" ||
        fail "x-taskbar: $field edit failed"
    f=$out/x-taskbar-edit-$field.txt
    # shellcheck disable=SC2046
    set -- $(desk_rect "$f" 1 "$region" "$key")
    [ "$#" = 4 ] && [ "$3" -gt 0 ] && [ "$4" -gt 0 ] ||
        fail "x-taskbar: missing $field paint geometry"
    vis_crop "$out/taskbar-style-before.raw" "$@" "$out/taskbar-style-before.crop"
    vis_crop "$out/taskbar-style-after.raw" "$@" "$out/taskbar-style-after.crop"
    ! cmp -s "$out/taskbar-style-before.crop" "$out/taskbar-style-after.crop" ||
        fail "x-taskbar: $field changed no desktop/window pixels"
done
rm -f "$out"/taskbar-*.raw "$out"/taskbar-*.crop

# ------------------------------------------------- 4. the public surface
# A full record drops identifiers, which would otherwise surface below as
# unexhibited names without their cause.
overflowed=$(grep -l '^rmgui-showcase: EXHIBITS recorded=[0-9]* dropped=[1-9]' "$out"/*.txt || true)
[ -z "$overflowed" ] || fail "the exhibit record dropped identifiers in: $(echo $overflowed)"
sort -u "$out"/surface-*.txt > "$out/surface.txt"
sed -n 's/^rmgui-showcase: EXHIBIT name=\([A-Za-z0-9_]*\) .*/\1/p' "$out"/*.txt |
    sort -u > "$out/exhibited.txt"
comm -23 "$out/surface.txt" "$out/exhibited.txt" > "$out/unexhibited.txt"
missing=$(cat "$out/unexhibited.txt")
[ -z "$missing" ] || fail "public identifiers no page exhibited: $(echo $missing)"
unknown=$(comm -13 "$out/surface.txt" "$out/exhibited.txt")
[ -z "$unknown" ] || fail "EXHIBIT names that are not public identifiers: $(echo $unknown)"
functions=$(wc -l < "$out/surface-functions.txt" | tr -d ' ')
enums=$(wc -l < "$out/surface-enums.txt" | tr -d ' ')
macros=$(wc -l < "$out/surface-macros.txt" | tr -d ' ')
surface=$(wc -l < "$out/exhibited.txt" | tr -d ' ')

printf 'showcase: PASS %s pages (%s class) hosting %s classes, one live element each; %s node kinds demonstrated; %s state flags reachable by pointer and keyboard; busiest page %s (%s with the Settings window open) of RMGUI_SHOWCASE_NODE_CAPACITY=%s nodes; %s scripted interactions; surface %s functions, %s enum constants, %s macros: %s exhibited, 0 missing; %s of %s swept pointer moves quiet\n' \
    "$pages" "$class_page_count" "$class_count" "$kind_count" "$state_count" \
    "$max_nodes" "$max_open" "$NODE_CAP" "$scripted" "$functions" "$enums" "$macros" \
    "$surface" "$quiet_skipped" "$quiet_moves"
