# shellcheck shell=sh
# Sourced by showcase.sh; inspect actual catalog and retained host state.
wp() {
    awk -v n="$2" -v who="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "DESK" &&
            ($3 == "window=" who || (who == "desktop" && $3 ~ /^desktop=/)) {
            for (i = 3; i <= NF; ++i)
                if (index($i,key "=") == 1) { print substr($i,length(key)+2); exit }
        }' "$1"
}
f=$out/windowparts-cycle.txt
show windowparts-cycle --page 6 --click desk-experience --receipt \
    --click desk-maximize-notes --receipt --click desk-minimize-notes --receipt \
    --click desk-task-notes --receipt --click desk-restore-notes --receipt ||
    fail 'windowparts: maximize/minimize/taskbar/restore did not run'
[ "$(wp "$f" 1 desktop demo)" = EXPERIENCE ] &&
    [ "$(wp "$f" 2 notes maximized)" = 1 ] &&
    [ "$(wp "$f" 2 notes frame)" = "$(wp "$f" 2 desktop area)" ] &&
    [ "$(wp "$f" 3 notes state)" = minimized ] &&
    [ "$(wp "$f" 3 notes maximized)" = 1 ] &&
    [ "$(wp "$f" 4 notes state)" = open ] &&
    [ "$(wp "$f" 4 notes maximized)" = 1 ] &&
    [ "$(wp "$f" 5 notes maximized)" = 0 ] &&
    [ "$(wp "$f" 5 notes frame)" = "$(wp "$f" 1 notes frame)" ] ||
    fail 'windowparts: maximize state or saved normal rectangle was lost'

f=$out/windowparts-dpi.txt
show windowparts-dpi --page 6 --click desk-experience --click desk-maximize-notes --receipt \
    --resize 2360x1520@200 --receipt --click desk-restore-notes --receipt ||
    fail 'windowparts: maximized DPI change did not run'
[ "$(wp "$f" 1 notes restore)" = "$(wp "$f" 2 notes restore)" ] &&
    [ "$(wp "$f" 2 notes frame)" = "$(wp "$f" 2 desktop area)" ] &&
    [ "$(wp "$f" 3 notes maximized)" = 0 ] ||
    fail 'windowparts: DPI change overwrote logical restore geometry'

f=$out/windowparts-key.txt
show windowparts-key --page 6 --click desk-lion --click desk-title-notes \
    --key enter --receipt --key space --receipt ||
    fail 'windowparts: caption keyboard activation did not run'
[ "$(wp "$f" 1 desktop demo)" = LION ] &&
    [ "$(wp "$f" 1 notes maximized)" = 1 ] &&
    [ "$(wp "$f" 2 notes maximized)" = 0 ] &&
    [ "$(wp "$f" 2 mail inactive)" = 1 ] &&
    [ "$(wp "$f" 2 notes shadow_bounds)" != 0,0,0,0 ] ||
    fail 'windowparts: Enter/Space did not share maximize/restore activation'
receipt_has "$f" 1 '^rmgui-showcase: INPUT event=KEY key=ENTER .*result=ACTION' &&
    receipt_has "$f" 2 '^rmgui-showcase: INPUT event=KEY key=SPACE .*result=ACTION' ||
    fail 'windowparts: keyboard receipts do not report frame activation'

f=$out/windowparts-disabled.txt
show windowparts-disabled --page 6 --click desk-experience --pointer desk-maximize-clock --press --receipt --release ||
    fail 'windowparts: disabled maximize specimen did not run'
[ "$(wp "$f" 1 clock maximized)" = 0 ] &&
    receipt_has "$f" 1 '^rmgui-showcase: INPUT .*result=REFUSED' ||
    fail 'windowparts: nonresizable maximize acted instead of refusing'

f=$out/windowparts-reopen.txt
show windowparts-reopen --page 6 --click desk-experience --click desk-maximize-notes \
    --click desk-close-notes --receipt --click desk-start --receipt ||
    fail 'windowparts: maximized close/reopen did not run'
[ "$(wp "$f" 1 notes state)" = closed ] &&
    [ "$(wp "$f" 2 notes state)" = open ] &&
    [ "$(wp "$f" 2 notes maximized)" = 0 ] ||
    fail 'windowparts: reopening did not reset maximized state'
printf 'windowparts: layouts, maximize/restore, logical restore DPI, inactive and keyboard PASS\n'
