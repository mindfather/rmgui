# shellcheck shell=sh
# A no-op action dispatcher leaves the numeric value unchanged; byte-based
# field offsets and semantic focus distinguish real state from caption text.
a11y_page=$(page_of Accessibility)
[ -n "$a11y_page" ] || fail "accessibility: no Accessibility page"
f=$out/x-a11y-actions.txt
show x-a11y-actions --size 1600x2600 --page "$a11y_page" \
    --receipt --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt \
    --click a11y-action --click a11y-perform --receipt ||
    fail "accessibility: action stream refused"
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* label="target=3 action=2 rc=0 slider=35 ' &&
receipt_has "$f" 2 'HOT hotspot=a11y-readout .* label="target=3 action=2 rc=0 slider=36 ' &&
receipt_has "$f" 3 'HOT hotspot=a11y-readout .* label="target=3 action=3 rc=0 slider=35 ' &&
receipt_has "$f" 4 'HOT hotspot=a11y-readout .* label="target=3 action=4 rc=0 slider=75 ' &&
receipt_has "$f" 5 'HOT hotspot=a11y-readout .* label="target=3 action=5 rc=0 slider=75 ' &&
receipt_has "$f" 6 'HOT hotspot=a11y-readout .* label="target=3 action=6 rc=1 slider=75 ' &&
receipt_has "$f" 12 'HOT hotspot=a11y-readout .* label="target=3 action=1 rc=0 slider=75 .* focus=[1-9][0-9]* ' ||
    fail "accessibility: numeric actions, unsupported menu or layout focus changed"
for symbol in rmgui_a11y_walk rmgui_a11y_focus rmgui_a11y_hit_test \
    rmgui_a11y_text_range rmgui_a11y_text_line rmgui_a11y_perform rmgui_layout_set_a11y \
    rmgui_a11y_from_button rmgui_a11y_from_choice rmgui_a11y_from_slider \
    rmgui_a11y_from_list_row rmgui_a11y_from_dropdown rmgui_a11y_from_tab \
    rmgui_a11y_from_field rmgui_a11y_from_progress rmgui_a11y_from_context_menu \
    rmgui_a11y_from_section rmgui_a11y_from_window_frame; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
        fail "accessibility: no real output from $symbol"
done

f=$out/x-a11y-edit.txt
show x-a11y-edit --size 1600x2600 --page "$a11y_page" \
    --click a11y-choice --receipt \
    --click a11y-field --key ctrl+a --text 'é日' --receipt \
    --key home --key shift+right --receipt --click a11y-lines --receipt ||
    fail "accessibility: UTF-8 field stream refused"
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* checked=1 ' &&
receipt_has "$f" 2 'HOT hotspot=a11y-readout .* caret=5 selection=5,5 ' &&
receipt_has "$f" 3 'HOT hotspot=a11y-readout .* caret=2 selection=0,2 ' ||
    fail "accessibility: choice or UTF-8 byte selection changed"

# Refuse a whole over-capacity TEXT event instead of inserting a prefix.
a11y_long=$(printf '%0193d' 0)
f=$out/x-a11y-capacity.txt
show x-a11y-capacity --size 1600x2600 --page "$a11y_page" \
    --click a11y-field --key ctrl+a --text abc --text "$a11y_long" --receipt ||
    fail "accessibility: capacity refusal stream failed"
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* caret=3 selection=3,3 ' &&
receipt_has "$f" 1 'EMIT .*event=a11y-announcement .*result=REFUSED ' ||
    fail "accessibility: an oversized field event was silently truncated"

# HIDDEN must prune the annotated gallery and its real button child.
set -- --size 1600x2600 --page "$a11y_page" --receipt
a11y_i=0
while [ "$a11y_i" -lt 13 ]; do
    set -- "$@" --click a11y-state
    a11y_i=$((a11y_i + 1))
