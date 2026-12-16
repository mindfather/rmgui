/* ttf_internal.h — the native TrueType/OpenType face reader and glyph
 * rasterizer behind rmgui_font_init (ttf.c). Private: never installed.
 *
 * rmgui__ttf_init validates the table directory and every table it keeps
 * (head, hhea, maxp, hmtx, cmap, loca/glyf or CFF, kern, GPOS); every later
 * read is checked against those extents, so no byte sequence makes a query
 * read outside data[0, length). Malformed structures found later read as
 * absent: a glyph without outline, a pair without kerning. Outlines are
 * TrueType quadratic (simple and composite glyphs) or CFF Type 2
 * charstrings; collections use their first font.
 *
 * The rasterizer reproduces stb_truetype 1.26's signed-area coverage
 * exactly (same flattening, edge order and arithmetic), so well-formed
 * faces draw the bytes they always drew; work and scratch per glyph are
 * bounded (see rmgui__ttf_render). */
#ifndef RMGUI_TTF_INTERNAL_H
#define RMGUI_TTF_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#define RMGUI_TTF_PAIR_TABLES 8u

/* A CFF INDEX: object i spans data[base + off(i), base + off(i + 1)) where
 * off(i) is the i-th entry of the `size`-byte offset array at `offsets`. */
typedef struct {
    uint32_t offsets;
    uint32_t base;
    uint32_t end;   /* one past the INDEX's last data byte */
    uint32_t count;
    uint8_t size;
} rmgui_ttf_index_t;

/* An opened face; zero-filled holds none (data == NULL). */
typedef struct {
    const unsigned char *data;
    uint32_t length;
    uint32_t glyphs;            /* maxp.numGlyphs, 65535 without maxp */
    int32_t ascent, descent;    /* hhea, font units; ascent > descent */
    int32_t line_gap;           /* hhea lineGap, font units */
    uint32_t hmtx, metrics;     /* hmtx offset, numberOfHMetrics >= 1 */
    uint32_t hmtx_end;          /* hmtx table end */
    uint32_t cmap, cmap_end;    /* the chosen subtable, its table's end */
    uint16_t cmap_format;
    uint8_t cff;                /* 1: CFF outlines, 0: glyf */
    uint8_t loca_long;
    uint32_t loca, loca_glyphs; /* glyphs loca locates */
    uint32_t glyf, glyf_end;
    /* Kerning: GPOS pair adjustment when the face has any, else the first
     * kern subtable (horizontal, format 0). */
    uint32_t gpos, gpos_end, gpos_lookups;  /* gpos == 0: none */
    uint32_t pair_tables[RMGUI_TTF_PAIR_TABLES]; /* the first pair subtables */
    uint8_t pair_count, pair_more;          /* cached; 1: more follow them */
    uint32_t kern_pairs, kern_count;        /* kern_count == 0: none */
    /* CFF */
    uint32_t cff_start, cff_end;
    rmgui_ttf_index_t charstrings, gsubrs, subrs, fonts;
    uint32_t fdselect;          /* 0: not CID-keyed */
} rmgui_ttf_t;

/* Opens the first font of `data[0, length)`. Returns 0, or -1 with `face`
 * unchanged when the bytes are not a font this reader can draw. `data` is
 * borrowed for the face's lifetime. */
int rmgui__ttf_init(rmgui_ttf_t *face, const unsigned char *data,
                    size_t length);

/* Glyph of `codepoint`, 0 when the face maps none. */
uint32_t rmgui__ttf_glyph(const rmgui_ttf_t *face, uint32_t codepoint);

/* The first codepoint in [*cp, last] that the face maps to a glyph: sets
 * *cp to it and returns its glyph, else sets *cp = last + 1 and returns 0.
 * Matches rmgui__ttf_glyph codepoint by codepoint, searching once per run
 * of unmapped codepoints. last < 0x110000. */
uint32_t rmgui__ttf_next(const rmgui_ttf_t *face, uint32_t *cp, uint32_t last);

/* hmtx advance width of `glyph`, font units (signed 16-bit, as stored). */
int rmgui__ttf_advance(const rmgui_ttf_t *face, uint32_t glyph);

