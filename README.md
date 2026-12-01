# RMGui

**Retained-mode UI in pure C11 for games, creative tools, and custom-loop applications.**

Build layouts that stay put, animate the parts that should move, composite 3D
meshes inline with 2D controls, and keep full control over your own window,
event loop, and memory.

[Download v0.14.4 (ABI 14)](https://github.com/mindfather/rmgui/releases/tag/v0.14.4)
· [Quick Start](docs/guides/getting-started.md)
· [C Examples](docs/guides/first-examples.md)
· [Showcase Guide](docs/guides/showcase.md)
· [Documentation](docs/index.md)

---

![RMGui Desktop Environment: live 60 fps showcase cycling through pixel-retro with spinning inline 3D taskbar meshes, translucent Aero glass (experience), and classic Finder/Track Info (lion) skins.](docs/guides/images/hero-desktop.webp)

*60 fps capture from `rmgui-showcase` — draggable floating windows, rotating 3D meshes composited inline with 2D controls, and live skin hot-swapping (`pixel-retro` → `experience` → `lion`) in pure C11.*

---

## Why RMGui?

Most C UI libraries force a choice between barebones immediate-mode debug UIs
and heavyweight frameworks that hijack your main loop. RMGui takes a middle path:

- **You own the host.** RMGui never creates windows, polls OS events, spawns
  threads, or steals your frame loop. Feed input events in; render to your own
  RGBA8 framebuffer or consume a recorded GPU draw stream.
- **Predictable retained layout & zero idle work.** Start with a single control
  in a rectangle you supply, or opt into the retained flex/grid/overlay layout
  engine with dirty-rect damage tracking so static screens do zero repainting
  at rest.
- **Highly expressive visuals & motion.** Built-in support for non-rectangular
  hit masks (ellipses, hexagons, concave stars), nine-slice skins with
  scheme-aware tinting, procedural backdrops, embossed relief, conic gradients,
  Q16 fixed-point animation tracks with spring retargeting, and particle
  emitters.
- **Inline 3D meshes in 2D UI.** Place animated, cel-shaded or textured 3D
  meshes directly inside a 2D UI layout—such as a rotating 3D start button or
  taskbar globe—rendered cleanly through both the CPU software rasterizer and
  the GPU backend.
- **Explicit memory & failure contracts.** Pure C11 with caller-owned state
  buffers, strict compiler warning cleanliness, and transactional error
  handling.

---

## Elements & Visuals

| Real-Time Charts & Telemetry | Docking & Workspaces |
| :---: | :---: |
| ![Live 60 fps streaming area chart, sparkline, stacked bars, flame graph, candlesticks, and heatmap.](docs/guides/images/charts-live.webp) | ![Interactive 60 fps docking layout with file tree, tabbed editor/console, and draggable floating inspector.](docs/guides/images/docking-live.webp) |
| **Non-Rectangular Hit Masks** | **Particle Effects** |
| ![60 fps interactive rounded, ellipse, hexagon, and concave star buttons with live pixel-accurate hit-test matrices.](docs/guides/images/shapes-live.webp) | ![60 fps confetti, fireworks, sparks, and shockwave particle bursts with static-slot physics.](docs/guides/images/particles-live.webp) |
| **Procedural Backdrops & Shaped Tiles** | **Pickers, Calendar & Markdown Rich Text** |
| ![Zellige and hatch procedural patterns clipped through rounded, hexagonal, and concave-star masks.](docs/guides/images/backdrops-gallery.png) | ![Searchable combo box, ISO calendar date picker, HSVA color picker with swatches, and selectable Markdown rich text.](docs/guides/images/widgets-gallery.png) |

### Included Element Set

- **Actions & values:** Buttons (rectangular, image, relief, and arbitrary hit-mask shapes), toggles, sliders with detents, spin boxes, radio/checkbox groups.
- **Text & pickers:** Single- and multi-line text fields (UTF-8, undo coalescing, IME preedit, password masking), searchable combo boxes, dropdowns, date picker, color picker, and scrollable/selectable Markdown rich text.
- **Data views:** Virtualized indexed lists, hierarchical trees, sortable tables, real-time area/line/candlestick charts, and sparklines.
- **Workspaces & chrome:** Docking containers, resizable splitters, tabs, floating window frames, menubars, toolbars, context menus, scrollbars, progress meters, tooltips, and toasts.
- **Theming & skins:** Data-driven KDL and JSON themes plus built-in skins (`bevel-classic`, `flat-hairline`, `pixel-retro`, `experience`, `lion`) with light/dark role tinting.

See [docs/guides/first-examples.md](docs/guides/first-examples.md) for runnable C
snippets, or explore every element interactively in the
[showcase](docs/guides/showcase.md).

---

## Architecture & Engineering

### Rendering Backends

| Backend | How it works | Best for |
| --- | --- | --- |
| **CPU Software** (`rmgui_fb_t`) | Paints directly into a host-owned RGBA8 buffer with zero graphics API dependencies. | Embedded hosts, deterministic headless testing, simple SDL/Canvas 2D blits. |
| **Recorded Draw Stream** | Records UI paint calls into bounded command buffers without binding to a specific GPU API. | Integrating RMGui into an existing custom engine renderer. |
| **Native GPU / WebGL2** (`gpu/native_gpu.h`, `gpu/gpu_sokol.h`) | Batched GPU rasterizer with a persistent R8 glyph atlas, dirty-rect upload compositor, and inline 3D mesh pass support. | High-DPI interactive apps, games, and WebAssembly GPU hosts. |

### Highlights

- **Cross-platform static builds:** Linux x86-64, Windows x86-64, macOS arm64, and WebAssembly (standard and Wasm EH), with optional modular builds via `modules.d/`.
- **Text, media & accessibility:** Unicode BiDi, text shaping, accessibility (`a11y`) records, and built-in PNG, JPEG, WebP, and SVG (raster and direct vector) decoders.
- **ABI & contract discipline:** Explicit startup ABI guard (`rmgui_abi_version() == RMGUI_ABI_VERSION`), per-header public contracts under [docs/contracts/](docs/contracts/index.md), and symbol-namespace enforcement.
- **Deterministic verification:** A headless CLI host (`rmgui-showcase`) drives scripted input and pixel comparisons; 200+ automated tests cover ASan/UBSan consumer builds, Wasm-vs-native byte parity, and damaged-vs-full repaint equivalence.

---

## Quick Start

### Run the interactive showcase from source

```sh
# Headless CLI (no windowing dependencies)
make showcase-native
./build/native/rmgui-showcase --help

# WebAssembly showcase (Canvas 2D + WebGL2, requires Emscripten)
make showcase-web
python3 -m http.server 8080 --directory build/showcase-web
```

Desktop window builds are also available via `make showcase-x11`,
`make showcase-win32`, and `make showcase-macos-arm64-window`.

### Link a prebuilt static library

Download an archive from
[v0.14.4](https://github.com/mindfather/rmgui/releases/tag/v0.14.4), unpack it,
and compile [docs/examples/meters.c](docs/examples/meters.c):

```sh
package=/path/to/rmgui-0.14.4-native-febeb3f319b7
cc -std=c11 -I"$package/include" docs/examples/meters.c \
    "$package/librmgui.a" "$package/libckdl.a" -lm -o meters
./meters > meters.rgba
```

Include `<rmgui/rmgui.h>` or individual headers, apply the target flags from
`rmgui.target`, and verify `rmgui_abi_version() == RMGUI_ABI_VERSION` at
startup.

---

## Documentation

- [Getting Started](docs/guides/getting-started.md) — packages, linking, and drawing your first frame
- [Four Small C Examples](docs/guides/first-examples.md) — button, slider, chart, and Markdown rich text
- [Showcase Guide](docs/guides/showcase.md) — running the interactive showcase and scripted captures
- [Layout](docs/guides/layout.md) · [Styling & Skins](docs/guides/styling.md) · [Motion](docs/guides/motion.md) · [Rendering](docs/guides/rendering.md) · [Input](docs/guides/input.md)
- [Public API Contracts](docs/contracts/index.md) — per-header behavioral specifications
- [Building & Tests](docs/guides/building.md) — building all targets, running checks, and generating Doxygen docs

## License

[MIT](LICENSE)
