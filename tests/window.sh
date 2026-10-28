#!/bin/sh
# window.sh — the X11 window host (showcase/rmgui_host_x11.c) under Xvfb,
# each check against the CLI host's sheet after the equivalent script:
#
#   1. the window maps at 1180x760 and, for every page opened with --page N,
#      its pixels read back equal `rmgui-showcase --page N --sheet`; the
#      title names the page; an occluded window repaints on Expose;
#   2. synthetic input (XSendEvent): a page-tab click changes the page,
#      typing edits the TEXT_FIELD entry, Ctrl+A Ctrl+C puts a DOCUMENT
#      pane's text on the CLIPBOARD selection, Ctrl+V installs a declaration
#      another client holds there, the wheel scrolls the SCROLL page on both
#      axes; the TARGET page's armed crosshair hides the X cursor over the
#      window (the probe reads it with XFixesGetCursorImage) and Escape
#      gives it back;
#   3. an idle page costs ~0 CPU over 10 s, and a MOTION animation runs in
#      real time: the window stops changing about as long after the click as
#      the animation lasts, on the frame the CLI host paints at that clock;
#   4. resizing the window, then a desktop DPI change (RESOURCE_MANAGER
#      Xft.dpi), re-place the sheet as --resize does;
#   5. import and export go through a kdialog stub on PATH that records its
#      argv (--attach names the window) and prints a chosen path: the chosen
#      declaration is installed, a cancel changes nothing, the export is
#      written where the dialog said; with no kdialog a zenity stub is used;
#      with neither the export lands in the working directory, and
#      --import PATH installs a declaration at start.
#
# It starts its own Xvfb on DISPLAY :57 (RMGUI_WINDOW_DISPLAY overrides) and
# stops it, and the host, on exit. Local only: it needs /usr/bin/Xvfb.
#
# usage: window.sh <out-dir> <window-host> <cli-host> <probe>
set -eu

[ "$#" -eq 4 ] || {
    echo "usage: window.sh <out-dir> <window-host> <cli-host> <probe>" >&2
    exit 2
}
out=$1
abs() { printf '%s/%s\n' "$(cd "$(dirname "$1")" && pwd)" "$(basename "$1")"; }
window=$(abs "$2")
cli=$(abs "$3")
probe=$(abs "$4")
display=${RMGUI_WINDOW_DISPLAY:-:57}
xvfb=/usr/bin/Xvfb

fail() {
    echo "window: FAIL ($*)" >&2
    exit 1
}

