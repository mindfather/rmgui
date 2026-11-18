# Building the project site

The project site is static. It has no effect on the library, packages or CI.
Assemble it with `sh`, Doxygen, `tar` and `sha256sum`. Download these two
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

The landing page and examples picker are plain HTML/CSS. Guides and public
contracts come from `docs/guides/` and `docs/contracts/`; Doxygen generates
HTML under `docs/` in the assembled site. The editable C meter sample is
`docs/examples/meters.c` in the source tree. The checked-in images are
captures, not site build products:

- `meters.png`: compile and run `meters.c` with the native archive as in
  [Getting started](../guides/getting-started.md).
- `docking.png`: run the released Linux showcase CLI with
  `--size 960x560 --page 9 --sheet docking.rgba`, then run
  `magick -size 960x560 -depth 8 rgba:docking.rgba docking.png`.

For a new release, update the guide and contract content, header and web
archive pins, download links and demo page numbers against the new tag.
Do not commit Doxygen HTML, extracted packages or assembled site files.
