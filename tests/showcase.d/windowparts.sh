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

# Global pairing moves only caption controls; the explicit desktop selector
# still wins and none returns the exact original controls and frame. The
# selector exists on the WINDOW page only: the Desktop Environment shell follows the
# active skin and is covered by the shell receipts in skin_styles.
for page in "$(page_of WINDOW)"; do
    who=notes
    show windowparts-global-pairing --page "$page" --skin none --click desk-legacy --receipt \
        --skin experience --receipt --skin lion --receipt \
        --click desk-experience --receipt \
        --skin experience --click desk-lion --receipt \
        --skin none --click desk-legacy --receipt ||
        fail "windowparts: global pairing page$page did not run"
    f=$out/windowparts-global-pairing.txt
    for n in 1 2 3 6; do
        [ "$(wp "$f" "$n" desktop demo)" = LEGACY ] ||
            fail "windowparts: global style changed the explicit LEGACY selector"
    done
    [ "$(wp "$f" 4 desktop demo)" = EXPERIENCE ] &&
        [ "$(wp "$f" 5 desktop demo)" = LION ] ||
        fail "windowparts: explicit nonlegacy selector did not override global style"
    for n in 2 3 4 5 6; do
        [ "$(wp "$f" "$n" "$who" frame)" = "$(wp "$f" 1 "$who" frame)" ] ||
            fail "windowparts: pairing changed page$page $who frame"
    done
    for n in 2 4; do
        frame=$(wp "$f" "$n" "$who" frame)
        close=$(wp "$f" "$n" "$who" close)
        minimize=$(wp "$f" "$n" "$who" minimize)
        awk -v f="$frame" -v c="$close" -v m="$minimize" 'BEGIN {
            split(f,a,","); split(c,b,","); split(m,d,",")
            exit !(b[1] > a[1]+a[3]/2 && d[1] > a[1]+a[3]/2 && b[1] > d[1])
        }' || fail "windowparts: Experience controls are not right-side close-before-minimize"
    done
    for n in 3 5; do
        frame=$(wp "$f" "$n" "$who" frame)
        close=$(wp "$f" "$n" "$who" close)
        minimize=$(wp "$f" "$n" "$who" minimize)
        awk -v f="$frame" -v c="$close" -v m="$minimize" 'BEGIN {
            split(f,a,","); split(c,b,","); split(m,d,",")
            exit !(b[1] < a[1]+a[3]/2 && d[1] < a[1]+a[3]/2 && b[1] < d[1])
        }' || fail "windowparts: Lion controls are not left-side close-before-minimize"
        title=$(wp "$f" "$n" "$who" title)
        maximize=$(wp "$f" "$n" "$who" maximize)
        awk -v f="$frame" -v t="$title" -v c="$close" -v m="$minimize" -v z="$maximize" 'BEGIN {
            split(f,a,","); split(t,tb,","); split(c,b,","); split(m,d,","); split(z,e,",")
            strip=tb[2]+tb[4]-a[2]
            if (strip != 24 || b[1]-a[1] != 8 || d[1]-b[1]-b[3] != 7 ||
                e[1]-d[1]-d[3] != 7) exit 1
            for (i=1; i<=3; ++i) {
                r=i==1?c:i==2?m:z; split(r,p,",")
                offset=2*(p[2]-a[2])+p[4]-strip
                if (p[3] != 14 || p[4] != 14 || offset < -1 || offset > 1) exit 1
            }
        }' || fail "windowparts: Lion caption strip, centring, diameter, gap or margin violates the chrome contract"
    done
    for key in close minimize maximize; do
        [ "$(wp "$f" 1 "$who" "$key")" = "$(wp "$f" 6 "$who" "$key")" ] ||
            fail "windowparts: none did not restore exact $key geometry on page$page"
    done
done
