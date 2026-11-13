/* section.h — the section element: a titled panel grouping host content.
 * It owns no state and no input: the host arranges its own controls in the
 * content box and paints them after the section. */
#ifndef RMGUI_SECTION_H
#define RMGUI_SECTION_H

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"

/* Horizontal placement of the title in the section's title row. */
typedef enum { RMGUI_SECTION_TITLE_START,
               RMGUI_SECTION_TITLE_CENTER } rmgui_section_title_t;

/* Distances from a section's outer edges to its content box, device px. */
typedef struct { int left, top, right, bottom; } rmgui_section_insets_t;

/* An arranged section. `title` is the title's line box, empty without a
 * title; `content` is the box the host arranges its controls in. Both lie
 * inside the arranged rect. */
typedef struct { rmgui_rect_t title, content; } rmgui_section_parts_t;

/*
 * The insets of a section resolved by `rs` (any class the host resolves: the
 * element reads border_width, padding_x, padding_y and line_height): the
 * border plus the padding on every side, and on top one title line and one
 * more padding_y when `title` is a non-empty string. Negative record lengths
 * count as 0. NULL `rs` yields all zeros.
 */
rmgui_section_insets_t rmgui_section_insets(const rmgui_style_resolved_t *rs,
                                            const char *title);

/*
 * The outer size of a section around a `content` box: the content plus the
 * insets, and never narrower than the title's single-line width in `font` at
 * rs->font_px plus the horizontal insets. Negative content extents count as
 * 0; the result saturates at INT_MAX. NULL `rs` yields {0, 0}; NULL `font`
 * measures the title as 0 wide.
 */
rmgui_size_t rmgui_section_measure(const rmgui_font_t *font,
                                   const rmgui_style_resolved_t *rs,
                                   const char *title, rmgui_size_t content);

/*
 * Arranges a section in `rect`. The content box is `rect` less the insets,
 * empty (never negative) when `rect` is smaller than them. The title's line
 * box sits one border and one padding_y below the top edge, as wide as the
 * title measures and no wider than the content box, at the content box's
 * left edge (START) or centred in it (CENTER). Returns 0, or -1 with `out`
 * unchanged for NULL `rs` or `out` or an `align` outside the enum.
 */
int rmgui_section_arrange(const rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          const char *title, rmgui_section_title_t align,
                          rmgui_section_parts_t *out);

/*
 * Paints the section's face over `rect` as rmgui_paint_box_clipped does
 * (PANEL/FACE for rs->states when a skin binds it, else rs->background under
 * border_width strokes of rs->border), then the title in `font` and rs->text
 * inside its arranged line box. Writes only pixels inside `rect`, `clip` and
 * the framebuffer; the content box holds face pixels only. NULL `fb` or `rs`
 * or an invalid `align` paints nothing; NULL `font` or no title paints the
 * face alone.
 */
void rmgui_section_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         rmgui_rect_t clip, const char *title,
                         rmgui_section_title_t align);

/* Explicit section destination with identical face, title and clipping.
 * RECORD requires prepared title glyphs and latches bounded-storage failures. */
void rmgui_section_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *,
    rmgui_section_title_t);

/*
 * Paints the title alone, exactly the title pixels rmgui_section_paint
 * writes over its face: a host that lays its own backdrop over the face
 * paints the face (rmgui_section_paint with a NULL font, or
 * rmgui_paint_box_clipped), the backdrop, then this. Same refusals as
 * rmgui_section_paint; NULL `font` or no title paints nothing.
 */
void rmgui_section_paint_title(rmgui_fb_t *fb, rmgui_font_t *font,
                               const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                               rmgui_rect_t clip, const char *title,
                               rmgui_section_title_t align);

/* Explicit destination for rmgui_section_paint_title. */
void rmgui_section_paint_title_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *,
    rmgui_section_title_t);

#endif /* RMGUI_SECTION_H */
