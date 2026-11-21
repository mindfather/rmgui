BEGIN {
    ids["Button"] = "button"
    ids["Slider"] = "slider"
    ids["Chart"] = "chart"
    ids["Rich text"] = "rich-text"
    n = split("_Bool bool char const double else enum float for if int long return " \
              "short signed sizeof static struct switch typedef unsigned void volatile " \
              "while break case continue default do NULL true false", words, " ")
    for (i = 1; i <= n; ++i)
        keywords[words[i]] = 1
}

function fail(message) {
    print message > "/dev/stderr"
    failed = 1
    exit 1
}

function escape(text) {
    gsub(/&/, "\\&amp;", text)
    gsub(/</, "\\&lt;", text)
    gsub(/>/, "\\&gt;", text)
    return text
}

function highlight(line,    result, token, kind, end) {
    while (length(line)) {
        kind = ""
        if (comment || line ~ /^\/\*/) {
            end = index(substr(line, comment ? 1 : 3), "*/")
            end = end ? end + (comment ? 1 : 3) : 0
            token = end ? substr(line, 1, end) : line
            comment = !end
            kind = "comment"
        } else if (line ~ /^\/\//) {
            token = line
            kind = "comment"
        } else if (match(line, /^"([^"\\]|\\.)*"|^'([^'\\]|\\.)*'/)) {
            token = substr(line, 1, RLENGTH)
            kind = "literal"
        } else if (match(line, /^(0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*/)) {
            token = substr(line, 1, RLENGTH)
            kind = "literal"
        } else if (match(line, /^[a-zA-Z_][a-zA-Z_0-9]*/)) {
            token = substr(line, 1, RLENGTH)
            if (token in keywords)
                kind = "keyword"
            else if (token ~ /^(rmgui_|RMGUI_)/)
                kind = "symbol"
        } else {
            token = substr(line, 1, 1)
        }
        result = result (kind ? "<span class=\"c-" kind "\">" escape(token) "</span>" \
                              : escape(token))
        line = substr(line, length(token) + 1)
    }
    return result
}

function code_block(snippet,    lines, count, line) {
    comment = 0
    sub(/\n$/, "", snippet)
    count = split(snippet, lines, "\n")
    printf "<div class=\"snippet\"><pre class=\"c-source\" tabindex=\"0\" aria-label=\"C source\"><code>"
    for (line = 1; line <= count; ++line)
        printf "%s<span class=\"c-line\">%s</span>", (line > 1 ? "\n" : ""), highlight(lines[line])
    print "</code></pre></div>"
}

NR == FNR {
    if (/^## /)
        id = ids[substr($0, 4)]
    if (!reading && id != "" && $0 == "```c") {
        if (id in code)
            fail("Duplicate C snippet: " id)
        reading = 1
    } else if (reading && $0 == "```") {
        reading = 0
    } else if (reading) {
        if (length($0) > 80 || /\t/)
            fail("C snippet exceeds 80 columns or uses tabs: " id)
        code[id] = code[id] $0 "\n"
    }
    next
}

/^[[:space:]]*<!-- code:c$/ {
    inline_c = 1
    inline_code = ""
    next
}

inline_c {
    if (/^[[:space:]]*-->$/) {
        code_block(inline_code)
        inline_c = 0
    } else {
        inline_code = inline_code $0 "\n"
    }
    next
}

/^[[:space:]]*<!-- snippet:[a-z-]+ -->$/ {
    id = $0
    sub(/^.*snippet:/, "", id)
    sub(/ -->$/, "", id)
    if (!(id in code))
        fail("Missing C snippet: " id)
    code_block(code[id])
    used[id] = 1
    next
}

{ print }

END {
    if (failed)
        exit 1
    if (reading)
        fail("Unclosed C snippet: " id)
    if (inline_c)
        fail("Unclosed inline C snippet")
    for (title in ids) {
        id = ids[title]
        if (!(id in code))
            fail("Missing C snippet: " id)
        if (directory != "") {
            path = directory "/" id ".inc"
            printf "%s", code[id] > path
            close(path)
        } else if (!(id in used)) {
            fail("Homepage does not display snippet: " id)
        }
    }
}
