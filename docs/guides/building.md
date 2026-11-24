# Source builds and development checks

## Building

`make native wasm wasm-eh native-san windows-x86_64 macos-arm64
showcase-native showcase-web showcase-windows showcase-x11 showcase-win32
showcase-macos-arm64 showcase-macos-arm64-window`
— one GNU make, one checkout, pinned toolchains in CI (`showcase-x11` also
needs libX11's headers and pkg-config; `macos-arm64` and both macOS showcase
targets need osxcross's `aarch64-apple-darwin27-*` wrappers on PATH).
`make compile-commands` writes `compile_commands.json` for clangd, with
the staged `build/native/include` the tests and showcase include.
Use clangd definitions and references to trace implementations and callers.
Keep public obligations in `docs/contracts/<header>.md`, not in
implementation prose or the installed headers, which stay signature-only.
Group three or more related source files into a
feature directory. Source directories do not change the module dependency
graph or the installed `<rmgui/*.h>` include paths.

Use `mkdir -p build && make docs` to render the guides and declarations to
`build/docs/html/` with Doxygen. Doxygen merges each ``## `name` `` section of
`docs/contracts/<header>.md` into that declaration through
`docs/site/contract_filter.py`, so a type, function or constant carries its
contract on its own reference page. `make docs` fails when a section names
nothing in its header; ``## `Type.member` `` extends the type's page, and text
before the first section documents the header file. Use [site assembly](../site/BUILD.md)
for the standalone website.

## Development checks

| Gate | Proves |
| --- | --- |
| `make check-native` | consumer contract, headers self-contained, symbol namespace, kernel, faces, conformance pixels, effects digests |
| `make check-modules` | the module registry against the code: declared dependencies cover every cross-module reference, are acyclic, subsets build and run, a base-only program links no other module (also run by `check-native`) |
| `make check-native-san` | the consumer and effects under ASan+UBSan, fatal |
| `make check-wasm` / `check-wasm-eh` | the same archive through emcc on both longjmp lowerings |
| `make check-lib` | all six archives, then the installed header set and the symbol namespace of native, wasm and wasm-eh |
| `make check-showcase` | receipts, live states, scripted interactions, exhibit completeness: every public symbol demonstrated or red; its PASS line reports the page, interaction and surface counts |
| `make windows-x86_64` | MinGW archive; headers + consumer links (PE images linked, not executed) |
| `make macos-arm64` | osxcross archive (aarch64-apple-darwin27, MacOSX27.0 SDK); headers + consumer links (ad-hoc signed Mach-O arm64 images linked, not executed) |
| `make check-gpu-sokol` / `check-gpu-sokol-gles3` / `check-gpu-sokol-webgl2` | the GPU compositor as a headless sokol host: exact fixtures, error codes, pass/state handoff, retained UI pages within 1 LSB of the CPU composite (WebGL2 needs chromium and emcc) |
| `make check-gpu-sokol-native` | both shader variants with real sokol implementations: strict C11 compositor objects, D3D11 linked PE images (not executed), Metal compile-only (needs MinGW and osxcross) |
| `make check-gpu-showcase` / `check-gpu-web` | both browser renderers' API and host-feature wiring, all-page differential pixels and receipts, Desktop Environment occlusion, idle pacing and WebGL2 fallback (SwiftShader WebGL2; needs chromium and emcc) |
| `make check-gpu-bench` | EGL surfaceless native and CPU raster/upload output checks, retained-frame parity, retired CPU instructions, renderer work, and diagnostic timings. The seven `guibench/` scenes exercise large layer, shadow, chart, and prepared-image workloads. Software GL requires `RMGUI_BENCH_ALLOW_SOFTWARE=1` and is not hardware performance evidence. |
| `make check-window` | the X11 showcase window under Xvfb against the scripted host (local only) |

A public symbol added without a showcase demonstration fails
`check-showcase` by construction, except the `rmgui_gpu_*` and `rmgui_native_*`
symbols: optional GPU modules have their own GPU/native gates. A header drifting from the
staged set fails `check-native`.

## Native release performance

Run `repodev-testlab submit rmgui-desktop-native-accept REV` for the exact
committed revision, or run `RMGUI_OWNED_SOURCE_FAST_PATH=1
RMGUI_BENCH_NATIVE_ACCEPT=1 make check-gpu-bench` on the calibrated desktop.
Rescore the resulting evidence with `sh tests/gpu_bench.sh --native-accept OUTDIR`.
The Intel TestLab replay remains useful for correctness and profiling, but
cannot substitute for the desktop work profile.

The gate covers every showcase scene at 1× and 2× plus both dense-text
scenes. `tests/gpu_bench_work_baseline.json` freezes a released comparator
on one CPU/core, compiler, driver, and 30-frame / 5-warmup configuration.
For each scene and each rendering path, the median and p95 userspace retired
instructions may exceed the reference by at most 5%. The benchmark pins its
submission thread and counts from frame update through submission, excluding
blocking GPU completion, readback verification, kernel work and driver helper
threads. Missing or multiplexed samples fail; wall time, GPU timer readings,
and CPU frequency do not set the budget.

Native renderer work may not exceed the reference peak for draw count,
instances, triangles, buffer uploads, copy and blur counters, or dependency-pass
pixel area. Clipped quad coverage has a 0.1% allowance capped at 64 device
pixels for minor content changes such as version text. Overlap counts per draw;
coverage measures submitted work, not hardware shader invocations. It cannot
detect a more expensive shader that submits the same work. Pixel, retention,
mesh, fallback, readback, and static-upload checks still apply. When recalibrating
after a platform or scene change, measure a released comparator with the same
instrumentation; do not derive the ceilings from the candidate under test.
