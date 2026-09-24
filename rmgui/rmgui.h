/* rmgui.h — umbrella header of the RMGui retained-mode UI library.
 *
 * Including this header declares the whole public surface: the trusted
 * layout kernel (uk_*), the style schema and KDL codec (ui_style*), the
 * widget painters (ui_widget_*), the bytes-in font service (uifont_*) and
 * the software framebuffer (render.h, draw.h). Each of those headers is also
 * self-contained on its own. Consumers include it as <rmgui/rmgui.h> and link
 * `librmgui.a libckdl.a -lm`, in that order. The headers are C11 (not C++);
 * a package's rmgui.target names any further flags its consumers need (the
 * wasm-eh package: -fwasm-exceptions -sSUPPORT_LONGJMP=wasm).
 *
 * Fonts are bytes-in: the library has no filesystem loader and never
 * searches for a font. The caller supplies uifont_init with trusted,
 * complete, already-validated TrueType bytes; the rasterizer (stb_truetype,
 * compiled private to the archive) is not hardened against hostile font data
 * and the byte length does not bound its reads (see uifont.h).
 */
#ifndef RMGUI_H
#define RMGUI_H

#include "render.h"
#include "draw.h"
#include "uifont.h"
#include "ui_style.h"
#include "ui_style_schema.h"
#include "uk_kernel.h"
#include "uk_modal.h"
#include "ui_widget.h"

/* Version of the headers being compiled against. */
#define RMGUI_VERSION_MAJOR 0
#define RMGUI_VERSION_MINOR 1
#define RMGUI_VERSION_PATCH 0
#define RMGUI_VERSION_STRING "0.1.0"

/* Binary interface generation: bumped whenever a public type's layout or a
 * public function's signature changes incompatibly. Headers and archive
 * agree exactly when rmgui_abi_version() == RMGUI_ABI_VERSION. */
#define RMGUI_ABI_VERSION 1

/* The version the linked archive was built as: a static NUL-terminated
 * "MAJOR.MINOR.PATCH" string, never NULL. */
const char *rmgui_version(void);

/* The ABI generation the linked archive was built as. */
int rmgui_abi_version(void);

#endif /* RMGUI_H */
