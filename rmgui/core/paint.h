/* paint.h — element-agnostic painters: the face box model (inset and
 * content box), the face box itself, clipped text and published paragraphs.
 * Every coordinate is a logical framebuffer pixel. */
#ifndef RMGUI_PAINT_H
#define RMGUI_PAINT_H

#include <stddef.h>

#include "fb.h"
#include "geom.h"
#include "layout.h"
#include "style.h"

/*
 * Capacity in bytes, including the terminator, of the scratch an element
 * uses to hold one ellipsized single-row label (rmgui_style_ellipsize output).
 * A label is painted from at most RMGUI_PAINT_TEXT_CAP - 1 of its bytes.
 */
#define RMGUI_PAINT_TEXT_CAP 96

/*
 * Longest single painted line in bytes, excluding the terminator. Painters
 * copy a line out of its text before drawing it, so a flowed line is never
 * longer than any text the flow accepts (RMGUI_TEXT_MEASURE_CAP - 1 bytes).
 */
#define RMGUI_PAINT_LINE_CAP 4096

/*
 * The box model every face obeys. A face strokes itself inside the rect it
 * is given, so an element's content box is its rect inset by the declared
 * padding plus the stroke the class reserves:
 *   BUTTON        pad + RMGUI_PAINT_STROKE_PX
 *   FIELD         pad + border_w
 *   CONTEXT_MENU  pad + border_w
 *   other classes pad (their stroke lies under the padding)
 * A host that declares exactly this inset as a node's padding makes the
 * kernel's content box the box the painter draws into.
 */
typedef struct { int x, y; } rmgui_paint_inset_t;

/* Width in pixels of the one-pixel face stroke BUTTON reserves outside its
 * padding. */
#define RMGUI_PAINT_STROKE_PX 1

/*
 * The content inset of `class_id`'s face for the resolved record `style`
 * (resolved for that class). Returns {0, 0} when `style` is NULL.
 */
rmgui_paint_inset_t rmgui_paint_face_inset(rmgui_style_class_t class_id,
                                           const rmgui_style_resolved_t *style);

/*
 * `r` inset by `inset` on both axes; negative inset components count as 0.
 * The result always lies inside `r`: an inset wider than the rect yields an
 * empty box centred in it, never a negative extent.
 */
rmgui_rect_t rmgui_paint_content_box(rmgui_rect_t r, rmgui_paint_inset_t inset);

/*
 * Fills `r` with `style->face` and strokes `style->border_w` nested one-pixel
 * rings of `style->border` inside it. Writes only pixels of `r` that lie in
 * the framebuffer. NULL `fb` or `style` paints nothing.
 */
void rmgui_paint_box(rmgui_fb_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *style);

/*
 * Draws the NUL-terminated UTF-8 `text` with its line box's top-left at
 * (x, y) in `color` at `font_px`, writing only pixels inside the
 * intersection of `r` and `clip`. NULL `fb` or `text`, or an empty
 * intersection, paints nothing.
 */
void rmgui_paint_text(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                      int x, int y, const char *text, int font_px,
                      rmgui_color_t color);

/*
 * Paints one TEXT node as the kernel published it, writing only pixels
 * inside the intersection of `node->rect` and `node->clip`:
 *   - `text_truncated`: the first `text_bytes` bytes of `text`, followed by
 *     U+2026 when `text_ellipsis`, as one line at (text_x, text_y);
 *   - otherwise every line rmgui_text_flow_line_prefix produces at the
 *     published `flow_w` (0: lines end only at newlines), one line height
 *     apart from text_y; rows below the visible area are not flowed.
 * `text` must be the node's text (strlen < RMGUI_TEXT_MEASURE_CAP; longer
 * text paints nothing on the wrapped path). NULL `fb`, `node` or `text`
 * paints nothing.
 */
void rmgui_paint_paragraph(rmgui_fb_t *fb,
                           const rmgui_layout_snapshot_node_t *node,
                           const char *text, int font_px,
                           rmgui_color_t color);

#endif /* RMGUI_PAINT_H */
