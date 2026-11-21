#ifndef RMGUI_SECTION_H
#define RMGUI_SECTION_H

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

typedef enum { RMGUI_SECTION_TITLE_START,
               RMGUI_SECTION_TITLE_CENTER } rmgui_section_title_t;

/** A section with optional borrowed NUL-terminated title and its alignment. */
typedef struct {
    const char *title;
    rmgui_section_title_t align;
} rmgui_section_t;

/** Prepare the title before recording without emitting commands. Returns 0
 * or -1 for invalid arguments, style or preparation. */
int rmgui_section_prepare(const rmgui_ui_t *ui, const rmgui_section_t *section);

/** Draw the face and title using the theme's TEXT_FIELD style, without laying
 * out children. Returns 0 or -1 for invalid arguments or style; paint errors
 * latch on the target. */
int rmgui_section_draw(const rmgui_ui_t *ui, const rmgui_section_t *section,
                       rmgui_rect_t box);

typedef struct { int left, top, right, bottom; } rmgui_section_insets_t;

typedef struct { rmgui_rect_t title, content; } rmgui_section_parts_t;

rmgui_section_insets_t rmgui_section_insets(const rmgui_style_resolved_t *rs,
                                            const char *title);

rmgui_size_t rmgui_section_measure(const rmgui_font_t *font,
                                   const rmgui_style_resolved_t *rs,
                                   const char *title, rmgui_size_t content);

int rmgui_section_arrange(const rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          const char *title, rmgui_section_title_t align,
                          rmgui_section_parts_t *out);

void rmgui_section_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         rmgui_rect_t clip, const char *title,
                         rmgui_section_title_t align);

void rmgui_section_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *,
    rmgui_section_title_t);

void rmgui_section_paint_title(rmgui_fb_t *fb, rmgui_font_t *font,
                               const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                               rmgui_rect_t clip, const char *title,
                               rmgui_section_title_t align);

void rmgui_section_paint_title_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *,
    rmgui_section_title_t);

#endif /* RMGUI_SECTION_H */
