# The Settings INTERFACE import request is host transport only: each activation
# bumps a serial once, without changing the installed declaration. The sheet
# dimensions printed inside the window follow resize and UI scale.
show x-import --page 0 --click settings --click interface-tab --receipt \
    --click import --receipt --click import --receipt ||
    fail 'x-import: interface import control cannot be activated twice'
for pair in '1 0' '2 1' '3 2'; do
    set -- $pair
    receipt_has "$out/x-import.txt" "$1" "^rmgui-showcase: IMPORT serial=$2\$" ||
        fail "x-import: activation $1 has wrong import serial"
    receipt_has "$out/x-import.txt" "$1" '^rmgui-showcase: target=.*style-generation=1$' ||
        fail "x-import: activation $1 changed the installed style"
done

show x-import-size --size 2360x1520 --scale 200 --page 0 \
    --click settings --click interface-tab --receipt \
    --resize 1440x1040@200 --receipt ||
    fail 'x-import: scaled Settings did not survive resize'
receipt_has "$out/x-import-size.txt" 1 \
    'text="Device 2360x1520  Logical 1180x760  Scale 200%"' ||
    fail 'x-import: the Settings readout did not report the initial scaled sheet'
receipt_has "$out/x-import-size.txt" 2 \
    'text="Device 1440x1040  Logical 720x520  Scale 200%"' ||
    fail 'x-import: the Settings readout did not follow resize'
for extent in 1180x760 720x520; do
    show "x-import-$extent" --offer-renderer --size "$extent" --page 0 --click settings \
        --click interface-tab --receipt ||
        fail "x-import: Settings did not fit $extent"
    receipt_has "$out/x-import-$extent.txt" 1 '^rmgui-showcase: HOT hotspot=import ' ||
        fail "x-import: the import control is not visible at $extent"
    receipt_has "$out/x-import-$extent.txt" 1 \
        '^rmgui-showcase: TEXT .*inside=1 truncated=0 .*text="Device ' ||
        fail "x-import: the size readout is clipped at $extent"
done
