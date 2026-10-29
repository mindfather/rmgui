#!/bin/sh
# make check-gpu-bench: CPU raster + upload versus native GPU frame times on
# the EGL surfaceless GLES3 device, for the TestLab rmgui-gpu-replay workload.
#
# usage: gpu_bench.sh BINARY
# usage: gpu_bench.sh --native-accept OUTDIR
# usage: gpu_bench.sh --self-test-native OUTDIR (manufactured record controls)
# Submit a committed integrated revision with `repodev-testlab submit
# rmgui-gpu-replay REV`; use --native-accept on its collected result directory.
# RMGUI_BENCH_NATIVE_ACCEPT=1 also gates immediately after a hardware run.
# Native refuses are nonfatal during development, never hardware passes.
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
# Page absolute targets are optimization goals; release uses same-run ratios,
# draw ceilings and the dense-text absolute limit. Printed target is independent.
# Counter arrays: flushes=blend,texture,program,pass_barrier,capacity;
# gpu_bytes/peak_gpu_bytes=atlas,image,mask,root,blur,layer,mesh,geometry;
# commands follows native opcode order. Missing class tags block class timers.
# counters_steady is the last timed frame; steady_max retains per-frame maxima
# for UI draws/uploads/readbacks. cpu_fallbacks_observed includes cold/warmup/
# measured/verification frames; earlier violations cannot hide behind a clean last frame.
# Native draws are UI-only. Mesh/orb draws are separate and never subtracted.
# Output directory: $TESTLAB_OUT, else build/gpu-bench/out. Files: gpu.json
# (renderer/vendor/version of the timed context), bench.json, bench.log.
# TestLab also enables gpu-batches.jsonl: up to three separate diagnostic samples
# per scene, timestamped native draw batches and pass-begin/clear spans in GPU ns.
# Outside TestLab, opt in with RMGUI_BENCH_GPU_BATCH_TIMERS=1.
# gpu-batches.jsonl retains a whole-record raw prefix within 5 MiB and reports
# omitted frame/batch serialization counts. Query measurement continues.
# Diagnostic stdout is capped at 1 MiB; ordinary artifact limits stay.
# TestLab also runs one cold mixed/all-families child for exact CHEAP sources,
# one matching Mesa linked container and at most 3 MiB of native compiler stderr.
# Compiler hashes/statistics remain raw; source-to-native identity is unverified.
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
#   .scenes[] {name, kind painter|mixed|synthetic|showcase, width, height, dpr,
#     status PASS|FAIL|REFUSED|CAPACITY|ERROR, refused_op, refused_stage,
#     capacity_kind, stream {commands, ..., ops{OPNAME: count}},
#     memory_estimate_bytes {gpu{...}, cpu{...}},
#     phase_ms {mode NATIVE, record, prepare, consume, gpu, gpu_wait_and_sync} or null,
#     cpu_raster {total, raster, upload_submit, draw_submit, gpu,
#       upload_bytes_per_frame, upload_check}            (A: paint+upload+quad)
#     native {mode NATIVE, status, prepare_verdict, record, prepare, consume,
#       end_to_end (record+prepare+consume+commit+glFinish), gpu, phase_ms,
#       counters_first_frame, counters_steady, check, ...}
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
          .native.steady_max.ui_draws==(if $root.changed_frames==true and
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
            .counters.damage_pixels==.damage_pixels and .end_to_end.n>0 and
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
    jq -r --slurpfile gpu "$1/gpu.json" '
      def budgets: {
        BUTTON:[1.2,3.5,8], DROPDOWN:[1.2,3.5,8], SLIDER:[1.2,3.5,8],
        CHOICE:[1.2,3.5,8], TEXT_FIELD:[1.3,3.7,8], TAB:[1.3,3.7,8],
        WINDOW:[1.8,5.0,16], CONTEXT_MENU:[1.3,3.8,10], CHARTS:[2.0,5.5,20],
        DOCKING:[1.8,5.5,12], IMAGES:[2.0,6.0,24], SCROLL:[1.7,5.0,12],
        OVERLAY:[1.2,3.5,8], PROGRESS:[1.5,4.0,12], SKINS:[2.0,6.0,24],
        KERNEL:[1.6,4.5,12], DRAW:[3.0,8.0,24], TEXT:[1.5,4.0,10],
        LAYOUT:[1.7,5.0,20], MOTION:[1.8,5.0,16], EFFECTS:[1.6,4.5,16],
        BACKDROPS:[3.0,9.0,24], ABOUT:[1.8,5.0,10], "Desktop-Environment":[3.0,9.0,24],
        "Desktop-Environment-hover":[3.0,9.0,24]};
      def ratio(a;b): if (a|type)=="number" and (b|type)=="number" and b>0 then a/b else null end;
      def verdict: if . then "PASS" else "FAIL" end;
      def timing($n):
        type=="object" and .n==$n and
        all(.median_ms,.p95_ms,.min_ms,.max_ms,.mean_ms; type=="number" and .>=0);
      def taskbar_mesh($frames;$hover):
        .native.mesh as $m |
        ($m.insertions==5 and $m.cpu_rasterizations==0 and $m.check=="PASS" and
         ($m|has("gpu_ms")) and $m.gpu_ms==null and $m.gpu_timing=="included_in_frame_total" and
         ($m.cpu_prepare_ms|timing($frames)) and ($m.draw_submit_ms|timing($frames)) and
         ($m.first_frame.mesh_draws|type)=="number" and $m.first_frame.mesh_draws>=6 and
         $m.first_frame.conversions==5 and $m.first_frame.uploads==5 and
         $m.uploads==0 and
         (if $hover then
            $m.mesh_draws==2 and $m.conversions==1 and $m.retained_hits==4
          else $m.mesh_draws==0 and $m.conversions==0 and $m.retained_hits==5 end));
      . as $root |
      ($root.hardware_evidence == true and
        (($gpu[0].renderer // "") | test("\\S") and
         (test("llvmpipe|softpipe|swrast|software|swiftshader|^(angle|webkit|webgl)";"i")|not))) as $hardware |
      [ .scenes[] |
        . as $s | (.name | sub("^showcase/";"") | sub("@[12]x$";"")) as $page |
        (budgets[$page] // null) as $budget |
        (.name | startswith("synthetic/dense-text-translucent-windows@")) as $dense |
        (($page|startswith("Desktop-Environment")) and
         ($page|startswith("Desktop-Environment-lion-")|not)) as $taskbar |
        (if $budget then $budget[.dpr-1] elif $dense then (if .dpr==1 then 8 else 18 end) else null end) as $target |
        (if $budget then $budget[2] elif $dense then 32 else null end) as $ceiling |
        ratio(.native.end_to_end.median_ms;.cpu_raster.total.median_ms) as $median |
        ratio(.native.end_to_end.p95_ms;.cpu_raster.total.p95_ms) as $p95 |
        (.native.counters_steady // {}) as $c |
        .native.steady_max as $max |
        $max.ui_draws as $ui_draws |
        ($hardware and .native.mode=="NATIVE" and .native.status=="PASS" and .native.prepare_verdict.result=="OK" and
         .native.check.status=="PASS" and .native.end_to_end.n==$root.frames and
         .native.gpu.n==$root.frames and $median!=null and $p95!=null and
         $median<=0.5 and $p95<=0.75 and
         $c.cpu_fallbacks==0 and $c.readbacks==0 and
         $c.glyph_upload_bytes==0 and $c.image_upload_bytes==0 and
         .native.cpu_fallbacks_observed==0 and $max.readbacks==0 and
         $max.glyph_upload_bytes==0 and $max.image_upload_bytes==0 and
         $ui_draws!=null and $ui_draws>=0 and $ui_draws>=($c.draws//0) and
         ($ceiling==null or $ui_draws<=$ceiling) and
         ($dense==false or .native.end_to_end.median_ms<=$target) and
         ($taskbar==false or taskbar_mesh($root.frames;$page=="Desktop-Environment-hover"))) as $pass |
        {name,dpr,required:(.kind=="showcase" or $dense),pass:$pass,
         median_ratio:$median,p95_ratio:$p95,ui_draws:$ui_draws,draw_ceiling:$ceiling,
         mesh_draws:.native.mesh.mesh_draws,mesh_conversions:.native.mesh.conversions,
         mesh_uploads:.native.mesh.uploads,target_ms:$target,
         target_pass:($target==null or (.native.end_to_end.median_ms!=null and .native.end_to_end.median_ms<=$target)),
         status:.native.status}
      ] as $rows |
      ([budgets|keys[] as $page | 1,2 | "showcase/\($page)@\(.)x"] +
       ["lion","experience" | . as $skin | "rest","drag","resize","settings","drag-live","resize-live" |
        . as $state | 1,2 | "showcase/Desktop-Environment-\($skin)-\($state)@\(.)x"]) as $expected |
      ($expected - [$rows[].name]) as $missing |
      ($hardware and ($missing|length)==0 and
       ([$rows[]|select(.required)]|length)>0 and
       all($rows[]|select(.required);.pass)) as $pass |
      ($rows[] | "NATIVE_ACCEPT \(.pass|verdict) scene=\(.name) dpr=\(.dpr) native=\(.status) median_ratio=\(.median_ratio) p95_ratio=\(.p95_ratio) ui_draws=\(.ui_draws)/\(.draw_ceiling) mesh_draws=\(.mesh_draws) target_ms=\(.target_ms) target=\(.target_pass|verdict)"),
      ($missing[] | "NATIVE_ACCEPT FAIL missing_scene=\(.)"),
      "NATIVE_ACCEPT \($pass|verdict) hardware=\($hardware) required=\([$rows[]|select(.required)]|length) missing=\($missing|length)",
      (if $pass then empty else error("native release acceptance failed") end)
    ' "$1/bench.json"
}
if [ "${1:-}" = --self-test-native ]; then
    [ "$#" -eq 2 ] || { echo 'usage: gpu_bench.sh --self-test-native OUTDIR' >&2; exit 2; }
    fixture=$(mktemp -d "${TMPDIR:-/tmp}/native-bench-contract.XXXXXX")
    trap 'rm -rf "$fixture"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' HUP TERM
    jq 'def timing: {n:30,median_ms:0.01,p95_ms:0.02,min_ms:0.001,max_ms:0.03,mean_ms:0.01};
      def retained($case;$provenance): {
        case:$case,applicable:true,status:"PASS",damage_provenance:$provenance,
        production_damage_rect:(if $provenance=="synthetic-api-only" then [0,0,.width,.height] else [0,0,1,1] end),
        production_damage_pixels:(if $provenance=="synthetic-api-only" then .width*.height else 1 end),
        mesh_excluded_from_api_damage_collection:($provenance=="synthetic-api-only"),
        damage_pixels:1,differing_pixels:0,outside_damage_differing_pixels:0,outside_damage_changed_pixels:0,
        changed_pixels:1,negative:{detected:true,differing_pixels:1},
        partial_fnv1a64:"0000000000000000",full_fnv1a64:"0000000000000000",
        cpu_check:{status:"PASS"},counters:{damage_pixels:1,cpu_fallbacks:0},end_to_end:{n:30}};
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
      .hardware_evidence=true | .changed_frames=false | .scenes |= map(
      ((.name|startswith("showcase/Desktop-Environment")) and
       (.name|startswith("showcase/Desktop-Environment-lion-")|not)) as $taskbar |
      (.name|test("^showcase/Desktop-Environment-hover@[12]x$")) as $hover |
      .native.output_fingerprint as $fingerprint |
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
      .cpu_raster.total={n:30,median_ms:100,p95_ms:100} |
      .native={mode:"NATIVE",status:"PASS",prepare_verdict:{result:"OK"},
        output_fingerprint:$fingerprint,check:{status:"PASS"},end_to_end:{n:30,median_ms:0.1,p95_ms:0.2},
        gpu:{n:30},counters_steady:{draws:1,mesh_draws:0,cpu_fallbacks:0,
          readbacks:0,glyph_upload_bytes:0,image_upload_bytes:0},cpu_fallbacks_observed:0,
        mesh:{insertions:(if $taskbar then 5 else 0 end),mesh_draws:(if $hover then 2 else 0 end),
          conversions:(if $hover then 1 else 0 end),uploads:0,
          retained_hits:(if $hover then 4 elif $taskbar then 5 else 0 end),cpu_rasterizations:0,
          gpu_ms:null,gpu_timing:"included_in_frame_total",cpu_prepare_ms:timing,draw_submit_ms:timing,
          check:(if $taskbar then "PASS" else null end),
          first_frame:{mesh_draws:(if $taskbar then 6 else 0 end),
            conversions:(if $taskbar then 5 else 0 end),uploads:(if $taskbar then 5 else 0 end)}},
        steady_max:{ui_draws:1,readbacks:0,glyph_upload_bytes:0,image_upload_bytes:0}}) | .frames=30' \
      "$2/bench.json" > "$fixture/good.json"
    printf '%s\n' '{"renderer":"native acceptance contract fixture"}' > "$fixture/gpu.json"
    cp "$fixture/good.json" "$fixture/bench.json"
    native_accept "$fixture" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance positive fixture' >&2; exit 1;
    }
    jq '.scenes |= map(if .name=="showcase/Desktop-Environment-experience-drag-live@1x"
      then .native_retained[0].production_damage_rect=[1,1,2,3] |
        .native_retained[0].production_damage_pixels=6 else . end)' \
      "$fixture/good.json" > "$fixture/bench.json"
    native_accept "$fixture" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance partial production probe fixture' >&2; exit 1;
    }
    echo 'NATIVE_ACCEPT_CONTROL PASS bounded_partial_production_probe'
    jq '.changed_frames=true | .scenes |= map(.native_retained=[] |
      if (.name|test("^synthetic/fill-(blit|stretch|filtered-(up|down))@1x$"))
      then .native.steady_max.ui_draws=2 | .native.counters_steady.draws=2 else . end)' \
      "$fixture/good.json" > "$fixture/bench.json"
    native_accept "$fixture" > "$fixture/control.log" 2>&1 || {
        cat "$fixture/control.log" >&2; echo 'FAIL native acceptance changed-frame positive fixture' >&2; exit 1;
    }
    echo 'NATIVE_ACCEPT_CONTROL PASS changed_frames_without_retained'
    for control in refused median p95 draws dense glyph software missing missing_glass timer fallback pixels earlier_draw earlier_upload earlier_readback earlier_fallback missing_mesh mesh_draws mesh_conversion mesh_fallback mesh_upload mesh_check mesh_prepare mesh_submit mesh_timing mesh_first evidence_missing_fill evidence_failed_fill evidence_missing_fingerprint evidence_bad_fingerprint evidence_fingerprint_region evidence_missing_retained evidence_missing_retained_fingerprints evidence_mismatched_retained evidence_missing_primary evidence_primary_leave evidence_primary_union evidence_nonproduction_primary evidence_missing_animated evidence_static_animated evidence_bad_production_probe evidence_missing_production_probe evidence_production_probe_area evidence_changed_missing_fill evidence_changed_draws; do
        jq --arg control "$control" '
          if $control=="refused" then .scenes |= map(.native.status="REFUSED")
          elif $control=="median" then .scenes |= map(.native.end_to_end.median_ms=51)
          elif $control=="p95" then .scenes |= map(.native.end_to_end.p95_ms=76)
          elif $control=="draws" then .scenes |= map(.native.counters_steady.draws=100)
          elif $control=="dense" then .scenes |= map(if (.name|startswith("synthetic/")) then .native.end_to_end.median_ms=19 else . end)
          elif $control=="glyph" then .scenes |= map(.native.counters_steady.glyph_upload_bytes=1)
          elif $control=="software" then .hardware_evidence=false
          elif $control=="missing" then .scenes |= map(select(.name!="showcase/BUTTON@1x"))
          elif $control=="missing_glass" then .scenes |= map(select(.name!="showcase/Desktop-Environment-experience-settings@2x"))
          elif $control=="timer" then .scenes |= map(.native.gpu=null)
          elif $control=="fallback" then .scenes |= map(.native.counters_steady.cpu_fallbacks=1)
          elif $control=="pixels" then .scenes |= map(.native.check.status="FAIL")
          elif $control=="earlier_draw" then .scenes |= map(.native.steady_max.ui_draws=100)
          elif $control=="earlier_upload" then .scenes |= map(.native.steady_max.image_upload_bytes=1)
          elif $control=="earlier_readback" then .scenes |= map(.native.steady_max.readbacks=1)
          elif $control=="earlier_fallback" then .scenes |= map(.native.cpu_fallbacks_observed=1)
          elif $control=="missing_mesh" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then del(.native.mesh) else . end)
          elif $control=="mesh_draws" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.mesh_draws=0 else . end)
          elif $control=="mesh_conversion" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.conversions=0 else . end)
          elif $control=="mesh_fallback" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.cpu_rasterizations=1 else . end)
          elif $control=="mesh_upload" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.uploads=1 else . end)
          elif $control=="mesh_check" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.check=null else . end)
          elif $control=="mesh_prepare" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.cpu_prepare_ms.n=0 else . end)
          elif $control=="mesh_submit" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment-hover@")) then .native.mesh.draw_submit_ms.n=0 else . end)
          elif $control=="mesh_timing" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.gpu_timing="excluded" else . end)
          elif $control=="mesh_first" then .scenes |= map(if (.name|startswith("showcase/Desktop-Environment")) then .native.mesh.first_frame.conversions=0 else . end)
          elif $control=="evidence_missing_fill" then .scenes |= map(select(.name!="synthetic/fill-solid@1x"))
          elif $control=="evidence_failed_fill" then .scenes |= map(if .name=="synthetic/fill-solid@1x" then .status="FAIL" else . end)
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
          elif $control=="evidence_changed_missing_fill" then .changed_frames=true | .scenes |= map(
            select(.name!="synthetic/fill-solid@1x") | .native_retained=[] |
            if (.name|test("^synthetic/fill-(blit|stretch|filtered-(up|down))@1x$"))
            then .native.steady_max.ui_draws=2 | .native.counters_steady.draws=2 else . end)
          elif $control=="evidence_changed_draws" then .changed_frames=true | .scenes |= map(.native_retained=[])
          else error("unknown control") end' "$fixture/good.json" > "$fixture/bench.json"
        if native_accept "$fixture" > "$fixture/control.log" 2>&1; then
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
    native_accept "$2"
    exit
