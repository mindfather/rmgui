#!/bin/sh
# Validate a TestLab rmgui-gpu-replay result directory as the host does:
# flat regular files with portable names, reserved names absent, at most 4096
# files and 8060928 bytes; gpu.json identity strings non-blank and not
# "unknown"; bench.json a JSON object; LOG holds the exact GL_RENDERER line;
# software renderers rejected unless --allow-software (local development only).
set -eu
usage() { echo 'usage: gpu_bench_contract.sh [--allow-software] [--self-test] OUTDIR LOG' >&2; exit 2; }
allow=0
self_test=0
if [ "${1:-}" = --allow-software ]; then allow=1; shift; fi
if [ "${1:-}" = --self-test ]; then self_test=1; shift; fi
[ "$#" -eq 2 ] || usage
dir=$1
log=$2
fail() { echo "CONTRACT FAIL: $*" >&2; exit 1; }
if [ "$self_test" = 1 ]; then
    work=$(mktemp -d "${TMPDIR:-/tmp}/gpu-bench-contract.XXXXXX")
    trap 'rm -rf "$work"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' HUP TERM
    option=
    if [ "$allow" = 1 ]; then option=--allow-software; fi
    if ! sh "$0" $option "$dir" "$log" > "$work/control.log" 2>&1; then
        cat "$work/control.log" >&2
        fail 'positive fixture'
    fi
    echo 'CONTRACT_CONTROL PASS positive_fixture'
    jq -e 'any(.scenes[]; .name|test("^showcase/Desktop-Environment(-hover)?@[12]x$"))' \
      "$dir/bench.json" > /dev/null || fail 'self-test requires Desktop Environment scenes'
    mkdir "$work/out"
    cp "$dir/gpu.json" "$work/out/gpu.json"
    jq -c '.scenes |= map(if (.name|test("^showcase/Desktop-Environment(-hover)?@[12]x$"))
        then del(.native.mesh.mesh_draws,.native.mesh.conversions,.native.mesh.uploads)
        else . end)' "$dir/bench.json" > "$work/out/bench.json"
    if sh "$0" $option "$work/out" "$log" > "$work/control.log" 2>&1; then
        fail 'accepted missing native taskbar mesh counters'
    fi
    grep -Fq 'native benchmark record contract' "$work/control.log" || {
        cat "$work/control.log" >&2
        fail 'missing mesh fixture failed for an unrelated reason'
    }
    echo 'CONTRACT_CONTROL PASS rejected=missing_mesh'
    for corruption in missing_scene reordered_scene cpu_fallback missing_retention flat_panes; do
        jq -c --arg corruption "$corruption" '
          if $corruption=="missing_scene" then .scenes |= .[:-1]
          elif $corruption=="reordered_scene" then
            .scenes[-1] as $last | .scenes[-1]=.scenes[-2] | .scenes[-2]=$last
          elif $corruption=="missing_retention" then .scenes[-7].native.counters_steady.layers_reused=0
          elif $corruption=="flat_panes" then .scenes[-4].stream.ops.LAYER_SHADOW=0
          else .scenes[-1].native.cpu_fallbacks_observed=1 end
        ' "$dir/bench.json" > "$work/out/bench.json"
        if sh "$0" $option "$work/out" "$log" > "$work/control.log" 2>&1; then
            fail "accepted guibench $corruption"
        fi
        grep -Fq 'native benchmark record contract' "$work/control.log" || {
            cat "$work/control.log" >&2
            fail "guibench $corruption failed for an unrelated reason"
        }
        echo "CONTRACT_CONTROL PASS rejected=guibench_$corruption"
    done
    exit
