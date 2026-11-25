# RMGui

Retained UI for games and interactive media, in C11. Build layouts that
stay put, animate the parts that should move, and keep your own game loop.

[Download v0.14.4](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.14.4)
· [Quick start](docs/guides/getting-started.md)
· [Examples](docs/guides/first-examples.md)
· [Documentation](docs/index.md)
· [Showcase](docs/guides/showcase.md)

## A reward HUD

Refused equip shakes the card. Successful equip pops it, bursts confetti,
and retargets the charge meter without moving hit targets.

![Three loadout cards shake, pop, emit confetti, and switch from blue glass to stepped amber hardware.](docs/examples/reward-hud/reward.gif)

[Build, play, or replay this example](docs/examples/reward-hud/README.md).

## A mixer strip

Feed a host event to a retained slider and button; use their value to drive
a meter. The host supplies the rectangles and styles and retains the controls.

```c
rmgui_input_result_t input =
    rmgui_slider_input(gain, slider_style, slider_box, event);
if (!input.consumed &&
    rmgui_button_input(reset, reset_box, event).kind ==
        RMGUI_INPUT_RESULT_ACTIVATE)
    gain->value = 25;

if (rmgui_progress_set_value(meter, (uint32_t)gain->value) != 0)
    return -1;
rmgui_slider_paint(fb, slider_style, slider_box, clip, gain, NULL, 0);
rmgui_progress_paint(fb, font, meter_style, meter_box, clip, meter, NULL);

rmgui_style_resolved_t face;
if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_BUTTON, reset->states,
                        16, 100, &face) != 0)
    return -1;
rmgui_button_paint(fb, font, &face, reset_box, clip, "Reset");
```

![Mixer strip: drag the gain slider to raise the meter; Reset restores 25%.](docs/guides/images/mixer.gif)

## A telemetry view

Push each reading into a caller-owned ring. Paint the last six seconds
below a Markdown note parsed and laid out once.

```c
if (rmgui_chart_series_push(history, now_ms, sample) != 0)
    return -1;

const rmgui_chart_view_t view = {
    .t0 = now_ms - 6000, .t1 = now_ms, .v0 = 0, .v1 = 100,
};
rmgui_chart_plot_samples(fb, plot, clip, &view, chart_style, history, 0,
                         RMGUI_CHART_PLOT_AREA);
rmgui_chart_axis_paint(fb, plot, clip, &view, chart_style, font, 13);
rmgui_richtext_paint(fb, note, note_box, clip, NULL, NULL);
```

![Telemetry view: a formatted Markdown heading and note above a scrolling area chart.](docs/guides/images/telemetry.gif)

`fb` is a host-owned RGBA8 framebuffer. The telemetry excerpt starts once
the clock reaches six seconds. See the [illustrated examples](docs/guides/first-examples.md)
for chart setup and Markdown layout, or the [quick start](docs/guides/getting-started.md)
to build a complete sample.

Include `<rmgui/rmgui.h>` or individual headers. Link
`librmgui.a libckdl.a -lm` with the flags in `rmgui.target`. Match the
headers and archive: `rmgui_abi_version() == RMGUI_ABI_VERSION`.

[MIT license](LICENSE)
