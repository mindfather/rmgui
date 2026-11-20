# Link to the installed header's file reference without changing source Markdown links.
{
    rest = $0
    while (match(rest, /\]\(\.\.\/\.\.\/rmgui\/([[:alnum:]_]+\/)*[[:alnum:]_]+\.h\)/)) {
        printf "%s](@ref ", substr(rest, 1, RSTART - 1)
        header = substr(rest, RSTART, RLENGTH)
        rest = substr(rest, RSTART + RLENGTH)
        sub(/^.*\//, "", header)
        printf "%s", header
    }
    print rest
}
