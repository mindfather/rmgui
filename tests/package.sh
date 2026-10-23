#!/bin/sh
# package.sh — library archives carry README.md and its checksum;
# showcase archives do not carry README.md.
# usage: sh tests/package.sh <archive.tar.gz>
set -eu

[ "$#" -eq 1 ] || { echo "usage: sh tests/package.sh <archive.tar.gz>" >&2; exit 2; }
archive=$1
stem=${archive##*/}
stem=${stem%.tar.gz}
fail() { echo "package: FAIL $archive: $*" >&2; exit 1; }
members=$(tar -tzf "$archive") || fail 'cannot list archive'
label=$(tar -xzOf "$archive" "$stem/rmgui.target") || fail 'missing rmgui.target'
target=$(printf '%s\n' "$label" | sed -n 's/^target=//p')
case $target in
    native|native-san|wasm|wasm-eh|windows-x86_64|macos-arm64)
        printf '%s\n' "$members" | grep -Fx "$stem/README.md" >/dev/null ||
            fail 'missing README.md'
        sums=$(tar -xzOf "$archive" "$stem/SHA256SUMS") || fail 'missing SHA256SUMS'
        printf '%s\n' "$sums" | grep -Eq '^[[:xdigit:]]{64}  README\.md$' ||
            fail 'SHA256SUMS does not list README.md'
        ;;
    showcase-linux-x86_64|showcase-windows-x86_64|showcase-macos-arm64|showcase-web)
        if printf '%s\n' "$members" | grep -Fx "$stem/README.md" >/dev/null; then
            fail 'showcase archive contains README.md'
        fi
        ;;
    *) fail "unknown target '$target'" ;;
esac
printf 'package: %s README.md contract PASS\n' "$archive"
