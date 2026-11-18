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
Keep public obligations in the [API contracts](../contracts/index.md), not in
implementation prose. Group three or more related source files into a
feature directory. Source directories do not change the module dependency
graph or the installed `<rmgui/*.h>` include paths.

Use `mkdir -p build && make docs` to render the guides, public contracts and
declarations to `build/docs/html/` with Doxygen. Use [site assembly](../site/BUILD.md)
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
| `make check-gpu-bench` | EGL surfaceless CPU raster/upload and native GPU timings, counters, fingerprints and CPU parity checks for 102 scenes; the final seven `guibench/` scenes cover 400/4000 fractional opacity layers, 24/96 shadowed gradient cards, 24 overlapping shadowed text layers, four 4096-sample line series and 200 prepared image cells at 1280x800, 1x. Animation children use the square-cornered, corner-AA-free form because native rounded coverage and CPU binary rounded corners differ; positions, opacity and fractional offsets are unchanged. Layer/shadow scenes enable bounded native surface retention. Software GL requires `RMGUI_BENCH_ALLOW_SOFTWARE=1` and is not hardware performance evidence. |
| `make check-window` | the X11 showcase window under Xvfb against the scripted host (local only) |

A public symbol added without a showcase demonstration fails
`check-showcase` by construction, except the `rmgui_gpu_*` and `rmgui_native_*`
symbols: optional GPU modules have their own GPU/native gates. A header drifting from the
staged set fails `check-native`.
