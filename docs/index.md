# RMGui documentation

[Latest public release: v0.12.0 (ABI 12)](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.12.0)

RMGui is a C11 UI library for an application that already owns its window
and event loop. Start with one control in a rectangle you supply; add
retained layout when the screen needs it.

## Draw your first frame

[Install the library and run the meters example](guides/getting-started.md).
It writes a software frame without a window. Then take the button from
the [four illustrated C examples](guides/first-examples.md) and drive it
from your event loop:

1. **Own the host.** Keep the window, event loop, framebuffer, assets and
   element state in your application. RMGui updates the state
   and paints; it does not poll events, open windows or present pixels.
2. **Initialize once.** Match the headers and archive and check the ABI at
   startup. Allocate the RGBA8 destination with `rmgui_fb_alloc`. Keep
   a zero-initialized button across frames, initialize a [font](contracts/font.md)
   from trusted bytes for its label, and start with the immutable built-in
   [style](contracts/style.md).
3. **Route input.** Pick a button rectangle in framebuffer pixels. Send
   pointer events to the hit control or the one holding capture, and
   keys and text to the focused control. Apply results such as activation
   to your application. See [input, editing and gestures](guides/input.md).
4. **Resolve style.** Pass the class, current state flags, font size and
   UI scale to `rmgui_style_resolve`. A press or hover can change the
   resolved values without changing the rectangle. See
   [style, skins and recipes](guides/styling.md).
5. **Paint and track damage.** Repaint the whole framebuffer to start.
   With [retained layout](guides/layout.md), arrange changes to publish
   geometry and damage; clip scene painting to the damage regions. Redraw
   the background and overlapping elements there, not just the control
   that changed. Include damage from any paint or animation changes you
   manage outside the layout tree.
6. **Present.** Copy or upload the finished pixels to the window or
   canvas. Update just the damaged regions if the presentation surface
   preserves the rest. See [rendering and images](guides/rendering.md)
   for software, recorded and GPU targets.

## Choose an element

- **Actions and values.** Use a [button](contracts/button.md) to trigger
  a command, a [toggle](contracts/toggle.md) for an on/off setting, a
  [slider](contracts/slider.md) for a bounded value, or a
  [spin box](contracts/spinbox.md) when the value also needs precise typing.
  For the current source API, see [typed controls](contracts/index.md):
  buttons, sliders, checkboxes and radios accept arranged boxes and resolve
  their own paint style.
- **Text and pickers.** Use a [field](contracts/field.md) for editable
  text, a [combo](contracts/combo.md) for a searchable set of choices,
  and a [date](contracts/datepicker.md) or [color picker](contracts/colorpicker.md)
  for structured values. Use [rich text](contracts/richtext.md) for
  selectable, formatted reading content.
- **Lists and data views.** Use an individual [list row](contracts/list_row.md)
  for a hand-built list. For large collections, use an [indexed model](contracts/model.md)
  with a virtual list, a [tree](contracts/tree.md) for a hierarchy, or a
  [table](contracts/table.md) for sortable columns.
- **Panels and commands.** Use a [splitter](contracts/splitter.md) for
  resizable panes or [docking](contracts/dock.md) to rearrange workspace
  panels. Use [tabs](contracts/tab.md) to switch views and a
  [toolbar](contracts/toolbar.md) or [menubar](contracts/menubar.md)
  to surface commands.
- **Status and visualization.** Use [progress](contracts/progress.md)
  for completion, a [tooltip](contracts/tooltip.md) for an in-place hint,
  or a [toast](contracts/toast.md) for transient feedback. Use a
  [sparkline](contracts/chart_spark.md) for a compact trend or combine a
  [plot](contracts/chart_plot.md) with [axes](contracts/chart_axis.md).

The [modules and elements guide](guides/modules.md) explains storage and
state for composed widgets, dashboard controls and indexed models.
Try them in the [showcase](guides/showcase.md), or give them
[motion and property animation](guides/motion.md).

## Look up a contract

Use [Public API contracts](contracts/index.md) to find headers by task.
Use Doxygen’s **Files** and **Data Structures** for the complete
generated reference: declarations, type fields, units and lifetimes.

To build the reference locally, run `mkdir -p build && make docs` and
open `build/docs/html/index.html`. See the [source build guide](guides/building.md)
or the [project site assembly guide](site/BUILD.md).
