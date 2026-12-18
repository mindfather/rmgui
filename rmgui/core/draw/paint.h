#ifndef RMGUI_PAINT_H
#define RMGUI_PAINT_H

#include <stddef.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "layout.h"
#include "mask.h"
#include "style.h"
#include "skin.h"
#include "draw_target.h"

typedef struct { int x, y; } rmgui_paint_inset_t;

#define RMGUI_PAINT_STROKE_PX 1

rmgui_paint_inset_t rmgui_paint_face_inset(rmgui_style_class_t class_id,
                                           const rmgui_style_resolved_t *style);

rmgui_rect_t rmgui_paint_content_box(rmgui_rect_t r, rmgui_paint_inset_t inset);

void rmgui_paint_box(rmgui_fb_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *style);

void rmgui_paint_box_clipped(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *style);

void rmgui_paint_skin_box(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                          rmgui_skin_target_t skin_target,
                          const rmgui_style_resolved_t *style);

int rmgui_paint_box_ground(const rmgui_style_resolved_t *style,
                           rmgui_mask_nine_t *ground);

void rmgui_paint_text(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t r,
                      rmgui_rect_t clip, int x, int y, const char *text,
                      size_t length, int font_px, rmgui_color_t color);

void rmgui_paint_paragraph(rmgui_fb_t *fb, rmgui_font_t *font,
                           const rmgui_layout_snapshot_node_t *node,
                           const char *text, int font_px,
                           rmgui_color_t color);

void rmgui_paint_box_to(rmgui_target_t *, rmgui_rect_t,
                        const rmgui_style_resolved_t *);
void rmgui_paint_box_clipped_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
                                const rmgui_style_resolved_t *);
void rmgui_paint_skin_box_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
                             rmgui_skin_target_t, const rmgui_style_resolved_t *);
void rmgui_paint_text_to(rmgui_target_t *, rmgui_font_t *, rmgui_rect_t,
                         rmgui_rect_t, int, int, const char *, size_t, int,
                         rmgui_color_t);
void rmgui_paint_paragraph_to(rmgui_target_t *, rmgui_font_t *,
                              const rmgui_layout_snapshot_node_t *,
                              const char *, int, rmgui_color_t);

#endif /* RMGUI_PAINT_H */
