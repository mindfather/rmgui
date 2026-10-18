# shellcheck shell=sh
# DISABLED reads as greyed out: on every class page, in every built-in colour
# scheme, the live element toggled DISABLED is compared with the same element
# at rest, read from the painted pixels (sourced by tests/showcase.sh with its
# helpers show, fail, schemes and scheme_name in scope; sheets are the
# default 1180x760).
#
# Per element: face = the painted face sample of its SPEC line; ink = the
# pixel of its content box farthest in relative luminance from the face (the
# label, or a slider's filled track and thumb); CR = the WCAG contrast of
# ink against face; D = |L(face) - L(page)|; W = the mean |L(p) - L(page)|
# over the element, L the WCAG relative luminance and page the sheet's
# backdrop beside it. The element is the SPEC rect, except a slider's integer
# track (its rect's top half) and a window's title band (down to as far below
# the close button as the button is below the frame's top); a context menu's
# content box is its Copy row. LIST_ROW has no page of its own: its unselected
# row on the DROPDOWN page, which the toggle disables with the dropdown.
#
# DISABLED must, against REST:
#   CR_d <= 0.65 CR_r   the ink loses at least 35% of its contrast: measured
#                       at most 0.61 (solarized-light SLIDER), while a class
#                       painting DISABLED with its REST ink measures 1.00;
#   CR_d >= 1.25        the ink is still there: measured at least 1.36 (nord
#                       SLIDER), and an overlay that hides the label is 1.00;
#   W_d <= 0.95 W_r     the element as a whole sinks toward the page:
#                       measured at most 0.93 (solarized-light TEXT_FIELD,
#                       whose face already is the page and whose ring stays),
#                       while an unchanged element is 1.00 and a dark tint
#                       laid over a light scheme's face measures up to 4.66;
#   D_d <= D_r + 0.002  its face never moves away from the page (0.002 lets
#                       a translucent disabled declaration round a channel):
#                       measured at most +0.000, a dark tint over a light
#                       face +0.73.
# Catches a class that paints DISABLED like REST, a face-only tint that keeps
# REST's ink, and a fixed dark tint that greys a dark scheme but blackens a
# light one.

# dis_spec <file> <n> <class> <key>: <key>= of the element's SPEC line in the
# n-th receipt of <file>: the live one, or LIST_ROW's second row
dis_spec() {
    awk -v n="$2" -v cls="$3" -v key="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "SPEC" {
            live = index($0, " live=1 ") > 0
            row = index($0, " vocabulary=LIST_ROW ") > 0 && ++rows == 2
            if ((cls == "LIST_ROW" && row) || (cls != "LIST_ROW" && live))
                for (i = 3; i <= NF; ++i)
                    if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}
# dis_close_y <file> <n>: "y h" of the window-close hotspot in receipt n
dis_close_y() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=window-close" {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) { split(substr($i, 6), v, ","); print v[2], v[4]; exit }
        }' "$1"
}
# dis_measure <raw> <file> <n> <class>: "L_face L_ink CR D W" of the element
# in the n-th receipt of <file>, painted on <raw>
dis_measure() {
    dis_rect=$(dis_spec "$2" "$3" "$4" rect)
    dis_box=$(dis_spec "$2" "$3" "$4" content)
    dis_sample=$(dis_spec "$2" "$3" "$4" sample)
    dis_face=$(dis_spec "$2" "$3" "$4" painted)
    dis_close=$(dis_close_y "$2" "$3")
    [ -n "$dis_rect" ] && [ -n "$dis_box" ] && [ -n "$dis_face" ] || return 1
    # shellcheck disable=SC2046
    set -- "$1" "$4" $(echo "$dis_rect $dis_box $dis_sample" | tr ',' ' ')
    # $3..$6 rect, $7..$10 content box, $11 $12 face sample
    case $2 in
    SLIDER)
        set -- "$@" "$3" "$4" "$5" $(($6 / 2))
        set -- "$@" "$3" "$4" "$5" $(($6 / 2)) ;;
    WINDOW)
        # shellcheck disable=SC2086
        set -- "$@" $dis_close
        [ "$#" = 14 ] || return 1
        set -- "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}" "${11}" "${12}" \
            "$3" "$4" "$5" $((2 * ${13} + ${14} - 2 * $4)) \
            "$3" "$4" "$5" $((2 * ${13} + ${14} - 2 * $4)) ;;
    CONTEXT_MENU)
        set -- "$@" "$3" "$4" "$5" "$6" "$7" $((${12} - 5)) "$9" 11 ;;
    *)
        set -- "$@" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}" ;;
    esac
    # $13..$16 element, $17..$20 content box; the band also holds the page
    # margin at x = 4, the backdrop sample
    od -An -tu1 -v -j $((${14} * 1180 * 4)) -N $((${16} * 1180 * 4)) "$1" |
        awk -v x="${13}" -v w="${15}" -v cx="${17}" -v cy=$((${18} - ${14})) \
            -v cw="${19}" -v ch="${20}" -v face="$dis_face" '
            function lum(r, g, b) { return 0.2126 * lin[r] + 0.7152 * lin[g] + 0.0722 * lin[b] }
            function cr(a, b) { return a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05) }
            BEGIN {
                for (c = 0; c < 256; ++c)
                    lin[c] = c <= 10 ? c / 255 / 12.92 : exp(2.4 * log((c / 255 + 0.055) / 1.055))
                split(face, f, ",")
                lf = lum(f[1], f[2], f[3])
            }
            {
                for (i = 1; i <= NF; ++i) {
                    ch4 = k % 4
                    px[ch4] = $i
                    if (ch4 == 3) {
                        p = int(k / 4); col = p % 1180; row = int(p / 1180)
                        l = lum(px[0], px[1], px[2])
                        if (col == 4 && row == 0) lb = l
                        if (col >= x && col < x + w) { wsum += l > lb ? l - lb : lb - l; ++count }
                        if (col >= cx && col < cx + cw && row >= cy && row < cy + ch) {
                            d = l > lf ? l - lf : lf - l
                            if (d >= far) { far = d; li = l }
                        }
                    }
                    ++k
                }
            }
            END {
                db = lf > lb ? lf - lb : lb - lf
                printf "%.4f %.4f %.4f %.4f %.4f\n", lf, li, cr(lf, li), db, wsum / count
            }'
}