done
show x-a11y-hidden "$@" --receipt || fail "accessibility: semantic hiding failed"
f=$out/x-a11y-hidden.txt
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* tree=35 walk_rc=0"' &&
receipt_has "$f" 2 'HOT hotspot=a11y-readout .* tree=33 walk_rc=0"' ||
    fail "accessibility: HIDDEN did not exclude the entire semantic subtree"

# SHOW_MENU must change the dropdown's public state, not merely log an intent.
f=$out/x-a11y-menu.txt
show x-a11y-menu --size 1600x2600 --page "$a11y_page" \
    --click a11y-target --click a11y-target \
    --click a11y-action --click a11y-action --click a11y-action --click a11y-action \
    --click a11y-perform --receipt ||
    fail "accessibility: dropdown menu action refused"
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* label="target=5 action=6 rc=0 .* dropdown=1 ' ||
    fail "accessibility: SHOW_MENU did not open the real dropdown"

f=$out/x-a11y-specimen-actions.txt
show x-a11y-specimen-actions --size 1600x2600 --page "$a11y_page" \
    --click a11y-menu-copy --receipt --click a11y-window-close --receipt ||
    fail "accessibility: specimen actions refused"
receipt_has "$f" 1 'target=accessibility result=ACTION' &&
receipt_has "$f" 2 'target=accessibility result=ACTION' ||
    fail "accessibility: clicking the menu row or window close did not activate it"

# Every gallery selection is applied to a real attached semantic record;
# the displayed names, not coverage-only calls, produce the enum receipt.
set -- --size 1180x1200 --page "$a11y_page" --receipt
for a11y_spec in a11y-role:ROLE a11y-state:STATE a11y-live:LIVE \
    a11y-orientation:ORIENTATION a11y-target:ELEMENT a11y-action:ACTION; do
    a11y_control=${a11y_spec%:*}
    a11y_enum=${a11y_spec#*:}
    a11y_count=$(grep -ho "RMGUI_A11Y_${a11y_enum}_[A-Z_]*" \
        rmgui/core/layout/a11y_types.h rmgui/core/a11y/a11y.h |
        sort -u | grep -v '_COUNT$' | wc -l | tr -d ' ')
    a11y_i=0
    while [ "$a11y_i" -lt "$a11y_count" ]; do
        set -- "$@" --click "$a11y_control"
        a11y_i=$((a11y_i + 1))
    done
done
show x-a11y-gallery "$@" --receipt || fail "accessibility: enum gallery refused"
f=$out/x-a11y-gallery.txt
for symbol in $(grep -ho 'RMGUI_A11Y_\(ROLE\|STATE\|LIVE\|ORIENTATION\|ELEMENT\|ACTION\)_[A-Z_]*' \
    rmgui/core/layout/a11y_types.h rmgui/core/a11y/a11y.h | sort -u); do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
        fail "accessibility: gallery did not visibly apply $symbol"
done

# Snapshot is an operable visual inspector, not receipt-only semantic output.
f=$out/x-a11y-snapshot.txt
show x-a11y-snapshot --size 1280x800 --page "$a11y_page" \
    --click a11y-perform --click a11y-snapshot --receipt \
    --click a11y-snapshot --receipt || fail "accessibility: snapshot view toggle refused"
receipt_has "$f" 1 'HOT hotspot=a11y-readout .* slider=36 .* walk_rc=0"' &&
receipt_has "$f" 1 'HOT hotspot=a11y-snapshot-state .* label="inspect=1 captured=[1-9][0-9]* slider=36"' &&
receipt_has "$f" 2 'HOT hotspot=a11y-readout .* slider=36 .* walk_rc=0"' &&
receipt_has "$f" 2 'HOT hotspot=a11y-snapshot-state .* label="inspect=0 captured=[1-9][0-9]* slider=36"' ||
    fail "accessibility: opening semantic snapshot lost specimen state"
printf 'showcase accessibility: builders, snapshot queries, actions, UTF-8 ranges and enum gallery PASS\n'
