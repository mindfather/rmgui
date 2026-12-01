# shellcheck shell=sh
# May be sourced by showcase.sh or run as: sh widgets.sh HOST OUT.
if ! command -v show >/dev/null 2>&1; then
    [ "$#" -eq 2 ] || { echo "usage: widgets.sh HOST OUT" >&2; exit 2; }
    widgets_host=$1
    out=$2
    mkdir -p "$out"
    fail() { echo "widgets: FAIL ($*)" >&2; exit 1; }
    show() { widgets_name=$1; shift; "$widgets_host" "$@" --exhibits > "$out/$widgets_name.txt"; }
    "$widgets_host" --receipt > "$out/widgets-boot.txt"
    page_of() { awk -v name="$1" '$2=="PAGE" { label=$0; sub(/^.* label=/,"",label); sub(/ active=.*$/,"",label); if(label==name){split($3,n,"=");print n[2];exit} }' "$out/widgets-boot.txt"; }
fi
widgets_page=$(page_of Widgets)
[ -n "$widgets_page" ] || fail 'Widgets page absent'
show x-widgets-combo --size 1600x2200 --page "$widgets_page" \
    --click widgets-combo --key ctrl+a --text 'Quest 12' --key down --key enter --receipt \
    --click widgets-combo --key ctrl+a --text 'discard me' --key escape --receipt \
    --click widgets-button:5 --click widgets-combo --key ctrl+a --text '234' --key escape \
    --click widgets-button:4 --click widgets-combo --key ctrl+a --text 'not listed' --key enter --receipt \
    --key escape --click widgets-button:4 --click widgets-combo --key ctrl+a --text 'Player quest' --key enter \
    --click widgets-button:6 --click widgets-button:6 --click widgets-button:7 --receipt || fail 'combo stream refused'
grep -q 'HOT hotspot=widgets-state .*matches=1 selected=1201 ' "$out/x-widgets-combo.txt" || fail 'filtered arrow commit did not choose Quest 1201'
grep -q 'target=widgets result=REFUSED' "$out/x-widgets-combo.txt" || fail 'restricted combo accepted unmatched text'
show x-widgets-calendar --size 1600x2200 --page "$widgets_page" \
    --click widgets-date:44 --click widgets-date:42 \
    --click widgets-date:22 --click widgets-date:23 \
    --click widgets-date:46 --click widgets-date:48 --click widgets-date:50 \
    --click widgets-button:8 --click widgets-button:8 --click widgets-button:8 \
    --click widgets-button:9 --click widgets-date:25 --click widgets-button:9 \
    --click widgets-button:16 --receipt || fail 'calendar stream refused'
show x-widgets-colour --size 1600x2200 --page "$widgets_page" \
    --drag widgets-sv @25,20 --drag widgets-hue @0,30 --drag widgets-alpha @0,-20 \
    --click widgets-palette --click widgets-button:10 --click widgets-recent \
    --click widgets-field:0 --key ctrl+a --text '#12345678' --key enter --receipt \
    --click widgets-field:4 --key ctrl+a --text '1200' --key enter \
    --click widgets-eyedropper --click widgets-palette --click widgets-button:15 --receipt || fail 'colour stream refused'
grep -q 'HOT hotspot=widgets-state .*colour=#12345678 ' "$out/x-widgets-colour.txt" || fail 'HEX field did not commit encoded RGBA'
show x-widgets-rich --size 1600x2200 --page "$widgets_page" \
    --click widgets-link --click widgets-button:11 --click widgets-button:12 --receipt \
    --click widgets-button:17 --click widgets-button:18 --click widgets-button:18 --click widgets-button:18 \
    --click widgets-editor --key ctrl+a --text '# Updated help
**Live** *markup* and `mono` with [a link](help).
- A bullet remains selectable.' \
    --click widgets-button:11 --click widgets-button:12 --receipt || fail 'rich text stream refused'
grep -Eq 'HOT hotspot=widgets-state .*link=1 clipboard=[1-9][0-9]* rc=0' "$out/x-widgets-rich.txt" || fail 'link activation or selection copy was inert'
show x-widgets-scroll --size 1280x800 --page "$widgets_page" \
    --pointer widgets-scroll --wheel 10 --click widgets-editor --key ctrl+a \
    --text '# Scrolled help' --receipt || fail 'scrolled markup editor refused'
