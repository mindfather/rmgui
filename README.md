# RMGui

A C11 retained-mode UI library: a trusted layout kernel, a style schema
with a KDL codec, widget painters, a bytes-in font service, and a
software framebuffer. It has no windowing, filesystem or font-loading
dependencies — the host supplies TrueType bytes, pixels and input, and
the library arranges and paints. Headers and archive agree when
`rmgui_abi_version() == RMGUI_ABI_VERSION`; link
`librmgui.a libckdl.a -lm` plus the per-target flags each package's
`rmgui.target` names.

## Module map

    rmgui/core       geom, fb, draw, font, text, style(+schema,KDL),
                     layout kernel, scroll, focus, input, paint
    rmgui/effects    motion, element motion, layers, particles,
                     backdrops — built on core's fb/draw/geom
    rmgui/elements   the widget painters (button, choice, slider,
                     dropdown, list row, field, tab, context menu,
                     window frame) — built on core
    rmgui/rmgui.h    the umbrella: the whole public surface

Two cross-module edges to know. `core/layout.h` includes
`effects/layer.h` and embeds its `rmgui_layer_transform_t` /
`rmgui_layer_shadow_t` by value in every layout node's visual record —
those two types are shared value types, part of the layout ABI wherever
they are declared. `effects/element_motion.h` includes `core/style.h`:
it turns a class's resolved motion (`rmgui_style_motion_resolved_t`)
into a layer transform and shadow, and a dragged element's sway into a
layer rotation. `rmgui.h` includes core, then
elements, then effects.

## The fastest way in

* `rmgui/rmgui.h` — one header declaring the whole surface; the comments
  in each module header state its contracts.
* `build/native/rmgui-showcase --page N --receipt` — the showcase's CLI
  host is a queryable behavior oracle, one page per run: the receipt
  lists every page as a `PAGE` index line and reports page N in detail
  (its specimen's geometry, state set and painted samples, the live
  element's state, text flow and hotspots). `--exhibits` names every
  public identifier the run demonstrated. `make showcase-native` builds
  it; its faces are linked in, so it runs from any directory.
* `make showcase-web` — the same showcase as a static page
  (`build/showcase-web/`) for browsing in a browser.

## Gates (each script's header comment states its full contract)

| Gate | Proves |
| --- | --- |
| `make check-native` | consumer contract, headers self-contained, symbol namespace, kernel, faces, conformance pixels, effects digests |
| `make check-native-san` | the consumer and effects under ASan+UBSan, fatal |
| `make check-wasm` / `check-wasm-eh` | the same archive through emcc on both longjmp lowerings |
| `make check-showcase` | receipts, live states, scripted interactions, exhibit completeness: every public symbol demonstrated or red; its PASS line reports the page, interaction and surface counts |
| `make windows-x86_64` | MinGW archive; headers + consumer links (PE images linked, not executed) |

A public symbol added without a showcase demonstration fails
`check-showcase` by construction; a header drifting from the staged set
fails `check-native`.

## Releases

Tagged builds at
<https://git.youssefamahmoud.com/mindfather/rmgui/releases>: five static
library archives (native, native-san, wasm, wasm-eh, windows-x86_64),
three showcase archives (showcase-web, the static page;
showcase-linux-x86_64 and showcase-windows-x86_64, the CLI host, which
needs no other file) plus `SHA256SUMS`, built by the tag run from one
checkout. The browser showcase is also attached to every packages run.

## Building

`make native wasm wasm-eh native-san windows-x86_64 showcase-native
showcase-web showcase-windows` — one GNU make, one checkout, pinned
toolchains in CI.
`make compile-commands` writes `compile_commands.json` for clangd, with
the staged `build/native/include` the tests and showcase include;
`make docs` renders this README and the public headers' contract comments
to `build/docs/html/` with Doxygen (`tools/doc_comments.awk` presents the
plain comments to it as doc comments).
