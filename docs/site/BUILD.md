# Building the project site

The project site is static. Assemble a release copy with `sh`, `awk`, `make`,
Doxygen, Python 3 with FontTools (`python3-fonttools` on Debian and Ubuntu), `tar`,
`sha256sum` and Emscripten 6.0.9 (`emcc` on `PATH`).
Download these two archives from
[the v0.12.0 release](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.12.0):

- `rmgui-0.12.0-showcase-web-223e7f844cf3.tar.gz`, for the full showcase.
- `rmgui-0.12.0-wasm-223e7f844cf3.tar.gz`, for the specimens and Reward HUD.

From the repository root, with the two archives in the current directory:

```sh
sh docs/site/build.sh rmgui-0.12.0-showcase-web-223e7f844cf3.tar.gz \
  rmgui-0.12.0-wasm-223e7f844cf3.tar.gz /tmp/rmgui-site
```

The destination must not exist. The script generates the API reference from
the checkout's public headers, verifies the published archive digests, copies
the unmodified web showcase and links the homepage specimens and Reward HUD
against the released Wasm archive. It does not build the library or deploy.
Use a private Emscripten cache (`EM_CACHE`) when building on a shared machine.

## Preview from source

BuildLab archives the dispatch commit and looks up successful `packages.yml`
packages jobs on that exact SHA in the public Forgejo API. The job checks the
run and artifact IDs, the source commit and Git tree, the producer's gate
stamp, and the manifest over every showcase file, including the GPU path.
It records the producer and digests in the preview receipt and compares the
showcase files in the image with that manifest. No job token is needed.

If no current qualifying artifact exists, the preview builds from source
through `check-wasm-eh` (which includes `check-native`) and `check-showcase`.
It does not dispatch a packages run or wait for one. If the lookup or
verification fails, the preview stops before replacing the live container.

To assemble the site locally from source without deploying it:

```sh
make wasm showcase-web
sh docs/site/build.sh --preview build/site
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/site
```

The preview uses the checkout's docs and browser demos. The homepage's package
links still point to the pinned public release.

## Serve the assembled site

Point the static host's document root at the **entire output directory**,
not `showcase/`.

| Request | File relative to the document root |
| --- | --- |
| `/` | `index.html` (project homepage and downloads) |
| `/docs/` | `docs/index.html` (Doxygen reference) |
| `/showcase/` | `showcase/index.html` (released WebAssembly showcase) |
| `/reward-hud/` | `reward-hud/index.html` (standalone demo with live repaint counters) |
| `/reward-hud.tar.gz` | Downloadable C11 example, build instructions and replay trace |
| `/showcase/?page=2` | Same showcase entry point with the Slider page selected |

Use normal directory indexes. Redirect `/showcase`, `/reward-hud` and
`/docs` to their slash-terminated paths, preserving query strings. The
showcase, homepage specimens and Reward HUD load JS and Wasm from their
own directories.
Serve `.mjs` as JavaScript and `.wasm` as `application/wasm`. Return 404 for
missing assets rather than serving the homepage as a fallback.
The site uses relative links so the same directory can also be served under
a path prefix ending in `/`.

On a host that previously served the showcase at `/`, replace the root with
this site. Do not redirect `/` to the showcase. If old asset URLs need to be
retained, redirect only explicitly chosen legacy paths to their counterparts
under `/showcase/`.

The homepage displays and compiles the same C snippets as
[Four small RMGui examples](../guides/first-examples.md). The four specimens
and numbered, highlighted source views share one Wasm module and subsetted
fonts. The browser loads them and the Reward HUD only as they enter the
viewport. Use **Selectable source** to switch a code canvas to native text
for selection and copying. The chart inspects samples; rich text has a
draggable scrollbar, text selection and a link. The demos repaint on
input or while HUD motion is active, never at rest.
The build caps the combined demo payload at 512 KiB uncompressed.
The standalone HUD uses the same browser host and adds repaint counters.

## Refresh example images

The gallery images show only the example output. To rerender them with
the same snippet source, unpack the native archive and run:

```sh
sh docs/examples/render.sh /path/to/extracted-native-package /tmp/rmgui-captures
```

The command compiles the exact README and guide snippets against the released
archive, using the bundled Noto fonts. Review the two README GIFs and seven
guide PNGs before replacing them in `docs/guides/images/`. For `meters.png`,
follow [Getting started](../guides/getting-started.md).

The Reward HUD clip uses its own trace, not the showcase. See
`docs/examples/reward-hud/README.md` (also in the site download) to build
the example, regenerate the clip or reproduce an individual frame.

For a new release, update the guide and contract content, Wasm and showcase
archive pins, download links and demo page numbers against the new tag.
Do not commit Doxygen HTML, extracted packages or assembled site files.

## Try the typed controls experiment

`docs/examples/widget-pilot.c` is a four-control mixer using an experimental
checkout-only C API. Build it against the native archive from this checkout:

```sh
make native
cc -std=c11 -Ibuild/native/include -Ibuild/native/include/rmgui \
  docs/examples/widget-pilot.c build/native/librmgui.a \
  build/native/libckdl.a -lm -o /tmp/rmgui-controls
/tmp/rmgui-controls assets/fonts/NotoSans-Regular.ttf > /tmp/controls.rgba
magick -size 360x120 -depth 8 rgba:/tmp/controls.rgba /tmp/controls.png
```

Each control keeps its input state together with its borrowed label or
detent marks. The host still supplies each box, routes input, and responds
to activation. One `rmgui_ui_t` borrows the target, font, clip and optional
theme. Omitted theme, font size and scale use the built-in theme, 17 px
and 100%. Use the same theme and scale for slider input and drawing;
input does not need a target, clip or font.

There is no style cache or invalidation step. Draws resolve the current
style; slider pointer events read just the thumb width at the current
scale. Keyboard events do not consult the style. Recorded text still
requires glyph preparation before recording. The header is not installed,
and the homepage snippets still show the released API.
