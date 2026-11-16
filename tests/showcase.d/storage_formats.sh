# shellcheck shell=sh
# Decode refusals retain immutable art; revisions select a different pinned
# source generation. Layout mutations publish real damage, not just captions.
formats_page=$(page_of 'Image formats')
show x-formats-live --size 1280x800 --page "$formats_page" \
    --click image-decode-jpeg --receipt --click image-limits \
    --click image-decode-webp-lossy --click image-generation --receipt \
    --click image-limits --click image-decode-png --receipt ||
    fail "Image formats live controls refused"
f=$out/x-formats-live.txt
receipt_has "$f" 1 'HOT hotspot=image-state .*selected=1 rc=0 dimension=16384 ' &&
receipt_has "$f" 2 'HOT hotspot=image-state .*selected=2 rc=-1 dimension=1 refused=4 generation=2 preserved=1' &&
receipt_has "$f" 3 'HOT hotspot=image-state .*selected=0 rc=0 dimension=16384 refused=0 generation=2 preserved=1' ||
    fail "Image formats did not decode, refuse transactionally and retain source revisions"
set -- --size 1280x800 --page "$formats_page" --receipt
jpeg_orientation=1
while [ "$jpeg_orientation" -le 8 ]; do
    set -- "$@" --click image-jpeg-next --receipt
    jpeg_orientation=$((jpeg_orientation + 1))
done
show x-jpeg-views "$@" || fail "JPEG progressive and orientation views refused"
f=$out/x-jpeg-views.txt
receipt_has "$f" 1 'HOT hotspot=image-jpeg-state .*orientation=0 dimensions=32x24' ||
    fail "JPEG progressive view did not decode the real fixture"
jpeg_orientation=1
while [ "$jpeg_orientation" -le 8 ]; do
    jpeg_dimensions=32x24
    [ "$jpeg_orientation" -lt 5 ] || jpeg_dimensions=24x32
    receipt_has "$f" "$((jpeg_orientation + 1))" \
        "HOT hotspot=image-jpeg-state .*orientation=$jpeg_orientation dimensions=$jpeg_dimensions" ||
        fail "JPEG EXIF orientation $jpeg_orientation did not publish the expected geometry"
    jpeg_orientation=$((jpeg_orientation + 1))
done
storage_page=$(page_of 'Layout storage / damage')
show x-storage-live --size 1280x800 --page "$storage_page" \
    --click storage-append --receipt --click storage-unchanged --receipt \
    --click storage-collapse --receipt --click storage-text --click storage-hidden --receipt \
    --click storage-capacity --click storage-append --receipt ||
    fail "Layout storage live controls refused"
f=$out/x-storage-live.txt
receipt_has "$f" 1 'HOT hotspot=storage-state .*nodes=3 capacity=3 .*rc=-1 preserved=1 ' &&
receipt_has "$f" 2 'HOT hotspot=storage-state .*damage=0 collapsed=0 rc=0 ' &&
receipt_has "$f" 3 'HOT hotspot=storage-state .*damage=1 collapsed=1 rc=0 ' &&
receipt_has "$f" 4 'HOT hotspot=storage-state .*hidden=1 text=borrowed 1 ' &&
receipt_has "$f" 5 'HOT hotspot=storage-state .*nodes=4 capacity=12 .*rc=0 preserved=1 ' ||
    fail "Layout storage did not preserve refused output, damage/collapse or resized caller capacity"
printf 'showcase storage and formats: transactional limits, source generations, progressive/EXIF JPEG and damage controls PASS\n'
