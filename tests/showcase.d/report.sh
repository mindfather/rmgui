# Report text travels without receipt prefixes; labels occupy the line tail.
# shellcheck disable=SC2086
$runner --report > "$out/report.txt" || fail 'report: sweep refused'
awk -v pages="$pages" '
    function value(key, i) {
        for (i = 1; i <= NF; ++i)
            if (index($i, key "=") == 1) return substr($i, length(key) + 2)
        return ""
    }
    /^report=/ { header = 1 }
    /^showcase_version=/ { version = 1 }
    /^rmgui_version=/ { library = 1 }
    /^abi=/ { abi = 1 }
    /^renderer=/ { renderer = 1 }
    /^sheet_size=/ { sheet = 1 }
    /^scale_percent=/ { scale = 1 }
    /^window_size=/ { window = 1 }
    /^skin=/ { skin = 1 }
    /^scheme=/ { scheme = 1 }
    /^page_count=/ { count = substr($0, 12) }
    /^page=/ {
        if (value("page") + 0 != lines + 0 || value("repaint_ms_median") + 0 <= 0 ||
            value("p95") + 0 < value("repaint_ms_median") + 0 ||
            $0 !~ / label=.+$/) bad = 1
        ++lines
    }
    END {
        if (!header || !version || !library || !abi || !renderer || !sheet || !scale ||
            !window || !skin || !scheme || count != pages || lines != pages || bad) exit 1
    }' "$out/report.txt" || fail 'report: malformed header or per-page timing'
[ "$(wc -c < "$out/report.txt")" -lt 16384 ] || fail 'report: clipboard cap exceeded'
show report-button --page 6 --click settings --click interface-tab \
    --pointer settings-list --wheel 0,12 --receipt --click report --receipt ||
    fail 'report: COPY REPORT activation refused'
receipt_has "$out/report-button.txt" 2 'report copied [0-9]+ bytes' ||
    fail 'report: copy status missing'
[ "$(field_of "$out/report-button.txt" CLIPBOARD 2 serial)" = 1 ] ||
    fail 'report: button must publish clipboard exactly once'
printf 'report: headers, %s page timings, clipboard bound and COPY REPORT activation\n' "$pages"
