# shellcheck shell=sh
# IMAGES: decode and IMAGE placements; BUTTON/IMAGE: sprite states and shape input.
im_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=IMAGES .*/\1/p' "$out/receipt-boot.txt")
[ -n "$im_page" ] || fail "images: no IMAGES page"
im_button_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=BUTTON .*/\1/p' "$out/receipt-boot.txt")
[ -n "$im_button_page" ] || fail "images: no BUTTON page"
show x-images-boot --page "$im_page" --receipt || fail "images: boot"
im_file=$out/x-images-boot.txt
for asset in 'photo.png 96x72' 'icon.png 64x64' 'sheet.png 72x288'; do
    grep -F "label=\"$asset\"" "$im_file" >/dev/null || fail "images: decoded size $asset"
done
grep -Eq 'hotspot=images-icon .*shape: ellipse corner=0 centre=1' "$im_file" || fail "images: icon shape hit"

# Independent placement arithmetic from the cell rect, with 2 px padding and
# a 32x24 thumbnail. Ignoring padding, centring or COVER clipping differs.
im_geometry() {
    awk '/^rmgui-showcase: HOT hotspot=images-fit / {
        split($0, lab, "label=\""); split(lab[2], fields, " "); fit=fields[1];
        image=fields[2]; sub(/^image=/,"",image); split(image, a, ",");
        scale=fields[3]; sub(/^scale=/,"",scale);
        r=$0; sub(/^.* rect=/,"",r); sub(/ .*/,"",r); split(r,b,",");
        iw=b[3]-4; ih=b[4]-4; w=iw; h=ih; k=0;
        if (fit=="INTEGER_SCALE") {
            k=int(iw/32); q=int(ih/24); if (q<k) k=q;
            if (k<1) k=1; if (k>4) k=4; w=32*k; h=24*k;
        } else if (fit!="STRETCH") {
            width_limited=(iw*24<=ih*32);
            if (fit=="COVER") width_limited=!width_limited;
            if (width_limited) h=int((iw*24+31)/32);
            else w=int((ih*32+23)/24);
        }
        x=b[1]+2+int((iw-w)/2); y=b[2]+2+int((ih-h)/2);
        if (a[1]!=x || a[2]!=y || a[3]!=w || a[4]!=h || scale!=k) {
            print "wrong placement: " $0; bad=1;
        }
        ++n;
    } END { exit bad || n!=4 }' "$1"
}
im_geometry "$im_file" || fail "images: initial image_rect"
show x-images-size --page "$im_page" --click images-wider --receipt \
    --click images-narrower --click images-narrower --receipt || fail "images: resizing cell"
awk '/^rmgui-showcase: target=/ {++n} n==1 {print}' "$out/x-images-size.txt" > "$out/images-wide.txt"
awk '/^rmgui-showcase: target=/ {++n} n==2 {print}' "$out/x-images-size.txt" > "$out/images-narrow.txt"
im_geometry "$out/images-wide.txt" && im_geometry "$out/images-narrow.txt" || fail "images: resized image_rect"

# Twelve damaged copies: three files x truncation, bad signature, bad IHDR
# type and cut IHDR. The sentinel destination and the shown photo must both
# survive, not merely an error report.
set -- --page "$im_page"
i=0
while [ "$i" -lt 12 ]; do
    set -- "$@" --click images-corrupt --receipt
    i=$((i+1))
done
show x-images-corrupt "$@" || fail "images: damaged copy run"
i=1
while [ "$i" -le 12 ]; do
    receipt_has "$out/x-images-corrupt.txt" "$i" "^rmgui-showcase: HOT hotspot=images-decode .*attempts=$i result=-1 untouched=1 intact=1 photo=96x72 fnv=" || fail "images: refusal $i changed destination/photo"
    i=$((i+1))
done

# Transparent corners dead before capture, and on captured release too.
show x-images-button-boot --page "$im_button_page" --click page-view:2 --receipt ||
    fail "images: BUTTON/IMAGE boot"
im_rect=$(sed -n 's/^rmgui-showcase: HOT hotspot=images-button .* rect=\([0-9,]*\) .*/\1/p' "$out/x-images-button-boot.txt")
IFS=, read -r im_x im_y im_w im_h <<EOF
$im_rect
EOF
[ -n "$im_h" ] || fail "images: button geometry"
im_corner="$((im_x+2)),$((im_y+2))"
show x-images-button --page "$im_button_page" --click page-view:2 --click "$im_corner" --receipt \
    --pointer images-button --receipt --press --receipt --release --receipt \
    --drag images-button "$im_corner" --receipt \
    --click images-disable --receipt --click images-button --receipt \
    --click images-disable --click images-button --leave --receipt || fail "images: button run"
f=$out/x-images-button.txt
for check in '1 0 0 0' '2 1 0 0' '3 2 0 0' '4 1 1 0' '5 0 1 0' '6 3 1 1' '7 3 1 1' '8 1 2 0'; do
    set -- $check
    receipt_has "$f" "$1" "^rmgui-showcase: HOT hotspot=images-button .*frame=$2 state=.* count=$3 disabled=$4 mask=72x72 measure=72x72" || fail "images: frame/count/disabled receipt $1"
done
printf 'images: decode sizes, 12 transactional refusals, four fitted image_rects at three cell sizes, hover/press/focus/disabled frames and alpha-shaped click/release PASS\n'
