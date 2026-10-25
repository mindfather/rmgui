#ifndef RMGUI_TARGET_FONT_H
#define RMGUI_TARGET_FONT_H

#include "draw_target.h"
#include "font.h"

/* Prepare outside painting: may allocate in the existing CPU glyph cache.
 * Capture every unique (stable face generation,glyph,size) once into bounded
 * stream storage. Cache eviction cannot invalidate the capture. The font
 * remains alive for shaping/draw calls but may be freed after recording;
 * captured coverage and identity remain valid until submit/discard.
 * Return 0, or -1 with a latched named resource/capacity refusal. CPU targets
 * require no preparation. Preparation must precede the first recorded command
 * and finish; a later call latches "glyph preparation after recording".
 */
int rmgui_font_prepare_to(rmgui_font_t *, rmgui_target_t *, const char *, size_t, int);

/* Same layout and straight-over coverage as rmgui_font_draw. Record targets
 * require all glyphs prepared in this stream; a miss latches an explicit
 * refusal, never invokes the allocating raster/cache path. No allocation.
 */
void rmgui_font_draw_to(rmgui_font_t *, rmgui_target_t *, rmgui_rect_t,
    int, int, const char *, size_t, int, rmgui_color_t);

/* Replay captured A8 through the same CPU glyph-row kernel; no font borrowed. */
void rmgui_target_replay_glyph(rmgui_fb_t *, rmgui_rect_t, int, int,
    const unsigned char *, int, int, rmgui_color_t);

#endif
