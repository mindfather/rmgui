#!/bin/sh
# package.sh — one built target as one downloadable archive, named for what
# it holds and the commit it was built from.
#
#   build/dist/<target>/rmgui-<version>-<target>-<commit12>.tar.gz
#   build/dist/<target>/rmgui-<version>-<target>-<commit12>.tar.gz.sha256
# build/dist/<target>/ belongs to this script and is replaced on each run.
#
# The archive holds a single directory of the same stem. A library target
# (native, wasm, wasm-eh, windows-x86_64, macos-arm64, native-san) holds
# exactly the package: README.md, include/rmgui/*.h, librmgui.a, licenses/,
# rmgui.target (the consumer contract: compile_flags, libraries,
# consumer_link_flags).
# A showcase target holds exactly the showcase linked from one library
# build, which embeds its faces and reads no file at run time:
#   showcase-linux-x86_64    rmgui-showcase, the scripted CLI host, and
#                            rmgui-showcase-window, the X11 window (make
#                            showcase-native showcase-x11, build/native)
#   showcase-windows-x86_64  rmgui-showcase-window.exe, the Win32 window,
#                            alone (make showcase-win32,
#                            build/windows-x86_64)
#   showcase-macos-arm64     rmgui-showcase, the scripted CLI host, and
#                            rmgui-showcase-window, the Cocoa window, bare
#                            and as a double-clickable .app bundle (make
#                            showcase-macos-arm64 showcase-macos-arm64-window,
#                            build/macos-arm64)
#   showcase-web             CPU and GPU static pages and their JS/Wasm
#                            payloads (make showcase-web, build/wasm-eh)
#   showcase-src             showcase/, web/, assets/, skins/ and tools/bin2c.c;
#                            build.sh builds the native CLI against an
#                            extracted library package, without library source
# and licenses/: that library's notices plus the faces' (noto-OFL.txt), and
# rmgui.target: a program's label, not a consumer contract — the library
# label's name, version, abi, then target=<showcase target>, the library's
# toolchain and licenses (theirs plus noto-OFL.txt), in the library order.
# Every archive also holds rmgui.source and SHA256SUMS over every other file
# in it. rmgui.source names the full commit and the make targets the caller
# ran to success on this tree before packaging; package.sh itself runs none
# of them. The version is the library build's rmgui.target label.
#
# Refuses a tree that differs from its HEAD commit, so the name and
# rmgui.source name the source the tree holds. The archived products are
# whatever build/ holds: make the checked targets on this tree first. Output
# bytes depend only on those files and the commit: members are sorted, owned
# by 0:0, readable by all (executable by all where the owner may execute,
# whatever the umask) and stamped with the commit time.
#
# usage: package.sh <target> <checked-make-target>...
set -eu

