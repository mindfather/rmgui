#!/bin/sh
# Validate a TestLab rmgui-gpu-replay result directory as the host does:
# flat regular files with portable names, reserved names absent, at most 4096
# files and 8060928 bytes; gpu.json identity strings non-blank and not
# "unknown"; bench.json a JSON object; LOG holds the exact GL_RENDERER line;
# software renderers rejected unless --allow-software (local development only).
set -eu
usage() { echo 'usage: gpu_bench_contract.sh [--allow-software] OUTDIR LOG' >&2; exit 2; }
allow=0
if [ "${1:-}" = --allow-software ]; then allow=1; shift; fi
[ "$#" -eq 2 ] || usage
dir=$1
log=$2
fail() { echo "CONTRACT FAIL: $*" >&2; exit 1; }
[ -d "$dir" ] && [ ! -L "$dir" ] || fail "$dir is not a directory"
[ -f "$log" ] || fail "log $log missing"
count=0
total=0
entries=$(find "$dir" -mindepth 1 -maxdepth 1 | LC_ALL=C sort)
old_ifs=$IFS
IFS='
'
for path in $entries; do
    name=${path##*/}
    printf '%s\n' "$name" | LC_ALL=C grep -Eq '^[a-zA-Z0-9][a-zA-Z0-9._-]*$' ||
        fail "invalid file name: $name"
    case $name in summary.json|log-tail.txt) fail "reserved name written: $name" ;; esac
    [ ! -L "$path" ] && [ -f "$path" ] || fail "not a regular file: $name"
    size=$(wc -c < "$path")
    count=$((count + 1))
    total=$((total + size))
done
IFS=$old_ifs
[ "$count" -le 4096 ] || fail "$count files exceed 4096"
[ "$total" -le 8060928 ] || fail "$total bytes exceed 8060928"
[ -f "$dir/gpu.json" ] || fail 'gpu.json missing'
[ -f "$dir/bench.json" ] || fail 'bench.json missing'
jq -e 'type == "object" and
    ([.renderer, .vendor, .version] | all(type == "string" and
        (gsub("\\s"; "") | length > 0) and
        (ascii_downcase | test("^\\s*unknown\\s*$") | not)))' "$dir/gpu.json" > /dev/null ||
    fail 'gpu.json lacks non-blank renderer/vendor/version strings'
jq -e 'type == "object"' "$dir/bench.json" > /dev/null || fail 'bench.json is not a JSON object'
renderer=$(jq -r .renderer "$dir/gpu.json")
grep -Fxq "GL_RENDERER=$renderer" "$log" || fail "log lacks the line GL_RENDERER=$renderer"
software=0
printf '%s\n' "$renderer" |
    grep -Eiq 'llvmpipe|softpipe|swrast|software|swiftshader|^(angle|webkit|webgl)' && software=1
if [ "$software" = 1 ] && [ "$allow" = 0 ]; then
    fail "software renderer is not hardware evidence: $renderer"
fi
echo "CONTRACT PASS files=$count bytes=$total renderer=$renderer software=$software"
