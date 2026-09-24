#!/bin/sh
# package.sh — one built target directory as one downloadable archive, named
# for what it holds and the commit it was built from.
#
#   build/dist/<target>/rmgui-<version>-<target>-<commit12>.tar.gz
#   build/dist/<target>/rmgui-<version>-<target>-<commit12>.tar.gz.sha256
# build/dist/<target>/ belongs to this script and is replaced on each run.
#
# The archive holds a single directory of the same stem with exactly the
# package: include/rmgui/*.h, librmgui.a, libckdl.a, licenses/, rmgui.target
# (the consumer contract: compile_flags, libraries, consumer_link_flags),
# rmgui.source and SHA256SUMS over every other file in it. rmgui.source names
# the full commit and the make targets the caller ran to success on this tree
# before packaging; package.sh itself runs none of them.
#
# Refuses a tree that differs from its HEAD commit, so the name and
# rmgui.source name the source the tree holds. The archived products are
# whatever build/<target> holds: make the checked targets on this tree
# first. Output bytes depend only on those files and the commit: members
# are sorted, owned by 0:0 and stamped with the commit time.
#
# usage: package.sh native|wasm|wasm-eh|windows-x86_64|native-san
#                   <checked-make-target>...
set -eu

[ "$#" -ge 2 ] || {
    echo "usage: package.sh native|wasm|wasm-eh|windows-x86_64|native-san <checked-make-target>..." >&2
    exit 2
}
target=$1
case $target in
    native|wasm|wasm-eh|windows-x86_64|native-san) ;;
    *) echo "package: unknown target '$target'; expected native, wasm, wasm-eh, windows-x86_64 or native-san" >&2; exit 2 ;;
esac
shift
checked=$*
src=build/$target
dist=build/dist/$target

git() { command git -c safe.directory="$PWD" "$@"; }
[ -z "$(git status --porcelain --untracked-files=all)" ] ||
    { echo "package: the tree differs from HEAD; commit or clean it first" >&2; exit 1; }
commit=$(git rev-parse --verify HEAD)
commit_time=$(git log -1 --format=%ct HEAD)

for f in librmgui.a libckdl.a rmgui.target include/rmgui/rmgui.h \
         licenses/LICENSE licenses/ckdl-COPYING licenses/stb_truetype-LICENSE; do
    [ -s "$src/$f" ] || { echo "package: $src/$f is missing; run make $target" >&2; exit 1; }
done
grep -qx "target=$target" "$src/rmgui.target" ||
    { echo "package: $src/rmgui.target does not label target=$target" >&2; exit 1; }
version=$(sed -n 's/^version=//p' "$src/rmgui.target")
[ -n "$version" ] || { echo "package: $src/rmgui.target names no version" >&2; exit 1; }

stem=rmgui-$version-$target-$(printf '%.12s' "$commit")
stage=$dist/$stem
rm -rf "$dist"
mkdir -p "$stage/include/rmgui" "$stage/licenses"
cp "$src/librmgui.a" "$src/libckdl.a" "$src/rmgui.target" "$stage/"
cp "$src"/include/rmgui/*.h "$stage/include/rmgui/"
cp "$src"/licenses/* "$stage/licenses/"
printf 'commit=%s\nchecked=%s\n' "$commit" "$checked" > "$stage/rmgui.source"
(cd "$stage" && find . -type f ! -name SHA256SUMS | sed 's|^\./||' | LC_ALL=C sort |
    xargs sha256sum > SHA256SUMS)

tar -C "$dist" --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@$commit_time" --mode='u+rw,go+r,go-w' -cf "$dist/$stem.tar" "$stem"
gzip -n -9 "$dist/$stem.tar"
rm -rf "$stage"
(cd "$dist" && sha256sum "$stem.tar.gz" > "$stem.tar.gz.sha256")
printf 'package: %s\n' "$dist/$stem.tar.gz"
