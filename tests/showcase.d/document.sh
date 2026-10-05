# document.sh — TEXT's DOCUMENT view, sourced by
# tests/showcase.sh with its helpers in scope.
#
# The expected text of every selection is computed here from the page's C
# source (the ARTICLE and LISTING initializers, unescaped), never from what
# the host reports, and compared by bytes and FNV-1a with the CLIPBOARD
# receipt line.

doc_text_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=TEXT .*/\1/p' "$out/receipt-boot.txt")
[ -n "$doc_text_page" ] || fail "document: no TEXT page"

doc_src=showcase/rmgui_showcase_page_document.c
# The caption's format is authored beside the article. Its three class
# labels come from the source's boot font table, not a receipt from the
# code under test.
doc_caption_template=$(LC_ALL=C awk '
    /snprintf\(caption, sizeof caption/ { on = 1; next }
    on && /font_label\(/ { exit }
    on {
        line = $0
        while (match(line, /"([^"\\]|\\.)*"/)) {
            printf "%s", substr(line, RSTART + 1, RLENGTH - 2)
            line = substr(line, RSTART + RLENGTH)
        }
    }' "$doc_src")
doc_caption=$(LC_ALL=C awk -v fmt="$doc_caption_template" '
    /^\} FONTS\[\] = \{/ { on = 1; next }
    /^#define FONT_COUNT/ { on = 0 }
    on && /^    \{"/ { split($0, q, "\""); label = q[4] }
    on && /FONT_CLASS_SERIF\}/ { serif = label }
    on && /FONT_CLASS_SANS_SERIF\}/ { sans = label }
    on && /FONT_CLASS_MONO\}/ { mono = label }
    END { printf fmt, serif, sans, mono }' showcase/rmgui_showcase.c)
[ -n "$doc_caption" ] || fail "x-doc-text: no authored caption or boot font labels"

# doc_article <file>: the article's source text: each block's string
# literals, the caption span as $doc_caption, blocks joined by '\n'.
doc_article() {
    LC_ALL=C awk -v caption="$doc_caption" '
        function unesc(s,    out, i, c, d) {
            out = ""
            for (i = 1; i <= length(s); ++i) {
                c = substr(s, i, 1)
                if (c != "\\") { out = out c; continue }
                d = substr(s, ++i, 1)
                if (d == "n") out = out "\n"
                else if (d == "t") out = out "\t"
                else if (d == "x") {
                    out = out sprintf("%c", hex(substr(s, i + 1, 2)))
                    i += 2
                } else out = out d
            }
            return out
        }
        function hex(h,    v, k) {
            v = 0
            for (k = 1; k <= 2; ++k)
                v = v * 16 + index("0123456789abcdef", tolower(substr(h, k, 1))) - 1
            return v
        }
        /^static const block_t ARTICLE\[\] = \{/ { on = 1; next }
        /^#define ARTICLE_BLOCKS/ { on = 0 }
        !on { next }
        /\{BLOCK_/ { if (blocks++) printf "\n" }
        {
            line = $0
            while (match(line, /"([^"\\]|\\.)*"/)) {
                printf "%s", unesc(substr(line, RSTART + 1, RLENGTH - 2))
                line = substr(line, RSTART + RLENGTH)
            }
            if ($0 ~ /[ ,]caption\}/) printf "%s", caption
        }' "$doc_src" > "$1"
}

# doc_listing <file>: the listing's lines joined by '\n'.
doc_listing() {
    LC_ALL=C awk '
        function unesc(s,    out, i, c, d) {
            out = ""
            for (i = 1; i <= length(s); ++i) {
                c = substr(s, i, 1)
                if (c != "\\") { out = out c; continue }
                d = substr(s, ++i, 1)
                if (d == "n") out = out "\n"
                else if (d == "t") out = out "\t"
                else out = out d
            }
            return out
        }
        /^static const char \*const LISTING\[\] = \{/ { on = 1; next }
        /^#define LISTING_LINES/ { on = 0 }
        on && match($0, /"([^"\\]|\\.)*"/) {
            if (lines++) printf "\n"
            printf "%s", unesc(substr($0, RSTART + 1, RLENGTH - 2))
        }' "$doc_src" > "$1"
}

