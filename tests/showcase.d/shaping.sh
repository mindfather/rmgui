# shellcheck shell=sh
# Real glyph painting, bidi data and caller-owned cluster carets.
shaping_page=$(page_of SHAPING)
f=$out/x-shaping-directions.txt
show x-shaping-directions --size 1180x1000 --page "$shaping_page" \
    --click shaping-rtl --click shaping-brackets --receipt \
    --click shaping-ltr --receipt --click shaping-auto --receipt \
    --click shaping-logical --click shaping-right --receipt \
    --click shaping-visual --click shaping-left --receipt \
    --click shaping-caret-auto --click shaping-right --receipt || fail "SHAPING direction/policy controls refused"
receipt_has "$f" 1 'EMIT n=0 event=shaping value=direction=RTL .*rc=0$' &&
receipt_has "$f" 1 'event=shaping-bidi value=.*mirrors=[1-9][0-9]* .*rc=0$' &&
receipt_has "$f" 2 'EMIT n=0 event=shaping value=direction=LTR .*rc=0$' &&
receipt_has "$f" 3 'EMIT n=0 event=shaping value=direction=AUTO .*rc=0$' &&
receipt_has "$f" 3 'event=shaping-bidi value=.*mirrors=[1-9][0-9]* .*rc=0$' &&
receipt_has "$f" 4 'EMIT n=0 event=shaping value=.*policy=LOGICAL .*rc=0$' &&
receipt_has "$f" 5 'EMIT n=0 event=shaping value=.*policy=VISUAL .*rc=0$' &&
receipt_has "$f" 6 'EMIT n=0 event=shaping value=.*policy=AUTO .*rc=0$' ||
    fail "SHAPING bidi direction, bracket mirroring or arrow policy changed"
for symbol in RMGUI_BIDI_LTR RMGUI_BIDI_RTL RMGUI_BIDI_AUTO \
    RMGUI_TEXT_CARET_LOGICAL RMGUI_TEXT_CARET_VISUAL RMGUI_TEXT_CARET_AUTO \
    RMGUI_SHAPER_LTR RMGUI_SHAPER_RTL; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" || fail "SHAPING did not demonstrate $symbol"
done

f=$out/x-shaping-clusters.txt
show x-shaping-clusters --size 1180x1000 --page "$shaping_page" \
    --click shaping-probe --receipt \
    --click shaping-ligature --receipt --click shaping-ligature --receipt \
    --click shaping-hit-fi --key home --key shift+right --receipt \
    --click shaping-select --receipt \
    --click shaping-left --click shaping-right --receipt \
    --pointer shaping-hit-fi --press --pointer @60,0 --release --receipt || fail "SHAPING cluster controls refused"
receipt_has "$f" 1 'event=shaping-range value=caret=7 anchor=6 .*rects=1 snap=1 .*rc=0$' &&
receipt_has "$f" 2 'event=shaping value=.*custom=0 rc=0$' &&
receipt_has "$f" 2 'event=shaping-range value=.*snap=0 .*rc=0$' &&
receipt_has "$f" 3 'event=shaping value=.*custom=1 rc=0$' &&
receipt_has "$f" 3 'event=shaping-range value=.*snap=1 .*rc=0$' &&
receipt_has "$f" 4 'event=shaping-range value=caret=1 anchor=0 .*rects=1 snap=1 hits=[1-9][0-9]* rc=0$' &&
receipt_has "$f" 5 'event=shaping-range value=.*anchor=0 .*rects=[1-9][0-9]* snap=1 .*rc=0$' &&
receipt_has "$f" 6 'event=shaping-range value=.*snap=1 .*rc=0$' &&
receipt_has "$f" 7 'event=shaping-range value=.*rects=[1-9][0-9]* snap=1 hits=[1-9][0-9]* rc=0$' ||
    fail "SHAPING hit-to-caret, drag selection or fi interior snapping changed"
for symbol in rmgui_text_caret rmgui_text_hit rmgui_text_move rmgui_text_selection \
    rmgui_a11y_text_selection rmgui_a11y_text_offset RMGUI_TEXT_AFFINITY_AFTER RMGUI_TEXT_AFFINITY_BEFORE; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" || fail "SHAPING did not demonstrate $symbol"
done

f=$out/x-shaping-fallback.txt
show x-shaping-fallback --size 1180x1000 --page "$shaping_page" \
    --click shaping-fallback --receipt --click shaping-fallback --receipt \
    --click shaping-fallback --receipt --click shaping-reset --receipt || fail "SHAPING fallback controls refused"
receipt_has "$f" 1 'event=shaping value=.*fallback=1 custom=1 rc=0$' &&
receipt_has "$f" 1 'event=shaping-bidi value=.*resolver=1 rc=0$' &&
receipt_has "$f" 2 'event=shaping value=.*fallback=2 custom=1 rc=0$' &&
receipt_has "$f" 3 'event=shaping value=.*fallback=0 custom=1 rc=0$' &&
receipt_has "$f" 4 'event=shaping value=direction=AUTO policy=AUTO fallback=0 custom=1 rc=0$' &&
receipt_has "$f" 4 'event=shaping-range value=caret=0 anchor=0 .*snap=1 .*rc=0$' ||
    fail "SHAPING ordered/resolver/off fallback or reset changed"
for symbol in rmgui_font_covers rmgui_bidi_resolve rmgui_bidi_reorder rmgui_bidi_mirror \
    rmgui_fallback_resolve rmgui_shaper_simple rmgui_shaper_shape rmgui_text_shape \
    rmgui_text_shape_prepare_to rmgui_text_shape_draw_to; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" || fail "SHAPING did not demonstrate $symbol"
done
printf 'showcase SHAPING: bidi, mirroring, rendered fallback, carets, selection and fi clusters PASS\n'
