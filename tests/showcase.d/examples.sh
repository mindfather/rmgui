# shellcheck shell=sh
# A detached copy must change applied role data, reset it, and cycle all schemes.
examples_page=$(page_of 'Authored examples')
for examples_pct in 100 200; do
    examples_name=x-examples-$examples_pct
    f=$out/$examples_name.txt
    show "$examples_name" --damage-check \
        --size "$((720 * examples_pct / 100))x$((520 * examples_pct / 100))" \
        --scale "$examples_pct" --page "$examples_page" \
        --click examples-next-scheme --receipt \
        --click examples-edit-accent --leave --receipt --sheet "$out/$examples_name-accent.raw" \
        --click examples-edit-background --leave --receipt --sheet "$out/$examples_name-background.raw" \
        --click examples-reset-copy --receipt ||
        fail "authored examples: live copied role editing refused at $examples_pct percent"
    receipt_has "$f" 1 'EMIT n=0 event=examples-palette value=scheme=gruvbox-dark accent=#d79921 background=#282828 rc=0$' &&
        receipt_has "$f" 2 'EMIT n=0 event=examples-palette value=scheme=gruvbox-dark accent=#f7b941 background=#282828 rc=0$' &&
        receipt_has "$f" 3 'EMIT n=0 event=examples-palette value=scheme=gruvbox-dark accent=#f7b941 background=#383838 rc=0$' &&
        receipt_has "$f" 4 'EMIT n=0 event=examples-palette value=scheme=gruvbox-dark accent=#d79921 background=#282828 rc=0$' ||
        fail "authored examples: edits or reset did not change the applied copy at $examples_pct percent"
    cmp -s "$out/$examples_name-accent.raw" "$out/$examples_name-background.raw" &&
        fail "authored examples: background edit changed no pixels at $examples_pct percent"
    for examples_api in rmgui_style_palette_builtin rmgui_style_palette_apply rmgui_style_palette_syntax; do
        grep -q "EXHIBIT name=$examples_api pages=.*Authored examples" "$f" ||
            fail "authored examples: no exercised $examples_api at $examples_pct percent"
    done
    rm -f "$out/$examples_name-accent.raw" "$out/$examples_name-background.raw"
done
set -- --page "$examples_page"
for examples_scheme in gruvbox-dark gruvbox-light solarized-dark solarized-light tokyo-night \
    nord dracula catppuccin-mocha catppuccin-latte aqua aero default; do
    set -- "$@" --click examples-next-scheme --receipt
done
show x-examples-cycle "$@" || fail "authored examples: scheme cycling refused"
examples_receipt=1
for examples_scheme in gruvbox-dark gruvbox-light solarized-dark solarized-light tokyo-night \
    nord dracula catppuccin-mocha catppuccin-latte aqua aero default; do
    receipt_has "$out/x-examples-cycle.txt" "$examples_receipt" \
        "EMIT n=0 event=examples-palette value=scheme=$examples_scheme .*rc=0$" ||
        fail "authored examples: cycle did not reach $examples_scheme"
    examples_receipt=$((examples_receipt + 1))
done
printf 'showcase authored examples: copied roles, live edits, reset and twelve schemes at scales 100/200 PASS\n'
