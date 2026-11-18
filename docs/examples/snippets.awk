BEGIN {
    ids["Button"] = "button"
    ids["Slider"] = "slider"
    ids["Chart"] = "chart"
    ids["Rich text"] = "rich-text"
}

function fail(message) {
    print message > "/dev/stderr"
    failed = 1
    exit 1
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

/^[[:space:]]*<!-- snippet:[a-z-]+ -->$/ {
    id = $0
    sub(/^.*snippet:/, "", id)
    sub(/ -->$/, "", id)
    if (!(id in code))
        fail("Missing C snippet: " id)
    snippet = code[id]
    sub(/\n$/, "", snippet)
    gsub(/&/, "\\&amp;", snippet)
    gsub(/</, "\\&lt;", snippet)
    gsub(/>/, "\\&gt;", snippet)
    printf "<pre><code>%s</code></pre>\n", snippet
    used[id] = 1
    next
}

{ print }

END {
    if (failed)
        exit 1
    if (reading)
        fail("Unclosed C snippet: " id)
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
