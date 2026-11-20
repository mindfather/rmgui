# RMGui documentation

[Latest public release: v0.12.0 (ABI 12)](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.12.0)

| Start here | What you get |
| --- | --- |
| [Four small examples](guides/first-examples.md) | Button, slider, chart and rich text: C, pixels and required inputs |
| [Getting started](guides/getting-started.md) | Choose an archive, link it and draw a frame |
| [Showcase](guides/showcase.md) | Run the interactive browser or desktop demo |
| [Public API contracts](contracts/index.md) | Header and contract pages organized by topic |
| Doxygen **Files** and **Data Structures** | Declarations and type contracts: units, ownership, lifetimes and limits |

Build the browsable reference: `mkdir -p build && make docs` → `build/docs/html/index.html`.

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
| [Project site assembly](site/BUILD.md) | Build the homepage and bundle the released browser showcase |
