# shellcheck shell=sh
# The two editors commit one sheet and one caller-owned runtime class.
style_page=$(page_of 'Style config')
f=$out/x-style-config.txt
show x-style-config --size 1180x1200 --page "$style_page" \
    --click style-accent --click style-apply-kdl --receipt \
    --click style-apply-json --receipt \
    --pointer style-badge --press --receipt --release \
    --click style-badge-overlay --click style-user-scheme --receipt ||
    fail "style config editor, runtime class or user scheme refused"
receipt_has "$f" 1 'EMIT .*event=style-config value=KDL applied: same snapshot, 379 schema rows, badge class 12$' &&
receipt_has "$f" 2 'EMIT .*event=style-config value=JSON applied: same snapshot, 379 schema rows, badge class 12$' &&
receipt_has "$f" 3 'EMIT .*event=style-badge value=hover=1 pressed=1$' &&
receipt_has "$f" 4 'EMIT .*event=style-config value=User scheme: eleven role colours and syntax, authored at runtime through JSON$' ||
    fail "style config did not commit both encodings or drive badge state overlays"
for symbol in rmgui_style_schema_find rmgui_style_schema_path rmgui_style_value_get \
    rmgui_style_value_set rmgui_style_walk rmgui_style_ext_init rmgui_style_ext_register \
    rmgui_style_ext_copy rmgui_style_ext_class rmgui_style_ext_find rmgui_style_ext_property \
    rmgui_style_ext_find_property rmgui_style_ext_set rmgui_style_ext_unset \
    rmgui_style_ext_check_author rmgui_style_ext_author rmgui_style_ext_walk \
    rmgui_style_resolve_class rmgui_style_ext_get rmgui_style_ext_get_name \
    rmgui_style_decode_with_ext_kdl rmgui_style_encode_with_ext_kdl \
    rmgui_style_decode_json rmgui_style_encode_json rmgui_style_palette_decode_json \
    rmgui_style_palette_encode_json rmgui_style_decode_with_palette_json \
    rmgui_style_encode_with_palette_json rmgui_style_decode_with_ext_json \
    rmgui_style_encode_with_ext_json; do
    grep -q "^rmgui-showcase: EXHIBIT name=$symbol pages=" "$f" ||
        fail "style config did not exercise $symbol"
done
f=$out/x-style-json-error.txt
show x-style-json-error --size 1180x1200 --page "$style_page" \
    --click style-json --key ctrl+a --text '{"schema":3,"spacing":{"md":999}}' \
    --click style-apply-json --receipt || fail "style config malformed JSON interaction refused"
receipt_has "$f" 1 'EMIT .*event=style-config value=line 1, column [0-9]+: invalid style value or range$' ||
    fail "style config did not display precise JSON diagnostics"

# Author actual extension values in both languages; the badge must paint them,
# and the next export must retain the committed runtime class.
f=$out/x-style-badge-author.txt
show x-style-badge-author --size 1280x1200 --page "$style_page" \
    --click style-json --key ctrl+a \
    --text '{"schema":3,"classes":{"badge":{"values":{"count":42,"padding":18,"shape":"square"}}}}' \
    --click style-apply-json --receipt \
    --click style-kdl --key ctrl+a --text 'schema 3; class "badge" { count 23; padding 9; shape "round"; }' \
    --click style-apply-kdl --receipt ||
    fail "style config runtime class authoring refused"
receipt_has "$f" 1 'HOT hotspot=style-badge .* label="count=42 padding=18 shape=square gap=[0-9]+"' &&
receipt_has "$f" 2 'HOT hotspot=style-badge .* label="count=23 padding=9 shape=round gap=[0-9]+"' ||
    fail "style config discarded authored runtime badge properties"

# The two front ends receive the selected per-call budget and must refuse
# without installing either a new snapshot or new runtime properties.
f=$out/x-style-budget.txt
show x-style-budget --size 1280x1200 --page "$style_page" \
    --click style-budget --click style-apply-kdl --receipt \
    --click style-apply-json --receipt \
    --click style-budget --click style-apply-json --receipt ||
    fail "style config decode budget interaction refused"
receipt_has "$f" 1 'HOT hotspot=style-budget .*label="max_bytes=64 rc=-1 generation=1"' &&
receipt_has "$f" 2 'HOT hotspot=style-budget .*label="max_bytes=64 rc=-1 generation=1"' &&
receipt_has "$f" 3 'HOT hotspot=style-budget .*label="max_bytes=65534 rc=0 generation=2"' ||
    fail "style config budget did not preserve the live snapshot or recover"
printf 'showcase Style config: two editable front ends, diagnostics, user scheme and runtime badge PASS\n'
