# shellcheck shell=sh
# The progress element (rmgui/elements/progress.h) through the PROGRESS page
# (showcase/rmgui_showcase_page_progress.c), sourced by tests/showcase.sh with
# its helpers (show, fail, receipt_has, field_of, page_of) in scope. Each check
# names the wrong implementation it catches.
#
# The page publishes one `progress-bar` hotspot per bar, labelled from
# rmgui_progress_accessibility and the record's phases:
#   bar name=<n> fill=<F> mode=<M> orientation=<O> min= max= now= indeterminate=
#       phase= stripe= reduced= moves=
# plus `progress-animate`, `-reduce`, `-value` and `-maximum` buttons and a
# `progress-readout`. The sheet is read back pixel by pixel with od.

pg_page=$(page_of PROGRESS)
[ -n "$pg_page" ] || fail "progress: no PROGRESS page"

# pg_label <file> <n> <kind> <key>: <key>= in the label of the n-th receipt's
# hotspot of <kind>
pg_label() {
    awk -v n="$2" -v kind="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=" kind &&
            match($0, /label="[^"]*"/) {
            words = split(substr($0, RSTART + 7, RLENGTH - 8), w, " ")
            for (i = 1; i <= words; ++i)
                if (index(w[i], key "=") == 1) { print substr(w[i], length(key) + 2); exit }
        }' "$1"
}
# pg_bar <file> <n> <name> <key>: <key>= of bar <name> in the n-th receipt
pg_bar() {
    awk -v n="$2" -v name="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=progress-bar" &&
            match($0, /label="[^"]*"/) {
            words = split(substr($0, RSTART + 7, RLENGTH - 8), w, " ")
            if (w[2] != "name=" name) next
            for (i = 1; i <= words; ++i)
                if (index(w[i], key "=") == 1) { print substr(w[i], length(key) + 2); exit }
        }' "$1"
}
# pg_rect <file> <n> <name>: x,y,w,h of bar <name> in the n-th receipt
pg_rect() {
    awk -v n="$2" -v name="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=progress-bar" &&
            index($0, "label=\"bar name=" name " ") {
            match($0, / rect=[0-9,-]*/)
            print substr($0, RSTART + 6, RLENGTH - 6); exit
        }' "$1"
}
# pg_expect <file> <n> <name> key=value...: every pair holds for the bar
pg_expect() {
    pg_f=$1 pg_n=$2 pg_name=$3
    shift 3
    for pg_kv in "$@"; do
        [ "$(pg_bar "$pg_f" "$pg_n" "$pg_name" "${pg_kv%%=*}")" = "${pg_kv#*=}" ] || {
            echo "bar $pg_name: wanted $pg_kv, read $(pg_bar "$pg_f" "$pg_n" "$pg_name" "${pg_kv%%=*}")" >&2
            return 1
        }
    done
}
# pg_rgb <raw> <width> <x> <y>: "r,g,b" of one sheet pixel
pg_rgb() {
    od -An -tu1 -j "$((($4 * $2 + $3) * 4))" -N3 "$1" | awk '{ print $1 "," $2 "," $3 }'
}
# pg_role <file> <index> : "r,g,b" of the n-th ROLE line's rgba
pg_role() {
    field_of "$1" ROLE "$2" rgba | cut -d, -f1-3
}
# pg_cell <raw> <width> <h|v> <x> <y> <w> <h> <inset> <L>: "r,g,b" of position
# L along the fill axis of the bar's interior, on its centre line; positions
# count from the leading edge (left; bottom when vertical)
pg_cell() {
    if [ "$3" = h ]; then
        pg_rgb "$1" "$2" "$(($4 + $8 + $9))" "$(($5 + $7 / 2))"
    else
        pg_rgb "$1" "$2" "$(($4 + $6 / 2))" "$(($5 + $7 - $8 - 1 - $9))"
    fi
}
# pg_edge <raw> <width> <x,y,w,h> <h|v> <inset> <extent> <fill> <track>: the
# fill covers exactly <extent> positions of the interior from its leading edge
pg_edge() {
    IFS=, read -r pg_x pg_y pg_w pg_h <<EOF
$3
EOF
    if [ "$4" = h ]; then
        pg_len=$((pg_w - 2 * $5))
    else
        pg_len=$((pg_h - 2 * $5))
    fi
    if [ "$6" -gt 0 ]; then
        [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" 0)" = "$7" ] &&
            [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$(($6 - 1))")" = "$7" ] ||
            return 1
    fi
    [ "$6" -ge "$pg_len" ] ||
        [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$6")" = "$8" ]
}
# pg_chunk <raw> <width> <x,y,w,h> <h|v> <inset> <start> <length> <fill> <track>:
# the fill covers exactly [start, start + length) of the interior's centre line
pg_chunk() {
    IFS=, read -r pg_x pg_y pg_w pg_h <<EOF
$3
EOF
    if [ "$4" = h ]; then
        pg_len=$((pg_w - 2 * $5))
    else
        pg_len=$((pg_h - 2 * $5))
    fi
    [ "$6" -eq 0 ] ||
        [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$(($6 - 1))")" = "$9" ] ||
        return 1
    [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$6")" = "$8" ] &&
        [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$(($6 + $7 - 1))")" = "$8" ] ||
        return 1
    [ "$(($6 + $7))" -ge "$pg_len" ] ||
        [ "$(pg_cell "$1" "$2" "$4" "$pg_x" "$pg_y" "$pg_w" "$pg_h" "$5" "$(($6 + $7))")" = "$9" ]
}

