# Four small RMGui examples

The host supplies an RGBA8 `fb`, device-pixel `box` and `clip`, and the
inputs listed below. The snippets target v0.14.0. The rich-text image was
captured with v0.13.0; the other images were captured with v0.11.2.
[Set up the library](getting-started.md).

## Button

![A Save changes button in its hover state](images/button.png)

```c
rmgui_input_result_t result = rmgui_button_input(button, box, event);

rmgui_style_resolved_t style;
if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_BUTTON, button->states,
                        17, 100, &style) != 0)
    return -1;
rmgui_button_paint(fb, font, &style, box, clip, "Save changes");
return result.kind == RMGUI_INPUT_RESULT_ACTIVATE;
```

| Host supplies | How to use it |
| --- | --- |
| `button` | Zero-initialize once; retain it across events. |
| `event` | Route pointer or focused keyboard input. Use `NULL` to repaint only. |
| `theme`, `font` | A validated style snapshot and an initialized font. |
| Result | `1`: run the save action. `0`: no activation. `-1`: style refused. |

[Button contract](../contracts/button.md)

## Slider

![A horizontal slider at 65 with three marked positions](images/slider.png)

```c
const int64_t detents[] = {25, 50, 75};
rmgui_style_resolved_t style;

if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_SLIDER, slider->states,
                        17, 100, &style) != 0)
    return -1;
rmgui_slider_paint(fb, &style, box, clip, slider, detents, 3);
```

| Attribute | Value |
| --- | --- |
| Range / initial value | `0`–`100` / `65` |
| Detents | Draw marks; they do not snap input. |
| Input | Initialize once with `rmgui_slider_init(slider, 0, 100, 65)`; retain the slider and route events through `rmgui_slider_input`. |

[Slider contract](../contracts/slider.md)

## Chart

![A filled time-series chart rising over six seconds](images/chart.png)

```c
if (!rmgui_chart_series_count(series)) {
    const int32_t samples[] = {12, 32, 24, 61, 53, 78, 68};
    rmgui_chart_series_init(series, slots, 7);
    for (uint32_t i = 0; i < 7; ++i) {
        if (rmgui_chart_series_push(series, i * 1000, samples[i]) != 0)
            return -1;
    }
}

rmgui_chart_plot_samples(fb, box, clip, view, chart_style, series, 0,
                         RMGUI_CHART_PLOT_AREA);
rmgui_chart_axis_paint(fb, box, clip, view, chart_style, font, 13);
```

| Attribute | Value |
| --- | --- |
| X / Y | Milliseconds / caller-defined value units |
| `series`, `slots` | Zero-initialized series and caller-owned 7-slot ring. |
| `view` | Set `v0 = 0`, `v1 = 100`, and `t1 = 6000` (milliseconds). |
| `chart_style` | Resolve `RMGUI_STYLE_CLASS_CHART`; index `0` selects its first series color. |
| `RMGUI_CHART_PLOT_AREA` | Fill down to the baseline, then draw the line. |

[Series contract](../../rmgui/elements/chart/chart_series.h) · [Plot contract](../contracts/chart_plot.md)

## Rich text

![Hamlet’s opening lines in a scrollable text view](images/rich-text.png)

The host supplies `markdown` and `markdown_len`, the bytes and length of a
loaded UTF-8 document. The demo reads `hamlet.md` (the “To be, or not to be”
soliloquy from *Hamlet*, Act III, Scene I) as a separate asset.

```c
if (!rich->layout) {
    if (rmgui_richtext_markdown(markdown, markdown_len, style->font_px, parsed))
        return -1;
    if (rmgui_richtext_layout(NULL, &parsed->document, fonts, style,
                              box.w, layout))
        return -1;
    if (rmgui_richtext_init(rich, layout) != 0)
        return -1;
}
rmgui_richtext_paint(fb, rich, box, clip, NULL, NULL);
```

| Host supplies | What it stores |
| --- | --- |
| `markdown`, `markdown_len` | Loaded UTF-8 bytes and their count, excluding any trailing NUL. |
| `rich` | Zero-initialize once; retain it across paints and input. |
| `parsed` | Separate output text, span, and paragraph buffers. Link targets borrow `markdown`. |
| `fonts`, `style` | Real font variants and paint metrics. Missing variants use regular. |
| `layout` | Caller-owned line array sized for the whole document. Pass `NULL` as the first argument to use the default text options. |
| Lifetimes | Keep source, parsed buffers, fonts, and line storage alive and unchanged through paint and input. |

For bounded views, use `rmgui_scroll_t` for the scrollbar and keep its vertical
offset in sync with `rich->scroll_y`. Route scrollbar gestures before text
selection. Pass the actual viewport width (excluding the scrollbar) to layout.

[Rich-text and Markdown contracts](../contracts/richtext.md)
