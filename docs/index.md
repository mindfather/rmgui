# RMGui documentation

RMGui is a retained-mode C11 UI library. It lays out, handles input for and
paints UI components; the host provides windows, events, clocks, assets and
presentation. This documentation describes the
[v0.11.2 release](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2)
(ABI 11), not unreleased APIs.

## Start here

- [Getting started](guides/getting-started.md): choose a package, compile a
  first frame and run the showcase.
- [Showcase guide](guides/showcase.md): interactive pages, scripted input
  and screenshot capture.
- [Public API contracts](contracts/index.md): ownership, lifetimes, limits,
  units and failure behavior for installed headers.
- The Doxygen **Files** and **Data Structures** indexes list declarations.
  Run `mkdir -p build && make docs` and open `build/docs/html/index.html`.

## Integration guides

| Topic | Use it for |
| --- | --- |
| [Modules and elements](guides/modules.md) | Library subsets, composed widgets, dashboard controls and indexed models |
| [Layout, text and accessibility](guides/layout.md) | Caller storage, published snapshots, text flow, shaping, semantic snapshots and docking |
| [Input, editing and gestures](guides/input.md) | Pointer and keyboard events, IME, clipboard and touch |
| [Style, skins and paint recipes](guides/styling.md) | KDL/JSON, schemes, authored palettes and registered faces |
| [Rendering and images](guides/rendering.md) | Pixels, paths, charts, image codecs, meshes, command streams and GPU targets |
| [Motion and property animation](guides/motion.md) | Element motion, caller-owned track storage and reduced motion |
| [Source builds and development checks](guides/building.md) | Toolchains, module and ABI checks, graphics and showcase gates |

[Project site source and assembly](site/BUILD.md)
