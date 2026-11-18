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
uses the released headers for the declaration index, and copies the
unmodified web showcase with its license notices. It does not compile,
start a server, publish or deploy anything. A static host must preserve the
output directory tree and serve `.wasm` as `application/wasm`.

The homepage is plain HTML/CSS. `build.sh` takes its C snippets from
[Four small RMGui examples](../guides/first-examples.md); Doxygen renders
the guides and public contracts under `docs/` in the assembled site.

## Refresh example images

The gallery images show only the example output. To rerender them with
the same snippet source, unpack the native archive and run:

```sh
sh docs/examples/render.sh /path/to/extracted-native-package /tmp/rmgui-captures
```

The command uses a C11 compiler, the released archive, the bundled Noto
fonts and ImageMagick. Review the PNGs before replacing the images
in `docs/guides/images/`. For `meters.png`, follow
[Getting started](../guides/getting-started.md).

For a new release, update the guide and contract content, header and web
archive pins, download links and demo page numbers against the new tag.
Do not commit Doxygen HTML, extracted packages or assembled site files.
