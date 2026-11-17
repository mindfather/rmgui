/* rmgui.h — umbrella header of the RMGui retained-mode UI library.
 *
 * Including this header declares the whole public surface: the core modules
 * (geometry, input events, framebuffer, drawing and coverage masks, bytes-in
 * fonts and PNG images, text flow, the style schema and KDL codec, scrolling,
 * the layout kernel, focus and the shared painters), the elements (button,
 * image button, choice, slider, list row, dropdown, tab, field, context menu,
 * section, window frame, docking and chart painters) and the effects (motion, element
 * motion, layer, particle, backdrop, patterns and emboss), plus bounded GLB
 * scenes, animation and the optional CPU cel mesh painter.
 * Every public symbol is prefixed rmgui_ (RMGUI_ for macros and
 * enum constants), and each header is also self-contained on its own.
 * Consumers include it as <rmgui/rmgui.h> and link
 * `librmgui.a libckdl.a -lm`, in that order. The headers are C11 (not C++);
 * each target's rmgui.target names any further flags its consumers need (the
 * wasm-eh target: -fwasm-exceptions -sSUPPORT_LONGJMP=wasm).
 *
 * One return convention holds across the surface; rects, colors and sizes
 * (geom.h) pass by value. A fallible operation returns 0 on success and -1
 * when refused, leaving every out-parameter and object argument unchanged;
 * mesh operations additionally distinguish documented negative error codes.
 * A mutator that cannot fail returns 1 when it changed state and 0 when it
 * did not. Predicates are named rmgui_<module>_is_<adjective>,
 * rmgui_<module>_has_<noun> or rmgui_<module>_contains and return 1 or 0.
 * A query returns its value (NULL or a documented empty value when there is
 * none); a query whose results are only out-parameters is fallible, 0/-1.
 * A NULL where a pointer is required is a refusal (a no-op for functions
 * returning nothing), never a crash, except where a function's header
 * states a precondition.
 *
 * Fonts are bytes-in: the library has no filesystem loader and never
 * searches for a font. The caller supplies rmgui_font_init with trusted,
 * complete, already-validated TrueType bytes; the rasterizer (stb_truetype,
 * compiled private to the archive) is not hardened against hostile font data
 * and the byte length does not bound its reads (see font.h).
 *
 * Images are bytes-in too: a caller-owned codec registry (image.h) sniffs
 * trusted PNG, JPEG or WebP bytes and returns a straight-alpha RGBA8
 * framebuffer, within limits the caller passes per call (documented defaults
 * apply to NULL). The decoders (stb_image for PNG and JPEG, compiled private
 * to the archive, and the in-house WebP decoder) are not hardened against
 * hostile data: the limits bound the declared image, not what a crafted
 * compressed stream can make a decoder allocate (see image.h).
 */
#ifndef RMGUI_H
#define RMGUI_H

/* A package built from a subset of the modules (see rmgui.mk) installs only
 * their headers; each include below is taken when its header is installed. */
