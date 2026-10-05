# shellcheck shell=sh
# A rect-only implementation activates at corners and publishes all-one maps.
shapes_page=$(page_of BUTTON)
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

# A retained device offset shifts the rescaled faces up instead of matching a fresh view.
show x-shapes-scroll-fresh --size 1440x1040 --scale 200 --page "$shapes_page" \
    --click page-view:1 --leave --advance 2000 --receipt ||
    fail "x-shapes-scroll-fresh did not run"
show x-shapes-scroll-rescaled --size 720x520 --scale 100 --page "$shapes_page" \
    --click page-view:1 --receipt --pointer shapes-scroll --wheel 4 --receipt \
    --resize 1440x1040@200 --leave --advance 2000 --receipt ||
    fail "x-shapes-scroll-rescaled did not run"
receipt_has "$out/x-shapes-scroll-rescaled.txt" 2 \
    '^rmgui-showcase: INPUT event=WHEEL .*target=shapes-scroll result=CHANGE value=[1-9][0-9]*$' ||
    fail "shapes scroll rescale: the initial viewport did not scroll"
shapes_hotspots() {
    awk -v n="$2" '
        /^rmgui-showcase: target=/ { ++r }
        r == n && $2 == "HOT" && $3 == "hotspot=shape" { print; ++rows }
        END { exit rows != 4 }
    ' "$1"
}
shapes_hotspots "$out/x-shapes-scroll-fresh.txt" 1 > "$out/x-shapes-scroll-fresh.lines" &&
    shapes_hotspots "$out/x-shapes-scroll-rescaled.txt" 3 > "$out/x-shapes-scroll-rescaled.lines" ||
    fail "shapes scroll rescale: missing shape hotspots"
cmp -s "$out/x-shapes-scroll-fresh.lines" "$out/x-shapes-scroll-rescaled.lines" ||
    fail "shapes scroll rescale: shape rects retain the old viewport offset"

# SHAPES publishes the viewport, not its thumb: its top-right pixel is inside
# the vertical thumb at offset zero. Move while held to prove a drag started.
rect=$(awk '$2=="HOT" && $3=="hotspot=shapes-scroll" {
    for(i=4;i<=NF;i++) if($i ~ /^rect=/) {print substr($i,6);exit}
}' "$out/x-shapes-scroll-rescaled.txt")
IFS=, read -r sx sy sw sh <<EOF
$rect
EOF
thumb="$((sx + sw - 1)),$((sy + 1))"
rect=$(awk '$2=="HOT" && $3=="hotspot=shapes-scroll" {
    for(i=4;i<=NF;i++) if($i ~ /^rect=/) {print substr($i,6);exit}
}' "$out/x-shapes-scroll-fresh.txt")
IFS=, read -r sx sy sw sh <<EOF
$rect
EOF
rescaled_bar="$((sx + sw - 1)),$((sy + 40))"
show x-shapes-scroll-held --size 720x520 --scale 100 --page "$shapes_page" \
    --click page-view:1 --pointer "$thumb" --press --pointer @0,40 --receipt \
    --resize 1440x1040@200 --pointer "$rescaled_bar" --receipt \
    --leave --advance 2000 --receipt || fail "x-shapes-scroll-held did not run"
receipt_has "$out/x-shapes-scroll-held.txt" 1 \
    '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=shapes-scroll result=CHANGE value=[1-9][0-9]*$' ||
    fail "shapes scroll rescale: the thumb drag did not start"
receipt_has "$out/x-shapes-scroll-held.txt" 2 \
    '^rmgui-showcase: INPUT event=POINTER_MOVE .*target=shapes-scroll result=NONE value=0$' ||
    fail "shapes scroll rescale: the rebuilt viewport retains a held drag"
shapes_hotspots "$out/x-shapes-scroll-held.txt" 3 > "$out/x-shapes-scroll-held.lines" ||
    fail "shapes scroll rescale: missing held-drag shape hotspots"
cmp -s "$out/x-shapes-scroll-fresh.lines" "$out/x-shapes-scroll-held.lines" ||
    fail "shapes scroll rescale: held-drag shape rects differ from the fresh view"
printf '%s\n' 'shapes: four BUTTON counters, transparent press/release and drag refusal, disabled refusal, rect-mode corner activation, kernel hit maps, snapshot lifetime and scroll/held-drag scale reset PASS'