# pg_scan <raw> <width> <x,y,w,h>: checksum of the interior's centre line.
# Isolates stripe pixels from the changing live value and its text.
pg_scan() {
    IFS=, read -r pg_sx pg_sy pg_sw pg_sh <<EOF
$3
EOF
    dd if="$1" bs=4 skip="$(((pg_sy + pg_sh / 2) * $2 + pg_sx + 3))" \
        count="$((pg_sw - 6))" 2>/dev/null | cksum
}

# pg-boot: all 25 bars retain their accessibility state and fill/orientation
# coverage. Animate starts on, without changing any initial phases or values.
show pg-boot --page "$pg_page" --receipt --sheet "$out/pg-boot.raw" || fail "progress: boot did not run"
f=$out/pg-boot.txt
[ "$(grep -c '^rmgui-showcase: HOT hotspot=progress-bar ' "$f")" = 25 ] ||
    fail "progress: the page does not publish its 25 bars"
for pg_row in smooth:SMOOTH segmented:SEGMENTED barbershop:BARBERSHOP declared:SMOOTH; do
    pg_tag=${pg_row%%:*} pg_fill=${pg_row#*:}
    for pg_v in 0 50 100; do
        pg_expect "$f" 1 "$pg_tag-h-$pg_v" "fill=$pg_fill" mode=DETERMINATE \
            orientation=HORIZONTAL min=0 max=100 now="$pg_v" indeterminate=0 \
            phase=0 stripe=0 reduced=0 ||
            fail "progress: $pg_tag-h-$pg_v is not a determinate horizontal $pg_fill bar at $pg_v of 100"
    done
    pg_expect "$f" 1 "$pg_tag-h-ind" "fill=$pg_fill" mode=INDETERMINATE \
        orientation=HORIZONTAL min=0 max=100 now=0 indeterminate=1 phase=0 ||
        fail "progress: $pg_tag-h-ind is not an indeterminate horizontal $pg_fill bar"
    pg_expect "$f" 1 "$pg_tag-v-50" "fill=$pg_fill" mode=DETERMINATE orientation=VERTICAL \
        min=0 max=100 now=50 indeterminate=0 ||
        fail "progress: $pg_tag-v-50 is not a determinate vertical $pg_fill bar at 50"
    pg_expect "$f" 1 "$pg_tag-v-ind" "fill=$pg_fill" mode=INDETERMINATE orientation=VERTICAL \
        indeterminate=1 ||
        fail "progress: $pg_tag-v-ind is not an indeterminate vertical $pg_fill bar"
done
pg_expect "$f" 1 live-h mode=DETERMINATE orientation=HORIZONTAL min=0 max=100 now=30 ||
    fail "progress: the live bar does not start at 30 of 100"
[ "$(pg_rect "$f" 1 smooth-h-0 | cut -d, -f3,4)" = 160,16 ] &&
    [ "$(pg_rect "$f" 1 smooth-v-50 | cut -d, -f3,4)" = 16,160 ] ||
    fail "progress: bar sizes are not rmgui_progress_measure's preferred 160x16, swapped when vertical"
receipt_has "$f" 1 '^rmgui-showcase: CLOCK clock=0 wake=1 ' &&
    [ "$(pg_label "$f" 1 progress-readout animate)" = 1 ] &&
    [ "$(pg_label "$f" 1 progress-readout reduced)" = 0 ] &&
    [ "$(pg_label "$f" 1 progress-readout bars)" = 25 ] &&
    [ "$(pg_rect "$f" 1 live-h | cut -d, -f3,4)" = 432,24 ] &&
    [ "$(pg_rect "$f" 1 smooth-h-ind | cut -d, -f3,4)" = 432,10 ] ||
    fail "progress: boot must animate, with a wide loading bar and thin busy track"

# pg-extent: the exact fill extents of the default declaration, read from the
# sheet. The interior of a 160-long bar is 154 (border 1 + padding 2 each
# side); floor(154*50/100) is 77 for the horizontal bar, bottom-up for the
# vertical one, and 0/100 percent fill nothing/everything. Catches an
# endpoint rounding exception, a vertical bar filling downward, and a fill
# painted over the border or padding.
pg_accent=$(pg_role "$f" 10)
pg_track=$(pg_role "$f" 1)
[ -n "$pg_accent" ] && [ -n "$pg_track" ] && [ "$pg_accent" != "$pg_track" ] ||
    fail "progress: the accent and background roles are not distinct"
pg_wide=$(sed -n 's/^rmgui-showcase: target=[a-z]* size=\([0-9]*\)x.*/\1/p' "$f")
for pg_case in smooth-h-0:h:0 smooth-h-50:h:77 smooth-h-100:h:154 smooth-v-50:v:77 \
    live-h:h:127; do
    IFS=: read -r pg_name pg_axis pg_cells <<EOF
$pg_case
EOF
    pg_edge "$out/pg-boot.raw" "$pg_wide" "$(pg_rect "$f" 1 "$pg_name")" "$pg_axis" 3 \
        "$pg_cells" "$pg_accent" "$pg_track" ||
        fail "progress: $pg_name does not fill exactly $pg_cells pixels of its interior"
done

# pg-floor: the wide live bar at 40% fills floor(426*40/100) = 170
# pixels, not the 171 produced by rounding or ceiling.
show pg-value --page "$pg_page" --click progress-value --receipt \
    --sheet "$out/pg-value.raw" || fail "progress: Value did not run"
f=$out/pg-value.txt
pg_expect "$f" 1 live-h now=40 max=100 &&
    [ "$(pg_label "$f" 1 progress-value live)" = 40/100 ] ||
    fail "progress: Value did not move the live bar from 30 to 40 of 100"
pg_edge "$out/pg-value.raw" "$pg_wide" "$(pg_rect "$f" 1 live-h)" h 3 170 "$pg_accent" "$pg_track" ||
    fail "progress: the live bar at 40% does not fill floor(426*40/100) = 170 pixels"

# pg-set: the value walks 40..100 by a tenth of the maximum and wraps to 0
# past it; the maximum alternates 100 and 1000 through rmgui_progress_init,
# keeping the share (40 of 100 is 400 of 1000). Catches a value that exceeds
# its maximum, a maximum change that drops the value, and a refusal path that
# changes the bar.
set -- --page "$pg_page"
pg_i=0
while [ "$pg_i" -lt 8 ]; do
    set -- "$@" --click progress-value --receipt
    pg_i=$((pg_i + 1))
done
set -- "$@" --click progress-maximum --receipt --click progress-value --receipt \
    --click progress-maximum --receipt
show pg-set "$@" || fail "progress: the value and maximum run did not run"
f=$out/pg-set.txt
pg_i=1
for pg_want in 40 50 60 70 80 90 100 0; do
    [ "$(pg_bar "$f" "$pg_i" live-h now)" = "$pg_want" ] &&
        [ "$(pg_bar "$f" "$pg_i" live-h max)" = 100 ] ||
        fail "progress: Value press $pg_i left the live bar at $(pg_bar "$f" "$pg_i" live-h now) of $(pg_bar "$f" "$pg_i" live-h max), not $pg_want of 100"
    pg_i=$((pg_i + 1))
done
[ "$(pg_bar "$f" 9 live-h now)" = 0 ] && [ "$(pg_bar "$f" 9 live-h max)" = 1000 ] &&
    [ "$(pg_bar "$f" 10 live-h now)" = 100 ] && [ "$(pg_bar "$f" 10 live-h max)" = 1000 ] &&
    [ "$(pg_bar "$f" 11 live-h now)" = 10 ] && [ "$(pg_bar "$f" 11 live-h max)" = 100 ] ||
    fail "progress: Maximum did not alternate 100 and 1000 keeping the share of the range"

# pg-animate: default animation advances the library's activity and stripe
# phases independently; the host also advances the determinate live value.
show pg-run --page "$pg_page" --receipt --advance 300 --receipt \
    --sheet "$out/pg-300.raw" --advance 600 --receipt --sheet "$out/pg-900.raw" \
    --advance 400 --receipt || fail "progress: Animate did not run"
f=$out/pg-run.txt
receipt_has "$f" 1 '^rmgui-showcase: CLOCK clock=0 wake=1 ' &&
    [ "$(pg_label "$f" 1 progress-readout animate)" = 1 ] &&
    [ "$(pg_label "$f" 1 progress-readout moving)" = 13 ] ||
    fail "progress: boot did not wake the host for its 13 moving bars"
pg_expect "$f" 2 smooth-h-ind phase=300 stripe=0 &&
    pg_expect "$f" 2 smooth-v-ind phase=300 stripe=0 &&
    pg_expect "$f" 2 barbershop-h-ind phase=300 stripe=300 &&
    pg_expect "$f" 2 barbershop-h-50 phase=0 stripe=300 &&
    pg_expect "$f" 2 barbershop-v-50 phase=0 stripe=300 &&
    pg_expect "$f" 2 smooth-h-50 phase=0 stripe=0 &&
    pg_expect "$f" 2 declared-h-ind phase=300 stripe=0 &&
    pg_expect "$f" 2 live-h phase=0 stripe=0 now=33 ||
    fail "progress: 300 ms did not step each bar by its own phases"
receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=300 wake=1 ' ||
    fail "progress: the page stopped waking while it animates"
pg_expect "$f" 3 smooth-h-ind phase=900 stripe=0 &&
    pg_expect "$f" 3 barbershop-h-ind phase=900 stripe=300 ||
    fail "progress: 900 ms did not step the indeterminate phase to 900 and the stripes to 300"
pg_expect "$f" 4 smooth-h-ind phase=100 stripe=0 &&
    pg_expect "$f" 4 barbershop-h-ind phase=100 stripe=100 &&
    pg_expect "$f" 4 barbershop-h-50 phase=0 stripe=100 ||
    fail "progress: 1300 ms is not 100 modulo the 1200 ms and 600 ms periods"
# The thin busy track's 426-pixel interior has a 106-pixel chunk and 320
# pixels of triangular travel. At 300 and 900 ms its start is 160.
for pg_at in 300:160 900:160; do
    pg_chunk "$out/pg-${pg_at%%:*}.raw" "$pg_wide" "$(pg_rect "$f" 1 smooth-h-ind)" h 3 \
        "${pg_at#*:}" 106 "$pg_accent" "$pg_track" ||
        fail "progress: the indeterminate chunk is not 106 long at ${pg_at#*:} after ${pg_at%%:*} ms"
done

# pg-split: 300 ms at once and 100 + 200 paint the same sheet, and 300 ms is
# not the sheet at rest. Catches a step that depends on its call boundaries
# and an animation that paints nothing new.
show pg-split --page "$pg_page" --advance 100 --advance 200 \
    --sheet "$out/pg-split.raw" || fail "progress: the split run did not run"
cmp -s "$out/pg-300.raw" "$out/pg-split.raw" ||
    fail "progress: +300 ms and +100 +200 ms paint different sheets"
show pg-still --page "$pg_page" --sheet "$out/pg-still.raw" ||
    fail "progress: the still run did not run"
! cmp -s "$out/pg-300.raw" "$out/pg-still.raw" ||
    fail "progress: 300 ms of animation left the sheet unchanged"
# Activity repeats after 1200 ms; the 101-value determinate loop after
# 8080 ms. Their joint period is 121200 ms, not 1200.
show pg-loop --page "$pg_page" --advance 121200 --receipt \
    --sheet "$out/pg-loop.raw" || fail "progress: the loop run did not run"
cmp -s "$out/pg-still.raw" "$out/pg-loop.raw" &&
    pg_expect "$out/pg-loop.txt" 1 live-h now=30 &&
    pg_expect "$out/pg-loop.txt" 1 smooth-h-ind phase=0 &&
    pg_expect "$out/pg-loop.txt" 1 barbershop-h-100 stripe=0 ||
    fail "progress: the joint activity/loading period did not restore the exact sheet bytes"

# A frozen chunk, a half-track sweep and phases without painted stripe
# movement must all fail, independently of the live value changing elsewhere.
show pg-travel --damage-check --page "$pg_page" --receipt --sheet "$out/pg-travel0.raw" \
    --advance 150 --receipt --sheet "$out/pg-travel150.raw" \
    --advance 450 --receipt --sheet "$out/pg-travel600.raw" ||
    fail "progress: the travel run did not run"
f=$out/pg-travel.txt
pg_chunk "$out/pg-travel0.raw" "$pg_wide" "$(pg_rect "$f" 1 smooth-h-ind)" h 3 \
    0 106 "$pg_accent" "$pg_track" &&
    pg_chunk "$out/pg-travel600.raw" "$pg_wide" "$(pg_rect "$f" 3 smooth-h-ind)" h 3 \
        320 106 "$pg_accent" "$pg_track" &&
    pg_expect "$f" 2 barbershop-h-100 stripe=150 &&
    [ "$(pg_scan "$out/pg-travel0.raw" "$pg_wide" "$(pg_rect "$f" 1 barbershop-h-100)")" != \
      "$(pg_scan "$out/pg-travel150.raw" "$pg_wide" "$(pg_rect "$f" 2 barbershop-h-100)")" ] ||
    fail "progress: the chunk did not reach both track ends or the stripes did not scroll"
for pg_n in 1 2 3; do
    pg_expect "$f" "$pg_n" declared-h-0 now=0 phase=0 stripe=0 moves=0 ||
        fail "progress: the empty declaration specimen acquired animation state"
done
specs_agree "$f" "$pg_page" ||
    fail "progress: animation changed a declaration specimen's sampled pixels"
[ "$(pg_scan "$out/pg-travel0.raw" "$pg_wide" "$(pg_rect "$f" 1 declared-h-0)")" = \
  "$(pg_scan "$out/pg-travel600.raw" "$pg_wide" "$(pg_rect "$f" 3 declared-h-0)")" ] ||
    fail "progress: the empty declaration specimen changed while loading"

# The live loop includes both endpoints, unlike modulo-100 animation.
show pg-live-loop --page "$pg_page" --advance 5600 --receipt \
    --advance 80 --receipt --advance 80 --receipt ||
    fail "progress: the determinate loading loop did not run"
pg_expect "$out/pg-live-loop.txt" 1 live-h now=100 &&
    pg_expect "$out/pg-live-loop.txt" 2 live-h now=0 &&
    pg_expect "$out/pg-live-loop.txt" 3 live-h now=1 ||
    fail "progress: loading did not traverse 100 -> 0 -> 1"

# Animate off freezes the loading value as well as both library phases.
show pg-paused --page "$pg_page" --advance 150 --click progress-animate \
    --leave --advance 2000 --receipt --sheet "$out/pg-paused0.raw" \
    --advance 1000 --receipt --sheet "$out/pg-paused1.raw" ||
    fail "progress: Animate off did not run"
receipt_has "$out/pg-paused.txt" 2 '^rmgui-showcase: CLOCK clock=3150 wake=0 ' &&
    pg_expect "$out/pg-paused.txt" 2 live-h now=31 &&
    pg_expect "$out/pg-paused.txt" 2 smooth-h-ind phase=150 &&
    pg_expect "$out/pg-paused.txt" 2 barbershop-h-100 stripe=150 &&
    cmp -s "$out/pg-paused0.raw" "$out/pg-paused1.raw" ||
    fail "progress: Animate off still moves a value, phase or painted pixel"

# A declared BARBERSHOP fill would normally step stripes even at value zero.
# The declaration specimen is deliberately not one of those animated bars.
show pg-spec-vars --page "$pg_page" --click settings --group 1 --receipt ||
    fail "progress: the declaration inspector did not open"
pg_fill_var=$(sed -n 's/^rmgui-showcase: VAR index=\([0-9]*\) field=progress\.fill-mode .*/\1/p' \
    "$out/pg-spec-vars.txt")
[ -n "$pg_fill_var" ] || fail "progress: no declared fill-mode inspector row"
show pg-spec-static --damage-check --page "$pg_page" --click settings --group 1 \
    --var "$pg_fill_var,0,2" --click settings-close --leave --advance 2000 --receipt \
    --sheet "$out/pg-spec0.raw" --advance 150 --receipt --sheet "$out/pg-spec150.raw" ||
    fail "progress: the declared BARBERSHOP specimen run did not run"
f=$out/pg-spec-static.txt
pg_expect "$f" 1 declared-h-0 fill=BARBERSHOP now=0 phase=0 stripe=0 moves=0 &&
    pg_expect "$f" 2 declared-h-0 fill=BARBERSHOP now=0 phase=0 stripe=0 moves=0 &&
    specs_agree "$f" "$pg_page" &&
    [ "$(pg_scan "$out/pg-spec0.raw" "$pg_wide" "$(pg_rect "$f" 1 declared-h-0)")" = \
      "$(pg_scan "$out/pg-spec150.raw" "$pg_wide" "$(pg_rect "$f" 2 declared-h-0)")" ] ||
    fail "progress: the declaration-controlled empty BARBERSHOP specimen moved"

# pg-reduce: Reduce motion with Animate on idles the host, steps nothing and
# paints a still sheet at any clock (a centred chunk, stripes at offset zero);
# the retained phases resume when motion returns. Catches a reduced bar that
# still sweeps or wakes, a step that clears the phases, and a resume from zero.
show pg-reduced --damage-check --page "$pg_page" --click progress-reduce --receipt \
    --sheet "$out/pg-r0.raw" --advance 500 --receipt --sheet "$out/pg-r500.raw" ||
    fail "progress: Reduce motion did not run"
f=$out/pg-reduced.txt
receipt_has "$f" 1 '^rmgui-showcase: CLOCK clock=0 wake=0 ' &&
    [ "$(pg_label "$f" 1 progress-readout animate)" = 1 ] &&
    [ "$(pg_label "$f" 1 progress-readout reduced)" = 1 ] &&
    [ "$(pg_label "$f" 1 progress-readout moving)" = 0 ] &&
    pg_expect "$f" 1 smooth-h-ind reduced=1 moves=0 &&
    receipt_has "$f" 2 '^rmgui-showcase: CLOCK clock=500 wake=0 ' &&
    pg_expect "$f" 2 smooth-h-ind phase=0 stripe=0 &&
    pg_expect "$f" 2 barbershop-h-ind phase=0 stripe=0 &&
    pg_expect "$f" 2 live-h now=30 ||
    fail "progress: with Reduce motion on the page still wakes or steps its bars"
cmp -s "$out/pg-r0.raw" "$out/pg-r500.raw" ||
    fail "progress: a reduced-motion sheet changed with the clock"
show pg-resume --page "$pg_page" --advance 300 --click progress-reduce \
    --advance 500 --receipt --click progress-reduce --advance 300 --receipt ||
    fail "progress: the resume run did not run"
f=$out/pg-resume.txt
pg_expect "$f" 1 smooth-h-ind phase=300 reduced=1 &&
    pg_expect "$f" 1 barbershop-h-ind phase=300 stripe=300 &&
    pg_expect "$f" 1 live-h now=33 &&
    pg_expect "$f" 2 smooth-h-ind phase=600 reduced=0 &&
    pg_expect "$f" 2 barbershop-h-ind phase=600 stripe=0 &&
    pg_expect "$f" 2 live-h now=37 ||
    fail "progress: the phases were not retained across Reduce motion and resumed"

# pg-scale: at 200% every bar is rmgui_progress_measure's preferred size at that
# scale (320x32, swapped for vertical), the fill extent is still the floor of
# the doubled interior (308 * 50 / 100 = 154), and animation still wakes.
# Catches sizes or interior chosen at scale 100.
show pg-200 --size 2360x1520 --scale 200 --page "$pg_page" --receipt \
    --sheet "$out/pg-200.raw" || fail "progress: the 200% run did not run"
f=$out/pg-200.txt
[ "$(pg_rect "$f" 1 smooth-h-0 | cut -d, -f3,4)" = 320,32 ] &&
    [ "$(pg_rect "$f" 1 smooth-v-50 | cut -d, -f3,4)" = 32,320 ] ||
    fail "progress: at 200% the bars are not 320x32 and 32x320"
receipt_has "$f" 1 '^rmgui-showcase: CLOCK clock=0 wake=1 ' ||
    fail "progress: the page at 200% did not wake for its default animation"
pg_accent2=$(pg_role "$f" 10)
pg_track2=$(pg_role "$f" 1)
pg_wide2=$(sed -n 's/^rmgui-showcase: target=[a-z]* size=\([0-9]*\)x.*/\1/p' "$f")
pg_edge "$out/pg-200.raw" "$pg_wide2" "$(pg_rect "$f" 1 smooth-h-50)" h 6 154 \
    "$pg_accent2" "$pg_track2" &&
    pg_edge "$out/pg-200.raw" "$pg_wide2" "$(pg_rect "$f" 1 smooth-v-50)" v 6 154 \
        "$pg_accent2" "$pg_track2" ||
    fail "progress: at 200% the 50% fill is not 154 of the 308-pixel interior"

# A scale transition re-enters the page. Old values and phases must not
# leak into the new scale's default-on loading context.
show pg-rescale-fresh --size 2360x1520 --scale 200 --advance 900 \
    --page "$pg_page" --advance 300 --receipt --sheet "$out/pg-rescale-fresh.raw" &&
    show pg-rescaled --page "$pg_page" --advance 900 \
        --resize 2360x1520@200 --advance 300 --receipt --sheet "$out/pg-rescaled.raw" ||
    fail "progress: the rescale runs did not run"
pg_expect "$out/pg-rescaled.txt" 1 live-h now=33 reduced=0 &&
    pg_expect "$out/pg-rescaled.txt" 1 smooth-h-ind phase=300 reduced=0 &&
    receipt_has "$out/pg-rescaled.txt" 1 '^rmgui-showcase: CLOCK clock=1200 wake=1 ' &&
    cmp -s "$out/pg-rescale-fresh.raw" "$out/pg-rescaled.raw" ||
    fail "progress: rescaling retained old animation or changed fresh-scale pixels"

# Without wrapping, meters remain offscreen to the right and a Y wheel cannot
# reveal them. Without the viewport, wrapped meters stay below the sheet.
for pg_scale in 100 200; do
    show "pg-minimum-$pg_scale" --size "$((720 * pg_scale / 100))x$((520 * pg_scale / 100))" \
        --scale "$pg_scale" --page "$pg_page" --receipt \
        --pointer progress-viewport --wheel 100 --receipt --wheel -100 --receipt ||
        fail "progress: minimum-size viewport did not run at scale $pg_scale"
    f=$out/pg-minimum-$pg_scale.txt
    pg_offset=$(pg_label "$f" 2 progress-viewport offset)
    [ "$(pg_label "$f" 1 progress-viewport offset)" = 0 ] &&
        [ -n "$pg_offset" ] && [ "$pg_offset" -gt 0 ] &&
        [ "$(pg_label "$f" 3 progress-viewport offset)" = 0 ] &&
        pg_expect "$f" 1 declared-h-100 visible=1 &&
        pg_expect "$f" 1 smooth-v-50 visible=0 &&
        pg_expect "$f" 2 smooth-v-50 visible=1 &&
        pg_expect "$f" 3 declared-h-0 visible=1 &&
        text_boxed "$f" && specs_agree "$f" "$pg_page" ||
        fail "progress: at minimum size/scale $pg_scale matrix clips or wheeling cannot reveal vertical meters"
done

# pg-exhibit: every progress function and enum constant is named by one of
# this gate's runs for the PROGRESS page.
for pg_id in rmgui_progress_init rmgui_progress_set_value rmgui_progress_measure \
    rmgui_progress_paint rmgui_progress_step rmgui_progress_accessibility \
    RMGUI_PROGRESS_DETERMINATE RMGUI_PROGRESS_INDETERMINATE RMGUI_PROGRESS_HORIZONTAL \
    RMGUI_PROGRESS_VERTICAL RMGUI_PROGRESS_FILL_SMOOTH RMGUI_PROGRESS_FILL_SEGMENTED \
    RMGUI_PROGRESS_FILL_BARBERSHOP; do
    cat "$out"/pg-*.txt | grep -Eq "^rmgui-showcase: EXHIBIT name=$pg_id pages=([A-Z_]+,)*PROGRESS(,|\$)" ||
        fail "progress: the PROGRESS page never exhibited $pg_id"
done
rm -f "$out"/pg-*.raw
printf 'progress: loading contexts, 25 bars, exact floor extents at 100%% and 200%%, set/maximum, stepped animation, split invariance, reduced motion and wake PASS\n'
