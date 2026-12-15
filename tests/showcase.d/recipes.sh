# shellcheck shell=sh
recipes_page=$(page_of Recipes)
f=$out/x-recipes.txt
show x-recipes --damage-check --page "$recipes_page" --receipt \
    --click recipes-colour --click recipes-radius --click recipes-shadow \
    --click recipes-border --click recipes-state-cycle --receipt \
    --click recipes-gradient --receipt --click recipes-gradient --receipt \
    --click recipes-gradient --receipt || fail "recipes: live editing refused"
receipt_has "$f" 1 'HOT hotspot=recipes-state .*parity=0 diff=0 .*rc=0 pack=0' &&
receipt_has "$f" 2 'HOT hotspot=recipes-state .*parity=0 diff=0 colour=1 radius=16 shadow=0 gradient=0 border=3 state=1 ' &&
receipt_has "$f" 3 'HOT hotspot=recipes-state .*parity=0 diff=0 .*gradient=1 ' &&
receipt_has "$f" 4 'HOT hotspot=recipes-state .*parity=0 diff=0 .*gradient=2 ' &&
receipt_has "$f" 5 'HOT hotspot=recipes-state .*parity=0 diff=0 .*gradient=3 ' || fail "recipes: parameters or CPU/record parity changed"
set -- --page "$recipes_page" --receipt
recipes_i=0
while [ "$recipes_i" -lt 12 ]; do
    set -- "$@" --click recipes-operation --receipt
    recipes_i=$((recipes_i + 1))
done
show x-recipes-operations "$@" || fail "recipes: primitive cycle refused"
for recipes_symbol in FILL STROKE GLOW LINEAR RADIAL CONIC IMAGE NINE_PATCH TILE CONTOURS INK TILE_PREMUL; do
    grep -q "EXHIBIT name=RMGUI_RECIPE_$recipes_symbol pages=" "$out/x-recipes-operations.txt" || fail "recipes: no primitive $recipes_symbol"
done
for recipes_api in rmgui_recipe_paint_to rmgui_style_ext_bind_recipes rmgui_style_resolve_recipes rmgui_skin_recipe \
    rmgui_skin_builtin_sheets rmgui_skin_pack_encode_sheets_kdl rmgui_skin_pack_load rmgui_skin_pack_style \
    rmgui_skin_pack_binding rmgui_skin_pack_declarations rmgui_skin_pack_sheets rmgui_skin_pack_destroy \
    RMGUI_SKIN_MAX_SHEETS; do
    grep -q "EXHIBIT name=$recipes_api pages=" "$f" || fail "recipes: no API $recipes_api"
done
show x-recipes-skins --page "$recipes_page" --click recipes-skin --receipt \
    --click recipes-skin --receipt --click recipes-skin --receipt \
    --click recipes-skin --receipt --click recipes-skin --receipt || fail "recipes: builtin recipe cycle refused"
recipes_i=1
while [ "$recipes_i" -le 5 ]; do
    receipt_has "$out/x-recipes-skins.txt" "$recipes_i" 'HOT hotspot=recipes-state .*parity=0 diff=0 .*rc=0 pack=0' || fail "recipes: builtin recipe or skin pack pixels changed"
    recipes_i=$((recipes_i + 1))
done
printf 'showcase recipes: registered classes, live parameters, primitives, CPU/record, builtin and skin pack parity PASS\n'
