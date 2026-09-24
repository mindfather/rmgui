/* uifont_internal.h — private state and cross-unit seams of the uifont family.
 *
 * One private header serves the four uifont translation units under
 * src/rmgui/ (#782): uifont.c owns every mutable definition here exactly once
 * (the host state, the active-owner pointer and the stb_truetype
 * implementation); uifont_text.c owns repertoire/UTF-8 decoding and
 * advances; uifont_measure.c owns the measure cache and entry points;
 * uifont_draw.c owns the glyph cache, atlas and painters. Everything declared
 * here is family-private; the public surface is uifont.h alone. No unit in
 * this family reads files, searches paths or allocates outside the raster
 * plumbing in uifont.c. */
#ifndef AUTOMUGEN_UIFONT_INTERNAL_H
#define AUTOMUGEN_UIFONT_INTERNAL_H

#include "uifont.h"

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
/* stb_truetype is private to the library: uifont.c, which holds the
 * implementation, defines STBTT_STATIC before including this header, so
 * every stbtt_ function it compiles has internal linkage and the archive
 * exports none. The other family units see stb's ordinary declarations here
 * only for the stbtt_fontinfo layout; they never call an stbtt_ function
 * (none is defined outside uifont.c) and reach the face through the
 * uifont_face_* functions below. */
#include <stb_truetype.h>

#define UIFONT_ASCII_FIRST 0x20u
#define UIFONT_ASCII_LAST  0x7eu
#define UIFONT_LATIN1_FIRST 0x80u
#define UIFONT_LATIN1_LAST  0xffu
#define UIFONT_LATIN_EXT_A_FIRST 0x100u
#define UIFONT_LATIN_EXT_A_LAST  0x17fu
#define UIFONT_REPLACEMENT 0xfffdu
#define UIFONT_PAGE_W 512
#define UIFONT_PAGE_H 256
#define UIFONT_MAX_PAGES 4
#define UIFONT_MAX_GLYPHS 512
#define UIFONT_GLYPH_INDEX_CAP 1024
#define UIFONT_ATLAS_PAD 1
#define UIFONT_MAX_FREE_RECTS \
    (UIFONT_MAX_GLYPHS * 2 + UIFONT_MAX_PAGES)
#define UIFONT_MAX_STANDALONE_BYTES (16u * 1024u * 1024u)
#define UIFONT_SUPERSAMPLE_BELOW 12
#define UIFONT_SUPERSAMPLE_SCALE 2
#define UIFONT_MEASURE_CAP 128
#define UIFONT_MEASURE_WAYS 4
#define UIFONT_MEASURE_TEXT_CAP 256

enum {
    UIFONT_STYLE_REGULAR = 0,
    UIFONT_WEIGHT_REGULAR = 400
};

enum {
    UIFONT_MEASURE_WIDTH = 1,
    UIFONT_MEASURE_FIT,
    UIFONT_MEASURE_LAYOUT
};

typedef struct {
    unsigned char *pixels;
} uifont_page_t;

typedef struct {
    int x, y, w, h;
    unsigned char page;
    unsigned char valid;
} uifont_free_rect_t;

typedef struct {
    unsigned int codepoint;
    int size;
    unsigned char style;
    uint16_t weight;
    unsigned char supersample;
    unsigned char page;
    int atlas_x;
    int atlas_y;
    int allocation_w;
    int allocation_h;
    int width;
    int height;
    int stride;
    int xoff;
    int yoff;
    int lru_previous;
    int lru_next;
    unsigned char valid;
    unsigned char *standalone;
} uifont_glyph_t;

typedef struct {
    uint64_t hash;
    uint64_t font_epoch;
    size_t length;
    size_t primary;
    int font_px;
    int available_w;
    int secondary;
    unsigned char operation;
    unsigned char valid;
    unsigned char text[UIFONT_MEASURE_TEXT_CAP];
} uifont_measure_entry_t;

typedef struct {
    unsigned int codepoint;
    size_t span;
} uifont_decoded_t;

