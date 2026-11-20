# Building the project site

The project site is static. Assemble a release copy with `sh`, `awk`, Doxygen,
`tar`, `sha256sum` and Emscripten 6.0.9 (`emcc` on `PATH`).
Download these three archives from
[the v0.11.2 release](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2):

- `rmgui-0.11.2-native-b23c290a0694.tar.gz`, for the installed public headers.
- `rmgui-0.11.2-showcase-web-b23c290a0694.tar.gz`, for the full showcase.
- `rmgui-0.11.2-wasm-b23c290a0694.tar.gz`, to build the standalone reward HUD.

From the repository root, with the three archives in the current directory:

```sh
sh docs/site/build.sh rmgui-0.11.2-native-b23c290a0694.tar.gz \
  rmgui-0.11.2-showcase-web-b23c290a0694.tar.gz \
  rmgui-0.11.2-wasm-b23c290a0694.tar.gz /tmp/rmgui-site
```

The destination must not exist. The script checks the published digests,
uses the released headers for Doxygen, copies the unmodified web showcase,
and links the reward HUD against the released Wasm archive. It does not
build the library, start a server or publish anything. Use a private
Emscripten cache (`EM_CACHE`) when building on a shared machine.

## Preview from source

`Containerfile.preview` builds the complete site from the dispatch commit, not
from published archives. To build the same tree locally from the repository root:

```sh
make native wasm showcase-web
sh docs/site/build.sh --preview build/site
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/site
```

The preview uses the checkout's docs and browser demos. The homepage's package
links still point to the last published version.

## Serve the assembled site

Point the static host's document root at the **entire output directory**,
not `showcase/`.

| Request | File relative to the document root |
| --- | --- |
| `/` | `index.html` (project homepage and downloads) |
| `/examples.html` | `examples.html` (interactive demo picker) |
| `/docs/` | `docs/index.html` (Doxygen reference) |
| `/showcase/` | `showcase/index.html` (released WebAssembly showcase) |
| `/reward-hud/` | `reward-hud/index.html` (standalone demo with live repaint counters) |
| `/reward-hud.tar.gz` | Downloadable C11 example, build instructions and replay trace |
| `/showcase/?page=2` | Same showcase entry point with the Slider page selected |

Use normal directory indexes. Redirect `/showcase`, `/reward-hud` and
`/docs` to their slash-terminated paths, preserving query strings. The
showcase and reward HUD load JS and Wasm beside their own entry points.
Serve `.mjs` as JavaScript and `.wasm` as `application/wasm`. Return 404 for
missing assets rather than serving the homepage as a fallback.
The site uses relative links so the same directory can also be served under
a path prefix ending in `/`.

On a host that previously served the showcase at `/`, replace the root with
this site. Do not redirect `/` to the showcase. If old asset URLs need to be
retained, redirect only explicitly chosen legacy paths to their counterparts
under `/showcase/`.

The homepage takes its C snippets from
[Four small RMGui examples](../guides/first-examples.md).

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

The homepage shows a still frame so nothing starts moving on page load.
To regenerate that frame after refreshing the clip:

```sh
magick reward.gif -coalesce -delete '0-20,22--1' -strip poster.png
```

For a new release, update the guide and contract content, header and web
archive pins, download links and demo page numbers against the new tag.
Do not commit Doxygen HTML, extracted packages or assembled site files.
