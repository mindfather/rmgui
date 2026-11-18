# RMGui

A retained-mode C11 UI library for layout, widgets, text and styling.
Your application owns the window, events and display backend.

[Download v0.11.2](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2)
· [Quick start](docs/guides/getting-started.md)
· [Examples](docs/guides/first-examples.md)
· [Documentation](docs/index.md)
· [Showcase](docs/guides/showcase.md)

## Paint a button

```c
rmgui_style_resolved_t style;
if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_BUTTON, button->states,
                        17, 100, &style) != 0)
    return -1;
rmgui_button_paint(fb, font, &style, box, clip, "Save changes");
```

![A Save changes button drawn by RMGui](docs/guides/images/button.png)

The host supplies the framebuffer, font and rectangle. See the
[button example](docs/guides/first-examples.md#button) for event handling.

Include `<rmgui/rmgui.h>` or individual headers. Link
`librmgui.a libckdl.a -lm` with the flags in `rmgui.target`. Match the
headers and archive: `rmgui_abi_version() == RMGUI_ABI_VERSION`.

[MIT license](LICENSE)