/* hmtx left side bearing of `glyph`, font units; 0 when hmtx holds none. */
int rmgui__ttf_lsb(const rmgui_ttf_t *face, uint32_t glyph);

/* Horizontal kerning of `first` followed by `second`, font units. */
int rmgui__ttf_kern(const rmgui_ttf_t *face, uint32_t first, uint32_t second);

/* 0 only when rmgui__ttf_kern(face, first, any) is 0. */
int rmgui__ttf_may_kern(const rmgui_ttf_t *face, uint32_t first);

/* Kerning rows over fixed second glyphs, prepared once:
 * rmgui__ttf_row(rows, first, out) sets out[i] to
 * rmgui__ttf_kern(face, first, glyphs[i]) for each i < n, looking each
 * pair subtable's coverage of `first` up once per row and the second
 * glyphs' classes once. `glyphs` is borrowed; n <= RMGUI_TTF_ROW_MAX. */
#define RMGUI_TTF_ROW_MAX 128u
typedef struct {
    const rmgui_ttf_t *face;
    const uint16_t *glyphs;
    unsigned n;
    uint16_t classes[RMGUI_TTF_PAIR_TABLES][RMGUI_TTF_ROW_MAX];
} rmgui_ttf_rows_t;
void rmgui__ttf_rows_init(rmgui_ttf_rows_t *rows, const rmgui_ttf_t *face,
                          const uint16_t *glyphs, unsigned n);
void rmgui__ttf_row(const rmgui_ttf_rows_t *rows, uint32_t first, int *out);

/* The glyph's box in font units, y up: 1 with box = {x0, y0, x1, y1}, or 0
 * when the glyph has no box (no outline data). */
int rmgui__ttf_box(const rmgui_ttf_t *face, uint32_t glyph, int box[4]);

/* Rasterizes `glyph` at `scale` (pixels per font unit) into the `width` x
 * `height` coverage bitmap `out` (row stride `stride`) whose top-left pixel
 * is (x0, y0) in pixel space, y down: rmgui__ttf_box scaled, floored and
 * ceiled. Writes every pixel of the bitmap when the glyph has an outline.
 * Returns 1, or 0 when scratch could not be allocated or the outline
 * exceeds the per-glyph bounds; the bitmap is then unspecified. The bounds:
 * RMGUI_TTF_OUTLINE_WORK outline steps, RMGUI_TTF_EDGES_MAX edges, a sort of
 * at most RMGUI_TTF_SORT_WORK(edges) compares and a raster of at most
 * RMGUI_TTF_RASTER_WORK(width, height) span steps. Scratch up to 4096 bytes
 * is on the stack; more is allocated. */
int rmgui__ttf_render(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                      int x0, int y0, unsigned char *out, int width,
                      int height, int stride);

/* The scratch rmgui__ttf_render_into needs for `glyph` at `scale` drawn
 * `width` pixels wide: 0 when the glyph has no outline, SIZE_MAX when the
 * outline exceeds the bounds. Measures without storing or allocating. The
 * count includes RMGUI_TTF_SCRATCH_ALIGN - 1 bytes for aligning the block. */
size_t rmgui__ttf_scratch(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                          int width);

/* rmgui__ttf_render with `scratch[0, size)` as its only memory: never
 * allocates, and returns 0 when the scratch, cut to RMGUI_TTF_SCRATCH_ALIGN,
 * is smaller than rmgui__ttf_scratch reports less its alignment slack. */
int rmgui__ttf_render_into(const rmgui_ttf_t *face, uint32_t glyph,
                           float scale, int x0, int y0, unsigned char *out,
                           int width, int height, int stride, void *scratch,
                           size_t size);

#define RMGUI_TTF_SCRATCH_ALIGN 4u

#define RMGUI_TTF_EDGES_MAX 131072u
#define RMGUI_TTF_OUTLINE_WORK (1u << 22)
#define RMGUI_TTF_SORT_WORK(edges) \
    (64u * (uint64_t)(edges) * 18u + 4096u)
#define RMGUI_TTF_RASTER_WORK(width, height) \
    ((1u << 26) + 16u * (uint64_t)(width) * (uint64_t)(height))

#endif /* RMGUI_TTF_INTERNAL_H */