# doc_slice <file> <start> <end>: bytes [start, end) of <file>
doc_slice() {
    dd if="$1" bs=1 skip="$2" count=$(($3 - $2)) 2> /dev/null
}

# doc_fnv: "bytes=N fnv=XXXXXXXX" (FNV-1a 32) of stdin
doc_fnv() {
    od -An -tu1 -v | LC_ALL=C awk '
        function bxor(a, b,    r, p, k) {
            r = 0; p = 1
            for (k = 0; k < 8; ++k) {
                if (a % 2 != b % 2) r += p
                a = int(a / 2); b = int(b / 2); p *= 2
            }
            return r
        }
        BEGIN { h = 2166136261; n = 0 }
        {
            for (i = 1; i <= NF; ++i) {
                h = h - h % 256 + bxor(h % 256, $i)
                h = ((h % 256) * 16777216 + h * 403) % 4294967296
                ++n
            }
        }
        END { printf "bytes=%d fnv=%04x%04x\n", n, int(h / 65536), h % 65536 }'
}

# doc_sel <file> <n> <key>: <key>= of the DOC selection line of the n-th
# receipt of <file>
doc_sel() {
    awk -v n="$2" -v key="$3" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && /^rmgui-showcase: DOC selection / {
            for (i = 4; i <= NF; ++i)
                if (index($i, key "=") == 1) { print substr($i, length(key) + 2); exit }
        }' "$1"
}

# doc_clip <file> <n>: "bytes=N fnv=X" of the n-th receipt's CLIPBOARD line
doc_clip() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && /^rmgui-showcase: CLIPBOARD / { print $4, $5; exit }' "$1"
}

# doc_hot <file> <n> <kind> <k>: "X Y W H" of the k-th HOT line of <kind>
# in the n-th receipt of <file>; nothing when there is none
doc_hot() {
    awk -v n="$2" -v kind="$3" -v k="$4" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=" kind && ++seen == k {
            for (i = 4; i <= NF; ++i)
                if (index($i, "rect=") == 1) {
                    gsub(",", " ", $i); print substr($i, 6); exit
                }
        }' "$1"
}

# doc_starts <file>: the start= of every DOC selection line, in order
doc_starts() {
    awk '/^rmgui-showcase: DOC selection / {
            for (i = 4; i <= NF; ++i)
                if (index($i, "start=") == 1) print substr($i, 7)
        }' "$1"
}

# doc_byte <file> <offset>: the byte at <offset> of <file>, decimal
doc_byte() {
    od -An -tu1 -j "$2" -N1 "$1" | tr -d ' '
}

# doc_row <raw> <width> <y> <x0> <x1>: the bytes of pixels [x0, x1) of row y
doc_row() {
    od -An -tu1 -v -j $((($3 * $2 + $4) * 4)) -N $((($5 - $4) * 4)) "$1" | tr -s ' \n' '  '
}

doc_article "$out/doc-article.src"
doc_listing "$out/doc-listing.src"
doc_article_bytes=$(wc -c < "$out/doc-article.src" | tr -d ' ')
doc_listing_bytes=$(wc -c < "$out/doc-listing.src" | tr -d ' ')
[ "$doc_article_bytes" -gt 2000 ] && [ "$doc_listing_bytes" -gt 2000 ] ||
    fail "x-doc-text: the article ($doc_article_bytes bytes) or listing ($doc_listing_bytes) did not parse out of $doc_src"

