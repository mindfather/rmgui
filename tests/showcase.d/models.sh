# shellcheck shell=sh
# A nonvirtual implementation visits a million rows; identity-by-index loses
# the selected ID after a front insertion. These receipts distinguish both.
models_page=$(page_of Models)
[ -n "$models_page" ] || fail "models: no Models page"
f=$out/x-models-list.txt
show x-models-list --damage-check --size 1280x800 --page "$models_page" \
    --click models-list --click models-end --receipt \
    --click models-insert --receipt --click models-remove --receipt \
    --click models-view --key home --key shift+down --receipt \
    --key ctrl+down --text 97 --receipt \
    --key enter --receipt \
    --pointer models-view --press --pointer '@10,10' --receipt --release ||
    fail "models: virtual list input refused"
receipt_has "$f" 1 'HOT hotspot=models-state .*mode=1 rows=1000000 first=9999[0-9]+ end=1000000 selected=1 focus=1999999 ' &&
receipt_has "$f" 2 'HOT hotspot=models-state .* rows=1000001 .* focus=1999999 mutations=1 ' &&
receipt_has "$f" 3 'HOT hotspot=models-state .* rows=1000000 .* focus=1999999 mutations=2 ' &&
receipt_has "$f" 4 'HOT hotspot=models-state .* selected=2 focus=1000001 ' &&
receipt_has "$f" 5 'HOT hotspot=models-state .* selected=1 focus=1000097 ' &&
receipt_has "$f" 6 'HOT hotspot=models-state .* log=RMGUI_MODEL_EVENT_ACTIVATE:' &&
receipt_has "$f" 7 'HOT hotspot=models-state .* log=RMGUI_MODEL_EVENT_DRAG:' ||
    fail "models: range, identity, selection, matcher or drag changed"

f=$out/x-models-tree-keys.txt
show x-models-tree-keys --damage-check --size 1280x800 --page "$models_page" \
    --click models-view --key home --key right --receipt --key left --receipt ||
    fail "models: keyboard tree navigation refused"
receipt_has "$f" 1 'HOT hotspot=models-state .* rows=1199 .* focus=0 ' &&
receipt_has "$f" 2 'HOT hotspot=models-state .* rows=200 .* focus=0 ' ||
    fail "models: Right/Left did not expand/collapse the focused root"

f=$out/x-models-tree.txt
show x-models-tree --damage-check --size 1280x800 --page "$models_page" \
    --click models-lazy --click models-expand --receipt \
    --click models-lazy --click models-expand --receipt \
    --click models-collapse --receipt \
    --click models-perform --click models-action --click models-perform \
    --click models-action --click models-perform --receipt \
    --click models-action --click models-perform --receipt \
    --click models-action --click models-perform --receipt ||
    fail "models: lazy tree/action input refused"
receipt_has "$f" 1 'HOT hotspot=models-state .* rows=200 .* lazy=1 .* rc=-1 ' &&
receipt_has "$f" 2 'HOT hotspot=models-state .* rows=200000 .* lazy=0 .* rc=0 ' &&
receipt_has "$f" 3 'HOT hotspot=models-state .* rows=200 .* rc=0 ' &&
receipt_has "$f" 4 'HOT hotspot=models-state .* rows=1199 .* a11y=3 .* RMGUI_A11Y_ACTION_EXPAND .*rc=0' &&
receipt_has "$f" 5 'HOT hotspot=models-state .* rows=200 .* a11y=4 .* RMGUI_A11Y_ACTION_COLLAPSE .*rc=0' &&
receipt_has "$f" 6 'HOT hotspot=models-state .* a11y=5 .* RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW .*rc=0' ||
    fail "models: lazy refusal, expand/collapse or accessibility actions changed"

f=$out/x-models-table.txt
show x-models-table --damage-check --size 1280x800 --page "$models_page" \
    --click models-table --click models-header0 --click models-header0 --receipt \
    --drag models-resize '@200,0' --receipt \
    --drag models-resize '@-300,0' --receipt \
    --drag models-header0 models-header1 --receipt \
    --click models-frozen --pointer models-view --wheel 4,0 --click models-perform --receipt ||
    fail "models: table input refused"
receipt_has "$f" 1 'HOT hotspot=models-state .*mode=2 rows=100000 .* log=RMGUI_MODEL_EVENT_SORT:' &&
receipt_has "$f" 2 'HOT hotspot=models-state .* width=360 order=0,1 ' &&
receipt_has "$f" 3 'HOT hotspot=models-state .* width=64 order=0,1 ' &&
receipt_has "$f" 4 'HOT hotspot=models-state .* order=1,0 .*log=RMGUI_MODEL_EVENT_REORDER:' &&
receipt_has "$f" 5 'HOT hotspot=models-state .* frozen=0 .* a11y=1 ' ||
    fail "models: table sort, min/max resize, reorder or frozen column changed"

set -- --size 1280x800 --page "$models_page" --click models-list --click models-perform --receipt
models_i=0
while [ "$models_i" -lt 6 ]; do
    set -- "$@" --click models-mark --receipt
    models_i=$((models_i + 1))
done
models_i=0
while [ "$models_i" -lt 4 ]; do
    set -- "$@" --click models-selection --receipt
    models_i=$((models_i + 1))
done
show x-models-fields "$@" || fail "models: field marks or selection modes refused"
for models_symbol in RMGUI_MODEL_SELECT_NONE RMGUI_MODEL_SELECT_SINGLE RMGUI_MODEL_SELECT_MULTI \
    RMGUI_MODEL_SELECT_EXTENDED RMGUI_MODEL_TEXT RMGUI_MODEL_ICON RMGUI_MODEL_STATE \
    RMGUI_MODEL_DEPTH RMGUI_MODEL_HEIGHT RMGUI_MODEL_ALL_FIELDS; do
    grep -q "EXHIBIT name=$models_symbol pages=" "$out/x-models-fields.txt" ||
        fail "models: no visible field/mode $models_symbol"
done
for models_function in rmgui_model_init rmgui_model_rows_inserted rmgui_model_rows_removed \
    rmgui_model_rows_changed rmgui_model_rows_moved rmgui_model_view_init rmgui_model_visible \
    rmgui_model_row_rect rmgui_model_hit rmgui_model_sync rmgui_model_select \
    rmgui_model_is_selected rmgui_model_scroll_into_view rmgui_model_input rmgui_model_style \
    rmgui_list_view_paint_to rmgui_list_view_cell_to rmgui_tree_init rmgui_tree_expand \
    rmgui_tree_expand_all rmgui_tree_input rmgui_tree_paint_to rmgui_table_init \
    rmgui_table_resize rmgui_table_input rmgui_table_paint_to rmgui_a11y_from_list_view \
    rmgui_a11y_from_tree rmgui_a11y_from_table; do
    grep -q "EXHIBIT name=$models_function pages=" "$out"/x-models-*.txt ||
        fail "models: no exercised public API $models_function"
done
printf 'showcase models: million-row windows, stable identity, selection, lazy tree, table and a11y PASS\n'
