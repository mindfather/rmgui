#ifndef RMGUI_RICHTEXT_H
#define RMGUI_RICHTEXT_H
#include "font.h"
#include "text.h"
#include "text_shape.h"
#include "input.h"
#include "draw_target.h"
#include "host.h"
#include "style_ext.h"
#include "a11y_types.h"
#include "ui_context.h"
#define RMGUI_RICHTEXT_BOLD 1u
#define RMGUI_RICHTEXT_ITALIC 2u
#define RMGUI_RICHTEXT_MONO 4u
#define RMGUI_RICHTEXT_UNDERLINE 8u
#define RMGUI_RICHTEXT_STRIKE 16u
#define RMGUI_RICHTEXT_COLOR 32u
#define RMGUI_RICHTEXT_BACKGROUND 64u
typedef void (*rmgui_richtext_inline_fn)(void *, rmgui_target_t *,
    rmgui_rect_t box, rmgui_rect_t clip, unsigned glyph);
typedef struct {
    size_t start, length;
    unsigned flags;
    int font_px;
    rmgui_color_t color, background;
    int link_id;
    const char *link_target; size_t link_length;
    int inline_width, inline_height;
    unsigned glyph;
} rmgui_richtext_span_t;
typedef enum { RMGUI_RICHTEXT_LEFT, RMGUI_RICHTEXT_CENTER,
               RMGUI_RICHTEXT_RIGHT } rmgui_richtext_align_t;
typedef struct {
    size_t start, end;
    rmgui_richtext_align_t align;
    int indent; unsigned bullet;
} rmgui_richtext_paragraph_t;
typedef struct {
    const char *text; size_t length;
    const rmgui_richtext_span_t *spans; size_t span_count;
    const rmgui_richtext_paragraph_t *paragraphs; size_t paragraph_count;
} rmgui_richtext_document_t;
typedef struct {
    rmgui_font_t *regular, *bold, *italic, *bold_italic, *mono;
} rmgui_richtext_fonts_t;
typedef struct {
    int font_px, line_gap;
    rmgui_color_t text, background, selection, link;
} rmgui_richtext_style_t;
int rmgui_richtext_style(const rmgui_style_ext_resolved_t *,
    const rmgui_richtext_style_t *defaults, rmgui_richtext_style_t *out);
typedef struct {
    size_t start, end, next, span, paragraph;
    int x, y, width, height;
} rmgui_richtext_line_t;
typedef struct {
    rmgui_richtext_line_t *lines; size_t count, capacity;
    int width, height;
    const rmgui_richtext_document_t *document;
    rmgui_richtext_fonts_t fonts;
    rmgui_richtext_style_t style;
    const rmgui_text_options_t *text_options;
    rmgui_text_shape_storage_t *shape_workspace;
    rmgui_text_shaped_t shaped;
    rmgui_shaped_glyph_t shaped_bullet;
} rmgui_richtext_layout_t;
typedef struct {
    const rmgui_richtext_layout_t *layout;
    const rmgui_host_t *host;
    size_t anchor, caret, hover_span, pressed_span;
    int scroll_y;
    unsigned char focused, disabled, capture;
    const rmgui_text_options_t *text_options;
    rmgui_text_shape_storage_t *shape_workspace;
    rmgui_text_affinity_t affinity;
} rmgui_richtext_t;

/** Rich text state with an optional borrowed inline painter and its user data.
 * The caller still owns the document, fonts, layout cache and shaping storage. */
typedef struct {
    rmgui_richtext_t state;
    rmgui_richtext_inline_fn inline_paint;
    void *inline_user;
} rmgui_richtext_view_t;

/** Stage the current layout's text before recording. CPU targets need no
 * staging. Inline callbacks are not invoked; their resources are the host's
 * responsibility. Returns 0 on success or -1 on error. */
int rmgui_richtext_prepare(const rmgui_ui_t *, const rmgui_richtext_view_t *);
/** Draw with the current layout's fonts and style and the optional inline
 * callback. Returns -1 for invalid arguments, otherwise 0; paint failures
 * latch on the target. */
