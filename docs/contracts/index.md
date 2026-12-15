# Public API contracts

Use this index to pick a public header by task. Each link opens the header's
reference page, where its contract text sits on the type, function or
constant it describes, with units, lifetimes, capacities and failure rules.
Use Doxygen’s **Files** to find any public declaration and
**Data Structures** to inspect types and fields.
For integration order, go back to the [first frame guide](../index.md).

## Set up the host and route input

- Check release and ABI identity: [rmgui.h](rmgui.md).
- Route events, keyboard focus and touch: [input.h](input.md),
  [focus.h](focus.md), [gesture.h](gesture.md).
- Bridge clipboard, input-method placement and cursors: [host.h](host.md).

## Lay out, scroll and describe the UI

- Arrange and hit-test the retained tree, then repaint its damage:
  [geom.h](../../rmgui/core/geom.h), [layout.h](layout.md), [scroll.h](scroll.md).
- Publish semantics to a platform accessibility bridge:
  [a11y.h](a11y.md), [a11y_types.h](../../rmgui/core/layout/a11y_types.h),
  [a11y_shaped_text.h](a11y_shaped_text.md).
- Measure and paint a label or paragraph: [font.h](font.md), [text.h](text.md).
- Add bidirectional ordering, font fallback or complex shaping:
  [text_shape.h](text_shape.md), [bidi.h](bidi.md), [fallback.h](fallback.md),
  [shaper.h](shaper.md).

## Choose controls and compose a screen

- In the current source, use the shared [paint context](../../rmgui/core/ui_context.h)
  with each element header's typed `*_draw` API. The action/value views in
  [ui.h](../../rmgui/elements/ui.h) cover buttons, sliders, checkboxes and radios.
  Other controls reuse their existing state when it already holds their
  configuration. See [typed elements](../guides/modules.md)
  for a frame example and the storage and preparation rules.
- Use the lower-level APIs for explicit style resolution and custom painting:
  [button.h](button.md),
  [image_button.h](image_button.md), [choice.h](choice.md), [toggle.h](toggle.md),
  [slider.h](slider.md), [spinbox.h](spinbox.md).
- Edit, choose or display text and values: [field.h](field.md),
  [dropdown.h](dropdown.md), [combo.h](combo.md), [datepicker.h](datepicker.md),
  [colorpicker.h](colorpicker.md), [richtext.h](richtext.md).
- Show collection data without laying out every row: [model.h](model.md),
  [list_row.h](list_row.md), [tree.h](tree.md), [table.h](table.md).
- Arrange workspace panels or switch views: [section.h](section.md),
  [splitter.h](splitter.md), [tab.h](tab.md), [dock.h](dock.md),
  [window_frame.h](window_frame.md).
- Surface contextual or persistent commands: [context_menu.h](context_menu.md),
  [toolbar.h](toolbar.md), [menubar.h](menubar.md).
- Signal completion or explain state: [progress.h](progress.md),
  [tooltip.h](tooltip.md), [toast.h](toast.md).

## Display charts

- Retain a sample history, then plot it with axes:
  [chart_series.h](../../rmgui/elements/chart/chart_series.h),
  [chart_plot.h](chart_plot.md), [chart_axis.h](chart_axis.md).
- Draw a compact trend, bars, candles, heat map or flame graph:
  [chart_spark.h](chart_spark.md), [chart_bars.h](chart_bars.md),
  [chart_candles.h](chart_candles.md), [chart_heat.h](chart_heat.md),
  [chart_flame.h](chart_flame.md).

## Resolve a theme and paint faces

- Resolve class and state to device-pixel metrics:
  [style.h](style.md), [style_schema.h](style_schema.md), [style_ext.h](style_ext.md).
- Load or edit theme data: [style_kdl.h](style_kdl.md),
  [style_json.h](style_json.md), [style_palette.h](style_palette.md).
- Paint a face with a recipe, skin or built-in art: [paint.h](paint.md),
  [recipe.h](recipe.md), [skin.h](skin.md), [skin_builtin.h](skin_builtin.md).
- Export built-in art as data and load verified skin packs:
  [skin_pack.h](skin_pack.md).

## Draw pixels, paths and images

- Manage software pixels and draw primitives: [fb.h](fb.md), [draw.h](draw.md),
  [rounded.h](rounded.md), [path.h](path.md), [mask.h](mask.md).
- Paint images, gradients, tiles and nine-patch fills:
  [image.h](image.md), [gradient.h](gradient.md), [image_fill.h](image_fill.md).
- Load other image formats: [image_jpeg.h](image_jpeg.md),
  [image_svg.h](image_svg.md), [image_webp.h](image_webp.md).

## Animate and layer effects

- Animate a control state or custom property: [motion.h](motion.md),
  [motion_store.h](motion_store.md), [element_motion.h](element_motion.md),
  [tracks.h](tracks.md), [tracks_style.h](tracks_style.md).
- Composite transformed layers and effects: [layer.h](layer.md),
  [backdrop.h](backdrop.md), [emboss.h](emboss.md), [pattern.h](pattern.md),
  [particle.h](particle.md).

## Record or accelerate rendering

- Paint immediately or record commands for replay: [draw_target.h](draw_target.md),
  [target_font.h](target_font.md), [target_layer.h](target_layer.md),
  [target_composite.h](target_composite.md), [target_scroll.h](target_scroll.md),
  [target_effects.h](target_effects.md).
- Submit to a host-owned GPU pass: [native_gpu.h](native_gpu.md),
  [gpu_sokol.h](gpu_sokol.md), [target_native_effects.h](target_native_effects.md),
  [target_native_geometry.h](target_native_geometry.md).
- Paint meshes and the cloud orb: [mesh.h](mesh.md), [mesh_paint.h](mesh_paint.md),
  [mesh_large.h](mesh_large.md), [mesh_large_paint.h](mesh_large_paint.md),
  [gpu_mesh.h](gpu_mesh.md), [gpu_cloud_orb.h](gpu_cloud_orb.md).
