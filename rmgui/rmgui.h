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
 * Images are bytes-in too: rmgui_image_decode_png takes trusted PNG bytes
 * and returns a straight-alpha RGBA8 framebuffer. The decoder (stb_image,
 * compiled private to the archive) is not hardened against hostile data;
 * the width, height and pixel-count caps of image.h bound only the declared
 * image, not what a crafted compressed stream can make it allocate (see
 * image.h).
 */
#ifndef RMGUI_H
#define RMGUI_H

#include "geom.h"
#include "input.h"
#include "fb.h"
#include "image.h"
#include "draw.h"
#include "mask.h"
#include "gradient.h"
#include "rounded.h"
#include "image_fill.h"
#include "font.h"
#include "text.h"
#include "style.h"
#include "style_schema.h"
#include "style_palette.h"
#include "skin.h"
#include "skin_builtin.h"
#include "scroll.h"
#include "layout.h"
#include "focus.h"
#include "paint.h"
#include "button.h"
#include "image_button.h"
#include "choice.h"
#include "slider.h"
#include "list_row.h"
#include "dropdown.h"
#include "tab.h"
#include "field.h"
#include "context_menu.h"
#include "window_frame.h"
#include "progress.h"
#include "section.h"
#include "dock.h"
#include "motion.h"
#include "layer.h"
#include "element_motion.h"
#include "motion_store.h"
#include "particle.h"
#include "backdrop.h"
#include "pattern.h"
#include "emboss.h"
#include "chart_series.h"
#include "chart_axis.h"
#include "chart_bars.h"
#include "chart_flame.h"
#include "chart_heat.h"
#include "chart_candles.h"
#include "chart_plot.h"
#include "chart_spark.h"
#include "mesh.h"
#include "mesh_paint.h"
#include "mesh_large.h"
#include "mesh_large_paint.h"

#include "draw_target.h"
#include "target_font.h"
#include "target_composite.h"
#include "target_layer.h"
#include "target_scroll.h"
#include "target_effects.h"
#include "target_native_geometry.h"
#include "target_native_effects.h"

/* Optional GPU declarations require the host's Sokol types first. Defining
 * RMGUI_NATIVE_GPU to zero omits the native declarations from this umbrella. */
#if defined(SOKOL_GFX_INCLUDED)
#if !defined(RMGUI_NATIVE_GPU) || RMGUI_NATIVE_GPU
#include "native_gpu.h"
#endif
#endif

/* Version of the headers being compiled against. While MAJOR is 0, MINOR
 * equals RMGUI_ABI_VERSION; a change that keeps the ABI bumps only PATCH. */
#define RMGUI_VERSION_MAJOR 0
#define RMGUI_VERSION_MINOR 8
#define RMGUI_VERSION_PATCH 0
#define RMGUI_VERSION_STRING "0.8.0"

/* Binary interface generation: bumped whenever a public type's layout or a
 * public function's signature changes incompatibly, or a public symbol is removed.
 * Headers and archive agree exactly when rmgui_abi_version() == RMGUI_ABI_VERSION. */
#define RMGUI_ABI_VERSION 8

/* The version the linked archive was built as: a static NUL-terminated
 * "MAJOR.MINOR.PATCH" string, never NULL. */
const char *rmgui_version(void);

/* The ABI generation the linked archive was built as. */
int rmgui_abi_version(void);

#endif /* RMGUI_H */
