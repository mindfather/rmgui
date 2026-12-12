#!/bin/sh
# make check-gpu-bench: CPU raster + upload versus native GPU frame times on
# the EGL surfaceless GLES3 device for the rmgui-gpu-replay workload.
# The census follows the compiled painter/fixture tables and showcase page roster,
# at both DPRs, then appends guibench/:
# anim-400, effects-24, effects-96, panes-24, chart-4096, images-200, anim-4000
# (1280x800 at 1x). Animation uses square-cornered children to exclude the
# CPU/native rounded-corner coverage difference. Layer/shadow scenes retain
# exactly their child and shadow target count. Images use eight prepared
# 64x64 snapshots of generated 256x256 RGBA sources. Mixed-command checks
# derive aggregate_only from the ordinary census, without scene exemptions.
#
# usage: gpu_bench.sh BINARY
# usage: gpu_bench.sh --native-accept OUTDIR
# usage: gpu_bench.sh --self-test-native OUTDIR (manufactured record controls)
# Run --native-accept on a collected hardware benchmark result directory.
# RMGUI_BENCH_NATIVE_ACCEPT=1 also gates immediately after a hardware run.
# REFUSED/CAPACITY are nonfatal in development, never --native-accept passes.
# Whole-page scenes use each page's default view: DRAW/BASICS, not DRAW/PATHS.
# Appended DRAW-PATHS scenes are informational cpu_profile_only measurements:
# CPU upload checks must pass, while native prepare must refuse PATH_FILL.
# They are never hardware passes or required native-performance scenes.
# .scenes[].native holds NATIVE verdict/timings/counters/check.
# phase_ms.gpu_wait_and_sync is a residual, not a GPU measurement.
# Mixed scenes without reference edge provenance use check.policy=aggregate_only.
# Its sealed-stream census counts translucent command coverage rectangles,
# intersected with clip/extent, at each device pixel; D is the maximum across
# isolated render scopes, not a sum of parent and offscreen child depths.
# Immutable sampled-source alpha/tint/coverage determines translucency; cached
# resource+source-crop summaries exclude unrelated atlas sprites. Coverage
# rectangles include holes/AA and unknown capture/child alpha conservatively.
# A rectangle difference buffer gives the exact maximum of that census without
# scanning every pixel for every command. No scene-name exemptions apply.
# D<64 retains MAE<=2 / filtered<=1. For D>=64, increment=min(2,0.5*log2(D/32)):
# MAE<=2+increment / filtered<=1+increment (caps 4 and 3 respectively).
# Repeated low-alpha OVER can accumulate CPU combined-UNORM versus hardware
# fixed-function product-rounding error; this bounded aggregate allowance never
# changes per-pixel max/ink/edge/local fixture limits.
# .native.check adds translucent_overdraw_depth, aggregate_mae_ceiling and
# aggregate_filtered_mae_ceiling; census_class still uses its frozen class row.
# Aggregate-only checks are not a replacement for native fixture gates.
# Every otherwise-passing D>=64 aggregate scene also renders an unscored native
# control: omitted-over-attenuation sets partial-alpha RECT alpha to zero,
# omitting the recorded destination-fade commands rather than changing RGB.
# The actual GPU readback must fail against the original reference/census row.
# No changed source commands, render errors or accepted corruption fail closed.
# .native.overdraw_control records that result; original check/timings/counters
# remain the unmodified scene. NATIVE_OVERDRAW_NATIVE_CONTROL logs scene/D/metric.
# Release acceptance scores retired instructions and renderer work against the
# frozen desktop baseline. Elapsed CPU/GPU times are diagnostics only.
# Counter arrays: flushes=blend,texture,program,pass_barrier,capacity;
# gpu_bytes/peak_gpu_bytes=atlas,image,mask,root,blur,layer,mesh,geometry;
# commands follows native opcode order. Missing class tags block class timers.
# counters_steady is the last timed frame; steady_max retains per-frame maxima
# for UI draws/uploads/readbacks. cpu_fallbacks_observed includes cold/warmup/
# measured/verification frames; earlier violations cannot hide behind a clean last frame.
# Native draws are UI-only. Mesh/orb draws are separate and never subtracted.
# steady_max also records instances, triangles, buffer uploads, copied pixels,
# blur working pixels/taps, Gaussian requests, dependency pass area, and clipped quad coverage.
# Output directory: $TESTLAB_OUT (when set by harness), else build/gpu-bench/out.
# Files: gpu.json (renderer/vendor/version of the timed context), bench.json,
# bench.log. Harness runs also enable gpu-batches.jsonl: up to three separate
# diagnostic samples per scene, timestamped native draw batches and pass-begin/
# clear spans in GPU ns. Locally, opt in with RMGUI_BENCH_GPU_BATCH_TIMERS=1.
# Frame records include Gaussian texture requests (sum of pass area times
# active taps, not physical memory reads). On Mesa Intel, pipeline_statistics
# reports per-context hardware vertex/fragment shader invocations, not shader
# instructions. Unsupported devices report null and a reason in the metadata.
# gpu-batches.jsonl retains a whole-record raw prefix within 5 MiB and reports
# omitted frame/batch serialization counts. Query measurement continues.
# Diagnostic stdout is capped at 1 MiB; ordinary artifact limits stay.
# RMGUI_BENCH_FRAMES (default 30) timed frames after RMGUI_BENCH_WARMUP
# (default 5) per measurement. A software renderer prints
# HARDWARE_EVIDENCE=no and fails unless RMGUI_BENCH_ALLOW_SOFTWARE=1.
# RMGUI_BENCH_CHANGED_FRAMES=1 appends a two-pixel cursor alternating positions
# to every native frame; verification applies the same cursor to the CPU oracle.
# Only this opt-in diagnostic adds changed_frames:true to bench.json.
#
# bench.json (times in ms; every timing is {n,median_ms,p95_ms,min_ms,max_ms,
# mean_ms} or null; CPU upload checks retain their zero-error opaque-pixel bound):
#   .hardware_evidence bool, .frames, .warmup, .clock, .sync, .gpu_timer,
#   .summary {scenes, passed, failed, refused, capacity, errors, ...}
#   .census {showcase_pages (1x names), expected_scenes (ordered names),
#     opcode_names (the compiled command vocabulary)}
#   .scenes[] {name, kind painter|mixed|synthetic|showcase|cpu_profile_only,
#     width, height, dpr,
#     status PASS|FAIL|REFUSED|CAPACITY|ERROR, refused_op, refused_stage,
#     capacity_kind, stream {commands, ..., ops{OPNAME: count}},
#     memory_estimate_bytes {gpu{...}, cpu{...}},
#     phase_ms {mode NATIVE, record, prepare, consume, gpu, gpu_wait_and_sync} or null,
#     cpu_raster {total, raster, upload_submit, draw_submit, gpu,
#       upload_bytes_per_frame, upload_check}            (A: paint+upload+quad)
#     native {mode NATIVE, status, prepare_verdict, record, prepare, consume,
#       end_to_end (record+prepare+consume+commit+glFinish), gpu, phase_ms,
#       counters_first_frame, counters_steady, check, ...}
#     .cpu_raster.cpu_instructions and .native.cpu_instructions:
#       {n,median,p95,max} userspace submission-thread instructions, or null.
#     damage[] {case full_repaint|caret_blink|scroll, applicable, reason,
#       damage_px_median, damage_fraction_median, cpu{total,
#       step_state_layout_paint, gpu, upload_check}}}
# e.g. jq -r '.scenes[] | [.name, .status, .cpu_raster.total.median_ms,
#   .native.end_to_end.median_ms] | @tsv' bench.json
# phase_ms values use the same timing objects as above. gpu_wait_and_sync is
# measured per frame as end_to_end - record - prepare - consume, then summarized;
# it includes pass/commit overhead plus glFinish waiting, not pure GPU time.
# Experience rest native_retained adds tray-hover, start-hover, bell-badge-corner,
# and window-exposure at both DPRs. Each records enter/leave/enter (move/return/
# move), actual normal record-presenter damage and native mesh old/new tile
# damage from the same input. Scored damage is their union, never derived from
# pixels; no mesh-count exclusion or event replay. Full damage is a legitimate
# before-policy baseline (CLEAR, no initial), partial damage uses LOAD and a
# separately owned prior output. First PRESS-to-MOVE is preserved. Bell pointer
# crosses the visible badge corner; notification count is unchanged.
# Period-shell mesh poses are static: public clock advancement cannot animate
# them. Default/legacy Desktop rest additionally records animated-hover at both
# DPRs, advancing100ms after globe enter, leaving, then entering100ms again.
# It must produce actual native mesh damage on each enter. Exact extra CLI:
# native-retained/showcase/Desktop-Environment-damage-animated-hover@{1,2}x
# All ten production cases keep the same12finish path and direct provenance.
# Exact filtered capture entrypoints:
# native-retained/showcase/Desktop-Environment-experience-damage-CASE@{1,2}x
# use FRAMES=2 WARMUP=1 and the existing twelve glFinish boundaries.
# Native storage is fixed at creation, including 131072 instances.
# Pool preflight failures retain their native capacity diagnostic.
set -eu
script_dir=$(CDPATH= cd "$(dirname "$0")" && pwd)
work_baseline=$script_dir/gpu_bench_work_baseline.json
native_evidence()
{
    jq -e '
      def joined($a;$b):
        if $a[2]<=0 or $a[3]<=0 then $b
        elif $b[2]<=0 or $b[3]<=0 then $a
        else [([$a[0],$b[0]]|min),([$a[1],$b[1]]|min),
          ([$a[0]+$a[2],$b[0]+$b[2]]|max),([$a[1]+$a[3],$b[1]+$b[3]]|max)] |
          [.[0],.[1],.[2]-.[0],.[3]-.[1]] end;
      def bounded($width;$height):
        . as $r | type=="array" and length==4 and
        all($r[]; type=="number" and floor==.) and
        $r[0]>=0 and $r[1]>=0 and $r[2]>0 and $r[3]>0 and
        $r[0]+$r[2]<=$width and $r[1]+$r[3]<=$height;
      def production($scale;$cases):
        ([.native_retained[].case]|sort)==($cases|sort) and
        all(.native_retained[];
          .applicable and .status=="PASS" and .production_native==true and
          .damage_provenance=="showcase-native-presenter-plus-native-mesh-union" and
          (.mesh_excluded_from_api_damage_collection|not) and
          (.production_damage_rect|bounded(1180*$scale;760*$scale)) and
          .production_damage_pixels==(.production_damage_rect[2]*.production_damage_rect[3]) and
          .damage_pixels>0 and .damage_pixels<=($scale*$scale*1180*760) and
          ([.transitions[].phase]==["enter-or-move","leave-or-return","enter-or-move"]) and
          (if .case=="animated-hover" then .animation_advance_ms==100 and
            all(.transitions[]|select(.phase=="enter-or-move");
              .native_mesh_damage_rect[2]>0 and .native_mesh_damage_rect[3]>0) else true end) and
          all(.transitions[];
            (.production_damage_rect|bounded(1180*$scale;760*$scale)) and
            .damage_rect==joined(.production_damage_rect;.native_mesh_damage_rect) and
            .load_action==(if .damage_rect==[0,0,1180*$scale,760*$scale] then "CLEAR" else "LOAD" end) and
            .initial_prior_output==(.load_action=="LOAD") and
            .differing_pixels==0 and .outside_damage_differing_pixels==0 and
            .outside_damage_changed_pixels==0 and .changed_pixels>0 and
            (.partial_fnv1a64|test("^[0-9a-f]{16}$")) and .partial_fnv1a64==.full_fnv1a64));
      . as $root |
      ["showcase/DRAW-PATHS@1x","showcase/DRAW-PATHS@2x"] as $cpu_profiles |
      (.census.expected_scenes|type)=="array" and (.census.expected_scenes|length)>0 and
      [.scenes[].name]==.census.expected_scenes and
      ([.scenes[] | select(.kind=="cpu_profile_only") | .name]==$cpu_profiles) and
      all(.scenes[]; (.name|IN($cpu_profiles[]))==(.kind=="cpu_profile_only")) and
      all(.scenes[] | select(.kind=="cpu_profile_only");
        .status=="REFUSED" and .native.status=="REFUSED" and
        .refused_stage=="prepare" and .native.stage=="prepare" and .refused_op=="PATH_FILL" and
        .native.prepare_verdict.result=="REFUSED" and
        $root.census.opcode_names[.native.prepare_verdict.opcode]==.refused_op and
        .stream.ops[.refused_op]>0 and .native.check==null and
        .cpu_raster.upload_check.status=="PASS" and
        .cpu_raster.samples==$root.frames) and
      all(.scenes[] | select(.native.check != null);
        .native.output_fingerprint as $f |
        $f.algorithm=="fnv1a64" and ($f.value|test("^[0-9a-f]{16}$")) and
        $f.format=="RGBA8" and $f.row_order=="GL-bottom-up" and
        $f.region==[0,0,.width,.height]) and
      ([.scenes[] | select(.name|startswith("synthetic/fill-"))] as $fill |
        ([$fill[].name]|sort)==(["solid","blit","stretch","filtered-up","filtered-down",
          "nine-stretch","nine-tile","nine-shade","masked-rounded" |
          "synthetic/fill-\(.)@1x"]|sort) and
        all($fill[]; .status=="PASS" and .native.status=="PASS" and
          .native.check.status=="PASS" and .stream.commands==1 and
          # A lone opaque full-surface fill becomes the pass clear. The
          # changed-frame marker still needs its own draw above that clear.
          .native.steady_max.ui_draws==(
            if .name=="synthetic/fill-solid@1x" and $root.changed_frames!=true then 0
            elif $root.changed_frames==true and
              (.name|test("^synthetic/fill-(blit|stretch|filtered-(up|down))@1x$"))
            then 2 else 1 end))) and
      (if .changed_frames==true then true else
        (["showcase/TEXT_FIELD@1x","showcase/TEXT_FIELD@2x"] +
          ["lion","experience" | . as $skin | "drag","resize" | . as $action |
            1,2 | "showcase/Desktop-Environment-\($skin)-\($action)-live@\(.)x"]) as $expected |
        all($expected[]; . as $name |
          any($root.scenes[]; .name==$name and any(.native_retained[]; .applicable))) and
        ([.scenes[].native_retained[] | select(.applicable)] as $retained |
          any($retained[]; .case=="caret_blink" and .damage_provenance=="showcase-native-presenter") and
          any(.scenes[].native_retained[]; .case=="scroll" and .production_damage_pixels>0) and
          ([$retained[] | select(.case=="live_drag" or .case=="live_resize")]|length)==8 and
          all($retained[]; .status=="PASS" and .differing_pixels==0 and
            .outside_damage_differing_pixels==0 and .outside_damage_changed_pixels==0 and
            .changed_pixels>0 and .negative.detected and .negative.differing_pixels>0 and
            (.partial_fnv1a64|test("^[0-9a-f]{16}$")) and
            .partial_fnv1a64==.full_fnv1a64 and .cpu_check.status=="PASS" and
            .counters.damage_pixels==.damage_pixels and .samples>0 and
            .counters.cpu_fallbacks==0)) and
        all(1,2; . as $scale |
          any($root.scenes[]; .name=="showcase/Desktop-Environment-experience-rest@\($scale)x" and
            production($scale;["tray-hover","start-hover","bell-badge-corner","window-exposure"])) and
          any($root.scenes[]; .name=="showcase/Desktop-Environment@\($scale)x" and
            production($scale;["animated-hover"]))) and
        all(.scenes[] | select(.name|test("experience-(drag|resize)-live@"));
          . as $scene | all(.native_retained[];
            .damage_provenance=="synthetic-api-only" and .mesh_excluded_from_api_damage_collection and
            (.production_damage_rect|bounded($scene.width;$scene.height)) and
            .production_damage_pixels==(.production_damage_rect[2]*.production_damage_rect[3])))
      end)
    ' "$1/bench.json" > /dev/null || {
        echo 'NATIVE_EVIDENCE FAIL fingerprints/fill ladder/retained parity (see bench.json)' >&2
        return 1
    }
    echo 'NATIVE_EVIDENCE PASS fingerprints/fill-ladder; retained required unless changed_frames=true'
}
native_accept()
{
    [ -f "$1/bench.json" ] && [ -f "$1/gpu.json" ] || {
        echo 'NATIVE_ACCEPT FAIL missing bench.json/gpu.json' >&2; return 1;
    }
    native_evidence "$1" || return 1
    jq -r --slurpfile gpu "$1/gpu.json" --slurpfile baseline "$2" '
      def draw_ceilings: {
        BUTTON:8, DROPDOWN:8, SLIDER:8, CHOICE:8, TEXT_FIELD:8, TAB:8,
        WINDOW:16, CONTEXT_MENU:10, CHARTS:20, DOCKING:12, IMAGES:24, SCROLL:12,
        OVERLAY:8, PROGRESS:12, SKINS:24, KERNEL:12, DRAW:24, TEXT:10, LAYOUT:20,
        MOTION:16, EFFECTS:16, BACKDROPS:24, ABOUT:10, "Desktop-Environment":24,
        "Desktop-Environment-hover":24};
      def verdict: if . then "PASS" else "FAIL" end;
      def count: type=="number" and .>=0 and floor==.;
      def instructions($frames;$base):
        .n==$frames and (.p95|count) and (.max|count) and
        (.median|type=="number" and .>0) and .median<=.p95 and .p95<=.max and
        ($base.median|type=="number" and .>0) and ($base.p95|count and .>0) and
        .median<=($base.median*1.05|ceil) and .p95<=($base.p95*1.05|ceil);
      def budgeted_gpu_work:
        "instances","triangles","buffer_upload_bytes","copied_pixels",
        "quad_bbox_pixels","dependency_pass_pixels","blur_working_pixels","blur_taps","ui_draws";
      # Tiny content changes (e.g. a version digit) move glyph bbox edges.
      # Allow at most one 8x8 device-pixel tile, only on this coverage metric.
      def gpu_ceiling($metric):
        if $metric=="quad_bbox_pixels" then . + ([64, (./1000|floor)]|min) else . end;
      def taskbar_mesh($hover):
        .native.mesh as $m |
        ($m.insertions==5 and $m.cpu_rasterizations==0 and $m.check=="PASS" and
         ($m.first_frame.mesh_draws|type)=="number" and $m.first_frame.mesh_draws>=6 and
         $m.first_frame.conversions==5 and $m.first_frame.uploads==5 and
         $m.uploads==0 and
         (if $hover then
            $m.mesh_draws==2 and $m.conversions==1 and $m.retained_hits==4
          else $m.mesh_draws==0 and $m.conversions==0 and $m.retained_hits==5 end));
      . as $root | $baseline[0] as $base |
      ($root.hardware_evidence == true and
        (($gpu[0].renderer // "") | test("\\S") and
         (test("llvmpipe|softpipe|swrast|software|swiftshader|^(angle|webkit|webgl)";"i")|not))) as $hardware |
      ($base.schema=="rmgui-native-work/1" and
       ($base.baseline_revision|type=="string" and test("^[a-f0-9]{40}$")) and
       ($root.cpu_work.model|type=="string" and length>0) and
       ($root.cpu_work.cpu|count) and $root.cpu_work==$base.cpu_work and
       ($gpu[0]|{renderer,vendor,version})==$base.gpu and
       $root.frames==$base.frames and $root.warmup==$base.warmup and
       ($root.changed_frames!=true)) as $comparable |
      [ .scenes[] |
        . as $s | (.name | sub("^showcase/";"") | sub("@[12]x$";"")) as $page |
        (.name | startswith("synthetic/dense-text-translucent-windows@")) as $dense |
        (($page|startswith("Desktop-Environment")) and
         ($page|startswith("Desktop-Environment-lion-")|not)) as $taskbar |
        (if $dense then 32 else draw_ceilings[$page] end) as $ceiling |
        $base.scenes[.name] as $limit |
        .native.counters_steady as $c | .native.steady_max as $max |
        {name, native:.native.cpu_instructions, raster:.cpu_raster.cpu_instructions,
         draws:$max.ui_draws, ceiling:$ceiling,
         required:(.kind=="showcase" or $dense), cpu_profile_only:(.kind=="cpu_profile_only"),
         violations:[
           if $limit.extent==[.width,.height,.dpr] then empty else "scene_budget" end,
           if .status=="PASS" and .native.mode=="NATIVE" and .native.status=="PASS" and
              .native.prepare_verdict.result=="OK" and .native.check.status=="PASS" and
              .cpu_raster.upload_check.status=="PASS" then empty else "render" end,
           if (.native.cpu_instructions|instructions($root.frames;$limit.native))
              then empty else "native_instructions" end,
           if (.cpu_raster.cpu_instructions|instructions($root.frames;$limit.raster))
              then empty else "raster_instructions" end,
           if $c.cpu_fallbacks==0 and .native.cpu_fallbacks_observed==0 and
              $c.readbacks==0 and $max.readbacks==0 and
              $c.glyph_upload_bytes==0 and $max.glyph_upload_bytes==0 and
              $c.image_upload_bytes==0 and $max.image_upload_bytes==0
              then empty else "fallback_readback_or_static_upload" end,
           if ($c.draws|count) and ($max.ui_draws|count) and $max.ui_draws>=$c.draws and
              ($ceiling==null or $max.ui_draws<=$ceiling)
              then empty else "draw_ceiling" end,
           # Legacy work/1 did not count polygon vertices. Compare its exact
           # non-vertex peak, not a difference between independent maxima.
           # 2n 16-byte vertices for 3n-2 triangles (n >= 4).
           if ($max.vertex_upload_bytes|count) and ($max.non_vertex_upload_bytes|count) and
              ($max.buffer_upload_bytes|count) and
              $max.vertex_upload_bytes*10 <= $max.triangles*128 and
              $max.buffer_upload_bytes >= ([$max.vertex_upload_bytes,$max.non_vertex_upload_bytes]|max) and
              $max.buffer_upload_bytes <= $max.vertex_upload_bytes+$max.non_vertex_upload_bytes
              then empty else "gpu_upload_accounting" end,
           (budgeted_gpu_work as $k | $limit.gpu[$k] as $reference |
             (if $k=="buffer_upload_bytes" and ($limit.gpu|has("vertex_upload_bytes")|not)
              then $max.non_vertex_upload_bytes else $max[$k] end) as $value |
             if ($value|count) and ($reference|count) and $value<=($reference|gpu_ceiling($k))
                then empty else "gpu_work:\($k)=\($value)/\($reference)" end),
           if $taskbar and (taskbar_mesh($page=="Desktop-Environment-hover")|not)
              then "taskbar_mesh" else empty end]}
      ] as $rows |
      [$rows[]|select(.required)] as $required |
      (($base.scenes|keys)-[$required[].name]) as $missing |
      ($hardware and $comparable and ($missing|length)==0 and ($required|length)>0 and
       all($required[]; .violations==[])) as $pass |
      ($rows[] | if .cpu_profile_only then "NATIVE_ACCEPT CPU_PROFILE_ONLY scene=\(.name)"
        elif .required then "NATIVE_ACCEPT \((.violations==[] and $hardware and $comparable)|verdict) scene=\(.name) instructions_native=\(.native.median)/\(.native.p95) instructions_raster=\(.raster.median)/\(.raster.p95) ui_draws=\(.draws)/\(.ceiling) violations=\(.violations|join(","))"
        else empty end),
      ($missing[] | "NATIVE_ACCEPT FAIL missing_scene=\(.)"),
      (if $comparable then empty else "NATIVE_ACCEPT FAIL counter profile mismatch: cpu=\($root.cpu_work|tojson) gpu=\($gpu[0]|{renderer,vendor,version}|tojson) frames=\($root.frames) warmup=\($root.warmup) changed_frames=\($root.changed_frames // false)" end),
      "NATIVE_WORK_BASELINE revision=\($base.baseline_revision)",
      # The desktop runner reads this exact summary line.
      "NATIVE_ACCEPT \($pass|verdict) hardware=\($hardware) required=\($required|length) missing=\($missing|length)",
      (if $pass then empty else error("native release work acceptance failed") end)
    ' "$1/bench.json"
}
if [ "${1:-}" = --self-test-native ]; then
    [ "$#" -eq 2 ] || { echo 'usage: gpu_bench.sh --self-test-native OUTDIR' >&2; exit 2; }
    fixture=$(mktemp -d "${TMPDIR:-/tmp}/native-bench-contract.XXXXXX")
    trap 'rm -rf "$fixture"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' HUP TERM
    jq 'def work: {n:30,median:100,p95:110,max:120};
      def retained($case;$provenance): {
        case:$case,applicable:true,status:"PASS",damage_provenance:$provenance,
        production_damage_rect:(if $provenance=="synthetic-api-only" then [0,0,.width,.height] else [0,0,1,1] end),
        production_damage_pixels:(if $provenance=="synthetic-api-only" then .width*.height else 1 end),
        mesh_excluded_from_api_damage_collection:($provenance=="synthetic-api-only"),
        damage_pixels:1,differing_pixels:0,outside_damage_differing_pixels:0,outside_damage_changed_pixels:0,
        changed_pixels:1,negative:{detected:true,differing_pixels:1},
        partial_fnv1a64:"0000000000000000",full_fnv1a64:"0000000000000000",
        cpu_check:{status:"PASS"},counters:{damage_pixels:1,cpu_fallbacks:0},samples:30};
      def primary($case;$width;$height):
        retained($case;"showcase-native-presenter-plus-native-mesh-union") |
        .production_native=true | .mesh_excluded_from_api_damage_collection=false |
        .production_damage_rect=[0,0,$width,$height] | .production_damage_pixels=($width*$height) |
        .damage_pixels=($width*$height) | .animation_advance_ms=(if $case=="animated-hover" then 100 else null end) |
        .counters.damage_pixels=.damage_pixels |
        .transitions=(["enter-or-move","leave-or-return","enter-or-move"] |
          map({phase:.,production_damage_rect:[0,0,$width,$height],
            native_mesh_damage_rect:(if $case=="animated-hover" then [0,0,1,1] else [0,0,0,0] end),
            load_action:"CLEAR",initial_prior_output:false,
            damage_rect:[0,0,$width,$height],differing_pixels:0,outside_damage_differing_pixels:0,
            outside_damage_changed_pixels:0,changed_pixels:1,
            partial_fnv1a64:"0000000000000000",full_fnv1a64:"0000000000000000"}));
      .hardware_evidence=true | .changed_frames=false | .frames=30 | .warmup=5 |
      .cpu_work={event:"perf-userspace-retired-instructions",compiler:"cc",model:"fixture",cpu:0,owned_source_fast_path:true} |
      .scenes |= map(
      ((.name|startswith("showcase/Desktop-Environment")) and
       (.name|startswith("showcase/Desktop-Environment-lion-")|not)) as $taskbar |
      (.name|test("^showcase/Desktop-Environment-hover@[12]x$")) as $hover |
      (if .name=="synthetic/fill-solid@1x" then 0 else 1 end) as $draws |
      (.native.output_fingerprint // {algorithm:"fnv1a64",value:"0000000000000000",
        format:"RGBA8",row_order:"GL-bottom-up",region:[0,0,.width,.height]}) as $fingerprint |
      .native_retained=(if (.name|test("^showcase/TEXT_FIELD@[12]x$"))
        then [retained("caret_blink";"showcase-native-presenter")]
        elif (.name|test("^showcase/SCROLL@[12]x$"))
        then [{case:"scroll",applicable:false,production_damage_pixels:1}]
        elif (.name|test("^showcase/Desktop-Environment-(lion|experience)-(drag|resize)-live@[12]x$"))
        then [retained((if (.name|contains("-drag-live@")) then "live_drag" else "live_resize" end);
          "synthetic-api-only")]
        elif (.name|test("^showcase/Desktop-Environment-experience-rest@[12]x$"))
        then . as $scene | ["tray-hover","start-hover","bell-badge-corner","window-exposure"] |
          map(primary(.;$scene.width;$scene.height))
        elif (.name|test("^showcase/Desktop-Environment@[12]x$"))
        then [primary("animated-hover";.width;.height)]
        else [] end) |
      .status=(if .kind=="cpu_profile_only" then "REFUSED" else "PASS" end) |
      .cpu_raster={samples:30,cpu_instructions:work,upload_check:{status:"PASS"}} |
      if .kind=="cpu_profile_only" then . else
      .native={mode:"NATIVE",status:"PASS",prepare_verdict:{result:"OK"},
        output_fingerprint:$fingerprint,check:{status:"PASS"},cpu_instructions:work,
        counters_steady:{draws:$draws,mesh_draws:0,cpu_fallbacks:0,
          readbacks:0,glyph_upload_bytes:0,image_upload_bytes:0},cpu_fallbacks_observed:0,
        mesh:{insertions:(if $taskbar then 5 else 0 end),mesh_draws:(if $hover then 2 else 0 end),
          conversions:(if $hover then 1 else 0 end),uploads:0,
          retained_hits:(if $hover then 4 elif $taskbar then 5 else 0 end),cpu_rasterizations:0,
          check:(if $taskbar then "PASS" else null end),
          first_frame:{mesh_draws:(if $taskbar then 6 else 0 end),
            conversions:(if $taskbar then 5 else 0 end),uploads:(if $taskbar then 5 else 0 end)}},
        steady_max:{ui_draws:$draws,readbacks:0,glyph_upload_bytes:0,image_upload_bytes:0,
          instances:2,triangles:0,buffer_upload_bytes:96,copied_pixels:0,
          vertex_upload_bytes:0,non_vertex_upload_bytes:96,
          quad_bbox_pixels:100000,dependency_pass_pixels:0,blur_working_pixels:0,blur_taps:0}} end)' \
      "$2/bench.json" > "$fixture/good.json"
    printf '%s\n' '{"renderer":"native acceptance contract fixture"}' > "$fixture/gpu.json"
    jq --slurpfile gpu "$fixture/gpu.json" '
      {schema:"rmgui-native-work/1",baseline_revision:"0000000000000000000000000000000000000000",
       cpu_work,gpu:($gpu[0]|{renderer,vendor,version}),frames,warmup,
       scenes:(.scenes | map(select(.kind=="showcase" or
         (.name|startswith("synthetic/dense-text-translucent-windows@"))) |
         {key:.name,value:{extent:[.width,.height,.dpr],native:.native.cpu_instructions,
           raster:.cpu_raster.cpu_instructions,gpu:.native.steady_max}}) | from_entries)}
    ' "$fixture/good.json" > "$fixture/baseline.json"
    jq '(.scenes[]|select(.name=="showcase/ABOUT@1x")).native.steady_max.quad_bbox_pixels+=64' \
      "$fixture/good.json" > "$fixture/bench.json"
    native_accept "$fixture" "$fixture/baseline.json" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance without timings' >&2; exit 1;
    }
    required=$(jq '.scenes|length' "$fixture/baseline.json")
    grep -Fxq "NATIVE_ACCEPT PASS hardware=true required=$required missing=0" "$fixture/control.log" ||
        { cat "$fixture/control.log" >&2; echo 'FAIL desktop runner summary contract' >&2; exit 1; }
    echo 'NATIVE_ACCEPT_CONTROL PASS no_elapsed_timings'
    # An indexed quadrilateral adds eight 16-byte vertices to the reported
    # total, but may not buy any extra room in the old non-vertex budget.
    jq '.scenes["showcase/DRAW@1x"].gpu |=
      (del(.vertex_upload_bytes,.non_vertex_upload_bytes) | .triangles=10)' \
      "$fixture/baseline.json" > "$fixture/legacy.json"
    for extra in 0 1; do
        jq --argjson extra "$extra" '(.scenes[] | select(.name=="showcase/DRAW@1x")).native.steady_max |=
          (.triangles=10 | .vertex_upload_bytes=128 | .non_vertex_upload_bytes+=$extra |
           .buffer_upload_bytes+=128+$extra)' "$fixture/good.json" > "$fixture/bench.json"
        if native_accept "$fixture" "$fixture/legacy.json" > "$fixture/control.log" 2>&1; then
            [ "$extra" -eq 0 ] || { echo 'FAIL legacy non-vertex budget exceeded' >&2; exit 1; }
        else
            [ "$extra" -eq 1 ] && grep -q 'gpu_work:buffer_upload_bytes=97/96' "$fixture/control.log" ||
                { cat "$fixture/control.log" >&2; echo 'FAIL legacy vertex accounting' >&2; exit 1; }
        fi
    done
    echo 'NATIVE_ACCEPT_CONTROL PASS legacy_polygon_accounting'
    jq '.scenes |= map(if .name=="showcase/Desktop-Environment-experience-drag-live@1x"
      then .native_retained[0].production_damage_rect=[1,1,2,3] |
        .native_retained[0].production_damage_pixels=6 else . end)' \
      "$fixture/good.json" > "$fixture/bench.json"
    native_accept "$fixture" "$fixture/baseline.json" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance partial production probe fixture' >&2; exit 1;
    }
    echo 'NATIVE_ACCEPT_CONTROL PASS bounded_partial_production_probe'
    jq '.changed_frames=true | .scenes |= map(.native_retained=[] |
      if .name=="synthetic/fill-solid@1x" then .native.steady_max.ui_draws=1 | .native.counters_steady.draws=1
      elif (.name|test("^synthetic/fill-(blit|stretch|filtered-(up|down))@1x$"))
      then .native.steady_max.ui_draws=2 | .native.counters_steady.draws=2 else . end)' \
      "$fixture/good.json" > "$fixture/bench.json"
    native_evidence "$fixture" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance changed-frame positive fixture' >&2; exit 1;
    }
    echo 'NATIVE_ACCEPT_CONTROL PASS changed_frames_without_retained'
    if native_accept "$fixture" "$fixture/baseline.json" > "$fixture/control.log" 2>&1; then
        echo 'FAIL native acceptance accepted changed-frame diagnostics' >&2; exit 1
    fi
    echo 'NATIVE_ACCEPT_CONTROL PASS rejected=changed_frame_workload'
    mv "$fixture/bench.json" "$fixture/changed.json"
    for control in refused refused_page capacity_page missing_page median p95 raster_instructions bad_vertex_peak \
        counter_samples counter_profile draws dense_gpu_work glyph software missing missing_glass \
        fallback pixels earlier_draw earlier_upload earlier_readback earlier_fallback missing_mesh \
        mesh_draws mesh_conversion mesh_fallback mesh_upload mesh_check mesh_first \
        evidence_cpu_profile_pass evidence_cpu_profile_error evidence_cpu_profile_missing \
        evidence_cpu_profile_reason evidence_cpu_profile_pixels evidence_missing_fill evidence_failed_fill \
        evidence_redundant_solid_draw evidence_changed_missing_marker \
        evidence_missing_fingerprint evidence_bad_fingerprint evidence_fingerprint_region \
        evidence_missing_retained evidence_missing_retained_fingerprints evidence_mismatched_retained \
        evidence_missing_primary evidence_primary_leave evidence_primary_union evidence_nonproduction_primary \
        evidence_missing_animated evidence_static_animated evidence_bad_production_probe \
        evidence_missing_production_probe evidence_production_probe_area evidence_changed_missing_fill \
        evidence_changed_draws; do
        case $control in
            evidence_changed_*) input=$fixture/changed.json ;;
            *) input=$fixture/good.json ;;
        esac
        jq --arg control "$control" '
          if $control=="refused" then .scenes |= map(.native.status="REFUSED")
          elif $control=="evidence_cpu_profile_pass" or $control=="evidence_cpu_profile_error" then
            .scenes |= map(if .kind=="cpu_profile_only" then
              .native.status=(if $control=="evidence_cpu_profile_pass" then "PASS" else "ERROR" end) else . end)
          elif $control=="evidence_cpu_profile_missing" then .scenes |= map(select(.kind!="cpu_profile_only"))
          elif $control=="evidence_cpu_profile_reason" then
            .scenes |= map(if .kind=="cpu_profile_only" then .refused_op="RECT" else . end)
          elif $control=="evidence_cpu_profile_pixels" then
            .scenes |= map(if .kind=="cpu_profile_only" then .cpu_raster.upload_check.status="FAIL" else . end)
          elif $control=="refused_page" or $control=="capacity_page" then
            .census.showcase_pages[-1] as $page |
            .scenes |= map(if .name==$page then
              .native.status=(if $control=="refused_page" then "REFUSED" else "CAPACITY" end) else . end)
          elif $control=="missing_page" then
            .census.showcase_pages[-1] as $page | .scenes |= map(select(.name!=$page))
          elif $control=="median" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .native.cpu_instructions.median=106 else . end)
          elif $control=="p95" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .native.cpu_instructions.p95=117 else . end)
          elif $control=="raster_instructions" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .cpu_raster.cpu_instructions.p95=117 else . end)
          elif $control=="counter_samples" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .native.cpu_instructions.n=29 else . end)
          elif $control=="counter_profile" then .cpu_work.model="different CPU"
          elif $control=="draws" then .scenes |= map(.native.counters_steady.draws=100)
          elif $control=="dense_gpu_work" then .scenes |= map(if .name=="synthetic/dense-text-translucent-windows@2x"
            then .native.steady_max.quad_bbox_pixels+=65 else . end)
          elif $control=="glyph" then .scenes |= map(.native.counters_steady.glyph_upload_bytes=1)
          elif $control=="software" then .hardware_evidence=false
          elif $control=="missing" then .scenes |= map(select(.name!="showcase/BUTTON@1x"))
          elif $control=="missing_glass" then .scenes |= map(select(.name!="showcase/Desktop-Environment-experience-settings@2x"))
          elif $control=="fallback" then .scenes |= map(.native.counters_steady.cpu_fallbacks=1)
          elif $control=="pixels" then .scenes |= map(.native.check.status="FAIL")
          elif $control=="earlier_draw" then .scenes |= map(.native.steady_max.ui_draws=100)
          elif $control=="earlier_upload" then .scenes |= map(.native.steady_max.image_upload_bytes=1)
          elif $control=="bad_vertex_peak" then .scenes |= map(.native.steady_max.vertex_upload_bytes=128)
          elif $control=="earlier_readback" then .scenes |= map(.native.steady_max.readbacks=1)
          elif $control=="earlier_fallback" then .scenes |= map(.native.cpu_fallbacks_observed=1)
          elif $control=="missing_mesh" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then del(.native.mesh) else . end)
          elif $control=="mesh_draws" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.mesh_draws=0 else . end)
          elif $control=="mesh_conversion" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.conversions=0 else . end)
          elif $control=="mesh_fallback" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.cpu_rasterizations=1 else . end)
          elif $control=="mesh_upload" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.uploads=1 else . end)
          elif $control=="mesh_check" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.check=null else . end)
          elif $control=="mesh_first" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.first_frame.conversions=0 else . end)
          elif $control=="evidence_missing_fill" then .scenes |= map(select(.name!="synthetic/fill-solid@1x"))
          elif $control=="evidence_failed_fill" then .scenes |= map(if .name=="synthetic/fill-solid@1x" then .status="FAIL" else . end)
          elif $control=="evidence_redundant_solid_draw" then .scenes |= map(
            if .name=="synthetic/fill-solid@1x" then .native.steady_max.ui_draws=1 | .native.counters_steady.draws=1 else . end)
          elif $control=="evidence_changed_missing_marker" then .scenes |= map(
            if .name=="synthetic/fill-solid@1x" then .native.steady_max.ui_draws=0 | .native.counters_steady.draws=0 else . end)
          elif $control=="evidence_missing_fingerprint" then .scenes |= map(if .name=="showcase/BUTTON@1x" then del(.native.output_fingerprint) else . end)
          elif $control=="evidence_bad_fingerprint" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .native.output_fingerprint.value="not-a-hash" else . end)
          elif $control=="evidence_fingerprint_region" then .scenes |= map(if .name=="showcase/BUTTON@1x" then .native.output_fingerprint.region[2]+=1 else . end)
          elif $control=="evidence_missing_retained" then .scenes |= map(if .name=="showcase/TEXT_FIELD@2x" then .native_retained=[] else . end)
          elif $control=="evidence_missing_retained_fingerprints" then .scenes |= map(if .name=="showcase/TEXT_FIELD@2x" then .native_retained[0] |= del(.partial_fnv1a64,.full_fnv1a64) else . end)
          elif $control=="evidence_mismatched_retained" then .scenes |= map(if .name=="showcase/Desktop-Environment-experience-drag-live@1x" then .native_retained[0].partial_fnv1a64="0000000000000001" else . end)
          elif $control=="evidence_missing_primary" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-rest@1x" then .native_retained=[] else . end)
          elif $control=="evidence_primary_leave" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-rest@2x"
            then .native_retained[0].transitions[1].differing_pixels=1 else . end)
          elif $control=="evidence_primary_union" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-rest@1x"
            then .native_retained[1].transitions[0].damage_rect=[0,0,1,1] else . end)
          elif $control=="evidence_nonproduction_primary" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-rest@2x"
            then .native_retained[0] |= (.production_native=false | .damage_provenance="synthetic-api-only")
            else . end)
          elif $control=="evidence_missing_animated" then .scenes |= map(
            if .name=="showcase/Desktop-Environment@1x" then .native_retained=[] else . end)
          elif $control=="evidence_static_animated" then .scenes |= map(
            if .name=="showcase/Desktop-Environment@2x"
            then .native_retained[0].transitions[0].native_mesh_damage_rect=[0,0,0,0] else . end)
          elif $control=="evidence_bad_production_probe" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-drag-live@1x"
            then .native_retained[0].production_damage_rect[0] = -1 else . end)
          elif $control=="evidence_missing_production_probe" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-drag-live@2x"
            then .native_retained[0] |= del(.production_damage_rect) else . end)
          elif $control=="evidence_production_probe_area" then .scenes |= map(
            if .name=="showcase/Desktop-Environment-experience-resize-live@1x"
            then .native_retained[0].production_damage_pixels -= 1 else . end)
          elif $control=="evidence_changed_missing_fill" then .scenes |= map(select(.name!="synthetic/fill-solid@1x"))
          elif $control=="evidence_changed_draws" then .scenes |= map(
            if .name=="synthetic/fill-blit@1x" then .native.steady_max.ui_draws=1 | .native.counters_steady.draws=1 else . end)
          else error("unknown control") end' "$input" > "$fixture/bench.json"
        if native_accept "$fixture" "$fixture/baseline.json" > "$fixture/control.log" 2>&1; then
            echo "FAIL native acceptance accepted $control" >&2; exit 1
        fi
        case $control in evidence_*)
            grep -Fq 'NATIVE_EVIDENCE FAIL' "$fixture/control.log" || {
                cat "$fixture/control.log" >&2
                echo "FAIL native acceptance rejected $control outside evidence gate" >&2; exit 1;
            } ;;
        esac
        echo "NATIVE_ACCEPT_CONTROL PASS rejected=$control"
    done
    echo 'NATIVE_ACCEPT_CONTROL PASS positive_fixture'
    exit
