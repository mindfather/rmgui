# Building the project site

The project site is static. It has no effect on the library, packages or CI.
Assemble it with `sh`, `awk`, Doxygen, `tar` and `sha256sum`. Download these two
archives from [the v0.11.2 release](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2):

- `rmgui-0.11.2-native-b23c290a0694.tar.gz`, for the installed public headers.
- `rmgui-0.11.2-showcase-web-b23c290a0694.tar.gz`, for interactive examples.

From the repository root, with both archives in the current directory:

```sh
sh docs/site/build.sh rmgui-0.11.2-native-b23c290a0694.tar.gz \
  rmgui-0.11.2-showcase-web-b23c290a0694.tar.gz /tmp/rmgui-site
```

The destination must not exist. The script checks both published digests,
uses the released headers for Doxygen and copies the unmodified web showcase
with its licenses. It does not compile, start a server or publish anything.

## Serve the assembled site

Point the static host's document root at the **entire output directory**,
not `showcase/`.

| Request | File relative to the document root |
| --- | --- |
| `/` | `index.html` (project homepage and downloads) |
| `/examples.html` | `examples.html` (interactive demo picker) |
| `/docs/` | `docs/index.html` (Doxygen reference) |
| `/showcase/` | `showcase/index.html` (released WebAssembly showcase) |
| `/reward-hud.tar.gz` | Downloadable C11 example, build instructions and replay trace |
| `/showcase/?page=2` | Same showcase entry point with the Slider page selected |

Use normal directory indexes. Redirect `/showcase` to `/showcase/` and
`/docs` to `/docs/`, preserving query strings. The homepage links to
`showcase/`; the showcase resolves its JS and Wasm beside that entry point.
Keep those files under `showcase/`, serve `.wasm` as `application/wasm`, and
return 404 for missing assets rather than serving the homepage as a fallback.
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

For a new release, update the guide and contract content, header and web
archive pins, download links and demo page numbers against the new tag.
Do not commit Doxygen HTML, extracted packages or assembled site files.