grep -q 'HOT hotspot=widgets-state .*help=13 map=2 ' "$out/x-widgets-scroll.txt" || fail 'scrolled editor did not map the hidden heading marker and visible text'
show x-widgets-toasts --size 1600x2200 --page "$widgets_page" \
    --click widgets-button:0 --click widgets-button:1 --click widgets-button:2 --click widgets-button:3 \
    --advance 200 --pointer widgets-toast:0 --advance 4000 --receipt \
    --click widgets-close:0 --receipt --leave --advance 4000 --receipt \
    --click widgets-button:13 --click widgets-button:13 --click widgets-button:13 --click widgets-button:13 \
    --click widgets-button:14 --click widgets-button:14 || fail 'toast stream refused'
grep -q 'HOT hotspot=widgets-state .*queue=2 ' "$out/x-widgets-toasts.txt" || fail 'hover did not pause the first toast while the queue waited'
grep -q 'HOT hotspot=widgets-state .*queue=0 ' "$out/x-widgets-toasts.txt" || fail 'toast expiration failed after dismissal/promotion'
set -- --size 1600x2200 --page "$widgets_page"
widgets_i=0
while [ "$widgets_i" -lt 17 ]; do set -- "$@" --click widgets-button:0; widgets_i=$((widgets_i+1)); done
show x-widgets-capacity "$@" --receipt || fail 'queue capacity stream refused'
grep -q 'HOT hotspot=widgets-state .*queue=16 .*rc=-1' "$out/x-widgets-capacity.txt" || fail 'a full queue evicted or overwrote a notification'
show x-widgets-a11y --size 1600x2200 --page "$(page_of Accessibility)" --receipt || fail 'widget semantic records refused'
cat "$out"/x-widgets-*.txt > "$out/widgets-all.txt"
for widgets_symbol in \
    rmgui_field_layout_invalidate \
    rmgui_combo_bind rmgui_combo_filter rmgui_combo_open rmgui_combo_commit rmgui_combo_revert \
    rmgui_combo_suggestion rmgui_combo_input rmgui_combo_paint rmgui_combo_paint_to rmgui_combo_style_register rmgui_a11y_from_combo \
    rmgui_date_valid rmgui_date_days_from_civil rmgui_date_civil_from_days rmgui_date_iso_week \
    rmgui_datepicker_init rmgui_datepicker_cells rmgui_datepicker_layout rmgui_datepicker_select \
    rmgui_datepicker_navigate rmgui_datepicker_zoom rmgui_datepicker_time rmgui_datepicker_input \
    rmgui_datepicker_style_register rmgui_datepicker_paint rmgui_datepicker_paint_to rmgui_a11y_from_datepicker rmgui_datepicker_a11y_action \
    rmgui_colorpicker_rgb_to_hsv rmgui_colorpicker_hsv_to_rgb rmgui_colorpicker_init \
    rmgui_colorpicker_set_rgba rmgui_colorpicker_set_hsva rmgui_colorpicker_remember rmgui_colorpicker_recent rmgui_colorpicker_choose \
    rmgui_colorpicker_bind_fields rmgui_colorpicker_fields_sync rmgui_colorpicker_field_commit rmgui_colorpicker_field_input \
    rmgui_colorpicker_fields_layout rmgui_colorpicker_fields_paint rmgui_colorpicker_fields_paint_to \
    rmgui_colorpicker_style_register rmgui_colorpicker_geometry rmgui_colorpicker_paint rmgui_colorpicker_paint_to rmgui_colorpicker_input \
    rmgui_a11y_from_colorpicker rmgui_colorpicker_accessibility_action \
    rmgui_toast_init rmgui_toast_enqueue rmgui_toast_dismiss rmgui_toast_arrange rmgui_toast_step rmgui_toast_rect \
    rmgui_toast_input rmgui_toast_paint rmgui_toast_paint_to rmgui_toast_style_register rmgui_a11y_from_toast \
    rmgui_richtext_style rmgui_richtext_layout rmgui_richtext_init rmgui_richtext_hit rmgui_richtext_select rmgui_richtext_copy \
    rmgui_richtext_input rmgui_richtext_paint rmgui_richtext_paint_to rmgui_richtext_markdown rmgui_richtext_markdown_mapped rmgui_richtext_markdown_mapped_ex \
    rmgui_a11y_from_richtext rmgui_richtext_a11y_action; do
    grep -q "^rmgui-showcase: EXHIBIT name=$widgets_symbol pages=" "$out/widgets-all.txt" || fail "not visibly demonstrated: $widgets_symbol"
done
printf 'showcase Widgets: filtering, calendar, colour fields, links, markup, notifications and capacity PASS\n'