int rmgui_richtext_draw(const rmgui_ui_t *, const rmgui_richtext_view_t *, rmgui_rect_t);

int rmgui_richtext_layout(const rmgui_richtext_t *,
    const rmgui_richtext_document_t *, const rmgui_richtext_fonts_t *,
    const rmgui_richtext_style_t *, int width, rmgui_richtext_layout_t *cache);
int rmgui_richtext_init(rmgui_richtext_t *, const rmgui_richtext_layout_t *);
typedef struct {
    size_t offset, span, line;
    int link_id;
    rmgui_text_affinity_t affinity;
} rmgui_richtext_hit_t;
int rmgui_richtext_hit(const rmgui_richtext_layout_t *, int x, int y,
    rmgui_richtext_hit_t *out);
int rmgui_richtext_select(rmgui_richtext_t *, size_t anchor, size_t caret);
#define RMGUI_RICHTEXT_COPY 1
int rmgui_richtext_copy(const rmgui_richtext_t *, char *, size_t capacity,
    size_t *length);
rmgui_input_result_t rmgui_richtext_input(rmgui_richtext_t *, rmgui_rect_t,
    const rmgui_input_t *);
int rmgui_richtext_prepare_to(const rmgui_richtext_t *, rmgui_target_t *);
void rmgui_richtext_paint_to(rmgui_target_t *, const rmgui_richtext_t *,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_richtext_inline_fn, void *);
void rmgui_richtext_paint(rmgui_fb_t *, const rmgui_richtext_t *,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_richtext_inline_fn, void *);
int rmgui_a11y_from_richtext(const rmgui_richtext_t *, size_t span,
    const char *name, rmgui_a11y_record_t *out);
int rmgui_a11y_richtext_selection(const rmgui_richtext_t *, size_t start,
    size_t end, rmgui_rect_t *rects, size_t capacity, size_t *count);
int rmgui_richtext_a11y_action(rmgui_richtext_t *, size_t span,
    rmgui_input_result_t *out);
typedef struct {
    char *text; size_t text_capacity;
    rmgui_richtext_span_t *spans; size_t span_capacity;
    rmgui_richtext_paragraph_t *paragraphs; size_t paragraph_capacity;
    rmgui_richtext_document_t document;
} rmgui_richtext_markdown_t;
int rmgui_richtext_markdown(const char *source, size_t length, int base_px,
    rmgui_richtext_markdown_t *out);

/** One half-open source range and its corresponding display range, in UTF-8
 * bytes. Visible runs are verbatim (equal lengths); hidden runs have zero
 * display length and their display_start is the boundary where they were removed. */
typedef struct {
    size_t source_start, source_length;
    size_t display_start, display_length;
} rmgui_richtext_markdown_run_t;

typedef struct {
    rmgui_richtext_markdown_run_t *runs;
    size_t capacity, count;
} rmgui_richtext_markdown_map_t;

/** Like rmgui_richtext_markdown, with an optional map of ordered, coalesced
 * runs covering the entire source. Set runs and capacity; count is written
 * on success. NULL runs is valid for an empty map; NULL map skips mapping.
 * All buffers must be disjoint. On failure, neither output is modified. */
int rmgui_richtext_markdown_mapped(const char *source, size_t length, int base_px,
    rmgui_richtext_markdown_t *out, rmgui_richtext_markdown_map_t *map);

#define RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS 1u
#define RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES 2u
#define RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS 4u
#define RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT 8u
#define RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE 16u
#define RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT 32u
#define RMGUI_RICHTEXT_MARKDOWN_FLAGS 63u

typedef struct {
    unsigned flags;
    int max_heading;
} rmgui_richtext_markdown_options_t;

int rmgui_richtext_markdown_mapped_ex(const char *source, size_t length, int base_px,
    const rmgui_richtext_markdown_options_t *options,
    rmgui_richtext_markdown_t *out, rmgui_richtext_markdown_map_t *map);
#endif