# x-doc-drag: a press-drag across lines of the mixed-face paragraph selects a
# byte range whose copy is exactly that range of the article's source: words
# joined by the spaces authored, no newline at a wrap. Catches a copy built
# from the painted fragments (newlines at wraps, lost spaces) or from the
# wrong offsets. At scale 100 the range crosses fragments in three faces.
for doc_scale in 100 200; do
    doc_size=$((1180 * doc_scale / 100))x$((760 * doc_scale / 100))
    show "doc-probe-$doc_scale" --size "$doc_size" --scale "$doc_scale" --page "$doc_text_page" \
        --click page-view:1 --receipt || fail "x-doc-drag: DOCUMENT did not render at scale $doc_scale"
    # The scrollbar's width is the library's 14 logical px scaled by the
    # kernel (14 at 100, 28 at 200); the x-scale comparator rightly exempts
    # these two HOT rects (their lengths track the scroll range, not 2x).
    doc_thumb_w=$((14 * doc_scale / 100))
    for thumb in 1 2; do
        # shellcheck disable=SC2046
        set -- $(doc_hot "$out/doc-probe-$doc_scale.txt" 1 doc-thumb "$thumb")
        [ "$#" = 4 ] && [ "$3" = "$doc_thumb_w" ] && [ "$4" -gt 0 ] ||
            fail "x-doc-drag: thumb $thumb is not $doc_thumb_w device px wide at scale $doc_scale"
    done
    # shellcheck disable=SC2046
    set -- $(doc_hot "$out/doc-probe-$doc_scale.txt" 1 doc-prose 1)
    [ "$#" = 4 ] || fail "x-doc-drag: no doc-prose hotspot at scale $doc_scale"
    # The three-face fixture paragraph has fixed logical flow offsets,
    # independent of the viewport height.
    f=$out/doc-drag-$doc_scale.txt
    show "doc-drag-$doc_scale" --size "$doc_size" --scale "$doc_scale" --page "$doc_text_page" --click page-view:1 \
        --drag "$(($1 + $3 * 40 / 100)),$(($2 + 328 * doc_scale / 100))" \
        "$(($1 + $3 * 30 / 100)),$(($2 + 408 * doc_scale / 100))" --key ctrl+c --receipt ||
        fail "x-doc-drag: the drag did not run at scale $doc_scale"
    start=$(doc_sel "$f" 1 start)
    end=$(doc_sel "$f" 1 end)
    [ "$(doc_sel "$f" 1 pane)" = prose ] && [ -n "$start" ] && [ "$end" -gt "$start" ] ||
        fail "x-doc-drag: the drag selected nothing in the prose pane at scale $doc_scale"
    expected=$(doc_slice "$out/doc-article.src" "$start" "$end" | doc_fnv)
    [ "$(doc_clip "$f" 1)" = "$expected" ] ||
        fail "x-doc-drag: ctrl+c copied '$(doc_clip "$f" 1)', the article's bytes $start..$end are '$expected' (scale $doc_scale)"
    if [ "$doc_scale" = 100 ]; then
        doc_slice "$out/doc-article.src" "$start" "$end" > "$out/doc-drag.sel"
        for word in fast predictable bold; do
            grep -q "$word" "$out/doc-drag.sel" ||
                fail "x-doc-drag: the selection $start..$end does not cross the '$word' fragment"
        done
    fi
done

