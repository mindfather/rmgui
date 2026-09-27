# doc_comments.awk — doxygen input filter: presents the headers' plain
# contract comments to doxygen as doc comments, leaving the files as they
# are. Reads one header and writes it to stdout with the same line count:
#
#   - the file's first comment block (its banner) documents the file;
#   - a /* block whose closing line is followed directly (no blank line) by
#     a declaration, #define or enum constant documents that declaration;
#   - a /* comment after code on the same line documents that member,
#     enum constant or #define (/**<).
#
# A block followed by a blank line, a closing brace or a preprocessor line
# other than #define stays a plain comment. On a documented line declaring
# several names (int x, y;), doxygen gives the doc to one name only: the
# first for a block above, the last for a trailing comment. Each other
# name gets /**< @copydoc <that name> */ after its `,` or `;`.
#
# Converted text is escaped so doxygen prints it as written rather than
# reading markup the comments never meant:
#
#   <x </x    an HTML tag (rmgui_<module>_..., <rmgui/rmgui.h>)   \<
#   *x _x     emphasis, where it can open (*out, <module>_is_)    \* \_
#   > +       a quote or list, leading a line's text (> 0, + w)   \> \+
#   ".. "     the end of the brief sentence (x .. x+len-1)        ..&nbsp;
#
# Backtick code spans and the ` * ` line decoration are left alone.
#
# usage: awk -f tools/doc_comments.awk header.h

# Escape one line of comment text; `start` is where its text begins.
# The global `code` carries backtick parity across a block's lines.
function escape(s, start,    out, i, c, prev, prev2, next_c, lead) {
    out = substr(s, 1, start - 1)
    prev = " "
    prev2 = " "
    lead = 1
    for (i = start; i <= length(s); i++) {
        c = substr(s, i, 1)
        next_c = substr(s, i + 1, 1)
        if (c == "`") {
            code = !code
        } else if (!code) {
            if (c == "<" && next_c ~ /[A-Za-z\/]/)
                out = out "\\"
            else if ((c == "*" || c == "_") && prev ~ /[ \t(<>{\[,:;']/ &&
                     next_c != "" && next_c !~ /[ \t\/]/)
                out = out "\\"
            else if ((c == ">" || c == "+" && next_c ~ /[ \t]/) && lead)
                out = out "\\"
            else if (c == " " && prev == "." && prev2 == ".")
                c = "&nbsp;"
        }
        if (c !~ /^[ \t]$/) lead = 0
        out = out c
        prev2 = prev
        prev = substr(s, i, 1)
    }
    return out
}

# Where a block line's text begins: after the opener on the first line,
# after the ` * ` decoration on the others.
function text_start(s, first,    t) {
    if (first) return index(s, "/*") + 2
    if (match(s, /^[ \t]*\*[^\/]/)) return RLENGTH
    return 1
}

function declares(line,    t) {
    t = line
    sub(/^[ \t]+/, "", t)
    if (t == "" || t ~ /^\/\*/ || t ~ /^}/) return 0
    if (t ~ /^#/) return t ~ /^#[ \t]*define[ \t]/
    return 1
}

# `line` with a copydoc of its first (or last) declared name after every
# other name's `,` or `;` outside (), [] and {}; unchanged when it declares
# fewer than two names. `line` is code only, its comment removed.
function copydocs(line, first,    i, c, depth, count, pos, name, j, k, out, from, target) {
    if (line ~ /^[ \t]*#/) return line
    depth = 0
    count = 0
    for (i = 1; i <= length(line); i++) {
        c = substr(line, i, 1)
        if (c ~ /[(\[{]/) depth++
        else if (c ~ /[)\]}]/) depth--
        else if (depth == 0 && (c == "," || c == ";")) {
            j = i - 1
            while (j > 0 && substr(line, j, 1) ~ /[ \t]/) j--
            if (substr(line, j, 1) == "]") {
                k = 0
                for (; j > 0; j--) {
                    if (substr(line, j, 1) == "]") k++
                    else if (substr(line, j, 1) == "[" && --k == 0) break
                }
                j--
                while (j > 0 && substr(line, j, 1) ~ /[ \t]/) j--
            }
            k = j
            while (k > 0 && substr(line, k, 1) ~ /[A-Za-z0-9_]/) k--
            pos[++count] = i
            name[count] = substr(line, k + 1, j - k)
        }
    }
    target = first ? 1 : count
    if (count < 2 || name[target] == "") return line
    out = ""
    from = 1
    for (i = 1; i <= count; i++) {
        out = out substr(line, from, pos[i] - from + 1)
        if (i != target) out = out " /**< @copydoc " name[target] " */"
        from = pos[i] + 1
    }
    return out substr(line, from)
}

# Emit the buffered block, converted when `doc` is set. The banner names
# its file explicitly: a bare @file would take the banner's first word as
# the file name. A converted non-banner block marks the line it documents.
function flush(doc,    i, open, base) {
    base = FILENAME
    sub(/.*\//, "", base)
    code = 0
    documented = doc && !banner
    for (i = 1; i <= n; i++) {
        if (doc) {
            buf[i] = escape(buf[i], text_start(buf[i], i == 1))
            if (i == 1) {
                open = index(buf[i], "/*")
                buf[i] = substr(buf[i], 1, open + 1) "*" \
                    (banner ? " @file " base : "") substr(buf[i], open + 2)
            }
        }
        print buf[i]
    }
    n = 0
    banner = 0
}

BEGIN { n = 0; seen_block = 0; banner = 0; documented = 0 }

# Inside a standalone block: buffer until its closing line.
n > 0 && !closed {
    buf[++n] = $0
    if (index($0, "*/")) closed = 1
    next
}

# A block just closed: this line decides whether it documents something.
n > 0 && closed {
    flush(banner || declares($0))
}

{
    t = $0
    sub(/^[ \t]+/, "", t)
    if (t ~ /^\/\*/) {
        banner = !seen_block
        seen_block = 1
        n = 1
        buf[1] = $0
        closed = index(substr(t, 3), "*/") > 0
        next
    }
    open = index($0, "/*")
    trailing = open > 1 && (t !~ /^#/ || t ~ /^#[ \t]*define[ \t]/)
    if (!trailing) open = length($0) + 1
    head = substr($0, 1, open - 1)
    tail = substr($0, open)
    if (documented)
        head = copydocs(head, 1)
    else if (trailing && index(substr(tail, 3), "*/"))
        head = copydocs(head, 0)
    if (trailing) {
        code = 0
        tail = escape(tail, 3)
        tail = "/**<" substr(tail, 3)
    }
    documented = 0
    print head tail
}

END { if (n > 0) flush(banner) }
