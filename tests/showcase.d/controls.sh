# shellcheck shell=sh
# Set RMGUI_CONTROLS_HOST to run this focused gate without the full showcase suite.
if [ -n "${RMGUI_CONTROLS_HOST:-}" ]; then
    set -eu
    out=${RMGUI_CONTROLS_OUT:-build/n-controls/controls-showcase}
    mkdir -p "$out"
    fail() { echo "controls: FAIL ($*)" >&2; exit 1; }
    show() {
        name=$1; shift
        "$RMGUI_CONTROLS_HOST" "$@" --exhibits > "$out/$name.txt"
    }
    page_of() {
        "$RMGUI_CONTROLS_HOST" --receipt | awk -v label="$1" '
            /^rmgui-showcase: PAGE / && index($0, " label=" label " active=") {
                split($3, page, "="); print page[2]; found=1
            } END { if (!found) exit 1 }'
    }
    receipt_has() {
        awk -v n="$2" -v re="$3" '
            /^rmgui-showcase: target=/ { ++r }
            r == n && $0 ~ re { found=1 }
            END { exit found ? 0 : 1 }' "$1"
    }
fi
controls_page=$(page_of Controls)
show x-controls-values --size 1280x800 --page "$controls_page" --receipt \
    --click controls-music --click controls-reduced --click controls-disabled \
    --click controls-integer --key ctrl+a --text 12 --key enter --receipt \
    --key ctrl+a --text invalid --key enter --receipt \
    --click controls-fixed --key ctrl+a --text '-3.50' --key enter --receipt \
    --key ctrl+a --text bad --key escape ||
    fail "Controls numeric and toggle stream refused"
f=$out/x-controls-values.txt
receipt_has "$f" 1 'HOT hotspot=controls-state .*tabs=40 selected=0 toolbar=8 music=1 reduced=0 coins=42 ' &&
receipt_has "$f" 2 'HOT hotspot=controls-state .*music=0 reduced=1 coins=12 ' &&
receipt_has "$f" 3 'HOT hotspot=controls-state .*coins=12 ' &&
receipt_has "$f" 4 'HOT hotspot=controls-fixed .*label="-3.50"' ||
    fail "Controls did not commit/revert real fields and toggle values"
show x-controls-overflow --size 1280x800 --page "$controls_page" \
    --drag controls-splitter @450,0 --receipt \
    --click controls-toolbar-overflow --key end --key enter --receipt ||
    fail "Controls toolbar overflow stream refused"
f=$out/x-controls-overflow.txt
receipt_has "$f" 1 'HOT hotspot=controls-state .*toolbar=5 ' &&
receipt_has "$f" 2 'HOT hotspot=controls-state .*rc=0' &&
receipt_has "$f" 2 'INPUT event=KEY key=ENTER .*result=ACTION value=7' ||
    fail "Controls did not activate a trailing overflow item"
show x-controls-mnemonics --size 1280x800 --page "$controls_page" \
    --key alt+f --receipt --key right --key enter --receipt \
    --key alt+f --key down --key down --key enter --receipt \
    --key alt+f --key enter --key alt+e --key down --key enter ||
    fail "Controls mnemonic bridge refused"
f=$out/x-controls-mnemonics.txt
receipt_has "$f" 1 'HOT hotspot=controls-command .*label="New session"' &&
receipt_has "$f" 1 'INPUT event=KEY key=CHAR mods=ALT .*result=OPEN value=0' &&
receipt_has "$f" 2 'HOT hotspot=controls-state .*music=0 ' &&
receipt_has "$f" 3 'HOT hotspot=controls-state .*rc=0' ||
    fail "Alt+F did not open the real menu or traverse/activate its commands"
show x-controls-tabs --size 1280x800 --page "$controls_page" \
    --drag controls-tab-first @250,0 --receipt --click controls-tab-close --receipt \
    --click controls-tab-next --click controls-tab-list --key end --key enter --receipt ||
    fail "Controls tab event stream refused"
f=$out/x-controls-tabs.txt
receipt_has "$f" 1 'HOT hotspot=controls-state .*tabs=40 selected=2 ' &&
receipt_has "$f" 2 'HOT hotspot=controls-state .*tabs=39 selected=1 ' &&
receipt_has "$f" 3 'HOT hotspot=controls-state .*tabs=39 selected=38 ' ||
    fail "Controls did not apply reorder/close events or reveal the final tab"
show x-controls-tooltip --size 1280x800 --page "$controls_page" \
    --pointer controls-music --advance 449 --receipt --advance 1 --receipt \
    --click controls-music --receipt || fail "Controls tooltip timer stream refused"
f=$out/x-controls-tooltip.txt
receipt_has "$f" 1 'HOT hotspot=controls-state .*tooltip=0 ' &&
receipt_has "$f" 2 'HOT hotspot=controls-state .*tooltip=1 ' &&
receipt_has "$f" 3 'HOT hotspot=controls-state .*tooltip=0 ' ||
    fail "Tooltip delay/cancellation did not follow supplied dt"
show x-controls-delay --size 1280x800 --page "$controls_page" --damage-check \
    --drag controls-delay @-400,0 --receipt --click controls-delay --key end --receipt \
    --key alt+f --key enter --receipt ||
    fail "Controls slider input/reset stream refused"
f=$out/x-controls-delay.txt
receipt_has "$f" 1 'HOT hotspot=controls-state .*delay=0 ' &&
    receipt_has "$f" 2 'HOT hotspot=controls-state .*delay=1000 ' &&
    receipt_has "$f" 3 'HOT hotspot=controls-state .*delay=450 ' ||
    fail "Tooltip delay did not follow pointer capture, keyboard input and New session"
set -- --size 1280x800 --page "$controls_page" --receipt
controls_side=0
while [ "$controls_side" -lt 4 ]; do
    set -- "$@" --key alt+v --key end --key enter --pointer controls-music --advance 500 --receipt
    controls_side=$((controls_side + 1))
done
show x-controls-tooltip-sides "$@" || fail "Tooltip placement controls refused"
for symbol in RMGUI_TOOLTIP_TOP RMGUI_TOOLTIP_BOTTOM RMGUI_TOOLTIP_LEFT RMGUI_TOOLTIP_RIGHT; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$out/x-controls-tooltip-sides.txt" ||
        fail "$symbol did not drive the visible placement control"
done
printf 'showcase controls: fields, switches, overflow, Alt mnemonics, tabs, slider and tooltip timers PASS\n'
