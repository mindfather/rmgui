/* Private glyph motion shared by fields and animated labels. */
#ifndef RMGUI_GLYPH_MOTION_INTERNAL_H
#define RMGUI_GLYPH_MOTION_INTERNAL_H

#include "field.h"

/* Ghost colours, when present, move with their slots. */
typedef struct {
    rmgui_field_glyph_t *glyph;
    rmgui_color_t (*ghost_color)[RMGUI_FIELD_GLYPHS_GHOST_CAP];
    uint8_t *count;
} rmgui__glyphs_store_t;

/* The colours bytes paint in: runs in order from byte 0, then `color`; or,
 * when `bytes` is not NULL, bytes[i] for byte i. */
typedef struct {
    const rmgui_label_run_t *runs;
    uint32_t run_count;
    const rmgui_color_t *bytes;
    rmgui_color_t color;
} rmgui__glyphs_ink_t;

/* `gone` starts at the replacement, while optional `gone_ink` describes
 * colours from the start of the original text. Returns 1 if a ghost was left. */
int rmgui__glyphs_note(const rmgui__glyphs_store_t *s, uint32_t at, uint32_t removed,
                        const char *gone, const rmgui__glyphs_ink_t *gone_ink, uint32_t inserted);
int rmgui__glyphs_age(const rmgui__glyphs_store_t *s, uint32_t dt_ms);
int rmgui__glyphs_gap(const rmgui_font_t *font, int font_px, const rmgui_field_glyph_t *glyph);

/* What one paint draws: the text, its ink, the recorded edits and (for a
 * label) the colours of each edit's ghost bytes. */
typedef struct {
    rmgui_target_t *fb;
    rmgui_font_t *font;
    rmgui_rect_t clip;
    const char *text;
    uint32_t length;
    int font_px;
    const rmgui_field_glyph_t *glyph;
    const rmgui_color_t (*ghost_color)[RMGUI_FIELD_GLYPHS_GHOST_CAP]; /* NULL: ghosts in ink.color */
    unsigned count;
    rmgui__glyphs_ink_t ink;
    rmgui_field_glyphs_mode_t mode;
} rmgui__glyphs_paint_t;

/* Paint a static span at (x, y) in its ink colours. */
void rmgui__glyphs_paint_text(const rmgui__glyphs_paint_t *p, uint32_t start, uint32_t end,
                               int x, int y);

/* Paint an animated row at (x, y); bit i of `ghosts` marks a ghost on the
 * row. Returns 0 with its total gap width in optional `shift_out`, or -1
 * without drawing when measuring failed. */
int rmgui__glyphs_paint_row(const rmgui__glyphs_paint_t *p, uint32_t start, uint32_t end,
                             uint32_t ghosts, int x, int y, int *shift_out);

#endif /* RMGUI_GLYPH_MOTION_INTERNAL_H */