fi
if [ "${1:-}" = --native-accept ]; then
    [ "$#" -eq 2 ] || { echo 'usage: gpu_bench.sh --native-accept OUTDIR' >&2; exit 2; }
    native_accept "$2" "$work_baseline"
    exit
fi
[ "$#" -eq 1 ] || { echo 'usage: gpu_bench.sh BINARY' >&2; exit 2; }
bin=$1
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
cd "$root"
[ -x "$bin" ] || { echo "FAIL missing benchmark binary: $bin" >&2; exit 1; }
out=${TESTLAB_OUT:-build/gpu-bench/out}
frames=${RMGUI_BENCH_FRAMES:-30}
warmup=${RMGUI_BENCH_WARMUP:-5}
if [ -n "${TESTLAB_OUT:-}" ]; then
    RMGUI_BENCH_GPU_BATCH_TIMERS=1
    export RMGUI_BENCH_GPU_BATCH_TIMERS
fi
case $frames in ''|*[!0-9]*) echo "FAIL RMGUI_BENCH_FRAMES=$frames" >&2; exit 2 ;; esac
case $warmup in ''|*[!0-9]*) echo "FAIL RMGUI_BENCH_WARMUP=$warmup" >&2; exit 2 ;; esac
mkdir -p "$out"
rm -f "$out/gpu.json" "$out/bench.json" "$out/bench.log" "$out/gpu-batches.jsonl"
work=$(mktemp -d "${TMPDIR:-/tmp}/gpu-bench.XXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' HUP TERM
echo "gpu-bench frames=$frames warmup=$warmup out=$out"
{
    status=0
    "$bin" "$out" "$frames" "$warmup" || status=$?
    echo "$status" > "$work/status"
} 2>&1 | tee "$out/bench.log"
status=$(cat "$work/status")
[ -f "$out/gpu.json" ] || { echo "FAIL benchmark wrote no gpu.json (exit $status)" >&2; exit 1; }
renderer=$(jq -r .renderer "$out/gpu.json")
allow=
evidence=true
if printf '%s\n' "$renderer" |
    grep -Eiq 'llvmpipe|softpipe|swrast|software|swiftshader|^(angle|webkit|webgl)'; then
    evidence=false
    echo "HARDWARE_EVIDENCE=no (renderer is software: $renderer)"
    if [ "${RMGUI_BENCH_ALLOW_SOFTWARE:-0}" != 1 ]; then
        echo 'FAIL software renderer; RMGUI_BENCH_ALLOW_SOFTWARE=1 permits local development runs only' >&2
        exit 1
    fi
    allow=--allow-software
else
    echo "HARDWARE_EVIDENCE=yes renderer=$renderer"
fi
if [ -f "$out/bench.json" ]; then
    jq --argjson evidence "$evidence" '.hardware_evidence = $evidence' "$out/bench.json" > "$work/bench.json"
    mv "$work/bench.json" "$out/bench.json"
fi
native_evidence "$out" || status=1
sh tests/gpu_bench_contract.sh $allow "$out" "$out/bench.log"
sh tests/gpu_bench_contract.sh $allow --self-test "$out" "$out/bench.log"
sh tests/gpu_bench.sh --self-test-native "$out"
[ "$status" -eq 0 ] || echo "FAIL benchmark exit $status (see FAIL/ERROR scenes above)" >&2
if [ "${RMGUI_BENCH_NATIVE_ACCEPT:-0}" = 1 ]; then native_accept "$out" "$work_baseline" || status=1; fi
exit "$status"