# CLASS:page for every class the class pages list: the walk. The universe
# is every class of the target, $CLASSES from the library header: a class
# that silently drops out of the walk is how CHART escaped (noted on #46).
# A class the walk does not visit needs an explicit line in dis_exemptions
# below — the class name first, then its reason — and an unwalked class
# without one fails the gate.
dis_classes=$(awk '$2 == "PAGE" && $NF == "kind=class" {
    sub(/^page=/, "", $3)
    for (i = 4; i < NF; ++i)
        if ($i ~ /^class[0-9]+=/) { sub(/^class[0-9]+=/, "", $i); printf " %s:%s", $i, $3 }
}' "$out/receipt-boot.txt")
dis_count=$(echo $dis_classes | wc -w | tr -d ' ')
[ "$dis_count" -gt 0 ] ||
    fail "x-disabled: no classes on class pages to walk"
# Host-only painter classes have no class-page input toggle. Their DISABLED
# colours are checked through their real painters by conformance T1.
dis_exemptions='CHART	hosted on the CHARTS exhibit page; DISABLED covered by style conformance T1
PROGRESS	hosted on the PROGRESS exhibit page; DISABLED covered by style conformance T1
SCROLLBAR	hosted on the SCROLL exhibit page; DISABLED covered by style conformance T1'
for dis_class in $CLASSES; do
    case $dis_classes in
    *" $dis_class:"*) ;;
    *)
        printf '%s\n' "$dis_exemptions" | awk -v c="$dis_class" '
            $1 == c && NF > 1 { found = 1 }
            END { exit found ? 0 : 1 }' ||
            fail "x-disabled: unwalked class $dis_class has no exemption"
        ;;
    esac
done
: > "$out/x-disabled.table"
for dis_scheme in $schemes; do
    dis_scheme=$(scheme_name "$dis_scheme")
    for dis_entry in $dis_classes; do
        dis_class=${dis_entry%%:*}
        dis_page=${dis_entry#*:}
        dis_file=$out/x-disabled-$dis_scheme-$dis_class.txt
        show "x-disabled-$dis_scheme-$dis_class" --scheme "$dis_scheme" --page "$dis_page" \
            --receipt --sheet "$out/dis-rest.raw" --click disabled-toggle --leave \
            --receipt --sheet "$out/dis-disabled.raw" ||
            fail "x-disabled: $dis_scheme $dis_class did not run"
        receipt_has "$dis_file" 2 "^rmgui-showcase: LIVE .* names=[A-Z+]*DISABLED" ||
            fail "x-disabled: $dis_scheme $dis_class: the toggle did not disable the live element"
        dis_rest=$(dis_measure "$out/dis-rest.raw" "$dis_file" 1 "$dis_class") &&
            dis_off=$(dis_measure "$out/dis-disabled.raw" "$dis_file" 2 "$dis_class") ||
            fail "x-disabled: $dis_scheme $dis_class: no SPEC geometry to measure"
        echo "$dis_scheme $dis_class $dis_rest $dis_off" >> "$out/x-disabled.table"
    done
done
rm -f "$out/dis-rest.raw" "$out/dis-disabled.raw"
dis_bad=$(awk '
    # scheme class | Lf Li CR D W (REST) | Lf Li CR D W (DISABLED)
    {
        why = ""
        if ($10 > 0.65 * $5) why = why sprintf(" contrast %.2f -> %.2f (> 0.65x)", $5, $10)
        if ($10 < 1.25) why = why sprintf(" ink gone (contrast %.2f < 1.25)", $10)
        if ($12 > 0.95 * $7) why = why sprintf(" element-to-page %.4f -> %.4f (> 0.95x)", $7, $12)
        if ($11 > $6 + 0.002) why = why sprintf(" face-to-page %.4f -> %.4f (moved away)", $6, $11)
        if (why != "") print $1 " " $2 ":" why
    }' "$out/x-disabled.table")
[ -z "$dis_bad" ] ||
    fail "x-disabled: DISABLED does not read as greyed out: $(echo "$dis_bad" | head -n 12 | tr '\n' ';')"
echo "disabled: $(wc -l < "$out/x-disabled.table" | tr -d ' ') class x scheme pairs grey out under DISABLED (ink contrast <= 0.65x REST and >= 1.25, element <= 0.95x REST from the page, face never further from it) PASS"
