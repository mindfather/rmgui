# shellcheck shell=sh
# A rect-only implementation activates at corners and publishes all-one maps.
shapes_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=BUTTON .*/\1/p' "$out/receipt-boot.txt")
images_page=$(sed -n 's/^rmgui-showcase: PAGE page=\([0-9]*\) label=IMAGES .*/\1/p' "$out/receipt-boot.txt")
[ -n "$shapes_page" ] && [ -n "$images_page" ] || fail "shapes: missing BUTTON/IMAGES page"
show x-shapes-map --page "$shapes_page" --click page-view:1 --receipt --click hit-mode --receipt --click hit-mode --receipt ||
    fail "x-shapes-map did not run"
awk '
    /^rmgui-showcase: target=/ { receipt++ }
    $2 == "SHAPE" {
        for (i=3; i<=NF; i++) { split($i, kv, "="); f[kv[1]]=kv[2] }
        s=f["shape"]; h=f["hits"]; m=f["mask"]; c=f["contains"];
        if (length(h)!=48 || length(m)!=48 || h!=c) bad=1;
        if (receipt==1) {
            initial[s]=h; oracle[s]=m;
            if (f["mode"]!="shape" || h!=m || h !~ /0/ || h !~ /1/) bad=1;
        } else if (receipt==2) {
            if (f["mode"]!="rect" || m!=oracle[s] || h !~ /^1+$/) bad=1;
            for (j=1;j<=48;j++)
                if ((substr(h,j,1)!=substr(initial[s],j,1)) != (substr(m,j,1)=="0")) bad=1;
        } else if (receipt==3 && (f["mode"]!="shape" || h!=initial[s])) bad=1;
        rows++;
    }
    END { exit bad || rows!=12 }
' "$out/x-shapes-map.txt" || fail "x-shapes-map: kernel verdicts must differ exactly outside each mask"

shapes_counter() {
    receipt_has "$1" "$2" "^rmgui-showcase: SHAPE shape=$3 mode=$4 count=$5 " ||
        fail "shapes: $3 expected counter=$5 mode=$4 in receipt $2"
}
index=0
for shape in rounded ellipse hexagon star; do
    rect=$(awk -v s="shape=$shape" '$2=="SHAPE" && $3==s {
        for(i=4;i<=NF;i++) if($i ~ /^rect=/) {print substr($i,6);exit}
    }' "$out/x-shapes-map.txt")
    IFS=, read -r sx sy sw sh <<EOF
$rect
EOF
    corner="$((sx + 1)),$((sy + 1))"
    show "x-shapes-$shape" --page "$shapes_page" --click page-view:1 \
        --pointer "shape:$index" --press --release --receipt \
        --click "$corner" --receipt \
        --pointer "shape:$index" --press --pointer "$corner" --release --receipt \
        --click hit-mode --click "$corner" --receipt \
        --click hit-mode --pointer "$corner" --press --pointer "shape:$index" --release --receipt \
        --click shape-disabled --click "shape:$index" --receipt \
        --click shape-disabled --click "shape:$index" --receipt || fail "x-shapes-$shape did not run"
    f="$out/x-shapes-$shape.txt"
    shapes_counter "$f" 1 "$shape" shape 1
    shapes_counter "$f" 2 "$shape" shape 1
    shapes_counter "$f" 3 "$shape" shape 1
    shapes_counter "$f" 4 "$shape" rect 2
    shapes_counter "$f" 5 "$shape" shape 2
    shapes_counter "$f" 6 "$shape" shape 2
    shapes_counter "$f" 7 "$shape" shape 3
    index=$((index + 1))
done

# Captured release outside the sheet must not leave a press latched.
show x-shapes-leave --page "$shapes_page" --click page-view:1 --pointer shape:3 --press --leave --release \
    --click shape:3 --receipt || fail "x-shapes-leave did not run"
shapes_counter "$out/x-shapes-leave.txt" 1 star shape 1
# Resources survive old snapshot generations on page leave and scale changes.
show x-shapes-lifetime --page "$shapes_page" --click page-view:1 --click shape:0 \
    --page "$images_page" --page "$shapes_page" --click page-view:1 \
    --click shape:0 --resize 2360x1520@200 --click shape:0 --receipt || fail "x-shapes-lifetime did not run"
shapes_counter "$out/x-shapes-lifetime.txt" 1 rounded shape 1
printf '%s\n' 'shapes: four BUTTON counters, transparent press/release and drag refusal, disabled refusal, rect-mode corner activation, kernel hit maps and snapshot lifetime PASS'