fi
compiler_capture()
{
    existing=0
    for file in "$out"/*; do
        [ -f "$file" ] || continue
        bytes=$(wc -c < "$file") || exit 1
        existing=$((existing + bytes))
    done
    reserve=524288
    available=$((8060928 - existing - reserve))
    if [ "$available" -lt 4096 ]; then
        echo "COMPILER_CAPTURE unavailable: artifact budget existing=$existing reserve=$reserve" >&2
        status=1
        return
    fi
    [ "$available" -le 3145728 ] || available=3145728
    blocks=$((available / 4096))
    limit=$((blocks * 4096))
    mkdir "$work/shader-out" "$work/cap" "$work/provenance" || exit 1
    {
        child_status=0
        env -u MESA_SHADER_READ_PATH INTEL_DEBUG=vs,fs MESA_SHADER_CACHE_DISABLE=true \
            MESA_SHADER_CAPTURE_PATH="$work/cap" \
            RMGUI_BENCH_SHADER_SOURCES="$work/provenance" RMGUI_BENCH_GPU_BATCH_TIMERS=0 \
            "$bin" "$work/shader-out" 1 0 mixed/all-families \
            2>&1 > /dev/null || child_status=$?
        printf '%s\n' "$child_status" > "$work/compiler-status"
    } | {
        drain_status=0
        dd bs=4096 count="$blocks" iflag=fullblock status=none \
            of="$out/cheap-native.txt" || drain_status=1
        wc -c > "$work/compiler-remainder" || drain_status=1
        printf '%s\n' "$drain_status" > "$work/compiler-drain"
    }
    child_status=$(cat "$work/compiler-status") || exit 1
    drain_status=$(cat "$work/compiler-drain") || exit 1
    remainder=$(cat "$work/compiler-remainder") || exit 1
    retained=$(wc -c < "$out/cheap-native.txt") || exit 1
    total=$((retained + remainder))
    reason=none
    [ "$child_status" -eq 0 ] || reason=child_failure
    [ "$drain_status" -eq 0 ] || reason=stderr_io_failure
    source_files=0
    source_ok=false
    for name in cheap.vert cheap.frag cheap-source.json; do
        file=$work/provenance/$name
        [ -f "$file" ] && [ ! -L "$file" ] || continue
        bytes=$(wc -c < "$file") || exit 1
        bound=65536
        [ "$name" != cheap-source.json ] || bound=1024
        [ "$bytes" -gt 0 ] && [ "$bytes" -le "$bound" ] || continue
        cp "$file" "$out/$name" || exit 1
        source_files=$((source_files + 1))
    done
    if [ "$source_files" -eq 3 ] &&
        jq -e --argjson vertex "$(wc -c < "$out/cheap.vert")" \
            --argjson fragment "$(wc -c < "$out/cheap.frag")" '
            .label=="rmgui_native410_cheap_shader" and .gl_program>0 and
            .source_files==2 and .provenance_files==1 and .file_count==3 and
            .vertex_bytes==$vertex and .fragment_bytes==$fragment
        ' "$out/cheap-source.json" > /dev/null; then
        source_ok=true
        (cd "$out" && sha256sum cheap.vert cheap.frag cheap-source.json) \
            > "$out/cheap-source.sha256" || exit 1
    else
        reason=missing_or_invalid_sources
    fi
    capture_files=0
    matching_files=0
    matched=
        for file in "$work/cap"/*; do
            [ -f "$file" ] && [ ! -L "$file" ] || continue
            capture_files=$((capture_files + 1))
            [ "$source_ok" = true ] || continue
            bytes=$(wc -c < "$file") || exit 1
            [ "$bytes" -le 262144 ] || continue
            if jq -e -Rs --rawfile vertex "$out/cheap.vert" --rawfile fragment "$out/cheap.frag" '
                def stage($source):
                    startswith($source) and
                    (ltrimstr($source) | .=="" or .=="\n" or .=="\n\n");
                split("[vertex shader]\n") as $v |
                ($v[1] // "" | split("[fragment shader]\n")) as $s |
                ($v|length)==2 and ($v[0]|startswith("[require]\n")) and
                ($s|length)==2 and ($s[0]|stage($vertex)) and ($s[1]|stage($fragment))
            ' "$file" > /dev/null; then
                matching_files=$((matching_files + 1))
                if [ -z "$matched" ]; then
                    matched=${file##*/}
                    cp "$file" "$out/cheap-linked.shader_test" || exit 1
                fi
            fi
        done
    [ "$matching_files" -gt 0 ] || {
        [ "$reason" != none ] || reason=missing_exact_linked_stages
    }
    vertex_headers=$(grep -Ec 'Native code for .*vertex shader' "$out/cheap-native.txt") ||
        { [ "$?" -eq 1 ] || exit 1; }
    fragment_headers=$(grep -Ec 'Native code for .*fragment shader' "$out/cheap-native.txt") ||
        { [ "$?" -eq 1 ] || exit 1; }
    if [ "$vertex_headers" -eq 0 ] || [ "$fragment_headers" -eq 0 ] ||
        ! grep -q 'src_hash' "$out/cheap-native.txt" ||
        ! grep -q 'sha1' "$out/cheap-native.txt"; then
        [ "$reason" != none ] || reason=native_compiler_headers_unavailable
    fi
    [ "$child_status" -eq 0 ] || reason=child_failure
    [ "$drain_status" -eq 0 ] || reason=stderr_io_failure
    # A retained prefix cannot establish a complete CHEAP assembly variant.
    jq -n --arg reason "$reason" --arg linked "$matched" \
        --argjson child "$child_status" --argjson drain "$drain_status" \
        --argjson total "$total" --argjson retained "$retained" --argjson limit "$limit" \
        --argjson files "$source_files" --argjson captures "$capture_files" \
        --argjson matches "$matching_files" --argjson vs "$vertex_headers" \
        --argjson fs "$fragment_headers" --argjson existing "$existing" \
        --argjson source_ok "$source_ok" '
        {status:(if $reason=="none" then "raw_capture" else "unavailable" end),
         reason:$reason, child_exit:$child, stderr_io_status:$drain,
         stderr_byte_accounting_complete:($drain==0),
         stderr_total_bytes:(if $drain==0 then $total else null end),
         stderr_retained_bytes:$retained,
         stderr_omitted_bytes:(if $drain==0 then $total-$retained else null end),
         stderr_limit_bytes:$limit,
         stderr_truncated:(if $drain==0 then $total>$retained else null end),
         ordinary_artifact_bytes:$existing, reserve_bytes:524288,
         source_provenance_files_retained:$files, sources_valid:$source_ok,
         artifact_files_retained:($files+2+(if $source_ok then 1 else 0 end)+
             (if $matches>0 then 1 else 0 end)),
         mesa_files_observed:$captures, exact_linked_matches:$matches,
         linked_original_filename:$linked, retained_vertex_headers:$vs,
         retained_fragment_headers:$fs, source_native_join:"unverified",
         complete_cheap_native_variant:"unverified",
         linked_identity:"exact stage bytes; Mesa envelope and filename are opaque",
         native_statistics:"raw static compiler estimates, not runtime counters",
         metadata_byte_limit:65536}
    ' > "$work/compiler.json" || exit 1
    metadata_bytes=$(wc -c < "$work/compiler.json") || exit 1
    for file in "$out/cheap-source.json" "$out/cheap-source.sha256"; do
        [ -f "$file" ] || continue
        bytes=$(wc -c < "$file") || exit 1
        metadata_bytes=$((metadata_bytes + bytes))
    done
    [ "$metadata_bytes" -le 65536 ] || exit 1
    cp "$work/compiler.json" "$out/cheap-compiler.json" || exit 1
    echo "COMPILER_CAPTURE $reason child=$child_status stderr=$total retained=$retained linked=$matching_files join=unverified"
    [ "$reason" = none ] || status=1
}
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
if [ -n "${TESTLAB_OUT:-}" ]; then
    rm -f "$out/cheap.vert" "$out/cheap.frag" "$out/cheap-source.json" \
        "$out/cheap-source.sha256" "$out/cheap-linked.shader_test" \
        "$out/cheap-native.txt" "$out/cheap-compiler.json"
fi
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
if [ "${RMGUI_BENCH_NATIVE_ACCEPT:-0}" = 1 ]; then native_accept "$out" || status=1; fi
if [ -n "${TESTLAB_OUT:-}" ]; then
    compiler_capture
    sh tests/gpu_bench_contract.sh $allow "$out" "$out/bench.log"
fi
exit "$status"