# x-doc-code-slice: the gutter of listing line 2 to the far side of line 5
# selects exactly those four authored lines (no dependence on the receipt
# to choose the expected bytes). Catches byte/line hit-test off-by-one
# errors that a copy of the receipt's own range would not expose.
doc_code_px=$(awk '$1 == "#define" && $2 == "CODE_PX" { print $3; exit }' "$doc_src")
doc_pad=$(awk '$1 == "#define" && $2 == "PANE_PAD" { print $3; exit }' "$doc_src")
set -- $(LC_ALL=C awk 'BEGIN { sum = 0 } NR == 2 { start = sum }
    NR == 5 { end = sum + length($0) }
    { sum += length($0) + 1 }
    END { print start, end }' "$out/doc-listing.src")
doc_expected_start=$1 doc_expected_end=$2
for doc_scale in 100 200; do
    doc_size=$((1180 * doc_scale / 100))x$((760 * doc_scale / 100))
    # shellcheck disable=SC2046
    set -- $(doc_hot "$out/doc-probe-$doc_scale.txt" 1 doc-code 1)
    [ "$#" = 4 ] || fail "x-doc-code-slice: no code pane at scale $doc_scale"
    doc_line_h=$((doc_code_px * doc_scale / 100 + 2))
    doc_top=$(($2 + doc_pad * doc_scale / 100))
    doc_from="$(($1 + 2)),$((doc_top + doc_line_h + doc_line_h / 2))"
    doc_to="$(($1 + $3 - 16)),$((doc_top + 4 * doc_line_h + doc_line_h / 2))"
    f=$out/doc-code-slice-$doc_scale.txt
    show "doc-code-slice-$doc_scale" --size "$doc_size" --scale "$doc_scale" --page "$doc_text_page" --click page-view:1 \
        --drag "$doc_from" "$doc_to" --key ctrl+c --receipt ||
        fail "x-doc-code-slice: the drag did not run at scale $doc_scale"
    [ "$(doc_sel "$f" 1 start) $(doc_sel "$f" 1 end)" = "$doc_expected_start $doc_expected_end" ] &&
        [ "$(doc_clip "$f" 1)" = \
          "$(doc_slice "$out/doc-listing.src" "$doc_expected_start" "$doc_expected_end" | doc_fnv)" ] ||
        fail "x-doc-code-slice: drag $doc_from..$doc_to selected $(doc_sel "$f" 1 start)..$(doc_sel "$f" 1 end), not the independently computed listing bytes $doc_expected_start..$doc_expected_end (scale $doc_scale)"
done

# x-doc-utf8: a click anywhere across the compound with the 2-byte a-umlaut
# lands on a codepoint boundary: the offsets before and after it are hit and
# the one inside it never is. Catches a hit test that maps x to bytes
# without the font's codepoint-aware fit.
doc_umlaut=$(LC_ALL=C grep -bo 'kapit' "$out/doc-article.src" | head -n 1 | cut -d: -f1)
doc_umlaut=$((doc_umlaut + 5))
[ "$(doc_byte "$out/doc-article.src" "$doc_umlaut")" = 195 ] ||
    fail "x-doc-utf8: the article's compound has no a-umlaut after 'kapit'"
# shellcheck disable=SC2046
set -- $(doc_hot "$out/doc-probe-100.txt" 1 doc-prose 1)
doc_x=$1 doc_y=$2 doc_w=$3 doc_h=$4
args="" ys=""
y=$((doc_y + 4))
while [ "$y" -lt $((doc_y + doc_h - 4)) ]; do
    args="$args --click $((doc_x + 2)),$y --receipt"
    ys="$ys $y"
    y=$((y + 6))
done
# shellcheck disable=SC2086
show doc-utf8-rows --page "$doc_text_page" --click page-view:1 --pointer doc-prose --wheel 20 $args ||
    fail "x-doc-utf8: the row probe did not run"
# The row holding the umlaut: the last whose line starts at or before it.
doc_row_y=$(doc_starts "$out/doc-utf8-rows.txt" |
    awk -v ys="$ys" -v u="$doc_umlaut" '
        BEGIN { split(ys, y, " ") }
        { ++n; if ($1 <= u) row = y[n] }
        END { print row }')
[ -n "$doc_row_y" ] || fail "x-doc-utf8: no line of the scrolled article starts before the a-umlaut"
args="" xs=""
x=$((doc_x + 2))
while [ "$x" -lt $((doc_x + doc_w - 16)) ]; do
    args="$args --click $x,$doc_row_y --receipt"
    xs="$xs $x"
    x=$((x + 1))
done
# shellcheck disable=SC2086
show doc-utf8 --page "$doc_text_page" --click page-view:1 --pointer doc-prose --wheel 20 $args ||
    fail "x-doc-utf8: the sweep did not run"
doc_starts "$out/doc-utf8.txt" > "$out/doc-utf8.offsets"
while read -r offset; do
    byte=$(doc_byte "$out/doc-article.src" "$offset")
    [ -z "$byte" ] || [ "$byte" -lt 128 ] || [ "$byte" -ge 192 ] ||
        fail "x-doc-utf8: a click landed on offset $offset, inside a UTF-8 sequence"
done < "$out/doc-utf8.offsets"
grep -qx "$doc_umlaut" "$out/doc-utf8.offsets" &&
    grep -qx "$((doc_umlaut + 2))" "$out/doc-utf8.offsets" &&
    ! grep -qx "$((doc_umlaut + 1))" "$out/doc-utf8.offsets" ||
    fail "x-doc-utf8: the sweep across the compound did not hit both sides of the a-umlaut ($doc_umlaut, $((doc_umlaut + 2)))"

# x-doc-all: ctrl+a on the focused pane then ctrl+c copies the pane's whole
# source text, for each pane. Catches a copy of the visible lines only, or a
# joining of blocks or listing lines other than by one '\n'.
f=$out/doc-all.txt
show doc-all --page "$doc_text_page" --click page-view:1 --click doc-prose --key ctrl+a --key ctrl+c --receipt \
    --click doc-code --key ctrl+a --key ctrl+c --receipt ||
    fail "x-doc-all: select-all did not run"
[ "$(doc_sel "$f" 1 pane) $(doc_sel "$f" 1 start) $(doc_sel "$f" 1 end)" = \
    "prose 0 $doc_article_bytes" ] &&
    [ "$(doc_clip "$f" 1)" = "$(doc_fnv < "$out/doc-article.src")" ] ||
    fail "x-doc-all: select-all + copy on the prose pane gave '$(doc_clip "$f" 1)', the article is '$(doc_fnv < "$out/doc-article.src")'"
[ "$(doc_sel "$f" 2 pane) $(doc_sel "$f" 2 start) $(doc_sel "$f" 2 end)" = \
    "code 0 $doc_listing_bytes" ] &&
    [ "$(doc_clip "$f" 2)" = "$(doc_fnv < "$out/doc-listing.src")" ] ||
    fail "x-doc-all: select-all + copy on the code pane gave '$(doc_clip "$f" 2)', the listing is '$(doc_fnv < "$out/doc-listing.src")'"

# x-doc-pane-switch: right-clicking the other pane drops the old pane's
# selection; Copy there must not put the first pane's bytes on the clipboard.
# Catches a menu action that acts on a stale selection from the wrong pane.
f=$out/doc-pane-switch.txt
show doc-pane-switch --page "$doc_text_page" --click page-view:1 --click doc-prose --key ctrl+a --key ctrl+c \
    --context doc-code --receipt --click doc-menu-action:1 --receipt ||
    fail "x-doc-pane-switch: the script did not run"
[ "$(doc_sel "$f" 1 pane) $(doc_sel "$f" 1 bytes) $(doc_sel "$f" 1 menu)" = "code 0 code" ] &&
    [ "$(doc_clip "$f" 1)" = "$(doc_fnv < "$out/doc-article.src")" ] &&
    [ "$(doc_clip "$f" 2)" = "$(doc_clip "$f" 1)" ] ||
    fail "x-doc-pane-switch: Copy on the code pane copied the old prose selection"

# x-doc-menu: a context click on the code pane opens the context menu with
# its top-left at the click; Copy copies the selection; Cut and Paste are
# disabled (clicking either neither copies nor closes); Select all selects
# the whole pane; a press outside the menu and Escape each close it. Catches
# a menu placed anywhere but the pointer, an action not wired, a wrong
# disabled mask, and a menu that outlives an outside click.
for doc_scale in 100 200; do
    doc_size=$((1180 * doc_scale / 100))x$((760 * doc_scale / 100))
    # shellcheck disable=SC2046
    set -- $(doc_hot "$out/doc-probe-$doc_scale.txt" 1 doc-code 1)
    [ "$#" = 4 ] || fail "x-doc-menu: no doc-code hotspot at scale $doc_scale"
    cx=$(($1 + $3 / 2)) cy=$(($2 + $4 / 2))
    f=$out/doc-menu-$doc_scale.txt
    show "doc-menu-$doc_scale" --size "$doc_size" --scale "$doc_scale" --page "$doc_text_page" --click page-view:1 \
        --drag "$(($1 + $3 / 10)),$(($2 + $4 / 5))" "$cx,$(($2 + $4 / 3))" \
        --context "$cx,$cy" --receipt \
        --click doc-menu-action:1 --receipt \
        --context "$cx,$cy" --click doc-menu-action:0 --receipt \
        --click doc-menu-action:2 --receipt \
        --click doc-menu-action:3 --receipt \
        --context "$cx,$cy" --click "$cx,$(($2 + $4 - 4))" --receipt \
        --context "$cx,$cy" --key escape --receipt ||
        fail "x-doc-menu: the menu script did not run at scale $doc_scale"
    # shellcheck disable=SC2046
    set -- $(doc_hot "$f" 1 doc-menu 1)
    [ "$#" = 4 ] && [ "$1 $2" = "$cx $cy" ] && [ "$(doc_sel "$f" 1 menu)" = code ] ||
        fail "x-doc-menu: the context click at $cx,$cy opened a menu at '$*' (scale $doc_scale)"
    for k in 1 2 3 4; do
        # shellcheck disable=SC2046
        set -- $(doc_hot "$f" 1 doc-menu 1) $(doc_hot "$f" 1 doc-menu-action "$k")
        [ "$#" = 8 ] && [ "$5" -ge "$1" ] && [ "$6" -ge "$2" ] &&
            [ $(($5 + $7)) -le $(($1 + $3)) ] && [ $(($6 + $8)) -le $(($2 + $4)) ] ||
            fail "x-doc-menu: action $k of the menu is not inside it (scale $doc_scale)"
    done
    start=$(doc_sel "$f" 1 start)
    end=$(doc_sel "$f" 1 end)
    [ -n "$start" ] && [ "$end" -gt "$start" ] &&
        [ "$(doc_sel "$f" 2 menu)" = none ] && [ -z "$(doc_hot "$f" 2 doc-menu 1)" ] &&
        [ "$(doc_clip "$f" 2)" = "$(doc_slice "$out/doc-listing.src" "$start" "$end" | doc_fnv)" ] ||
        fail "x-doc-menu: Copy did not copy the listing's bytes $start..$end and close (scale $doc_scale)"
    [ "$(doc_sel "$f" 3 menu)" = code ] && [ "$(doc_clip "$f" 3)" = "$(doc_clip "$f" 2)" ] &&
        [ "$(doc_sel "$f" 4 menu)" = code ] && [ "$(doc_clip "$f" 4)" = "$(doc_clip "$f" 2)" ] &&
        grep -q '^rmgui-showcase: CLIPBOARD serial=1 ' "$f" &&
        ! grep -q '^rmgui-showcase: CLIPBOARD serial=2 ' "$f" ||
        fail "x-doc-menu: a click on disabled Cut or Paste acted or closed the menu (scale $doc_scale)"
    [ "$(doc_sel "$f" 5 menu) $(doc_sel "$f" 5 start) $(doc_sel "$f" 5 end)" = \
        "none 0 $doc_listing_bytes" ] ||
        fail "x-doc-menu: Select all did not select the whole listing (scale $doc_scale)"
    [ "$(doc_sel "$f" 6 menu) $(doc_sel "$f" 6 end)" = "none $doc_listing_bytes" ] &&
        [ -z "$(doc_hot "$f" 6 doc-menu 1)" ] ||
        fail "x-doc-menu: a press outside the menu did not close it, or moved the selection (scale $doc_scale)"
    [ "$(doc_sel "$f" 7 menu)" = none ] ||
        fail "x-doc-menu: Escape did not close the menu (scale $doc_scale)"
done

# x-doc-shift: shift+click moves the head of the pane's selection and keeps
# its anchor. Catches a shift+click that starts a new selection.
# shellcheck disable=SC2046
set -- $(doc_hot "$out/doc-probe-100.txt" 1 doc-code 1)
f=$out/doc-shift.txt
show doc-shift --page "$doc_text_page" --click page-view:1 --drag "$(($1 + $3 / 10)),$(($2 + $4 / 5))" \
    "$(($1 + $3 / 3)),$(($2 + $4 / 4))" --receipt \
    --mods shift --click "$(($1 + $3 / 2)),$(($2 + $4 / 2))" --mods none --receipt \
    --click "$(($1 + $3 / 2)),$(($2 + $4 / 2))" --receipt ||
    fail "x-doc-shift: the script did not run"
anchor=$(doc_sel "$f" 1 start)
at=$(doc_sel "$f" 3 start)
[ -n "$anchor" ] && [ -n "$at" ] && [ "$at" -gt "$(doc_sel "$f" 1 end)" ] &&
    [ "$(doc_sel "$f" 3 end)" = "$at" ] &&
    [ "$(doc_sel "$f" 2 start) $(doc_sel "$f" 2 end)" = "$anchor $at" ] ||
    fail "x-doc-shift: shift+click selected $(doc_sel "$f" 2 start)..$(doc_sel "$f" 2 end), not the anchor $anchor to the click's $at"

# x-doc-scroll: a selection survives a wheel turn and its highlight moves
# with the text: rows of the scrolled pane equal the rows the offset higher
# before it, and differ from the same rows with nothing selected. Catches a
# selection dropped by scrolling and a highlight painted at the unscrolled
# position.
# shellcheck disable=SC2046
set -- $(doc_hot "$out/doc-probe-100.txt" 1 doc-code 1)
f=$out/doc-scroll.txt
show doc-scroll --page "$doc_text_page" --click page-view:1 --drag "$(($1 + 4)),$(($2 + $4 / 8))" "$(($1 + $3 / 2)),$(($2 + $4 / 2))" \
    --receipt --sheet "$out/doc-scroll-1.raw" --pointer doc-code --wheel 1 --receipt \
    --sheet "$out/doc-scroll-2.raw" || fail "x-doc-scroll: the script did not run"
show doc-scroll-plain --page "$doc_text_page" --click page-view:1 --receipt --sheet "$out/doc-scroll-0.raw" ||
    fail "x-doc-scroll: the plain run did not run"
offset=$(doc_field "$f" 2 '^rmgui-showcase: DOC pane=code lines=' offset)
[ "$(doc_sel "$f" 1 start) $(doc_sel "$f" 1 end)" = "$(doc_sel "$f" 2 start) $(doc_sel "$f" 2 end)" ] &&
    [ "$(doc_sel "$f" 1 end)" -gt "$(doc_sel "$f" 1 start)" ] && [ "$offset" -gt 0 ] ||
    fail "x-doc-scroll: the wheel moved the selection or did not scroll (offset ${offset:-?})"
x0=$(($1 + 1)) x1=$(($1 + $3 - 16))
for ry in $(($2 + $4 / 4)) $(($2 + $4 / 3)) $(($2 + 2 * $4 / 5)); do
    [ "$(doc_row "$out/doc-scroll-1.raw" 1180 "$ry" "$x0" "$x1")" = \
        "$(doc_row "$out/doc-scroll-2.raw" 1180 $((ry - offset)) "$x0" "$x1")" ] ||
        fail "x-doc-scroll: row $ry of the selected listing is not row $((ry - offset)) after scrolling $offset px"
    [ "$(doc_row "$out/doc-scroll-1.raw" 1180 "$ry" "$x0" "$x1")" != \
        "$(doc_row "$out/doc-scroll-0.raw" 1180 "$ry" "$x0" "$x1")" ] ||
        fail "x-doc-scroll: row $ry paints no highlight under the selection"
done
rm -f "$out"/doc-scroll-*.raw

# x-doc-rescale: the pane offsets are device px, dropped when the scale
# changes: every DOC line after --resize 2360x1520@200 from a scrolled page
# at 100 equals a fresh --scale 200 run's. Catches offsets carried across
# the scale.
show doc-fresh --size 2360x1520 --scale 200 --page "$doc_text_page" --click page-view:1 --receipt ||
    fail "x-doc-rescale: the fresh run did not run"
show doc-rescaled --page "$doc_text_page" --click page-view:1 --pointer doc-prose --wheel 4 --pointer doc-code --wheel 2 \
    --resize 2360x1520@200 --receipt || fail "x-doc-rescale: the rescaled run did not run"
grep '^rmgui-showcase: DOC ' "$out/doc-fresh.txt" > "$out/doc-fresh.doc"
grep '^rmgui-showcase: DOC ' "$out/doc-rescaled.txt" > "$out/doc-rescaled.doc"
[ -s "$out/doc-fresh.doc" ] && cmp -s "$out/doc-fresh.doc" "$out/doc-rescaled.doc" ||
    fail "x-doc-rescale: DOC lines after a rescale differ from a fresh run at 200: $(diff "$out/doc-fresh.doc" "$out/doc-rescaled.doc" | head -n 3 | tr '\n' ' ')"

# x-doc-view-lifecycle: switching to METRICS hides DOCUMENT and routes no
# clipboard/context input to it. Reentry preserves byte selection, but drops
# the menu and both device-pixel scroll offsets.
f=$out/doc-view-lifecycle.txt
show doc-view-lifecycle --page "$doc_text_page" --click page-view:1 \
    --click doc-code --key ctrl+a \
    --pointer doc-prose --wheel 4 --pointer doc-code --wheel 2 \
    --context doc-code --receipt \
    --key escape --click page-view:0 --advance 100 --receipt \
    --key ctrl+a --key ctrl+c --context text-label --receipt \
    --click page-view:1 --receipt --key ctrl+c --receipt ||
    fail "x-doc-view-lifecycle: the view switch did not run"
[ "$(doc_sel "$f" 1 pane) $(doc_sel "$f" 1 bytes) $(doc_sel "$f" 1 menu)" = \
    "code $doc_listing_bytes code" ] &&
    [ "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=prose lines=' offset)" -gt 0 ] &&
    [ "$(doc_field "$f" 1 '^rmgui-showcase: DOC pane=code lines=' offset)" -gt 0 ] ||
    fail "x-doc-view-lifecycle: the document did not start selected, scrolled and with its menu open"
for n in 2 3; do
    ! receipt_has "$f" "$n" '^rmgui-showcase: DOC ' &&
        ! receipt_has "$f" "$n" '^rmgui-showcase: HOT hotspot=doc-' &&
        [ "$(doc_clip "$f" "$n")" = "$(doc_clip "$f" 1)" ] &&
        [ "$(record CLOCK "$f" "$n" wake)" = 0 ] ||
        fail "x-doc-view-lifecycle: METRICS retained a hidden document receipt, input or wake"
done
[ "$(doc_sel "$f" 4 pane) $(doc_sel "$f" 4 start) $(doc_sel "$f" 4 end) $(doc_sel "$f" 4 menu)" = \
    "code 0 $doc_listing_bytes none" ] &&
    [ -z "$(doc_hot "$f" 4 doc-menu 1)" ] &&
    [ "$(doc_field "$f" 4 '^rmgui-showcase: DOC pane=prose lines=' offset)" = 0 ] &&
    [ "$(doc_field "$f" 4 '^rmgui-showcase: DOC pane=code lines=' offset)" = 0 ] &&
    [ "$(doc_clip "$f" 5)" = "$(doc_fnv < "$out/doc-listing.src")" ] ||
    fail "x-doc-view-lifecycle: document reentry lost its byte selection or retained its menu/pixel offsets"
