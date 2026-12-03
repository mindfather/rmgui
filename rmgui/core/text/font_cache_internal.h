/* font_cache_internal.h — the layout of a rmgui_font_t's storage: the face
 * and the glyph cache. The text module installs, finalizes and configures a
 * font through it (font.c); the render module fills the cache (font_draw.c).
 * Private: never installed. */
#ifndef RMGUI_FONT_CACHE_INTERNAL_H
#define RMGUI_FONT_CACHE_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "font_internal.h"

#define PAGE_W 512
#define PAGE_H 256
#define PAGES_MAX 4
#define CELL_MIN_W 8
#define BAND_MIN_H 8
#define BAND_SLOTS_MAX (PAGE_W / CELL_MIN_W)
#define BANDS_MAX (PAGES_MAX * (PAGE_H / BAND_MIN_H))
#define GLYPHS_MAX 1536
#define INDEX_CAP 2048
#define ATLAS_PAD 1
#define STANDALONE_MAX_BYTES (16u * 1024u * 1024u)
#define SUPERSAMPLE_BELOW 12
#define SUPERSAMPLE_SCALE 2
#define NO_BAND 0xffu

_Static_assert(BAND_SLOTS_MAX <= 64, "band occupancy is one uint64_t");
_Static_assert(BANDS_MAX < NO_BAND, "band ids are uint8_t");
_Static_assert(GLYPHS_MAX < INDEX_CAP && (INDEX_CAP & (INDEX_CAP - 1)) == 0,
               "the glyph index is a power of two with free slots");

/* A cached glyph. size == 0 marks a free record. In the atlas iff band !=
 * NO_BAND; standalone iff `standalone` != NULL; neither for an empty box. */
typedef struct {
    unsigned char *standalone;
    int32_t size;
    uint32_t stamp;
    uint16_t glyph;
    uint16_t width, height;
    int16_t xoff, yoff;
    uint8_t band;
    uint8_t slot;
    uint32_t record;    /* resource index of its last record lookup; a hint */
} cached_glyph_t;

/* One band of a page. h == 0 marks an unused record; a live band has
 * h >= BAND_MIN_H and holds glyphs of `size`, or none when size == 0. The
 * live bands of a page tile its rows [0, PAGE_H) exactly, and no two free
 * bands are adjacent. */
typedef struct {
    uint64_t used;
    uint32_t stamp;
    int32_t size;
    uint16_t y, h;
    uint16_t cell_w;
    uint8_t page;
    uint8_t slots;
} band_t;

/* A font's glyph cache-> All-zero is the empty cache-> */
typedef struct {
    unsigned char *pages[PAGES_MAX];
    band_t bands[BANDS_MAX];
    cached_glyph_t *glyphs;
    uint16_t index[INDEX_CAP];      /* glyph record + 1; 0 = empty */
    int page_count;
    int glyph_count;
    uint32_t clock;
    size_t standalone_bytes;
    uint64_t dropped;               /* glyphs a draw could not store */
} glyph_cache_t;

/* The layout of a rmgui_font_t's storage. */
typedef struct {
    rmgui_font_face_t face;         /* first: rmgui__font_face reads it */
    glyph_cache_t cache;
    uint64_t generation;
    rmgui_font_image_fn image;      /* colour images by codepoint, or NULL */
    void *image_user;
    /* ASCII advances of the last sizes drawn or prepared: drawing fills
     * them round robin, measuring only reads them. */
    rmgui_font_advances_t advances[RMGUI_FONT_ADVANCE_SIZES];
    unsigned advance_next;
} font_state_t;

/* The ASCII advances cached for `font_px`, or NULL. Reads only. */
static inline const uint16_t *rmgui__font_advances(const rmgui_font_t *font, int font_px)
{
    const font_state_t *state = (const font_state_t *)(const void *)font->bytes;
    for (unsigned i = 0; i < RMGUI_FONT_ADVANCE_SIZES; ++i)
        if (state->advances[i].font_px == font_px)
            return state->advances[i].px;
    return NULL;
}

#endif /* RMGUI_FONT_CACHE_INTERNAL_H */
