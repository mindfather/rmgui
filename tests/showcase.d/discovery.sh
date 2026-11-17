# shellcheck shell=sh
# Directory links must navigate; a one-byte-short mesh budget must refuse
# without replacing the retained scene or the measure output sentinel.
about_page=$(page_of ABOUT)
for discovery_label in INPUT 'Image formats' 'Layout storage / damage' 'Style config' \
    Accessibility 'Motion tracks' 'Authored examples' DRAW MOTION DOCKING 'Desktop Environment'; do
    discovery_page=$(page_of "$discovery_label")
    show "x-about-link-$discovery_page" --size 1280x800 --page "$about_page" \
        --click "about-page-$discovery_page" --receipt ||
        fail "ABOUT link to $discovery_label refused"
    receipt_has "$out/x-about-link-$discovery_page.txt" 1 \
        "^rmgui-showcase: target=[a-z]* .* page=$discovery_page label=" ||
        fail "ABOUT link did not open $discovery_label"
done
show x-about-scroll --size 1280x800 --page "$about_page" \
    --pointer about-scroll --wheel 99 --receipt || fail "ABOUT contracts did not scroll"
receipt_has "$out/x-about-scroll.txt" 1 \
    '^rmgui-showcase: INPUT event=WHEEL .*target=about-scroll result=CHANGE ' ||
    fail "ABOUT contracts are clipped instead of scrollable"

show x-mesh-budget --size 1280x800 --page "$(page_of 'Desktop Environment')" \
    --click mesh-budget --receipt --click mesh-budget --receipt ||
    fail "mesh budget comparison refused"
f=$out/x-mesh-budget.txt
receipt_has "$f" 1 'EMIT .*event=mesh-budget value=policy=one-byte-short result=-3 bytes=12345 unchanged=1$' &&
receipt_has "$f" 2 'EMIT .*event=mesh-budget value=policy=host result=0 bytes=[1-9][0-9]* unchanged=0$' &&
receipt_has "$f" 1 'HOT hotspot=taskbar-state .*budget=-3 unchanged=1 arena=12345"' ||
    fail "mesh budget did not preserve the output on refusal or recover with measured caller storage"
printf 'showcase discovery: eleven live destinations, scrollable contracts and transactional mesh budgets PASS\n'
