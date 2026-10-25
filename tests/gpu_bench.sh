#!/bin/sh
# make check-gpu-bench: CPU raster + upload versus GPU replay frame times on
# the EGL surfaceless GLES3 device, for the TestLab rmgui-gpu-replay workload.
#
# usage: gpu_bench.sh BINARY
# Output directory: $TESTLAB_OUT, else build/gpu-bench/out. Files: gpu.json
# (renderer/vendor/version of the timed context), bench.json, bench.log.
# TestLab also enables gpu-batches.jsonl: up to three separate diagnostic samples
# per scene/mode, timestamped draw batches and pass-begin/clear spans in GPU ns.
# Eligible full-viewport initial REPLACE streams pair CLEAR and DONTCARE passes;
# DONTCARE output must byte-match CLEAR. Other streams retain CLEAR only.
# Outside TestLab, opt in with RMGUI_BENCH_GPU_BATCH_TIMERS=1.
# gpu-batches.jsonl retains a whole-record raw prefix within 3 MiB and reports
# omitted frame/batch serialization counts. Query measurement continues.
# GPU_BATCH_SUMMARY lines retain scene/mode/policy aggregates across samples in
# bench.log even after raw serialization stops. Group tuples are GPU ns/draws/
# instances/records; overflow categories fold into an explicit other tuple.
# All added diagnostic stdout is capped at 1 MiB; ordinary artifact limits stay.
# RMGUI_BENCH_FRAMES (default 30) timed frames after RMGUI_BENCH_WARMUP
# (default 5) per measurement. A software renderer prints
# HARDWARE_EVIDENCE=no and fails unless RMGUI_BENCH_ALLOW_SOFTWARE=1.
#
# bench.json (times in ms; every timing is {n,median_ms,p95_ms,min_ms,max_ms,
# mean_ms} or null; checks are {status PASS|FAIL|MEASURED_ONLY, max_rgba,
# mean_abs, differing_pixels, compared_pixels, limit_max (class maximum),
# limit_mean (effective), overlap_bound, overlap_limit_max,
# pixels_over_class_max, pixels_over_limit, worst{x,y,diff,limit}}; the
# per-pixel limit is max(class maximum, summed class maxima of covering draws)):
#   .hardware_evidence bool, .frames, .warmup, .clock, .sync, .gpu_timer,
#   .summary {scenes, passed, failed, refused, capacity, errors, ...}
#   .scenes[] {name, kind painter|mixed|synthetic|showcase, width, height, dpr,
#     status PASS|FAIL|REFUSED|CAPACITY|ERROR, refused_op, refused_stage,
#     capacity_kind (API class or BENCH_* policy limit), replay_status (null if
#     prepare was not attempted; else {result, capacity_kind, operation,
#     command_index, instances, resources, images, upload_bytes}),
#     stream {commands, ..., ops{OPNAME: count}}, replay_desc (including separate
#     resources bind-table capacity and image_resources RGBA slot capacity),
#     memory_estimate_bytes {gpu{...}, cpu{...}},
#     phase_ms {mode FAST, record, prepare, consume, gpu_wait_and_sync} or null,
#     cpu_raster {total, raster, upload_submit, draw_submit, gpu,
#       upload_bytes_per_frame, upload_check}            (A: paint+upload+quad)
#     replay[] {mode FAST|EXACT, record (B), prepare, consume (C),
#       end_to_end (D: record+prepare+consume+commit+glFinish), gpu,
#       phase_ms, counters_first_frame, counters_steady, check}
#     damage[] {case full_repaint|caret_blink|scroll, applicable, reason,
#       damage_px_median, damage_fraction_median, cpu{total,
#       step_state_layout_paint, gpu, upload_check},
#       replay{record, prepare, consume, end_to_end, gpu, check}}}
# e.g. jq -r '.scenes[] | [.name, .status, .cpu_raster.total.median_ms,
#   .replay[0].end_to_end.median_ms] | @tsv' bench.json
# phase_ms values use the same timing objects as above. gpu_wait_and_sync is
# measured per frame as end_to_end - record - prepare - consume, then summarized;
# it includes pass/commit overhead plus glFinish waiting, not pure GPU time.
# Policy limits: 131072 replay instances and 1 GiB descriptor-backed GPU
# storage. Preflight policy rejections have BENCH_* capacity_kind and never
# fabricate an API status.
set -eu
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
sh tests/gpu_bench_contract.sh $allow "$out" "$out/bench.log"
[ "$status" -eq 0 ] || echo "FAIL benchmark exit $status (see FAIL/ERROR scenes above)" >&2
exit "$status"