typedef struct {
    int ready;
    const unsigned char *font_data;
    size_t font_length;
    stbtt_fontinfo font;
    uifont_page_t pages[UIFONT_MAX_PAGES];
    uifont_free_rect_t free_rects[UIFONT_MAX_FREE_RECTS];
    uifont_glyph_t glyphs[UIFONT_MAX_GLYPHS];
    uint16_t glyph_index[UIFONT_GLYPH_INDEX_CAP];
    uifont_measure_entry_t measurements[UIFONT_MEASURE_CAP];
    unsigned char measurement_next[UIFONT_MEASURE_CAP / UIFONT_MEASURE_WAYS];
    int page_count;
    int free_rect_count;
    int glyph_count;
    int lru_head;
    int lru_tail;
    size_t standalone_bytes;
    uint64_t font_epoch;
    uint64_t diagnostic_count;
} uifont_state_t;

typedef union uifont_allocation uifont_allocation_t;
union uifont_allocation {
    max_align_t alignment;
    struct { uifont_allocation_t *previous, *next; } links;
};
struct uifont_owner {
    uifont_state_t state;
    uifont_owner_allocator_t allocator;
    uifont_allocation_t *allocations;
    jmp_buf failure;
    uint64_t glyph_units_left;
    int failed;
};

/* One definition each, in uifont.c. Every access outside that unit goes
 * through the g_uifont macro below, which selects the owner's private state
 * while an owner glyph production is active and the shared host state
 * otherwise. */
extern uifont_state_t uifont_host;
extern _Thread_local uifont_owner_t *uifont_owner_active;
#define g_uifont (*(uifont_owner_active ? &uifont_owner_active->state : &uifont_host))

/* --- raster plumbing (uifont.c): the stb allocator hooks and the owner
 * work-charge ledger. Shared because uifont_measure.c charges hash work and
 * uifont_draw.c allocates supersample buffers through them. --- */
void uifont_raster_work(size_t units);
void *uifont_raster_allocate(size_t bytes, int pixels);
void uifont_raster_release(void *allocation);

/* --- the installed face (uifont.c): the only route from uifont_text.c,
 * uifont_measure.c and uifont_draw.c to stb_truetype. Each operates on the
 * face of g_uifont as selected at the call, with stb's own semantics. --- */
float uifont_face_scale(float pixel_height);
void uifont_face_vmetrics(int *ascent, int *descent, int *line_gap);
int uifont_face_glyph_index(int codepoint);
void uifont_face_hmetrics(int codepoint, int *advance, int *left_bearing);
int uifont_face_kern_advance(int codepoint, int next_codepoint);
void uifont_face_bitmap_box(int codepoint, float scale_x, float scale_y,
                            int *x0, int *y0, int *x1, int *y1);
void uifont_face_render(unsigned char *out, int width, int height, int stride,
                        float scale_x, float scale_y, int codepoint);

/* --- owner bookkeeping (uifont.c) --- */
void uifont_owner_clear(uifont_owner_t *owner);

/* --- diagnostics and size policy (uifont.c) --- */
void uifont_diagnostic(const char *message, int size);
int uifont_valid_size(int size);

/* --- text primitives (uifont_text.c): metrics policy, repertoire, UTF-8 and
 * advances shared by measurement, painting and owner glyph production. --- */
float uifont_scale(int final_pixel_size);
int uifont_round_float(float value);
int uifont_scaled_pixel_size(int pixel_size, double scale);
int uifont_repertoire_contains(unsigned int codepoint);
unsigned int uifont_face_codepoint(unsigned int codepoint);
uifont_decoded_t uifont_decode(const unsigned char *text, size_t len);
int uifont_face_advance(unsigned int face_codepoint, int size);
int uifont_codepoint_advance(unsigned int codepoint, int size);
int uifont_pair_advance(unsigned int codepoint, unsigned int next_codepoint,
                        int has_next, int size);
int uifont_advance_at(const unsigned char *bytes, size_t len,
                      uifont_decoded_t current, int pixel_size);

/* --- glyph production (uifont_draw.c): the bounded glyph cache shared by
 * the painters and the owner protocol. --- */
uifont_glyph_t *uifont_glyph(unsigned int codepoint, int size,
                             unsigned char style, uint16_t weight);

#endif /* AUTOMUGEN_UIFONT_INTERNAL_H */
