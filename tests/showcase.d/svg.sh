# shellcheck shell=sh
svg_page=$(page_of 'Image formats')
show x-svg-target-default --size 1280x800 --page "$svg_page" --receipt ||
    fail "SVG default target view refused"
show x-svg-target --size 1280x800 --page "$svg_page" --receipt --sheet "$out/svg-vector-off.raw" \
    --click svg-target --receipt --sheet "$out/svg-vector-on.raw" --click svg-size --receipt \
    --click svg-next --receipt --click svg-next --receipt \
    --click svg-next --receipt --click svg-strict --receipt \
    --click svg-target --receipt || fail "SVG vector target controls refused"
f=$out/x-svg-target.txt
receipt_has "$f" 1 'HOT hotspot=svg-state .*sample=0 strict=1 extent=64 rc=0 flags=0 .*vector=0' &&
receipt_has "$f" 2 'HOT hotspot=svg-state .*sample=0 strict=1 extent=64 rc=0 flags=0 .*vector=1' &&
receipt_has "$f" 3 'HOT hotspot=svg-state .*sample=0 strict=1 extent=96 rc=0 flags=0 .*vector=1' &&
receipt_has "$f" 4 'HOT hotspot=svg-state .*sample=1 strict=1 extent=96 rc=0 flags=0 .*vector=1' &&
receipt_has "$f" 5 'HOT hotspot=svg-state .*sample=2 strict=1 extent=96 rc=0 flags=0 .*vector=1' &&
receipt_has "$f" 6 'HOT hotspot=svg-state .*sample=3 strict=1 extent=96 rc=-1 flags=2 .*vector=1' &&
receipt_has "$f" 7 'HOT hotspot=svg-state .*sample=3 strict=0 extent=96 rc=0 flags=2 .*vector=1' &&
receipt_has "$f" 8 'HOT hotspot=svg-state .*sample=3 strict=0 extent=96 rc=0 flags=2 .*vector=0' ||
    fail "SVG target default, vector opt-in, samples or diagnostics changed"
set -- $(awk '
    /^rmgui-showcase: target=/ { ++receipt }
    receipt==1 && /HOT hotspot=svg-vector / {
        for(i=1;i<=NF;++i) if($i ~ /^rect=/) {
            sub(/^rect=/,"",$i); split($i,r,","); print r[1]+10, r[2]+10
        }
    }' "$f")
[ "$#" = 2 ] &&
    [ "$(pixel "$out/svg-vector-off.raw" 1280 "$1" "$2" | xargs)" = "9 11 16" ] &&
    [ "$(pixel "$out/svg-vector-on.raw" 1280 "$1" "$2" | xargs)" = "65 105 225" ] ||
    fail "SVG vector target did not change from background to the analytic royal blue sample"
rm -f "$out/svg-vector-off.raw" "$out/svg-vector-on.raw"
for svg_api in rmgui_svg_parse rmgui_svg_decode_into rmgui_image_decode_svg rmgui_svg_paint_to; do
    grep -q "EXHIBIT name=$svg_api pages=" "$f" || fail "SVG API $svg_api was not exhibited"
done
show x-svg-target-scale --size 2560x1600 --scale 200 --page "$svg_page" --receipt \
    --click svg-target --click svg-size --receipt || fail "SVG vector target at 200% refused"
receipt_has "$out/x-svg-target-scale.txt" 1 'HOT hotspot=svg-state .*extent=128 rc=0 flags=0 .*vector=0' &&
receipt_has "$out/x-svg-target-scale.txt" 2 'HOT hotspot=svg-state .*extent=192 rc=0 flags=0 .*vector=1' ||
    fail "SVG requested extent did not scale exactly twice"
awk '
    FNR==NR && /HOT hotspot=svg-(target|rgba|vector) / {
        for (i=1;i<=NF;++i) {
            if ($i ~ /^hotspot=/) key=$i;
            if ($i ~ /^rect=/) { sub(/^rect=/,"",$i); split($i,a,","); for(j=1;j<=4;++j) rect[key,j]=a[j]; }
        }
    }
    FNR!=NR && /^rmgui-showcase: target=/ { ++receipt }
    FNR!=NR && receipt==1 && /HOT hotspot=svg-(target|rgba|vector) / {
        for (i=1;i<=NF;++i) {
            if ($i ~ /^hotspot=/) key=$i;
            if ($i ~ /^rect=/) { sub(/^rect=/,"",$i); split($i,a,","); for(j=1;j<=4;++j) if(j!=2 && a[j]!=2*rect[key,j]) bad=1; ++seen; }
        }
    }
    END { exit bad || seen!=3 }
' "$out/x-svg-target-default.txt" "$out/x-svg-target-scale.txt" || fail "SVG target and specimens did not scale exactly twice"
printf 'showcase SVG: native-compatible default, CPU/record vector opt-in, samples, strict diagnostics and 2x geometry PASS\n'
