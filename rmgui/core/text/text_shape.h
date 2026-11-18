/* text_shape.h — opt-in bidi, font fallback and host shaping. */
#ifndef RMGUI_TEXT_SHAPE_H
#define RMGUI_TEXT_SHAPE_H
#include "shaper.h"
#include "bidi.h"
#include "fallback.h"
#include "draw_target.h"

/* Arrow policy. AUTO is visual in odd-level runs and logical elsewhere. */
typedef enum { RMGUI_TEXT_CARET_AUTO, RMGUI_TEXT_CARET_LOGICAL,
    RMGUI_TEXT_CARET_VISUAL } rmgui_text_caret_policy_t;
/* Boundary association: the following or preceding logical cluster. */
typedef enum { RMGUI_TEXT_AFFINITY_AFTER, RMGUI_TEXT_AFFINITY_BEFORE }
    rmgui_text_affinity_t;
/* One positioned glyph, in visual paint order; clusters remain logical byte
 * offsets into the original input, including across wraps. */
typedef struct {
    rmgui_shaped_glyph_t glyph;
    const rmgui_font_t *font;
    int x, y;
    size_t line;
    uint8_t level;
} rmgui_text_glyph_t;
/* One visual line, with logical [start,end) and its consumed next offset. */
typedef struct { size_t start, end, next, first, count; int width, y; }
    rmgui_text_shaped_line_t;
/* Caller-owned mutable workspace. Every array has capacity entries unless
 * named otherwise; offsets and clusters need capacity+1 entries. Glyph arrays
 * have glyph_capacity entries, lines line_capacity. Workspaces must not alias
 * input or each other. All workspace content may change even on refusal;
 * previously returned layouts using this workspace are invalidated on entry.
 * No allocation. Counts are size_t; geometry refusing overflow is int. */
typedef struct {
    uint32_t *codepoints;
    size_t *offsets, *clusters, *visual;
    uint8_t *levels;
    rmgui_bidi_work_t *bidi;
    const rmgui_font_t **fonts;
    rmgui_fallback_run_t *runs;
    size_t capacity;
    rmgui_shaped_glyph_t *shaped, *scratch;
    rmgui_text_glyph_t *glyphs;
    size_t glyph_capacity;
    rmgui_text_shaped_line_t *lines;
    size_t line_capacity;
} rmgui_text_shape_storage_t;
/* NULL options at existing entry points preserves legacy behaviour. An explicit
 * request borrows all pointers; shaper NULL means simple. fallback NULL means
 * the supplied primary font, including legacy missing-glyph substitution.
 * script/language pass through to a host shaper; script 0 leaves detection to
 * that host. Wrap uses the existing blank/token line breaker. */
typedef struct rmgui_text_options {
    rmgui_bidi_paragraph_t paragraph;
    const rmgui_fallback_request_t *fallback;
    const rmgui_shaper_t *shaper;
    uint32_t script;
    const char *language;
    rmgui_text_caret_policy_t caret_policy;
    rmgui_text_shape_storage_t *storage;
} rmgui_text_options_t;
/* Borrowed workspace result. Offsets are always logical UTF-8 byte offsets,
 * suitable for field edits and accessibility text ranges. */
typedef struct {
    const char *text;
    size_t length;
    const rmgui_text_glyph_t *glyphs;
    size_t glyph_count;
    const rmgui_text_shaped_line_t *lines;
    size_t line_count;
    int width, height, font_px;
} rmgui_text_shaped_t;
/* Shapes and wraps text using bidi -> fallback -> shaper, visually reordered
 * separately on each line. max_w >= 0 (0 unwrapped). font_px > 0. Refuses
 * malformed arguments, insufficient workspace, callback failure or geometry
 * overflow with -1 and *out unchanged. Input may contain malformed UTF-8;
 * maximal subparts become U+FFFD as in the legacy path. */
int rmgui_text_shape(const rmgui_font_t *font, const char *text, size_t length,
    int font_px, int max_w, const rmgui_text_options_t *options,
    rmgui_text_shaped_t *out);
/* Caret geometry at a cluster boundary. Interior ligature offsets snap to its
 * leading edge for AFTER, trailing for BEFORE. Returns -1 unchanged for an
 * out-of-range offset or NULL; empty text has the caret (0,0). */
int rmgui_text_caret(const rmgui_text_shaped_t *text, size_t offset,
    rmgui_text_affinity_t affinity, int *x, int *y);
/* Nearest visual cluster edge on the nearest line; ties choose the earlier
 * visual edge. Returns logical byte offset and edge affinity. -1 unchanged
 * on invalid arguments. */
int rmgui_text_hit(const rmgui_text_shaped_t *text, int x, int y,
    size_t *offset, rmgui_text_affinity_t *affinity);
/* Moves one cluster edge according to policy, preserving directional boundary
 * affinity. direction must be -1 or +1. Refuses invalid arguments unchanged;
 * edges clamp. Logical movement skips ligature interiors. */
int rmgui_text_move(const rmgui_text_shaped_t *text, size_t offset,
    rmgui_text_affinity_t affinity, int direction, rmgui_text_caret_policy_t policy,
    size_t *out_offset, rmgui_text_affinity_t *out_affinity);
/* Union of visual cluster pieces intersecting logical [start,end), one rect
 * per contiguous piece per line. A ligature is selected as a whole. NULL rects
 * queries count; insufficient capacity returns -1 without changing count or
 * rects. Coordinates relative to the text origin; line boxes have font_px+2
 * height. Empty ranges produce no rectangles. */
int rmgui_text_selection(const rmgui_text_shaped_t *text, size_t start, size_t end,
    rmgui_rect_t *rects, size_t capacity, size_t *count);
/* Prepare glyph ids, including host substitutions, outside painting. May fill
 * the existing allocating CPU raster cache; RECORD captures immutable coverage.
 * Returns -1 on raster/resource failure, including CPU cache eviction during
 * this call. RECORD storage can retain layouts larger than that cache. Fonts'
 * caches may change on refusal; RECORD also latches its resource refusal. */
int rmgui_text_shape_prepare_to(const rmgui_text_shaped_t *text, rmgui_target_t *target);
/* Paint a prepared layout at (x,y). Every glyph must have been prepared for
 * this target; CPU cache eviction requires preparation again. No allocation.
 * Invalid/missing preparation or coordinate overflow refuses before CPU pixels
 * change. RECORD failure remains latched for atomic submit. Images use legacy sizing. */
void rmgui_text_shape_draw_to(const rmgui_text_shaped_t *text,
    rmgui_target_t *target, rmgui_rect_t clip, int x, int y, rmgui_color_t color);
#endif