rm -rf "$out"
mkdir -p "$out"
out=$(cd "$out" && pwd)
[ -x "$xvfb" ] || fail "$xvfb is not installed"
number=${display#:}
[ ! -e "/tmp/.X$number-lock" ] || fail "display $display is in use (/tmp/.X$number-lock)"

host_pid=
xvfb_pid=
cleanup() {
    [ -z "$host_pid" ] || kill -CONT "$host_pid" 2>/dev/null || true
    [ -z "$host_pid" ] || kill "$host_pid" 2>/dev/null || true
    [ -z "$xvfb_pid" ] || kill "$xvfb_pid" 2>/dev/null || true
    wait 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 1' INT TERM

# -noreset: the server keeps the pointer position and the root's properties
# when its last client disconnects between checks.
"$xvfb" "$display" -screen 0 1920x1200x24 -nolisten tcp -noreset > "$out/xvfb.log" 2>&1 &
xvfb_pid=$!
tries=0
until [ -S "/tmp/.X11-unix/X$number" ]; do
    tries=$((tries + 1))
    [ "$tries" -le 100 ] || fail "Xvfb did not start on $display: $(cat "$out/xvfb.log")"
    sleep 0.05
done
DISPLAY=$display
export DISPLAY
# The real pointer rests outside every window, so no crossing event reaches
# the host that a check did not send.
"$probe" warp 1919 1199

# start <name> <host arguments>...: launch the window host, with PATH set to
# $host_path and the working directory $host_dir when those are set, and wait
# for its window: $wid (decimal XID), $ww and $wh.
host_path=
host_dir=
start() {
    name=$1
    shift
    (cd "${host_dir:-.}" && PATH=${host_path:-$PATH} exec "$window" "$@") \
        > "$out/$name.host.txt" 2>&1 &
    host_pid=$!
    found=$("$probe" find 5000) || fail "$name: no window mapped"
    # shellcheck disable=SC2086
    set -- $found
    wid=$1 ww=$2 wh=$3
}

# stop <name>: close the window; the host exits 0.
stop() {
    "$probe" close "$wid"
    status=0
    wait "$host_pid" || status=$?
    host_pid=
    [ "$status" -eq 0 ] || fail "$1: the host exited $status after WM_DELETE_WINDOW"
}

# sheet <name> <CLI arguments>...: the CLI host's sheet after that script,
# in $out/<name>.rgba, and its receipt in $out/<name>.txt.
sheet() {
    name=$1
    shift
    "$cli" "$@" --sheet "$out/$name.rgba" --receipt > "$out/$name.txt" ||
        fail "$name: the CLI script did not run"
}

# expect <name>: the window's pixels reach $out/<name>.rgba within 5 s.
expect() {
    "$probe" expect "$wid" "$out/$1.rgba" 5000 > "$out/$1.probe.txt" 2>&1 || {
        cat "$out/$1.probe.txt" >&2
        fail "$1: the window's pixels are not the CLI sheet"
    }
}

# center <receipt> <hotspot> [<page>] [<label>]: "X Y" of its HOT centre.
center() {
    awk -v name="$2" -v page="${3:-}" -v label="${4:-}" '
        $2 == "HOT" && $3 == "hotspot=" name && (page == "" || $4 == "page=" page) &&
            (label == "" || $5 == "label=\"" label "\"") {
            sub(/.* center=/, ""); sub(/,/, " "); print; found = 1; exit
        }
        END { exit found ? 0 : 1 }' "$1" || fail "no hotspot $2 in $1"
}

# ticks <pid>: utime + stime of the process, in clock ticks.
ticks() {
    awk '{ sub(/^.*\) /, ""); print $12 + $13 }' "/proc/$1/stat"
}

# click X Y: the CLI steps of the probe's click at (X, Y), then time for the
# motion it starts to come to rest.
click() {
    printf '%s\n' "--pointer $1,$2 --press --release --advance 2000"
}

# title_is <text>: the window's title is "RMGui showcase: <text>".
title_is() {
    got=$("$probe" title "$wid")
    [ "$got" = "RMGui showcase: $1" ] || fail "title is '$got', not 'RMGui showcase: $1'"
}

# --------------------------------------------------------------- 1. pages

"$cli" --receipt > "$out/pages.txt" || fail "CLI supplied no page receipt"
page_count=$(awk '$2 == "PAGE" { n++ } END { print n+0 }' "$out/pages.txt")
[ "$page_count" -gt 0 ] || fail "CLI supplied no page list"
page_of() {
    awk -v label="$1" '
        $2 == "PAGE" {
            name = $0; sub(/^.* label=/, "", name); sub(/ [a-z0-9_]+=.*/, "", name)
            if (name != label) next
            split($3, page, "="); value = page[2]; ++seen
        }
        END { if (seen == 1) print value; else exit 1 }' "$out/pages.txt" ||
        fail "no unique PAGE receipt for $1"
}
docking_page=$(page_of DOCKING)
scroll_page=$(page_of SCROLL)
motion_page=$(page_of MOTION)
text_page=$(page_of TEXT)
progress_page=$(page_of PROGRESS)
overlay_page=$(page_of OVERLAY)
effects_page=$(page_of EFFECTS)
page=0
while [ "$page" -lt "$page_count" ]; do
    sheet "page-$page" --page "$page"
    label=$(awk '/^rmgui-showcase: target=/ { name = $0; sub(/^.* label=/, "", name); sub(/ [a-z0-9_]+=.*/, "", name); print name }' "$out/page-$page.txt")
    if [ "$page" = "$progress_page" ]; then
        sheet progress-entry --page "$overlay_page"
        set -- $(center "$out/progress-entry.txt" strip-next)
        progress_next_x=$1 progress_next_y=$2
        set -- $(center "$out/page-$page.txt" progress-reduce)
        reduce_x=$1 reduce_y=$2
        start "page-$page" --page "$overlay_page"
        expect progress-entry
        # Page entry and reduced motion precede the host's next clock step.
        kill -STOP "$host_pid"
        "$probe" click "$wid" "$progress_next_x" "$progress_next_y"
        "$probe" click "$wid" "$reduce_x" "$reduce_y"
        kill -CONT "$host_pid"
        sheet "page-$page" --page "$overlay_page" \
            --click "$progress_next_x,$progress_next_y" --click "$reduce_x,$reduce_y" --advance 2000
    else
        start "page-$page" --page "$page"
    fi
    [ "$ww" = 1180 ] && [ "$wh" = 760 ] || fail "page $page: the window mapped at ${ww}x$wh"
    expect "page-$page"
    title_is "$label"
    if [ "$page" = "$progress_page" ]; then
        "$probe" dpi 192
        if "$probe" settle "$wid" 500 2000 >"$out/progress-scale-wake.txt" 2>&1; then
            fail "a scale rebuild restarted progress without scheduling its clock"
        fi
        grep -q '^window_probe: still changing after 2000 ms' "$out/progress-scale-wake.txt" ||
            fail "the scale-change animation liveness probe failed"
        "$probe" dpi 96
    fi
    if [ "$page" = 0 ]; then
        cp "$out/page-0.rgba" "$out/wrong-pixel.rgba"
        byte=$(od -An -tu1 -N1 "$out/wrong-pixel.rgba")
        octal=$(printf '%03o' "$((255 - byte))")
        printf "\\$octal" | dd of="$out/wrong-pixel.rgba" bs=1 count=1 conv=notrunc 2>/dev/null
        if "$probe" expect "$wid" "$out/wrong-pixel.rgba" 0 >"$out/wrong-pixel.txt" 2>&1; then
            fail "a one-pixel window corruption escaped the oracle"
        fi
        grep -q '^window_probe: 1 of ' "$out/wrong-pixel.txt" ||
            fail "the negative control did not isolate one wrong pixel"
        echo "NEGATIVE signature=one-wrong-window-pixel verdict=FAIL rejected=1/1"
        "$probe" occlude "$wid" 200
        expect "page-$page"
    fi
    stop "page-$page"
    page=$((page + 1))
done

# A real Ctrl+Button1 title drag crosses two dock groups; the CLI uses
# the same shared input hooks and must paint the identical merged layout.
set -- $(center "$out/page-$docking_page.txt" dock-title-project)
dock_from_x=$1 dock_from_y=$2
set -- $(center "$out/page-$docking_page.txt" dock-tab-editor)
dock_to_x=$1 dock_to_y=$2
start docking --page "$docking_page"
"$probe" drag "$wid" "$dock_from_x" "$dock_from_y" "$dock_to_x" "$dock_to_y" ctrl
sheet docking-merged --page "$docking_page" \
    --mods ctrl --drag "$dock_from_x,$dock_from_y" "$dock_to_x,$dock_to_y"
project_group=$(sed -n 's/^rmgui-showcase: DOCK window=project present=1 group=\([0-9]*\) .*/\1/p' "$out/docking-merged.txt")
editor_group=$(sed -n 's/^rmgui-showcase: DOCK window=editor present=1 group=\([0-9]*\) .*/\1/p' "$out/docking-merged.txt")
[ -n "$project_group" ] && [ "$project_group" = "$editor_group" ] ||
    fail "docking: dragging project onto editor did not merge tab groups"
expect docking-merged
stop docking

# A declaration other than the built-in one, for paste and import.
"$cli" --scheme nord --export --export-text "$out/fixture.kdl" > /dev/null ||
    fail "could not export the fixture declaration"

# --------------------------------------------------------------- 2. input

set -- $(center "$out/page-0.txt" page-tab 4)
tab_x=$1 tab_y=$2
start input --page 0
"$probe" click "$wid" "$tab_x" "$tab_y"
# shellcheck disable=SC2046
sheet input-tab --page 0 $(click "$tab_x" "$tab_y")
expect input-tab
title_is TEXT_FIELD
set -- $(center "$out/input-tab.txt" live-specimen)
live_x=$1 live_y=$2
"$probe" click "$wid" "$live_x" "$live_y"
"$probe" type "$wid" abc
# shellcheck disable=SC2046
sheet input-type --page 0 $(click "$tab_x" "$tab_y") $(click "$live_x" "$live_y") \
    --text a --text b --text c --advance 2000
grep -q '^rmgui-showcase: LIVE .* text="[^"]*abc' "$out/input-type.txt" ||
    fail "input-type: the CLI script did not type into the field"
expect input-type
stop input

# The clipboard both ways: a DOCUMENT pane's text copied onto CLIPBOARD
# (Ctrl+A, Ctrl+C) is the CLI's copy; another client's CLIPBOARD holding a
# declaration, pasted (Ctrl+V) where no text control has the focus, is
# installed as --style installs it.
set -- $(center "$out/page-$text_page.txt" page-view "$text_page" DOCUMENT)
document_x=$1 document_y=$2
# shellcheck disable=SC2046
sheet document-rest --page "$text_page" $(click "$document_x" "$document_y")
set -- $(center "$out/document-rest.txt" doc-code)
code_x=$1 code_y=$2
start copy --page "$text_page"
"$probe" click "$wid" "$document_x" "$document_y"
"$probe" click "$wid" "$code_x" "$code_y"
"$probe" key "$wid" a ctrl
"$probe" key "$wid" c ctrl
"$cli" --page "$text_page" $(click "$document_x" "$document_y") $(click "$code_x" "$code_y") --key ctrl+a --key ctrl+c --receipt \
    > "$out/copy.txt" || fail "copy: the CLI script did not run"
want=$(awk '/^rmgui-showcase: CLIPBOARD / { print $4, $5 }' "$out/copy.txt")
[ "$want" != "bytes=0 fnv=811c9dc5" ] || fail "copy: the CLI script copied nothing"
copied=$("$probe" clipboard 3000) || fail "copy: nothing reached CLIPBOARD"
[ "$copied" = "$want" ] || fail "copy: CLIPBOARD holds $copied, the CLI copied $want"
stop copy

start paste --page 0
"$probe" serve-clipboard "$out/fixture.kdl" 5000 > "$out/serve-clipboard.txt" &
serve_pid=$!
tries=0
until grep -q serving "$out/serve-clipboard.txt"; do
    tries=$((tries + 1))
    [ "$tries" -le 100 ] || fail "paste: the probe could not own CLIPBOARD"
    sleep 0.05
done
"$probe" key "$wid" v ctrl
sheet paste --page 0 --style "$out/fixture.kdl" --advance 2000
expect paste
kill "$serve_pid" 2>/dev/null || true
wait "$serve_pid" 2>/dev/null || true
stop paste

set -- $(center "$out/page-$scroll_page.txt" scroll-y)
y_x=$1 y_y=$2
set -- $(center "$out/page-$scroll_page.txt" scroll-both)
both_x=$1 both_y=$2
start wheel --page "$scroll_page"
"$probe" wheel "$wid" "$y_x" "$y_y" 5 3
sheet wheel-y --page "$scroll_page" --pointer "$y_x,$y_y" --wheel 1 --wheel 1 --wheel 1 --advance 2000
! cmp -s "$out/wheel-y.rgba" "$out/page-$scroll_page.rgba" || fail "wheel-y: the CLI script scrolled nothing"
expect wheel-y
"$probe" wheel "$wid" "$both_x" "$both_y" 7 2
sheet wheel-x --page "$scroll_page" --pointer "$y_x,$y_y" --wheel 1 --wheel 1 --wheel 1 --advance 2000 \
    --pointer "$both_x,$both_y" --wheel 1,0 --wheel 1,0 --advance 2000
! cmp -s "$out/wheel-x.rgba" "$out/wheel-y.rgba" || fail "wheel-x: the CLI script scrolled nothing"
expect wheel-x
stop wheel

# The TARGET crosshair arms targeting: the frame matches the CLI's, and the
# cursor the server shows over the window (XFixesGetCursorImage) is the
# default one at rest, blank while armed and the default again after
# Escape. The probe moves the real pointer onto the crosshair icon, where
# the synthetic click also lands, so the real moves paint what the CLI's
# --pointer does.
set -- $(center "$out/page-$effects_page.txt" page-view "$effects_page" TARGET)
target_x=$1 target_y=$2
# shellcheck disable=SC2046
sheet target-rest --page "$effects_page" $(click "$target_x" "$target_y")
set -- $(center "$out/target-rest.txt" crosshair)
cross_x=$1 cross_y=$2
start target --page "$effects_page"
"$probe" click "$wid" "$target_x" "$target_y"
"$probe" cursor "$wid" "$cross_x" "$cross_y" shown 3000 > "$out/cursor-rest.txt" ||
    fail "target: the cursor over the resting page is $(cat "$out/cursor-rest.txt"), not shown"
"$probe" click "$wid" "$cross_x" "$cross_y"
# shellcheck disable=SC2046
sheet target-armed --page "$effects_page" $(click "$target_x" "$target_y") $(click "$cross_x" "$cross_y")
grep -q '^rmgui-showcase: CURSOR hidden=1$' "$out/target-armed.txt" ||
    fail "target-armed: the CLI script did not arm targeting"
expect target-armed
"$probe" cursor "$wid" "$cross_x" "$cross_y" hidden 3000 > "$out/cursor-armed.txt" ||
    fail "target: the cursor over the armed page is $(cat "$out/cursor-armed.txt"), not blank"
"$probe" key "$wid" Escape
"$probe" cursor "$wid" "$cross_x" "$cross_y" shown 3000 > "$out/cursor-cancel.txt" ||
    fail "target: the cursor after Escape is $(cat "$out/cursor-cancel.txt"), not shown"
"$probe" warp 1919 1199
stop target

# ---------------------------------------------------------- 3. idle, time

start idle --page 0
expect page-0
sleep 1
before=$(ticks "$host_pid")
sleep 10
after=$(ticks "$host_pid")
idle_ticks=$((after - before))
[ "$idle_ticks" -le 2 ] || fail "idle: the host used $idle_ticks ticks of CPU in 10 s"
stop idle

sheet motion-rest --page "$motion_page"
set -- $(center "$out/motion-rest.txt" score)
score_x=$1 score_y=$2
start motion --page "$motion_page"
expect motion-rest
"$probe" click "$wid" "$score_x" "$score_y"
settled=$("$probe" settle "$wid" 500 5000) || fail "motion: the page never came to rest"
# The score animation runs 1000 ms of showcase clock from the release.
[ "$settled" -ge 900 ] && [ "$settled" -le 1500 ] ||
    fail "motion: the animation came to rest $settled ms after the click, not ~1000"
# The page paints its clock: the rested window is the CLI's frame at the
# clock the window reached, which counts real time from the pointer's
# arrival (the button's hover motion) to the end of the score animation.
clock=1000
matched=
while [ "$clock" -le 1400 ]; do
    # shellcheck disable=SC2046
    "$cli" --page "$motion_page" --pointer "$score_x,$score_y" --press --release --advance "$clock" \
        --sheet "$out/motion-end.rgba" > /dev/null || fail "motion: the CLI script did not run"
    if "$probe" expect "$wid" "$out/motion-end.rgba" 0 > /dev/null 2>&1; then
        matched=$clock
        break
    fi
    clock=$((clock + 1))
done
[ -n "$matched" ] || fail "motion: the rested window is no CLI frame at clock 1000..1400"
stop motion

# -------------------------------------------------------------- 4. resize

start resize --page 0
"$probe" resize "$wid" 1000 700
sheet resize-small --resize 1000x700
expect resize-small
"$probe" resize "$wid" 1600 1100
sheet resize-large --resize 1000x700 --resize 1600x1100
expect resize-large
"$probe" dpi 192
sheet resize-dpi --resize 1000x700 --resize 1600x1100 --resize 1600x1100@200
expect resize-dpi
"$probe" dpi 96
stop resize

# ------------------------------------------------------------- 5. dialogs

for tool in kdialog zenity; do
    [ -z "$(PATH=/usr/bin:/bin command -v "$tool")" ] ||
        fail "dialogs: a real $tool on /usr/bin:/bin would shadow the stub"
    mkdir -p "$out/bin-$tool"
    cat > "$out/bin-$tool/$tool" <<'EOF'
#!/bin/sh
for arg; do printf '[%s]' "$arg"; done >> "$STUB_LOG"
echo >> "$STUB_LOG"
reply=$(cat "$STUB_REPLY")
[ -n "$reply" ] || exit 1
printf '%s\n' "$reply"
EOF
    chmod +x "$out/bin-$tool/$tool"
done
STUB_REPLY=$out/stub-reply
export STUB_REPLY

# shellcheck disable=SC2046
sheet dialog-settings $(click $(center "$out/page-0.txt" settings))
set -- $(center "$out/page-0.txt" settings)
settings_x=$1 settings_y=$2
# shellcheck disable=SC2046
sheet dialog-interface $(click "$settings_x" "$settings_y") \
    $(click $(center "$out/dialog-settings.txt" interface-tab))
set -- $(center "$out/dialog-settings.txt" interface-tab)
interface_x=$1 interface_y=$2
set -- $(center "$out/dialog-interface.txt" import)
import_x=$1 import_y=$2
set -- $(center "$out/dialog-interface.txt" export)
export_x=$1 export_y=$2
open_settings="$(click "$settings_x" "$settings_y") $(click "$interface_x" "$interface_y")"
import_click=$(click "$import_x" "$import_y")

# open_interface: in the window, open Settings on its INTERFACE tab.
open_interface() {
    "$probe" click "$wid" "$settings_x" "$settings_y"
    "$probe" click "$wid" "$interface_x" "$interface_y"
}

STUB_LOG=$out/kdialog.log
export STUB_LOG
: > "$STUB_LOG"
host_path=$out/bin-kdialog:/usr/bin:/bin
start kdialog --page 0
open_interface
expect dialog-interface
echo "$out/fixture.kdl" > "$STUB_REPLY"
"$probe" click "$wid" "$import_x" "$import_y"
# shellcheck disable=SC2086
sheet dialog-import $open_settings $import_click --style "$out/fixture.kdl" --advance 2000
! cmp -s "$out/dialog-import.rgba" "$out/dialog-interface.rgba" ||
    fail "dialog-import: the fixture declaration changes no pixel"
expect dialog-import
[ "$(sed -n 1p "$STUB_LOG")" = "[--attach][$wid][--getopenfilename]" ] ||
    fail "kdialog: import argv was $(sed -n 1p "$STUB_LOG"), window $wid"
: > "$STUB_REPLY"
"$probe" click "$wid" "$import_x" "$import_y"
# shellcheck disable=SC2086
sheet dialog-cancel $open_settings $import_click --style "$out/fixture.kdl" --advance 2000 \
    $import_click
expect dialog-cancel
[ "$(wc -l < "$STUB_LOG")" -eq 2 ] || fail "kdialog: the cancelled import ran no dialog"
echo "$out/exported.kdl" > "$STUB_REPLY"
"$probe" click "$wid" "$export_x" "$export_y"
# shellcheck disable=SC2086
"$cli" $open_settings $import_click --style "$out/fixture.kdl" --advance 2000 $import_click \
    $(click "$export_x" "$export_y") --export-text "$out/expected.kdl" > /dev/null ||
    fail "dialog-export: the CLI script did not run"
tries=0
until cmp -s "$out/exported.kdl" "$out/expected.kdl"; do
    tries=$((tries + 1))
    [ "$tries" -le 100 ] || fail "dialog-export: $out/exported.kdl is not the CLI's export"
    sleep 0.05
done
[ "$(sed -n 3p "$STUB_LOG")" = "[--attach][$wid][--getsavefilename][style.kdl]" ] ||
    fail "kdialog: export argv was $(sed -n 3p "$STUB_LOG"), window $wid"
stop kdialog

STUB_LOG=$out/zenity.log
: > "$STUB_LOG"
host_path=$out/bin-zenity:/usr/bin:/bin
start zenity --page 0
open_interface
echo "$out/fixture.kdl" > "$STUB_REPLY"
"$probe" click "$wid" "$import_x" "$import_y"
expect dialog-import
[ "$(sed -n 1p "$STUB_LOG")" = "[--file-selection][--attach=$wid]" ] ||
    fail "zenity: import argv was $(sed -n 1p "$STUB_LOG"), window $wid"
stop zenity

# Neither tool: the export lands in the working directory, and the title
# says so.
mkdir -p "$out/no-dialog"
host_path=/usr/bin:/bin
host_dir=$out/no-dialog
start no-dialog --page 0
open_interface
"$probe" click "$wid" "$export_x" "$export_y"
tries=0
until [ -s "$out/no-dialog/style.kdl" ]; do
    tries=$((tries + 1))
    [ "$tries" -le 100 ] || fail "no-dialog: no style.kdl in the working directory"
    sleep 0.05
done
title_is "BUTTON - saved style.kdl"
stop no-dialog
host_dir=
# ... and --import PATH installs a declaration before the first frame.
start import-arg --page 3 --import "$out/fixture.kdl"
sheet import-arg --page 3 --style "$out/fixture.kdl"
expect import-arg
stop import-arg
# shellcheck disable=SC2086
"$cli" $open_settings $(click "$export_x" "$export_y") --export-text "$out/expected-plain.kdl" \
    > /dev/null || fail "no-dialog: the CLI script did not run"
cmp -s "$out/no-dialog/style.kdl" "$out/expected-plain.kdl" ||
    fail "no-dialog: style.kdl is not the CLI's export"

echo "window: PASS pages=$page_count expose=1 input=tab,type,copy,paste,wheel-y,wheel-x,docking-ctrl-title cursor=target idle_ticks=$idle_ticks" \
    "motion_rest_ms=$settled motion_clock=$matched resize=1000x700,1600x1100,1600x1100@200" \
    "dialogs=kdialog-import,kdialog-cancel,kdialog-export,zenity-import,none-export,import-arg"