fi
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
jq -e '
  def counter: type=="number" and .>=0 and floor==.;
  def timing:
    .==null or (type=="object" and (.n|counter) and .n>0 and
      all(.median_ms,.p95_ms,.min_ms,.max_ms,.mean_ms; type=="number" and .>=0));
  def mesh:
    type=="object" and
    all(.insertions,.mesh_draws,.conversions,.uploads,.retained_hits,.cpu_rasterizations; counter) and
    has("gpu_ms") and .gpu_ms==null and .gpu_timing=="included_in_frame_total" and
    has("cpu_prepare_ms") and (.cpu_prepare_ms|timing) and
    has("draw_submit_ms") and (.draw_submit_ms|timing) and
    has("check") and (.check==null or .check=="PASS" or .check=="FAIL") and
    (.first_frame|type)=="object" and
    all(.first_frame.mesh_draws,.first_frame.conversions,.first_frame.uploads; counter);
  (["anim-400","effects-24","effects-96","panes-24","chart-4096","images-200","anim-4000"] |
    map("guibench/\(.)@1x")) as $guibench |
  .summary.scenes==102 and (.scenes|length)==102 and
  [.scenes[-7:][].name]==$guibench and
  all(.scenes[-7:][];
    .kind=="synthetic" and .width==1280 and .height==800 and .dpr==1 and
    .status=="PASS" and .native.status=="PASS" and
    .native.output_fingerprint.algorithm=="fnv1a64" and
    (.native.output_fingerprint.value|test("^[0-9a-f]{16}$")) and
    .native.output_fingerprint.region==[0,0,1280,800]) and
  all(.scenes[-7:][] | select((.stream.ops.LAYER // 0)+(.stream.ops.LAYER_SHADOW // 0)>0);
    .native.counters_steady.layers_rendered==0 and
    .native.counters_steady.layers_reused==((.stream.ops.LAYER // 0)+2*(.stream.ops.LAYER_SHADOW // 0))) and
  .scenes[-4].stream.ops.LAYER_SHADOW==24 and
  (.scenes|type)=="array" and (.scenes|length)>0 and
  all(.scenes[];
    (has("replay")|not) and
    .native.mode=="NATIVE" and
    (.native.status | IN("PASS","FAIL","REFUSED","CAPACITY","ERROR")) and
    (.native.class_gpu_profile.available==false) and
    (.native.mesh|mesh) and
    (if .native.prepare_verdict==null then .native.stage=="record" or .native.stage=="create"
     else (.native.prepare_verdict.result|type)=="string" and
       (.native.prepare_verdict | has("opcode") and has("command_index") and has("capacity_kind")) end) and
    (if .native.status=="REFUSED" then .native.check==null
     elif .native.status=="PASS" then
       .native.prepare_verdict.result=="OK" and .native.check.status=="PASS" and
       .native.end_to_end.n>0 and .native.counters_steady.cpu_fallbacks==0 and
       .native.cpu_fallbacks_observed==0 and
       (.native.steady_max | has("ui_draws") and has("glyph_upload_bytes") and
         has("image_upload_bytes") and has("readbacks")) and
       (.native.counters_steady.commands|length)==43 and
       (.native.counters_steady.flushes|length)==5 and
       (.native.counters_steady.gpu_bytes|length)==8 and
       (.native.counters_steady.peak_gpu_bytes|length)==8
     else true end)) and
  (.summary.native | has("passed") and has("refused") and has("capacity") and has("failed") and has("errors"))
  ' "$dir/bench.json" > /dev/null || fail 'native benchmark record contract'
renderer=$(jq -r .renderer "$dir/gpu.json")
grep -Fxq "GL_RENDERER=$renderer" "$log" || fail "log lacks the line GL_RENDERER=$renderer"
software=0
printf '%s\n' "$renderer" |
    grep -Eiq 'llvmpipe|softpipe|swrast|software|swiftshader|^(angle|webkit|webgl)' && software=1
if [ "$software" = 1 ] && [ "$allow" = 0 ]; then
    fail "software renderer is not hardware evidence: $renderer"
fi
echo "CONTRACT PASS files=$count bytes=$total renderer=$renderer software=$software"