#if __has_include("geom.h")
#include "geom.h"
#endif
#if __has_include("input.h")
#include "input.h"
#endif
#if __has_include("gesture.h")
#include "gesture.h"
#endif
#if __has_include("host.h")
#include "host.h"
#endif
#if __has_include("fb.h")
#include "fb.h"
#endif
#if __has_include("image.h")
#include "image.h"
#endif
#if __has_include("image_jpeg.h")
#include "image_jpeg.h"
#endif
#if __has_include("image_webp.h")
#include "image_webp.h"
#endif
#if __has_include("image_svg.h")
#include "image_svg.h"
#endif
#if __has_include("draw.h")
#include "draw.h"
#endif
#if __has_include("mask.h")
#include "mask.h"
#endif
#if __has_include("gradient.h")
#include "gradient.h"
#endif
#if __has_include("rounded.h")
#include "rounded.h"
#endif
#if __has_include("path.h")
#include "path.h"
#endif
#if __has_include("image_fill.h")
#include "image_fill.h"
#endif
#if __has_include("font.h")
#include "font.h"
#endif
#if __has_include("text.h")
#include "text.h"
#endif
#if __has_include("style.h")
#include "style.h"
#endif
#if __has_include("style_schema.h")
#include "style_schema.h"
#endif
#if __has_include("style_palette.h")
#include "style_palette.h"
#endif
#if __has_include("style_kdl.h")
#include "style_kdl.h"
#endif
#if __has_include("style_json.h")
#include "style_json.h"
#endif
#if __has_include("style_ext.h")
#include "style_ext.h"
#endif
#if __has_include("recipe.h")
#include "recipe.h"
#endif
#if __has_include("skin.h")
#include "skin.h"
#endif
#if __has_include("skin_builtin.h")
#include "skin_builtin.h"
#endif
#if __has_include("scroll.h")
#include "scroll.h"
#endif
#if __has_include("layout.h")
#include "layout.h"
#endif
#if __has_include("a11y.h")
#include "a11y.h"
#endif
#if __has_include("focus.h")
#include "focus.h"
#endif
#if __has_include("paint.h")
#include "paint.h"
#endif
#if __has_include("button.h")
#include "button.h"
#endif
#if __has_include("image_button.h")
#include "image_button.h"
#endif
#if __has_include("choice.h")
#include "choice.h"
#endif
#if __has_include("slider.h")
#include "slider.h"
#endif
#if __has_include("list_row.h")
#include "list_row.h"
#endif
#if __has_include("dropdown.h")
#include "dropdown.h"
#endif
#if __has_include("tab.h")
#include "tab.h"
#endif
#if __has_include("field.h")
#include "field.h"
#endif
#if __has_include("combo.h")
#include "combo.h"
#endif
#if __has_include("datepicker.h")
#include "datepicker.h"
#endif
#if __has_include("colorpicker.h")
#include "colorpicker.h"
#endif
#if __has_include("toast.h")
#include "toast.h"
#endif
#if __has_include("richtext.h")
#include "richtext.h"
#endif
#if __has_include("splitter.h")
#include "splitter.h"
#endif
#if __has_include("tooltip.h")
#include "tooltip.h"
#endif
#if __has_include("toggle.h")
#include "toggle.h"
#endif
#if __has_include("spinbox.h")
#include "spinbox.h"
#endif
#if __has_include("toolbar.h")
#include "toolbar.h"
#endif
#if __has_include("menubar.h")
#include "menubar.h"
#endif
#if __has_include("context_menu.h")
#include "context_menu.h"
#endif
#if __has_include("window_frame.h")
#include "window_frame.h"
#endif
#if __has_include("progress.h")
#include "progress.h"
#endif
#if __has_include("section.h")
#include "section.h"
#endif
#if __has_include("dock.h")
#include "dock.h"
#endif
#if __has_include("motion.h")
#include "motion.h"
#endif
#if __has_include("tracks.h")
#include "tracks.h"
#endif
#if __has_include("tracks_style.h")
#include "tracks_style.h"
#endif
#if __has_include("layer.h")
#include "layer.h"
#endif
#if __has_include("element_motion.h")
#include "element_motion.h"
#endif
#if __has_include("motion_store.h")
#include "motion_store.h"
#endif
#if __has_include("particle.h")
#include "particle.h"
#endif
#if __has_include("backdrop.h")
#include "backdrop.h"
#endif
#if __has_include("pattern.h")
#include "pattern.h"
#endif
#if __has_include("emboss.h")
#include "emboss.h"
#endif
#if __has_include("chart_series.h")
#include "chart_series.h"
#endif
#if __has_include("chart_axis.h")
#include "chart_axis.h"
#endif
#if __has_include("chart_bars.h")
#include "chart_bars.h"
#endif
#if __has_include("chart_flame.h")
#include "chart_flame.h"
#endif
#if __has_include("chart_heat.h")
#include "chart_heat.h"
#endif
#if __has_include("chart_candles.h")
#include "chart_candles.h"
#endif
#if __has_include("chart_plot.h")
#include "chart_plot.h"
#endif
#if __has_include("chart_spark.h")
#include "chart_spark.h"
#endif
#if __has_include("mesh.h")
#include "mesh.h"
#endif
#if __has_include("mesh_paint.h")
#include "mesh_paint.h"
#endif
#if __has_include("mesh_large.h")
#include "mesh_large.h"
#endif
#if __has_include("mesh_large_paint.h")
#include "mesh_large_paint.h"
#endif

#if __has_include("draw_target.h")
#include "draw_target.h"
#endif
#if __has_include("target_font.h")
#include "target_font.h"
#endif
#if __has_include("target_composite.h")
#include "target_composite.h"
#endif
#if __has_include("target_layer.h")
#include "target_layer.h"
#endif
#if __has_include("target_scroll.h")
#include "target_scroll.h"
#endif
#if __has_include("target_effects.h")
#include "target_effects.h"
#endif
#if __has_include("target_native_geometry.h")
#include "target_native_geometry.h"
#endif
#if __has_include("target_native_effects.h")
#include "target_native_effects.h"
#endif

#if __has_include("model.h")
#include "model.h"
#endif
#if __has_include("tree.h")
#include "tree.h"
#endif
#if __has_include("table.h")
#include "table.h"
#endif
#if __has_include("bidi.h")
#include "bidi.h"
#endif
#if __has_include("fallback.h")
#include "fallback.h"
#endif
#if __has_include("shaper.h")
#include "shaper.h"
#endif
#if __has_include("text_shape.h")
#include "text_shape.h"
#endif
#if __has_include("a11y_shaped_text.h")
#include "a11y_shaped_text.h"
#endif

/* Optional GPU declarations require the host's Sokol types first. Defining
 * RMGUI_NATIVE_GPU to zero omits the native declarations from this umbrella. */
#if defined(SOKOL_GFX_INCLUDED)
#if !defined(RMGUI_NATIVE_GPU) || RMGUI_NATIVE_GPU
#if __has_include("native_gpu.h")
#include "native_gpu.h"
#endif
#endif
#endif

/* Version of the headers being compiled against. While MAJOR is 0, MINOR
 * equals RMGUI_ABI_VERSION; a change that keeps the ABI bumps only PATCH. */
#define RMGUI_VERSION_MAJOR 0
#define RMGUI_VERSION_MINOR 11
#define RMGUI_VERSION_PATCH 1
#define RMGUI_VERSION_STRING "0.11.1"

/* Binary interface generation: bumped whenever a public type's layout or a
 * public function's signature changes incompatibly, or a public symbol is removed.
 * Headers and archive agree exactly when rmgui_abi_version() == RMGUI_ABI_VERSION. */
#define RMGUI_ABI_VERSION 11

/* The version the linked archive was built as: a static NUL-terminated
 * "MAJOR.MINOR.PATCH" string, never NULL. */
const char *rmgui_version(void);

/* The ABI generation the linked archive was built as. */
int rmgui_abi_version(void);

#endif /* RMGUI_H */
