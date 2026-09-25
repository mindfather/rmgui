/* paint.h — element-agnostic painters: the face box model (inset and
 * content box), the face box itself, clipped text and published paragraphs. */
#ifndef RMGUI_PAINT_H
#define RMGUI_PAINT_H

#include <stddef.h>

#include "fb.h"
#include "geom.h"
#include "layout.h"
#include "style.h"

/*
 * Ellipsize scratch for one row of text. The capacity is part of the painted
 * result (rmgui_style_ellipsize truncates to it), so it matches the value buffer
 * the dropdown host used before the move (uk_settings.h UK_SETTINGS_VALUE_CAP).
 */
#define RMGUI_PAINT_TEXT_CAP 96

/*
 * Longest single line these painters draw in one uifont call, excluding the
 * terminator. uifont has no length-bounded draw, so a line is copied out
 * before it is drawn; the bound is the longest text an editable field can
 * hold (uk_runtime_copy.h UK_RUNTIME_STRING_BYTES, asserted where a host
 * binds one) so no painted row is ever silently shortened.
 */
#define RMGUI_PAINT_LINE_CAP 4096

/*
 * The box model every face below obeys, stated ONCE so that a painter and
 * the node it paints cannot disagree about where the content goes.
 *
 * A face strokes itself INSIDE the rect it is handed, over the face colour,
 * so an element's content box is its rect inset by the padding the
 * declaration asks for plus that stroke. The kernel adds a node's declared
 * padding back to the intrinsic size it measures (uk_kernel.c rmgui__layout_measure_node:
 * `*out_w = intrinsic_w + pad_l + pad_r + reserve_w`), so a host that
 * declares THESE insets as the node's padding gets the property the operator
 * asked for: padding GROWS the element and the content box stays the size of
 * the content. A host that declares something else — bare `pad_x` against a
 * face that also clears a stroke, or padding hand-added into `preferred_w`
 * while the node itself declares none — makes the kernel measure, wrap,
 * ellipsize, arrange and hit-test against a content box no painter uses, and
 * the content then leaves the rect it belongs to.
 *
 * The insets differ per CLASS because the faces differ, never per caller:
 * BUTTON clears its one-pixel stroke outside the padding (the box model
 * docs/rmgui-conformance-design.md T1 asserts), FIELD clears its declared
 * `border_w`, and the row/tab faces stroke under the padding their record
 * already carries.
 */
typedef struct { int x, y; } rmgui_paint_inset_t;
#define RMGUI_PAINT_STROKE_PX 1
rmgui_paint_inset_t rmgui_paint_face_inset(rmgui_style_class_t class_id,
                                       const rmgui_style_resolved_t *style);
/* `r` inset by `inset` on both axes. The result is always INSIDE `r`: an
 * inset wider than the rect yields an empty content box centred in it, never
 * a negative width whose centring arithmetic lands outside the element. */
rmgui_rect_t rmgui_paint_content_box(rmgui_rect_t r, rmgui_paint_inset_t inset);

/* Face + border of one resolved class/state record. */
void rmgui_paint_box(rmgui_fb_t *fb, rmgui_rect_t r,
                   const rmgui_style_resolved_t *style);

/* One text run clipped to the intersection of a node rect and its clip rect. */
void rmgui_paint_text(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                            int x, int y, const char *text, int font_size,
                            rmgui_color_t color);

/*
 * One text node exactly as the kernel published it: the measured prefix
 * (plus U+2026 when the node was ellipsized) when `text_truncated`, and
 * otherwise every wrapped line at the node's own flow width. Painters never
 * re-fit: this is the one place a bounded text node becomes pixels.
 */
void rmgui_paint_paragraph(rmgui_fb_t *fb, const rmgui_layout_snapshot_node_t *node,
                         const char *text, int font_px,
                         rmgui_color_t color);

#endif /* RMGUI_PAINT_H */