targets='native, wasm, wasm-eh, windows-x86_64, macos-arm64, native-san, showcase-linux-x86_64, showcase-windows-x86_64, showcase-macos-arm64, showcase-web or showcase-src'
[ "$#" -ge 2 ] || {
    echo "usage: package.sh <target> <checked-make-target>...; <target> is $targets" >&2
    exit 2
}
target=$1
shift
checked=$*
# lib: the library build the target is or links; make: the target that
# builds it; the positional parameters: the products it archives.
case $target in
    native|wasm|wasm-eh|windows-x86_64|macos-arm64|native-san)
        lib=$target make=$target
        set -- "build/$lib/librmgui.a" ;;
    showcase-linux-x86_64)
        lib=native make='showcase-native showcase-x11'
        set -- build/native/rmgui-showcase build/native/rmgui-showcase-window ;;
    showcase-windows-x86_64)
        lib=windows-x86_64 make=showcase-win32
        set -- build/windows-x86_64/rmgui-showcase-window.exe ;;
    showcase-macos-arm64)
        lib=macos-arm64 make='showcase-macos-arm64 showcase-macos-arm64-window'
        set -- build/macos-arm64/rmgui-showcase build/macos-arm64/rmgui-showcase-window ;;
    showcase-web)
        lib=wasm-eh make=showcase-web
        set --
        while IFS= read -r file; do
            set -- "$@" "build/showcase-web/$file"
        done < tools/showcase-web.files ;;
    showcase-src)
        lib=native make=showcase-native
        set -- tools/bin2c.c assets/fonts/*.ttf assets/tycoon/*.glb \
            tests/fixtures/image_jpeg_showcase.png tests/fixtures/image_jpeg_baseline.jpg \
            tests/fixtures/image_jpeg_progressive.jpg \
            tests/fixtures/image_jpeg_showcase_lossy.webp \
            tests/fixtures/image_jpeg_showcase_lossless.webp ;;
    *) echo "package: unknown target '$target'; expected $targets" >&2; exit 2 ;;
esac
src=build/$lib
dist=build/dist/$target

git() { command git -c safe.directory="$PWD" "$@"; }
[ -z "$(git status --porcelain --untracked-files=all)" ] ||
    { echo "package: the tree differs from HEAD; commit or clean it first" >&2; exit 1; }
commit=$(git rev-parse --verify HEAD)
commit_time=$(git log -1 --format=%ct HEAD)

need() {
    for f; do
        [ -s "$f" ] || { echo "package: $f is missing; run make $make" >&2; exit 1; }
    done
}
need "$@" "$src/rmgui.target"
notices=$(sed -n 's/^licenses=//p' "$src/rmgui.target")
[ -n "$notices" ] || { echo "package: $src/rmgui.target lists no licenses" >&2; exit 1; }
for notice in $notices; do need "$src/$notice"; done
[ "$target" != "$lib" ] || need README.md "$src/include/rmgui/rmgui.h"
grep -qx "target=$lib" "$src/rmgui.target" ||
    { echo "package: $src/rmgui.target does not label target=$lib" >&2; exit 1; }
version=$(sed -n 's/^version=//p' "$src/rmgui.target")
[ -n "$version" ] || { echo "package: $src/rmgui.target names no version" >&2; exit 1; }

stem=rmgui-$version-$target-$(printf '%.12s' "$commit")
stage=$dist/$stem
rm -rf "$dist"
mkdir -p "$stage/licenses"
if [ "$target" = showcase-src ]; then
    mkdir -p "$stage/tools" "$stage/assets/fonts" "$stage/assets/tycoon" \
        "$stage/tests/fixtures"
    cp -R showcase web "$stage/"
    cp rmgui/core/skin/skin_art.h rmgui/core/skin/skin_internal.h \
        rmgui/gpu/target/target_clip.h rmgui/gpu/target/target_source_internal.h \
        "$stage/showcase/"
    cp rmgui/gpu/native/native_solid.h "$stage/showcase/gpu/"
    cp tools/bin2c.c "$stage/tools/"
    # Ship the same source that paints built-ins, not a dump of their current pixels.
    kit=$stage/skins
    mkdir -p "$kit"
    cp LICENSE tools/skins/README.md tools/skins/bake.c \
        rmgui/core/skin/skin_art.h rmgui/core/skin/skin_source.h "$kit/"
    for id in remix experience lion; do
        mkdir -p "$kit/$id"
        cp "rmgui/core/skin/skin_builtin_$id.c" "$kit/$id/artwork.c"
        ${CC:-cc} -std=c11 -Wall -Wextra -Werror -pedantic -DRMGUI_SKIN_AUTHORING \
            -I"$kit" -I"$src/include/rmgui" -I"$src/include" \
            "$kit/bake.c" "$kit/$id/artwork.c" -L"$src" -lrmgui -lm -o "$dist/bake"
        "$dist/bake" --sources "$kit/$id"
    done
    rm "$dist/bake"
    python3 tools/skin-pack.py "$kit" "$version" "$commit" \
        "$(sed -n 's/^abi=//p' "$src/rmgui.target")"
    cp assets/fonts/*.ttf "$stage/assets/fonts/"
    cp assets/tycoon/*.glb "$stage/assets/tycoon/"
    cp tests/fixtures/image_jpeg_showcase.png tests/fixtures/image_jpeg_baseline.jpg \
        tests/fixtures/image_jpeg_progressive.jpg \
        tests/fixtures/image_jpeg_showcase_lossy.webp \
        tests/fixtures/image_jpeg_showcase_lossless.webp "$stage/tests/fixtures/"
    cat > "$stage/build.sh" <<'EOF'
#!/bin/sh
# Usage: sh build.sh /path/to/extracted/rmgui-native-package
# CC, CFLAGS and LDFLAGS may select a compatible compiler and library profile.
set -eu
[ "$#" -eq 1 ] || { echo "usage: sh build.sh <rmgui-package>" >&2; exit 2; }
package=$(CDPATH= cd "$1" && pwd)
CDPATH= cd "$(dirname "$0")"
mkdir -p build
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
    tools/bin2c.c -o build/bin2c
build/bin2c assets/fonts/NotoSans-Regular.ttf assets/fonts/NotoSans-Bold.ttf \
    assets/fonts/NotoSans-Italic.ttf assets/fonts/NotoSerif-Regular.ttf \
    assets/fonts/NotoSerif-Italic.ttf assets/fonts/NotoSansMono-Regular.ttf \
    assets/fonts/NotoSansMono-Bold.ttf assets/tycoon/start.glb \
    assets/tycoon/volume.glb assets/tycoon/bell.glb assets/tycoon/bug.glb \
    assets/tycoon/gear.glb tests/fixtures/image_jpeg_showcase.png \
    tests/fixtures/image_jpeg_baseline.jpg \
    tests/fixtures/image_jpeg_progressive.jpg \
    tests/fixtures/image_jpeg_showcase_lossy.webp \
    tests/fixtures/image_jpeg_showcase_lossless.webp > build/faces.c
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
    -Wframe-larger-than=4096 ${CFLAGS:-} -I"$package/include" -I"$package/include/rmgui" \
    showcase/*.c build/faces.c -L"$package" -lrmgui -lm \
    ${LDFLAGS:-} -o build/rmgui-showcase
EOF
else
    cp "$@" "$stage/"
fi
for notice in $notices; do cp "$src/$notice" "$stage/licenses/"; done
if [ "$target" = showcase-macos-arm64 ]; then
    # The window host also ships as a double-clickable bundle: Finder
    # launches it without a terminal, and NSHighResolutionCapable keeps the
    # sheet 1:1 on a Retina screen. The bundle's copy is a hardlink of the
    # bare binary beside it: tar records the second name as a link to the
    # first, so the archive carries the ~1 MiB binary once and extraction
    # materializes both paths.
    app="$stage/rmgui-showcase-window.app/Contents"
    mkdir -p "$app/MacOS"
    ln "$stage/rmgui-showcase-window" \
        "$app/MacOS/rmgui-showcase-window"
    {
        printf '<?xml version="1.0" encoding="UTF-8"?>\n'
        printf '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN"'
        printf ' "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
        printf '<plist version="1.0">\n<dict>\n'
        printf '\t<key>CFBundleExecutable</key>\n'
        printf '\t<string>rmgui-showcase-window</string>\n'
        printf '\t<key>CFBundleIdentifier</key>\n'
        printf '\t<string>com.mindfather.rmgui-showcase-window</string>\n'
        printf '\t<key>CFBundleName</key>\n'
        printf '\t<string>rmgui-showcase-window</string>\n'
        printf '\t<key>CFBundlePackageType</key>\n\t<string>APPL</string>\n'
        printf '\t<key>CFBundleShortVersionString</key>\n'
        printf '\t<string>%s</string>\n' "$version"
        printf '\t<key>CFBundleVersion</key>\n'
        printf '\t<string>%s</string>\n' "$(printf '%.12s' "$commit")"
        printf '\t<key>LSMinimumSystemVersion</key>\n\t<string>27.0</string>\n'
        printf '\t<key>NSHighResolutionCapable</key>\n\t<true/>\n'
        printf '</dict>\n</plist>\n'
    } > "$app/Info.plist"
fi
if [ "$target" = "$lib" ]; then
    mkdir -p "$stage/include/rmgui"
    cp "$src/rmgui.target" "$stage/"
    cp README.md "$stage/"
    cp "$src"/include/rmgui/*.h "$stage/include/rmgui/"
else
    cp assets/fonts/OFL.txt "$stage/licenses/noto-OFL.txt"
    { sed -n -e '/^name=/p' -e '/^version=/p' -e '/^abi=/p' "$src/rmgui.target"
      printf 'target=%s\n' "$target"
      sed -n '/^toolchain=/p' "$src/rmgui.target"
      sed -n 's|^licenses=\(.*\)$|licenses=\1 licenses/noto-OFL.txt|p' "$src/rmgui.target"
    } > "$stage/rmgui.target"
fi
printf 'commit=%s\nchecked=%s\n' "$commit" "$checked" > "$stage/rmgui.source"
(cd "$stage" && find . -type f ! -name SHA256SUMS | sed 's|^\./||' | LC_ALL=C sort |
    xargs sha256sum > SHA256SUMS)

tar -C "$dist" --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@$commit_time" --mode='u+rw,go+rX,go-w' -cf "$dist/$stem.tar" "$stem"
gzip -n -9 "$dist/$stem.tar"
rm -rf "$stage"
(cd "$dist" && sha256sum "$stem.tar.gz" > "$stem.tar.gz.sha256")
printf 'package: %s\n' "$dist/$stem.tar.gz"
