# shellcheck shell=sh
# The real field and touch recognizer drive the page; state receipts expose
# committed bytes separately from transient preedit and undo position.
input_page=$(page_of INPUT)
f=$out/x-input-edit.txt
show x-input-edit --size 1180x1200 --page "$input_page" \
    --click input:0 --key ctrl+a --text abc --receipt \
    --click input:7 --receipt --click input:8 --receipt \
    --click input:6 --click input:3 --click input:4 --receipt \
    --click input:5 --receipt --click input:9 --click input:10 \
    --click input:11 --receipt --click input:13 --receipt \
    --click input:11 --click input:12 --receipt || fail "INPUT editing stream refused"
receipt_has "$f" 1 'EMIT n=0 event=input-state value=length=3 caret=3 anchor=3 preedit=0 undo=1 redo=0 ' &&
receipt_has "$f" 2 'EMIT n=0 event=input-state value=length=222 .* undo=0 redo=1 ' &&
receipt_has "$f" 3 'EMIT n=0 event=input-state value=length=3 .* undo=1 redo=0 ' &&
receipt_has "$f" 4 'EMIT n=0 event=input-state value=length=0 .* clip=3 rc=0$' &&
receipt_has "$f" 5 'EMIT n=0 event=input-state value=length=3 .* clip=3 rc=0$' &&
receipt_has "$f" 6 'EMIT n=0 event=input-state value=length=3 .* preedit=9 ' &&
receipt_has "$f" 7 'EMIT n=0 event=input-state value=length=3 .* preedit=0 ' &&
receipt_has "$f" 8 'EMIT n=0 event=input-state value=length=9 caret=9 anchor=9 preedit=0 undo=4 redo=0 ' ||
    fail "INPUT undo/redo, clipboard or composition changed the wrong committed span"
for symbol in COPY CUT PASTE SELECT_ALL UNDO REDO; do
    grep -q "^rmgui-showcase: EXHIBIT name=RMGUI_FIELD_COMMAND_$symbol pages=" "$f" ||
        fail "INPUT did not exercise $symbol"
done

f=$out/x-input-clicks.txt
show x-input-clicks --size 1180x1200 --page "$input_page" \
    --click input:0 --key ctrl+a --text 'one two' \
    --click input:16 --click input:0 --receipt \
    --click input:16 --click input:0 --receipt \
    --click input:15 --click input:14 \
    --click input:22 --click input:23 --click input:24 --click input:25 --receipt ||
    fail "INPUT click/modifier/shortcut simulator refused"
receipt_has "$f" 1 'EMIT n=0 event=input-state value=length=7 caret=7 anchor=4 ' &&
receipt_has "$f" 2 'EMIT n=0 event=input-state value=length=7 caret=7 anchor=0 ' ||
    fail "INPUT double/triple click did not select word/paragraph"
for symbol in RMGUI_INPUT_KIND_AUX_PRESS RMGUI_INPUT_KIND_AUX_RELEASE RMGUI_INPUT_KEY_CHAR \
    RMGUI_INPUT_MOD_SHIFT RMGUI_INPUT_MOD_CTRL RMGUI_INPUT_MOD_ALT RMGUI_INPUT_MOD_META; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
        fail "INPUT did not demonstrate $symbol"
done

f=$out/x-input-gestures.txt
show x-input-gestures --size 1180x1200 --page "$input_page" \
    --pointer input:2 --press --release --advance 100 --press --release \
    --advance 500 --press --advance 550 --release \
    --press --pointer @20,0 --pointer @20,0 --release \
    --click input:17 --pointer input:2 --press --pointer @40,20 --pointer @20,10 --release \
    --pointer input:2 --press --key escape --release --receipt || fail "INPUT gesture stream refused"
for symbol in TAP DOUBLE_TAP LONG_PRESS PAN_BEGIN PAN_UPDATE PAN_END \
    PINCH_BEGIN PINCH_UPDATE PINCH_END CANCEL; do
    grep -q "^rmgui-showcase: EXHIBIT name=RMGUI_GESTURE_$symbol pages=" "$f" ||
        fail "INPUT gesture stream did not recognize $symbol"
done
for symbol in DOWN MOVE UP CANCEL; do
    grep -q "^rmgui-showcase: EXHIBIT name=RMGUI_INPUT_KIND_TOUCH_$symbol pages=" "$f" ||
        fail "INPUT gesture stream did not feed TOUCH_$symbol"
done
receipt_has "$f" 1 'EMIT n=0 event=input-gesture value=flags=512 contacts=1 pan=40,30 zoom=250 rotation=-?[0-9]+$' ||
    fail "INPUT cancellation or pinch/pan geometry changed"

f=$out/x-input-rotation.txt
show x-input-rotation --size 1180x1200 --page "$input_page" \
    --click input-pinch --click input-alt --pointer input-pad --press --pointer @0,40 --receipt ||
    fail "INPUT simulated pinch rotation refused"
receipt_has "$f" 1 'EMIT .*event=input-gesture value=.*rotation=[1-9][0-9]*$' ||
    fail "INPUT Alt-pinch did not rotate the visible contacts"

# The actual editor binds the public uint16_t-safe ceiling, not a 64-byte demo.
f=$out/x-input-capacity.txt
show x-input-capacity --size 1280x1200 --page "$input_page" \
    --click input:20 --receipt --click input:21 --receipt \
    --click input:0 --key end --key backspace --text Z --receipt ||
    fail "INPUT full-capacity editor refused"
receipt_has "$f" 1 'EMIT n=0 event=input-state value=length=65534 caret=65534 anchor=65534 ' &&
receipt_has "$f" 2 'EMIT n=0 event=input-state value=length=65534 .* rc=-1$' &&
receipt_has "$f" 3 'EMIT n=0 event=input-state value=length=65534 caret=65534 anchor=65534 ' ||
    fail "INPUT capacity, transactional paste refusal or editing the large sample changed"
printf 'showcase INPUT: editing, clipboard, composition, clicks, modifiers and all gesture transitions PASS\n'
