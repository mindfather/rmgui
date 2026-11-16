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
    for corruption in missing_scene reordered_scene missing_page opcode_count cpu_fallback missing_retention flat_panes cpu_profile_pass cpu_profile_error cpu_profile_missing cpu_profile_reason cpu_profile_pixels; do
        jq -c --arg corruption "$corruption" '
          if $corruption=="missing_scene" then .scenes |= .[:-1]
          elif $corruption=="reordered_scene" then
            .scenes[-1] as $last | .scenes[-1]=.scenes[-2] | .scenes[-2]=$last
          elif $corruption=="missing_page" then
            .census.showcase_pages[-1] as $page |
            .scenes |= map(select(.name!=$page and .name!=($page|sub("@1x$";"@2x")))) |
            .summary.scenes=(.scenes|length)
          elif $corruption=="opcode_count" then .scenes |= map(if .name=="guibench/anim-4000@1x"
            then .native.counters_steady.commands |= .[:-1] else . end)
          elif $corruption=="missing_retention" then
            .scenes |= map(if .name=="guibench/anim-400@1x" then .native.counters_steady.layers_reused=0 else . end)
          elif $corruption=="flat_panes" then
            .scenes |= map(if .name=="guibench/panes-24@1x" then .stream.ops.LAYER_SHADOW=0 else . end)
          elif $corruption=="cpu_profile_pass" or $corruption=="cpu_profile_error" then
            .scenes |= map(if .kind=="cpu_profile_only" then
              .native.status=(if $corruption=="cpu_profile_pass" then "PASS" else "ERROR" end) else . end)
          elif $corruption=="cpu_profile_missing" then .scenes |= map(select(.kind!="cpu_profile_only"))
          elif $corruption=="cpu_profile_reason" then
            .scenes |= map(if .kind=="cpu_profile_only" then .refused_op="RECT" else . end)
          elif $corruption=="cpu_profile_pixels" then
            .scenes |= map(if .kind=="cpu_profile_only" then .cpu_raster.upload_check.status="FAIL" else . end)
          else .scenes |= map(if .name=="guibench/anim-4000@1x"
            then .native.cpu_fallbacks_observed=1 else . end) end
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
  . as $root |
  ["showcase/DRAW-PATHS@1x","showcase/DRAW-PATHS@2x"] as $cpu_profiles |
  [.scenes[] | select(.kind=="cpu_profile_only")] as $cpu |
  [.scenes[] | select(.kind!="cpu_profile_only") | .name] as $scored |
  .census.expected_scenes as $expected |
  .census.opcode_names as $opcodes |
  ([$expected[] | select(startswith("guibench/"))]) as $gui_names |
  [.scenes[] | select(.name|startswith("guibench/"))] as $gui |
  ($expected|type)=="array" and ($expected|length)>0 and
  ($expected|length)==($expected|unique|length) and
  [.scenes[].name]==$expected and .summary.scenes==($expected|length) and
  (.census.showcase_pages|type)=="array" and (.census.showcase_pages|length)>0 and
  (.census.showcase_pages|length)==(.census.showcase_pages|unique|length) and
  all(.census.showcase_pages[]; . as $page |
    ($page|test("^showcase/.+@1x$")) and
    all(1,2; . as $scale |
      any($root.scenes[]; .kind=="showcase" and .dpr==$scale and
        .name==($page|sub("@1x$";"@\($scale)x"))))) and
  ($opcodes|type)=="array" and ($opcodes|length)>0 and
  all($opcodes[]; type=="string" and length>0) and
  ($opcodes|length)==($opcodes|unique|length) and
  $gui_names==$guibench and [$gui[].name]==$guibench and
  $scored[-($guibench|length):]==$guibench and
  [$cpu[].name]==$cpu_profiles and
  [.scenes[-($cpu_profiles|length):][].name]==$cpu_profiles and
  all($cpu[];
    .status=="REFUSED" and .native.status=="REFUSED" and .refused_stage=="prepare" and
    .refused_op=="PATH_FILL" and .native.stage=="prepare" and
    .native.prepare_verdict.result=="REFUSED" and
    $opcodes[.native.prepare_verdict.opcode]==.refused_op and
    .stream.ops[.refused_op]>0 and .native.check==null and
    .cpu_raster.upload_check.status=="PASS" and
    (.cpu_raster.total|timing) and .cpu_raster.total.n==$root.frames and
    (.cpu_raster.raster|timing) and .cpu_raster.raster.n==$root.frames) and
  all(.scenes[]; (.name|IN($cpu_profiles[]))==(.kind=="cpu_profile_only")) and
  all($gui[];
    .kind=="synthetic" and .width==1280 and .height==800 and .dpr==1 and
    .status=="PASS" and .native.status=="PASS" and
    .native.output_fingerprint.algorithm=="fnv1a64" and
    (.native.output_fingerprint.value|test("^[0-9a-f]{16}$")) and
    .native.output_fingerprint.region==[0,0,1280,800]) and
  all($gui[] | select((.stream.ops.LAYER // 0)+(.stream.ops.LAYER_SHADOW // 0)>0);
    .native.counters_steady.layers_rendered==0 and
    .native.counters_steady.layers_reused==((.stream.ops.LAYER // 0)+2*(.stream.ops.LAYER_SHADOW // 0))) and
  any($gui[]; .name=="guibench/panes-24@1x" and .stream.ops.LAYER_SHADOW==24) and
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
       (.native.counters_steady.commands|length)==($opcodes|length) and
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
