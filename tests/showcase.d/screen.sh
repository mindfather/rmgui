# Sourced by tests/showcase.sh; runner and out are defined there.
show x-screen-bound --size 8192x520 --receipt ||
    fail "x-screen: maximum device width was refused"
receipt_has "$out/x-screen-bound.txt" 1 '^rmgui-showcase: target=[a-z]+ .*size=8192x520 ' ||
    fail "x-screen: a supported request was silently resized"
if $runner --size 8193x520 --receipt > "$out/x-screen-oversize.txt" 2>&1; then
    fail "x-screen: an oversized initial request was silently clamped"
fi
grep -q 'requested device sheet 8193x520 exceeds maximum 8192x4608' \
    "$out/x-screen-oversize.txt" ||
    fail "x-screen: initial refusal lacks requested and maximum sizes"
if $runner --resize 8193x1500@200 --receipt > "$out/x-screen-resize.txt" 2>&1; then
    fail "x-screen: an oversized resize was silently clamped"
fi
grep -q 'requested device sheet 8193x1500 exceeds maximum 8192x4608' \
    "$out/x-screen-resize.txt" ||
    fail "x-screen: resize refusal lacks requested and maximum sizes"
