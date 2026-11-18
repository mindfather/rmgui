# Getting started

Use the [v0.11.2 release](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2)
for the library and showcase downloads. These guides describe that release,
including ABI generation 11.

## Run a desktop or browser demo

Choose a `showcase-linux-x86_64`, `showcase-windows-x86_64` or
`showcase-macos-arm64` archive. Unpack it and launch `rmgui-showcase-window`
(`.exe` on Windows; there is also a macOS `.app`). The Linux window needs
libX11; the Linux and macOS archives also include a headless `rmgui-showcase`
for scripting and capturing images.

For the browser, unpack `showcase-web` and serve its files together from a
static HTTP host. Open `index.html`. For a specific example, add `?page=2`
(slider) or `?page=9` (docking). The project site bundles this exact release.
See the [showcase guide](showcase.md) for other pages and capture options.

## Link the library

Pick the archive that matches the target and toolchain: `native`,
`native-san` (instrumented Linux), `windows-x86_64`, `macos-arm64`, `wasm`,
or `wasm-eh` (WebAssembly exception handling). Compare its SHA-256 against
`SHA256SUMS` on the release page before unpacking. Each archive contains the
install headers, `librmgui.a`, `libckdl.a`, `licenses/` and `rmgui.target`.
Use that target file's `compile_flags` and `consumer_link_flags`; keep the
application's objects before the libraries in the link command.

Include `<rmgui/rmgui.h>` or the individual installed headers. At initialization,
check `rmgui_abi_version() == RMGUI_ABI_VERSION`. Link the archive from the same
release as the headers; `rmgui_version()` returns the runtime version string.
Applications that use a sokol backend supply their own sokol_gfx implementation;
confirm its commit and shader languages against `rmgui.target`.

## Draw your first frame

Save the meter example from the repository README as `meters.c` beside an
unpacked native archive.
From that archive's directory:

```sh
cc -std=c11 -Iinclude ../meters.c librmgui.a libckdl.a -lm -o meters
./meters > meters.rgba
magick -size 360x156 -depth 8 rgba:meters.rgba meters.png
```

The example owns the pixel array and passes it to RMGui as a 360×156 RGBA8
framebuffer. RMGui draws three meters without opening a window. ImageMagick
only converts the output for viewing; it is not a library dependency.

In a windowed host, present that framebuffer with your own display backend
and route input to the element or layout scope that owns it. The
[layout and text guide](layout.md) explains the retained snapshot and damage
workflow. See [input and editing](input.md) for pointer, keyboard and IME
routing, [styling](styling.md) for widget geometry and paint, and the
[public contracts](../contracts/index.md) for ownership, units and failures.

## Build the released showcase source

`showcase-src` contains the hosts, example sources and embedded assets, but
not the library implementation. Extract it beside the matching `native`
package. From the showcase-source directory, run:

```sh
sh build.sh ../rmgui-0.11.2-native-b23c290a0694
build/rmgui-showcase --help
```

`CC`, `CFLAGS` and `LDFLAGS` select a compatible profile. This entry point
builds the headless native host only. For other hosts, see the
[source build guide](building.md).
