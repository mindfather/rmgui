#!/bin/sh
# package.sh — library archives carry README.md and its checksum;
# showcase archives omit the library README.md at their root.
# Every archive carries the verbatim Unicode notice, label and checksum entry.
# usage: sh tests/package.sh <archive.tar.gz>
set -eu

[ "$#" -eq 1 ] || { echo "usage: sh tests/package.sh <archive.tar.gz>" >&2; exit 2; }
archive=$1
stem=${archive##*/}
stem=${stem%.tar.gz}
fail() { echo "package: FAIL $archive: $*" >&2; exit 1; }
members=$(tar -tzf "$archive") || fail 'cannot list archive'
# The release publisher refuses an archive whose inflated tar exceeds 64 MiB.
inflated=$(gzip -dc "$archive" | wc -c)
[ "$inflated" -le 67108864 ] ||
    fail "inflates to $inflated bytes, past the publisher's 67108864-byte cap"
label=$(tar -xzOf "$archive" "$stem/rmgui.target") || fail 'missing rmgui.target'
target=$(printf '%s\n' "$label" | sed -n 's/^target=//p')
unicode_license=$(dirname "$0")/../assets/unicode/UNICODE-LICENSE.txt
printf '%s\n' "$members" | grep -Fx "$stem/licenses/rmgui-unicode-LICENSE.txt" >/dev/null ||
    fail 'missing licenses/rmgui-unicode-LICENSE.txt'
printf '%s\n' "$label" |
    grep -Eq '^licenses=(.* )?licenses/rmgui-unicode-LICENSE\.txt( |$)' ||
    fail 'rmgui.target does not list licenses/rmgui-unicode-LICENSE.txt'
tar -xzOf "$archive" "$stem/licenses/rmgui-unicode-LICENSE.txt" |
    cmp - "$unicode_license" || fail 'Unicode notice differs from the source'
sums=$(tar -xzOf "$archive" "$stem/SHA256SUMS") || fail 'missing SHA256SUMS'
printf '%s\n' "$sums" |
    grep -Eq '^[[:xdigit:]]{64}  licenses/rmgui-unicode-LICENSE\.txt$' ||
    fail 'SHA256SUMS does not list licenses/rmgui-unicode-LICENSE.txt'
! printf '%s\n' "$members" | grep -Fx "$stem/licenses/unicode-LICENSE.txt" >/dev/null ||
    fail 'ships the Unicode notice under its old name too'
case $target in
    native|native-san|wasm|wasm-eh|windows-x86_64|macos-arm64)
        printf '%s\n' "$members" | grep -Fx "$stem/README.md" >/dev/null ||
            fail 'missing README.md'
        printf '%s\n' "$sums" | grep -Eq '^[[:xdigit:]]{64}  README\.md$' ||
            fail 'SHA256SUMS does not list README.md'
        ;;
    showcase-src|showcase-linux-x86_64|showcase-windows-x86_64|showcase-macos-arm64|showcase-web)
        if printf '%s\n' "$members" | grep -Fx "$stem/README.md" >/dev/null; then
            fail 'showcase archive contains README.md'
        fi
        ;;
    *) fail "unknown target '$target'" ;;
esac
if [ "$target" = showcase-web ]; then
    for file in index.html gpu.html rmgui.js \
        rmgui-showcase.js rmgui-showcase.wasm rmgui-gpu.js rmgui-gpu.wasm; do
        printf '%s\n' "$members" | grep -Fx "$stem/$file" >/dev/null ||
            fail "web archive missing $file"
    done
fi
if [ "$target" = showcase-src ]; then
    for member in "$stem"/skins/ "$stem"/skins/remix/ "$stem"/skins/experience/ "$stem"/skins/lion/; do
        case "$member" in
            "$stem"/skins/) files='LICENSE README.md skin_art.h skin_source.h bake.c' ;;
            *) files='artwork.c recipes.kdl light.kdl dark.kdl pack.kdl' ;;
        esac
        for file in $files; do
            printf '%s\n' "$members" | grep -Fx "$member$file" >/dev/null ||
                fail "missing skin source $member$file"
        done
    done
    [ "$(printf '%s\n' "$members" | grep -c "^$stem/skins/.*[^/]$")" -eq 20 ] ||
        fail 'unexpected skin source members'
    for file in build.sh tools/bin2c.c web/index.html web/gpu.html web/rmgui.js \
        showcase/rmgui_host_cli.c showcase/rmgui_showcase.h \
        showcase/rmgui_showcase_assets.c showcase/rmgui_showcase_assets.h \
        showcase/gpu/rmgui_showcase_gpu.c showcase/window/rmgui_host_x11.c \
        licenses/LICENSE licenses/noto-OFL.txt rmgui.source SHA256SUMS \
        assets/fonts/NotoSans-Regular.ttf assets/fonts/NotoSans-Bold.ttf \
        assets/fonts/NotoSans-Italic.ttf assets/fonts/NotoSerif-Regular.ttf \
        assets/fonts/NotoSerif-Italic.ttf assets/fonts/NotoSansMono-Regular.ttf \
        assets/fonts/NotoSansMono-Bold.ttf assets/tycoon/start.glb \
        assets/tycoon/volume.glb assets/tycoon/bell.glb assets/tycoon/bug.glb \
        assets/tycoon/gear.glb showcase/rmgui_showcase_page_image_formats.c \
        tests/fixtures/image_jpeg_showcase.png tests/fixtures/image_jpeg_baseline.jpg \
        tests/fixtures/image_jpeg_progressive.jpg \
        tests/fixtures/image_jpeg_showcase_lossy.webp \
        tests/fixtures/image_jpeg_showcase_lossless.webp; do
        printf '%s\n' "$members" | grep -Fx "$stem/$file" >/dev/null ||
            fail "source archive missing $file"
    done
    printf '%s\n' "$members" | while IFS= read -r member; do
        case ${member#"$stem"/} in
            ''|build.sh|rmgui.source|rmgui.target|SHA256SUMS|licenses/|licenses/*|\
            skins/|skins/*|\
            tools/|tools/bin2c.c|assets/|assets/fonts/|assets/fonts/*.ttf|\
            assets/tycoon/|assets/tycoon/*.glb|web/|web/*.html|web/*.js|\
            tests/|tests/fixtures/|tests/fixtures/image_jpeg_showcase.png|\
            tests/fixtures/image_jpeg_baseline.jpg|\
            tests/fixtures/image_jpeg_progressive.jpg|\
            tests/fixtures/image_jpeg_showcase_lossy.webp|\
            tests/fixtures/image_jpeg_showcase_lossless.webp|\
            showcase/|showcase/*.c|showcase/*.h|showcase/window/|showcase/window/*.m|\
            showcase/gpu/) ;;
            *) fail "unexpected source archive member $member" ;;
        esac
    done
    includes=$(tar -xzOf "$archive" --wildcards "$stem/showcase/*.c" \
        "$stem/showcase/*.h" "$stem/showcase/*.m") || fail 'cannot read showcase sources'
    if printf '%s\n' "$includes" | grep -Eq \
        '#[[:space:]]*include[[:space:]]*["<](\.\./rmgui/|rmgui/([^">]*/|[^">]*_internal\.h))'; then
        fail 'showcase source includes a private library header'
    fi
fi
printf 'package: %s layout contract PASS\n' "$archive"
