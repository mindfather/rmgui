/* shaper.h — bytes-in shaping adapters. No host shaper is linked implicitly. */
#ifndef RMGUI_SHAPER_H
#define RMGUI_SHAPER_H
#include "font.h"
#include <stddef.h>
#include <stdint.h>

/* Direction of one homogeneous shaping run. */
typedef enum { RMGUI_SHAPER_LTR, RMGUI_SHAPER_RTL } rmgui_shaper_direction_t;
/* Borrowed UTF-8 run. script is an ISO 15924 tag packed big endian (0 unknown);
 * language is a borrowed NUL-terminated BCP 47 tag (NULL unknown). font_px > 0.
 * Input byte offsets are relative to this run, not the enclosing paragraph. */
typedef struct {
    const char *text;
    size_t length;
    const rmgui_font_t *font;
    int font_px;
    uint32_t script;
    rmgui_shaper_direction_t direction;
    const char *language;
} rmgui_shaper_run_t;
/* One glyph. glyph is the face glyph index (0 missing); codepoint identifies
 * an optional font image (0 for a host-generated glyph without an image).
 * [cluster,end) is a nonempty UTF-8 byte cluster. Multiple glyphs may share a
 * cluster. All geometry is integer device pixels; advances are nonnegative.
 * Glyphs are in logical cluster order even for RTL; the layout reverses cluster
 * groups, never the glyphs inside a group. Host adapters must convert their
 * native units and output convention accordingly, including L4 mirroring for
 * RTL. Offsets are from the pen; codepoint is a Unicode scalar or 0. */
typedef struct {
    uint32_t glyph, codepoint;
    size_t cluster, end;
    int advance_x, advance_y, offset_x, offset_y;
} rmgui_shaped_glyph_t;
/* Deterministic adapter: NULL output is a sizing query; writes *count only on
 * success, or returns -1 with count/output unchanged. A non-NULL output needs
 * capacity >= the sizing result. Repeated calls with the same immutable run
 * must agree. No allocation inside an adapter. HarfBuzz hosts can shape into
 * their own preallocated buffer, map byte clusters, and round positions here. */
typedef int (*rmgui_shaper_fn)(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count);
/* Borrowed callback and context; NULL callback selects the simple adapter. */
typedef struct { rmgui_shaper_fn shape; void *user; } rmgui_shaper_t;
/* Cmap adapter preserving legacy Latin kerning and per-glyph rounding, with
 * full cmap coverage, maximal-subpart UTF-8 replacement, zero-width selectors
 * and UAX #9 L4 mirroring for RTL. Does not perform joining or substitution. */
int rmgui_shaper_simple(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count);
/* Calls the supplied adapter (NULL selects simple), validating cluster order,
 * boundaries, face glyph range and nonnegative advances before output commit.
 * scratch holds capacity glyphs and may change on refusal. output and scratch
 * must not alias. NULL output queries size and needs no scratch. */
int rmgui_shaper_shape(const rmgui_shaper_t *shaper,
    const rmgui_shaper_run_t *run, rmgui_shaped_glyph_t *output, size_t capacity,
    rmgui_shaped_glyph_t *scratch, size_t scratch_capacity, size_t *count);
#endif
