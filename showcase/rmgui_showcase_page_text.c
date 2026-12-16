/*
 * rmgui_showcase_page_text.c — TEXT's METRICS, DOCUMENT and FACES views.
 * METRICS shows a second font instance, measurement, fitting, prefix widths,
 * the two line breakers, paragraph painter, text roles and animated label.
 * FACES shows a face whose glyphs a host rasterizer supplies through a
 * provider table. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Every number on the page is the return value of the library call its
 * caption names, taken at build time (readouts) or at paint time (the
 * dropped-glyph counter around the draw it counts). The canvases draw with
 * font B, an instance of the serif class's regular variant, a second font
 * that measures differently from the sheet's; it lives while this page does:
 * initialized when the page is built (again when the serif class is assigned
 * another font) and finalized when it is left. Font P, the provider face,
 * lives while the FACES view does.
 */
#include "rmgui_showcase_topics.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The exhibit cells this page paints. */
enum {
    CELL_SIZES,
    CELL_FIT,
    CELL_PREFIX,
    CELL_DROPPED,
    CELL_FLOW,
    CELL_PARAGRAPH,
    CELL_TEXT_ROLES,
    CELL_LABEL,
    CELL_LABEL_POST, /* the Post button: no canvas */
    /* The page's scrolling viewport: at a narrow sheet the three panels
     * stack inside it instead of squeezing into ellipsizing columns
     * (#8). */
    CELL_VIEWPORT,
    CELL_IMAGES,
    CELL_PROVIDER,
    CELL_GLYPH,
    /* Container ids start here: node_id(TAG_EXHIBIT, CONTAINER_BASE + n). */
    CONTAINER_BASE = 64
};

#define SAMPLE_SIZES 3
#define CANVAS_PAD 4
#define TICK_H 5
#define BAR_H 2
/* The width the fitted string is cut at and the paragraph is broken at. */
#define FIT_W 168
#define FLOW_W 300
#define MAX_FLOW_LINES 12
/* Codepoint boundaries of PREFIX_TEXT, plus one. */
#define MAX_TICKS 32

static const int SAMPLE_PX[SAMPLE_SIZES] = {12, 16, 24};
static const char SAMPLE_TEXT[] = "Quartz 0123 \xc3\x84\xc3\xa9\xc3\x91";
static const char FIT_TEXT[] = "fit() keeps the prefix that fits the box";
static const char PREFIX_TEXT[] = "na\xc3\xafve \xc2\xb7 caf\xc3\xa9";
/* Missing glyphs fall back; emoji joiners and selectors remain invisible. */
static const char MISSING_TEXT[] =
    "\xe6\xbc\xa2\xe5\xad\x97 \xe2\x98\x83 "
    "\xf0\x9f\x98\x80\xe2\x80\x8d\xef\xb8\x8f ok";
static const char PARAGRAPH[] =
    "The line breaker ends a line at the last blank that fits the width, "
    "and inside a token only when one word alone overflows it: "
    "pneumonoultramicroscopicsilicovolcanoconiosis.";
/*
 * Font B: its own glyph cache over the font assigned to the serif class, a
 * trusted repository font. The bytes are the linked-in static array, which
 * outlives the instance, as rmgui_font_init requires. font_b is the instance's
 * heap storage, non-NULL from the first build of this page to its leave
 * hook; font_b_live says it holds a face. font_b_generation is the
 * g.font_generation it was loaded at.
 */
static rmgui_font_t *font_b;
static int font_b_live;
static int font_b_result;
static unsigned font_b_generation;
static unsigned font_b_inits, font_b_finis;
/* Font P: the grid face below, installed by rmgui_font_init_provider. */
static rmgui_font_t *font_p;
static int font_p_live;
static int font_p_result;

/* Build-time measurements the canvases draw. */
static int size_w[SAMPLE_SIZES], size_lh[SAMPLE_SIZES];
static size_t fit_bytes;
static int fit_w;
static int tick_x[MAX_TICKS];
static int tick_count;
static rmgui_text_line_t flow_lines[MAX_FLOW_LINES];
static size_t flow_offsets[MAX_FLOW_LINES];
static int flow_count;
static int role_px[RMGUI_STYLE_TEXT_COUNT];
/* The declaration the text-role probe resolves: the installed one with the
 * button's text role set to each role in turn. */
static rmgui_style_snapshot_t role_probe;

/*
 * The animated label: a chat line the Post button appends one styled
 * message to, painted twice (LAND above WIPE) from one text through two
 * records. A message that would overflow LABEL_CAP bytes or LABEL_RUNS_CAP
 * runs replaces the whole line. Everything resets when the page is left.
 */
#define LABEL_CAP 96
#define LABEL_RUNS_CAP 24
#define LABEL_ROWS 4
#define MESSAGE_PIECES 3

/* Palette roles a label run takes its colour from. */
typedef enum { INK_TEXT, INK_ACCENT, INK_FOCUS, INK_MUTED } ink_role_t;

typedef struct {
    const char *text;
    ink_role_t ink;
} piece_t;

typedef struct {
    char text[LABEL_CAP + 1];
    uint32_t length;
    uint32_t run_length[LABEL_RUNS_CAP];
    ink_role_t run_ink[LABEL_RUNS_CAP];
    unsigned runs;
} chat_t;

static const char POST_LABEL[] = "Post styled text";
static const piece_t SEED = {"Post adds a styled message: ", INK_MUTED};
static const piece_t MESSAGES[][MESSAGE_PIECES] = {
    {{"Ann: ", INK_ACCENT}, {"runs keep ", INK_TEXT}, {"colour. ", INK_FOCUS}},
    {{"Bob: ", INK_FOCUS}, {"while they ", INK_TEXT}, {"land. ", INK_ACCENT}},
    {{"Ann: ", INK_ACCENT}, {"and ", INK_TEXT}, {"wipe. ", INK_FOCUS}},
};
#define MESSAGE_COUNT (sizeof MESSAGES / sizeof MESSAGES[0])

static chat_t chat;
static rmgui_label_glyphs_t label_land, label_wipe;
static rmgui_button_t post_button;
static unsigned label_posts;
static int label_noted;

/* Finalizes font B if it holds a face; its storage stays. */
static void font_b_fini(void)
{
    if (!font_b_live)
        return;
    SHOW(rmgui_font_fini)(font_b);
    font_b_live = 0;
    ++font_b_finis;
}

static void leave_text(void)
{
    font_b_fini();
    free(font_b);
    font_b = NULL;
    memset(&chat, 0, sizeof chat);
    memset(&label_land, 0, sizeof label_land);
    memset(&label_wipe, 0, sizeof label_wipe);
    memset(&post_button, 0, sizeof post_button);
    label_posts = 0;
    label_noted = 0;
}

/* Load font B from the serif class's font, unless it is loaded already. 0;
 * or -1 with the diagnostic set when its storage cannot be allocated. */
static int font_b_enter(void)
{
    const unsigned char *bytes;
    size_t length = 0;

    if (font_b_live && font_b_generation == g.font_generation)
        return 0;
    font_b_fini();
    if (font_b == NULL && (font_b = calloc(1, sizeof *font_b)) == NULL) {
        note_diagnostic("the TEXT page's font B could not be allocated");
        return -1;
    }
    bytes = class_font_bytes(FONT_CLASS_SERIF, FONT_VARIANT_REGULAR, &length);
    font_b_result = bytes == NULL
                        ? -1
                        : SHOW(rmgui_font_init)(font_b, bytes, length);
    font_b_live = font_b_result == 0;
    font_b_inits += (unsigned)font_b_live;
    font_b_generation = g.font_generation;
    return 0;
}

static int add_box(int parent, rmgui_layout_node_kind_t kind, unsigned n,
                   int gap, int flex, size_t *out_index, rmgui_layout_node_t *node)
{
    node_init(node, node_id(TAG_EXHIBIT, CONTAINER_BASE + n), kind);
    node->gap = gap;
    node->flex = (unsigned)flex;
    node->min_w = 0;
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(node, parent, out_index);
}

static int add_canvas(int parent, int cell, int height, rmgui_layout_node_t *node)
{
    node_init(node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node->preferred_h = height;
    return exhibit_node(node, parent, cell, NULL);
}

/* One single-line readout, in the dim palette colour when `dim`. */
static int readout(int parent, int dim, const char *fmt, ...)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    int slot = -1;
    va_list args;
    va_start(args, fmt);
    (void)vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    return add_label(parent, text_slot(&slot, "%s", line), slot, dim,
                     rmgui_font_line_height(body_px()) + dpx(2), NULL);
}

static int panel(int column, unsigned n, const char *caption, size_t *out_index,
                 rmgui_layout_node_t *node)
{
    if (add_box(column, RMGUI_LAYOUT_NODE_KIND_VBOX, n, dpx(2), 0, out_index, node) != 0)
        return -1;
    return readout((int)*out_index, 0, "%s", caption);
}

static int build_font_b(int column, rmgui_layout_node_t *node)
{
    const char *serif = font_label(g.class_font[FONT_CLASS_SERIF]);
    char caption[RMGUI_SHOWCASE_LINE_CAP];
    size_t p = 0;

    (void)snprintf(caption, sizeof caption,
                   "font B (%s): rmgui_font_init / _fini", serif);
    if (panel(column, 10, caption, &p, node) != 0)
        return -1;
    if (font_b_result != 0)
        return readout((int)p, 1, "init refused %s (%d)", serif, font_b_result);
    return readout((int)p, 1, "init = %d, RMGUI_FONT_BYTES = %u",
                   font_b_result, (unsigned)SHOW(RMGUI_FONT_BYTES)) != 0 ||
                   readout((int)p, 1, "inits %u, finis %u (leave, reassign)",
                           font_b_inits, font_b_finis) != 0
               ? -1
               : 0;
}

static int build_sizes(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    int i, height = 2 * dpx(CANVAS_PAD);
    if (panel(column, 11, "rmgui_font_measure / _line_height", &p, node) != 0)
        return -1;
    for (i = 0; i < SAMPLE_SIZES; ++i) {
        int px = dpx(SAMPLE_PX[i]);
        size_w[i] = SHOW(rmgui_font_measure)(font_b, SAMPLE_TEXT,
                                             sizeof SAMPLE_TEXT - 1u, px);
        size_lh[i] = SHOW(rmgui_font_line_height)(px);
        height += size_lh[i] + dpx(BAR_H) + dpx(CANVAS_PAD);
    }
    if (add_canvas((int)p, CELL_SIZES, height, node) != 0)
        return -1;
    for (i = 0; i < SAMPLE_SIZES; ++i)
        if (readout((int)p, 1, "%2d px: width %3d, line height %2d",
                    dpx(SAMPLE_PX[i]), size_w[i], size_lh[i]) != 0)
            return -1;
    return readout((int)p, 1, "drawn by rmgui_font_draw, bar = width");
}

static int build_fit(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    if (panel(column, 12, "rmgui_font_fit", &p, node) != 0)
        return -1;
    fit_bytes = SHOW(rmgui_font_fit)(font_b, FIT_TEXT, sizeof FIT_TEXT - 1u,
                                     body_px(), dpx(FIT_W));
    fit_w = rmgui_font_measure(font_b, FIT_TEXT, fit_bytes, body_px());
    if (add_canvas((int)p, CELL_FIT,
                   rmgui_font_line_height(body_px()) + 2 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    return readout((int)p, 1, "max_w %d: %zu of %zu bytes, %d px", dpx(FIT_W),
                   fit_bytes, sizeof FIT_TEXT - 1u, fit_w);
}

static int build_prefix(int column, rmgui_layout_node_t *node)
{
    rmgui_text_prefix_cursor_t cursor;
    size_t p = 0, end = 0, length = sizeof PREFIX_TEXT - 1u;
    int w = 0, h = 0, failed = 0;

    if (panel(column, 20, "rmgui_font_measure_prefix", &p, node) != 0)
        return -1;
    memset(&cursor, 0, sizeof cursor);
    tick_count = 0;
    /* One cursor, every codepoint boundary in order: each call costs only
     * the bytes `end` advanced. */
    for (;;) {
        if (SHOW(rmgui_font_measure_prefix)(font_b, PREFIX_TEXT, length, 0,
                                            end, body_px(), cursor.bytes,
                                            &w, &h) != 0) {
            failed = 1;
            break;
        }
        if (tick_count < MAX_TICKS)
            tick_x[tick_count++] = w;
        if (end == length)
            break;
        do
            ++end;
        while (end < length && ((unsigned char)PREFIX_TEXT[end] & 0xC0u) == 0x80u);
    }
    if (add_canvas((int)p, CELL_PREFIX,
                   rmgui_font_line_height(body_px()) + dpx(TICK_H) +
                       2 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    if (failed)
        return readout((int)p, 1, "measure_prefix refused at byte %zu", end);
    return readout((int)p, 1, "%d boundaries, last %d = measure %d",
                   tick_count, tick_x[tick_count - 1],
                   rmgui_font_measure(font_b, PREFIX_TEXT, length,
                                      body_px())) != 0 ||
                   readout((int)p, 1, "cursor: RMGUI_TEXT_PREFIX_CURSOR_BYTES %u",
                           (unsigned)SHOW(RMGUI_TEXT_PREFIX_CURSOR_BYTES)) != 0
               ? -1
               : 0;
}

static int build_dropped(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    if (panel(column, 21, "rmgui_font_dropped_glyphs", &p, node) != 0)
        return -1;
    if (add_canvas((int)p, CELL_DROPPED,
                   2 * rmgui_font_line_height(body_px()) + 2 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    return readout((int)p, 1, "tofu is drawn; only cache refusals count");
}

/* ---- per-glyph access: one glyph of font B through rmgui_font_glyph_*,
 * drawn in caller scratch and shown magnified, one cell per pixel. */

#define GLYPH_PX 24
#define GLYPH_SIDE 32
#define GLYPH_ZOOM 4
static unsigned char glyph_coverage[GLYPH_SIDE * GLYPH_SIDE];
static union {
    float align;
    unsigned char bytes[16384];
} glyph_scratch;
static int glyph_w, glyph_h, glyph_drawn;

static int build_glyph(int column, rmgui_layout_node_t *node)
{
    size_t p = 0, need = 0;
    int ascent = 0, descent = 0, gap = 0, advance = 0, bearing = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint32_t glyph;
    float scale;

    if (panel(column, 25, "rmgui_font_glyph_* (caller scratch)", &p, node) != 0)
        return -1;
    glyph = SHOW(rmgui_font_glyph_index)(font_b, 'g');
    (void)SHOW(rmgui_font_vmetrics)(font_b, &ascent, &descent, &gap);
    scale = SHOW(rmgui_font_scale_for_pixel_height)(font_b, (float)GLYPH_PX);
    (void)SHOW(rmgui_font_glyph_hmetrics)(font_b, glyph, &advance, &bearing);
    glyph_w = glyph_h = glyph_drawn = 0;
    if (SHOW(rmgui_font_glyph_box)(font_b, glyph, scale, &x0, &y0, &x1, &y1) == 0 &&
        x1 - x0 <= GLYPH_SIDE && y1 - y0 <= GLYPH_SIDE) {
        glyph_w = x1 - x0;
        glyph_h = y1 - y0;
        need = SHOW(rmgui_font_glyph_scratch_bytes)(font_b, glyph, scale);
        glyph_drawn = need <= sizeof glyph_scratch.bytes &&
                      SHOW(rmgui_font_glyph_render)(font_b, glyph, scale, glyph_coverage,
                                                    glyph_w, glyph_h, glyph_w,
                                                    glyph_scratch.bytes, need) == 0;
    }
    if (add_canvas((int)p, CELL_GLYPH,
                   (glyph_h > 0 ? glyph_h : GLYPH_PX) * dpx(GLYPH_ZOOM) +
                       2 * dpx(CANVAS_PAD) + 2, node) != 0)
        return -1;
    if (readout((int)p, 1, "'g' = glyph %u: advance %d, bearing %d; kern AV %d",
                (unsigned)glyph, advance, bearing,
                SHOW(rmgui_font_glyph_kern)(font_b, rmgui_font_glyph_index(font_b, 'A'),
                                            rmgui_font_glyph_index(font_b, 'V'))) != 0 ||
        readout((int)p, 1, "ascent %d, descent %d, line gap %d (font units)",
                ascent, descent, gap) != 0)
        return -1;
    if (!glyph_drawn)
        return readout((int)p, 1, "glyph render refused (%zu scratch bytes)", need);
    return readout((int)p, 1, "%dx%d at %d px, drawn in %zu scratch bytes",
                   glyph_w, glyph_h, GLYPH_PX, need);
}

/* ---- colour images: two procedurally drawn sprites for rmgui_font_set_images */

#define SPRITE_SIDE 32
#define IMAGES_TEXT "I \xe2\x9d\xa4 \xf0\x9f\x98\x80 text"
static unsigned char smile_pixels[SPRITE_SIDE * SPRITE_SIDE * RMGUI_FB_BYTES_PER_PIXEL];
static unsigned char heart_pixels[SPRITE_SIDE * SPRITE_SIDE * RMGUI_FB_BYTES_PER_PIXEL];
static const rmgui_fb_t smile_image = {SPRITE_SIDE, SPRITE_SIDE, smile_pixels};
static const rmgui_fb_t heart_image = {SPRITE_SIDE, SPRITE_SIDE, heart_pixels};
static int sprites_ready;

/* Coverage 0..255 of a disc of radius r (in 1/16 px) at distance d (1/16 px):
 * a one-pixel antialiased edge. */
static int disc_cover(long d, long r)
{
    long c = (r - d) * 255 / 16 + 128;
    return c < 0 ? 0 : c > 255 ? 255 : (int)c;
}

/* Straight-alpha RGBA, as rmgui_font_image_fn images are: the colour of a
 * pixel is its own, not scaled by its coverage. */
static void put_pixel(unsigned char *pixels, int x, int y, rmgui_color_t color, int cover)
{
    unsigned char *p = pixels + ((size_t)y * SPRITE_SIDE + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
    int a = cover * color.a / 255;
    if (a >= p[3]) {
        p[0] = color.r; p[1] = color.g; p[2] = color.b; p[3] = (unsigned char)a;
    }
}

static long dist16(int x, int y, long cx, long cy)
{
    long dx = 16L * x + 8 - cx, dy = 16L * y + 8 - cy;
    long squared = dx * dx + dy * dy, root = 0;
    while ((root + 1) * (root + 1) <= squared)
        ++root;
    return root;
}

static void make_sprites(void)
{
    int x, y;
    if (sprites_ready)
        return;
    memset(smile_pixels, 0, sizeof smile_pixels);
    memset(heart_pixels, 0, sizeof heart_pixels);
    for (y = 0; y < SPRITE_SIDE; ++y)
        for (x = 0; x < SPRITE_SIDE; ++x) {
            /* The grin: a gold face, two eyes, a smile arc. */
            long face = dist16(x, y, 256, 256), left = dist16(x, y, 176, 208),
                 right = dist16(x, y, 336, 208), mouth = dist16(x, y, 256, 248);
            put_pixel(smile_pixels, x, y, (rmgui_color_t){255, 196, 32, 255}, disc_cover(face, 240));
            put_pixel(smile_pixels, x, y, (rmgui_color_t){120, 72, 8, 255}, disc_cover(face, 240) *
                      (255 - disc_cover(face, 216)) / 255);
            if (face < 240) {
                put_pixel(smile_pixels, x, y, (rmgui_color_t){64, 40, 8, 255}, disc_cover(left, 36));
                put_pixel(smile_pixels, x, y, (rmgui_color_t){64, 40, 8, 255}, disc_cover(right, 36));
                if (16L * y + 8 > 256)
                    put_pixel(smile_pixels, x, y, (rmgui_color_t){64, 40, 8, 255},
                              disc_cover(mouth, 128) * (255 - disc_cover(mouth, 96)) / 255);
            }
            /* The heart: two lobes and a point, in one red. */
            {
                long lobe_l = dist16(x, y, 176, 192), lobe_r = dist16(x, y, 336, 192);
                int cover = disc_cover(lobe_l, 136) > disc_cover(lobe_r, 136) ?
                    disc_cover(lobe_l, 136) : disc_cover(lobe_r, 136);
                long dx = 16L * x + 8 - 256, dy = 16L * y + 8 - 208;
                if (dy >= 0 && dy < 256 && (dx < 0 ? -dx : dx) < 272 - dy * 272 / 256)
                    cover = 255;
                put_pixel(heart_pixels, x, y, (rmgui_color_t){226, 32, 56, 255}, cover);
            }
        }
    sprites_ready = 1;
}

static const rmgui_fb_t *demo_images(void *user, uint32_t codepoint, int font_px)
{
    (void)user;
    (void)font_px;
    return codepoint == 0x1F600u ? &smile_image : codepoint == 0x2764u ? &heart_image : NULL;
}

static int build_images(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    make_sprites();
    if (panel(column, 23, "rmgui_font_set_images", &p, node) != 0)
        return -1;
    if (add_canvas((int)p, CELL_IMAGES,
                   2 * rmgui_font_line_height(body_px()) + 2 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    return readout((int)p, 1, "colour images for codepoints; advances are the glyphs'");
}

/* ---- font P: a host rasterizer behind rmgui_font_init_provider
 *
 * The glyphs are 5x7 grids of square cells, GRID_UNITS font units a side,
 * standing on the baseline; lowercase letters take the capitals' grids.
 * Codepoints without a grid have no advance, so the font reports them
 * uncovered. Each pixel's coverage is the share of its 4x4 samples inside a
 * lit cell, at any pixel height the library asks for. */

#define GRID_UNITS 100
#define GRID_COLS 5
#define GRID_ROWS 7
#define GRID_ADVANCE 600
#define GRID_ASCENT 700
#define GRID_DESCENT (-100)
#define PROVIDER_LINES 2

static const int PROVIDER_PX[PROVIDER_LINES] = {16, 32};
static const char *const PROVIDER_TEXT[PROVIDER_LINES] = {
    "Host face: 5x7 cells, 0-9!", "RMGUI 5X7"};

/* Rows top to bottom; bit 4 is the left column. */
static const unsigned char GRID[('Z' - ' ') + 1][GRID_ROWS] = {
    ['!' - ' '] = {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04},
    ['(' - ' '] = {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02},
    [')' - ' '] = {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08},
    [',' - ' '] = {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08},
    ['-' - ' '] = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},
    ['.' - ' '] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C},
    ['/' - ' '] = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00},
    ['0' - ' '] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E},
    ['1' - ' '] = {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    ['2' - ' '] = {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},
    ['3' - ' '] = {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    ['4' - ' '] = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},
    ['5' - ' '] = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    ['6' - ' '] = {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},
    ['7' - ' '] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    ['8' - ' '] = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    ['9' - ' '] = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    [':' - ' '] = {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},
    ['A' - ' '] = {0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11},
    ['B' - ' '] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
    ['C' - ' '] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},
    ['D' - ' '] = {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C},
    ['E' - ' '] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},
    ['F' - ' '] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    ['G' - ' '] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F},
    ['H' - ' '] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    ['I' - ' '] = {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
    ['J' - ' '] = {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},
    ['K' - ' '] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
    ['L' - ' '] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    ['M' - ' '] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},
    ['N' - ' '] = {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},
    ['O' - ' '] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    ['P' - ' '] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
    ['Q' - ' '] = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D},
    ['R' - ' '] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    ['S' - ' '] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E},
    ['T' - ' '] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    ['U' - ' '] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    ['V' - ' '] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},
    ['W' - ' '] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A},
    ['X' - ' '] = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    ['Y' - ' '] = {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04},
    ['Z' - ' '] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},
};

/* The grid of `cp` (all clear for the space), or NULL when it has none. */
static const unsigned char *grid_of(uint32_t cp)
{
    const unsigned char *rows;
    int r;

    if (cp >= 'a' && cp <= 'z')
        cp -= 'a' - 'A';
    if (cp < ' ' || cp > 'Z')
        return NULL;
    rows = GRID[cp - ' '];
    for (r = 0; r < GRID_ROWS; ++r)
        if (rows[r] != 0)
            return rows;
    return cp == ' ' ? rows : NULL;
}

static int grid_advance(void *user, uint32_t cp)
{
    (void)user;
    return grid_of(cp) != NULL ? GRID_ADVANCE : 0;
}

/* A cell's side at `pixel_height`, in 1/16 px. */
static int grid_side16(int pixel_height)
{
    return pixel_height * GRID_UNITS * 16 / (GRID_ASCENT - GRID_DESCENT);
}

static int grid_box(void *user, uint32_t cp, int pixel_height,
                    int *x0, int *y0, int *x1, int *y1)
{
    int side = grid_side16(pixel_height);
    (void)user;
    *x0 = *y0 = *x1 = *y1 = 0;
    if (cp != ' ' && grid_of(cp) != NULL) {
        *x1 = (GRID_COLS * side + 15) / 16;
        *y0 = -((GRID_ROWS * side + 15) / 16);
    }
    return 1;
}

static int grid_render(void *user, uint32_t cp, int pixel_height,
                       unsigned char *out, int width, int height, int stride)
{
    const unsigned char *rows = grid_of(cp);
    int side = grid_side16(pixel_height), x0, top, x1, bottom, x, y, sx, sy;

    if (rows == NULL)
        return 1;
    (void)grid_box(user, cp, pixel_height, &x0, &top, &x1, &bottom);
    for (y = 0; y < height; ++y)
        for (x = 0; x < width; ++x) {
            int hits = 0;
            for (sy = 0; sy < 4; ++sy)
                for (sx = 0; sx < 4; ++sx) {
                    /* The sample's height above the baseline, 1/16 px. */
                    int above = -((top + y) * 16 + sy * 4 + 2);
                    int row = GRID_ROWS - 1 - above / side;
                    int col = ((x0 + x) * 16 + sx * 4 + 2) / side;
                    hits += row >= 0 && col < GRID_COLS &&
                            (rows[row] >> (GRID_COLS - 1 - col) & 1u);
                }
            out[y * stride + x] = (unsigned char)(hits * 255 / 16);
        }
    return 1;
}

static const rmgui_font_provider_t GRID_FACE = {
    GRID_ASCENT, GRID_DESCENT, grid_advance, NULL, grid_box, grid_render};

static int build_provider(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    int i, height = 2 * dpx(CANVAS_PAD);

    if (panel(column, 24, "rmgui_font_init_provider (host 5x7 rasterizer)",
              &p, node) != 0)
        return -1;
    if (!font_p_live) {
        if (font_p == NULL && (font_p = calloc(1, sizeof *font_p)) == NULL) {
            note_diagnostic("the TEXT page's font P could not be allocated");
            return -1;
        }
        font_p_result = SHOW(rmgui_font_init_provider)(font_p, &GRID_FACE, NULL);
        font_p_live = font_p_result == 0;
    }
    if (!font_p_live)
        return readout((int)p, 1, "init_provider refused (%d)", font_p_result);
    for (i = 0; i < PROVIDER_LINES; ++i)
        height += rmgui_font_line_height(dpx(PROVIDER_PX[i]));
    if (add_canvas((int)p, CELL_PROVIDER, height, node) != 0)
        return -1;
    return readout((int)p, 1, "init = %d; line 1 measures %d px",
                   font_p_result,
                   rmgui_font_measure(font_p, PROVIDER_TEXT[0],
                                      strlen(PROVIDER_TEXT[0]),
                                      dpx(PROVIDER_PX[0]))) != 0 ||
                   readout((int)p, 1, "covers q %d, \xc3\xa9 %d (no grid)",
                           rmgui_font_covers(font_p, 'q', body_px()),
                           rmgui_font_covers(font_p, 0xE9u, body_px())) != 0
               ? -1
               : 0;
}

static int build_text_roles(int column, rmgui_layout_node_t *node,
                            rmgui_style_resolved_t *rs)
{
    size_t p = 0;
    int t, height = 2 * dpx(CANVAS_PAD);
    if (panel(column, 22, "text roles (rmgui_style_text_t)", &p, node) != 0)
        return -1;
    for (t = 0; t < (int)RMGUI_STYLE_TEXT_COUNT; ++t) {
        role_probe = g.style;
        role_probe.button.text_style = (int16_t)t;
        if (SHOW(rmgui_style_resolve)(&role_probe, RMGUI_STYLE_CLASS_BUTTON,
                                      RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                                      g.scale_percent, rs) != 0) {
            role_px[t] = 0;
            if (readout((int)p, 1, "role %d: resolve refused", t) != 0)
                return -1;
            continue;
        }
        role_px[t] = rs->font_px;
        height += rmgui_font_line_height(rs->font_px);
        if (readout((int)p, 1, "%s: %d %+d = %d px",
                    named(STYLE_TEXT_NAMES, NAMES_COUNT(STYLE_TEXT_NAMES),
                          (int)rs->text_style),
                    body_px(), rs->font_px - body_px(), rs->font_px) != 0)
            return -1;
    }
    return add_canvas((int)p, CELL_TEXT_ROLES, height, node);
}

/* Both breakers over PARAGRAPH at FLOW_W; 1 when they broke it identically.
 * flow_lines keeps the prefix breaker's lines, which the canvas draws. */
static int break_paragraph(void)
{
    size_t length = sizeof PARAGRAPH - 1u, a = 0, b = 0;
    int identical = 1;
    char scratch[sizeof PARAGRAPH];

    flow_count = 0;
    while (b < length && flow_count < MAX_FLOW_LINES) {
        rmgui_text_line_t plain, prefix;
        if (SHOW(rmgui_text_flow_line)(PARAGRAPH, length, a, body_px(),
                                       dpx(FLOW_W), rmgui_font_measure_layout,
                                       font_b, scratch, sizeof scratch, &plain) != 0 ||
            SHOW(rmgui_text_flow_line_prefix)(
                PARAGRAPH, length, b, body_px(), dpx(FLOW_W),
                rmgui_font_measure_layout, rmgui_font_measure_prefix, font_b,
                NULL, 0, &prefix) != 0)
            return 0;
        identical = identical && a == b && plain.end == prefix.end &&
                    plain.next == prefix.next && plain.width == prefix.width;
        flow_offsets[flow_count] = b;
        flow_lines[flow_count++] = prefix;
        if (prefix.next <= b || plain.next <= a)
            return 0;
        a = plain.next;
        b = prefix.next;
    }
    return identical && b >= length;
}

static int build_flow(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    int i, identical, w = 0, h = 0, measured;

    if (panel(column, 30, "rmgui_text_flow_line / _prefix", &p, node) != 0)
        return -1;
    identical = break_paragraph();
    if (readout((int)p, 1, "%zu bytes; caller scratch for fallback",
                sizeof PARAGRAPH - 1u) != 0 ||
        readout((int)p, 1, "at %d px wide: %d lines, identical=%d", dpx(FLOW_W),
                flow_count, identical) != 0)
        return -1;
    for (i = 0; i < flow_count; ++i)
        if (readout((int)p, 1, "[%3zu,%3zu) w %3d", flow_offsets[i],
                    flow_lines[i].end, flow_lines[i].width) != 0)
            return -1;
    if (add_canvas((int)p, CELL_FLOW,
                   flow_count * rmgui_font_line_height(body_px()) +
                       2 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    measured = SHOW(rmgui_font_measure_layout)(font_b, PARAGRAPH,
                                               body_px(), dpx(FLOW_W), &w, &h);
    return readout((int)p, 1, "measure_layout = %d: wrapped at %d: %dx%d",
                   measured, dpx(FLOW_W), w, h);
}

static int build_paragraph(int column, rmgui_layout_node_t *node)
{
    size_t p = 0;
    if (panel(column, 31, "rmgui_paint_paragraph (kernel flow, sheet face)",
              &p, node) != 0)
        return -1;
    node_init(node, node_id(TAG_EXHIBIT, CELL_PARAGRAPH), RMGUI_LAYOUT_NODE_KIND_TEXT);
    node->text = PARAGRAPH;
    node->font_px = body_px();
    node->overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    node->min_w = 0;
    node->max_bound = RMGUI_LAYOUT_BOUND_W;
    node->max_w = dpx(FLOW_W);
    return exhibit_node(node, (int)p, CELL_PARAGRAPH, NULL);
}

/* ------------------------------------------------------ animated label */

static rmgui_color_t ink_color(ink_role_t ink)
{
    switch (ink) {
    case INK_ACCENT:
        return g.style.colors.accent;
    case INK_FOCUS:
        return g.style.colors.focus;
    case INK_MUTED:
        return g.style.colors.text_muted;
    case INK_TEXT:
    default:
        return g.style.colors.text;
    }
}

/* `c` as the label the library paints, its runs written to runs[]. */
static rmgui_label_text_t chat_label(const chat_t *c, rmgui_label_run_t runs[LABEL_RUNS_CAP])
{
    rmgui_label_text_t label;
    unsigned i;

    for (i = 0; i < c->runs; ++i) {
        runs[i].length = c->run_length[i];
        runs[i].color = ink_color(c->run_ink[i]);
    }
    label.text = c->text;
    label.length = c->length;
    label.runs = runs;
    label.run_count = c->runs;
    label.color = g.style.colors.text;
    return label;
}

/* Append `piece` as one run; 0, or -1 (c unchanged) when it does not fit. */
static int chat_append(chat_t *c, const piece_t *piece)
{
    size_t length = strlen(piece->text);

    if (c->length + length > LABEL_CAP || c->runs == LABEL_RUNS_CAP)
        return -1;
    memcpy(c->text + c->length, piece->text, length + 1u);
    c->length += (uint32_t)length;
    c->run_length[c->runs] = (uint32_t)length;
    c->run_ink[c->runs++] = piece->ink;
    return 0;
}

/* The next message appended to the line (or replacing it when it would
 * not fit), recorded in both labels' glyph motion. */
static void post_message(void)
{
    static chat_t next;
    const piece_t *message = MESSAGES[label_posts % MESSAGE_COUNT];
    rmgui_label_run_t before_runs[LABEL_RUNS_CAP], after_runs[LABEL_RUNS_CAP];
    rmgui_label_text_t before, after;
    unsigned i;

    next = chat;
    for (i = 0; i < MESSAGE_PIECES; ++i)
        if (chat_append(&next, &message[i]) != 0)
            break;
    if (i < MESSAGE_PIECES) {
        memset(&next, 0, sizeof next);
        for (i = 0; i < MESSAGE_PIECES; ++i)
            (void)chat_append(&next, &message[i]);
    }
    before = chat_label(&chat, before_runs);
    after = chat_label(&next, after_runs);
    label_noted = SHOW(rmgui_label_glyphs_note)(&label_land, &before, &after);
    if (label_noted == 0)
        label_noted = rmgui_label_glyphs_note(&label_wipe, &before, &after);
    chat = next;
    ++label_posts;
    g.structure_dirty = 1;
    emit_value("change", "label=%u bytes runs=%u", (unsigned)chat.length, chat.runs);
}

static int build_label(int column, rmgui_layout_node_t *node,
                       rmgui_style_resolved_t *rs)
{
    size_t p = 0;
    int moving;

    if (chat.length == 0)
        (void)chat_append(&chat, &SEED);
    if (panel(column, 13, "rmgui_label_glyphs_* (animated label)", &p, node) != 0 ||
        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return -1;
    node_init(node, node_id(TAG_EXHIBIT, CELL_LABEL_POST), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = SHOW(rmgui_button_measure)(&g.font, rs, POST_LABEL, 0).w;
    node->preferred_h = dpx(TOGGLE_H);
    node->focusable = 1;
    if (exhibit_node(node, (int)p, CELL_LABEL_POST, NULL) != 0 ||
        add_canvas((int)p, CELL_LABEL,
                   2 * LABEL_ROWS * rmgui_font_line_height(body_px()) + 3 * dpx(CANVAS_PAD), node) != 0)
        return -1;
    moving = SHOW(rmgui_label_glyphs_is_moving)(&label_land);
    if (readout((int)p, 1, "posts %u: %u bytes in %u runs, note = %d", label_posts,
                (unsigned)chat.length, chat.runs, label_noted) != 0)
        return -1;
    return readout((int)p, 1, "LAND (top) %u/%d moving=%d, WIPE %u/%d moving=%d",
                   (unsigned)label_land.count, RMGUI_FIELD_GLYPHS_CAP, moving,
                   (unsigned)label_wipe.count, RMGUI_FIELD_GLYPHS_CAP,
                   rmgui_label_glyphs_is_moving(&label_wipe));
}

/* Below this logical width three columns would ellipsize their readouts:
 * the panels stack into one column inside a scrolling viewport instead
 * (#8). Above it the page lays out as it always did. */
#define STACK_BELOW 1140

/* The viewport's scroll handle, re-declared by every build. */
static uint32_t text_viewport;

static int build_text(int parent)
{
    rmgui_layout_node_t node;
    rmgui_style_resolved_t rs;
    rmgui_scroll_t scroll;
    rmgui_layout_node_kind_t columns =
        g.fb.width * 100 < STACK_BELOW * g.scale_percent
            ? RMGUI_LAYOUT_NODE_KIND_VBOX
            : RMGUI_LAYOUT_NODE_KIND_HBOX;
    int side_by_side = columns == RMGUI_LAYOUT_NODE_KIND_HBOX;
    size_t viewport_index = 0, row = 0, a = 0, b = 0, c = 0;

    if (font_b_enter() != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    /* The page scrolls rather than clip its exhibits at a small size. */
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll,
                                    &text_viewport) != 0)
        return -1;
    node.scroll = text_viewport;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&node, parent, CELL_VIEWPORT, &viewport_index) != 0 ||
        add_box((int)viewport_index, columns, 0, dpx(MARGIN), 0, &row, &node) != 0)
        return -1;
    if (add_box((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, 1, dpx(ROW_GAP),
                side_by_side, &a, &node) != 0 ||
        build_font_b((int)a, &node) != 0 || build_sizes((int)a, &node) != 0 ||
        build_fit((int)a, &node) != 0 || build_label((int)a, &node, &rs) != 0)
        return -1;
    if (add_box((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, 2, dpx(ROW_GAP),
                side_by_side, &b, &node) != 0 ||
        build_prefix((int)b, &node) != 0 || build_dropped((int)b, &node) != 0 ||
        build_images((int)b, &node) != 0 ||
        build_text_roles((int)b, &node, &rs) != 0)
        return -1;
    if (add_box((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, 3, dpx(ROW_GAP),
                side_by_side, &c, &node) != 0 ||
        build_flow((int)c, &node) != 0 || build_paragraph((int)c, &node) != 0 ||
        build_glyph((int)c, &node) != 0)
        return -1;
    return 0;
}

/* ------------------------------------------------------------------ paint */

static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(r, clip), color);
}

static void draw_b(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y, const char *text,
                   size_t length, int font_px, rmgui_color_t color)
{
    ((void)SHOW(rmgui_font_draw), showcase_rmgui_font_draw)(font_b, target, prepare, clip, x, y, text, length, font_px,
                          color);
}

static void paint_sizes(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int i;
    for (i = 0; i < SAMPLE_SIZES; ++i) {
        draw_b(target, prepare, clip, x, y, SAMPLE_TEXT, sizeof SAMPLE_TEXT - 1u, dpx(SAMPLE_PX[i]),
               g.style.colors.text);
        y += size_lh[i];
        fill(target, prepare, (rmgui_rect_t){x, y, size_w[i], dpx(BAR_H)}, clip, g.style.colors.focus);
        y += dpx(BAR_H) + dpx(CANVAS_PAD);
    }
}

static void paint_fit(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int h = rmgui_font_line_height(body_px());
    rmgui_rect_t box = {x, y - dpx(2), dpx(FIT_W), h + 2 * dpx(2)};
    showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(box, clip), g.style.colors.border);
    draw_b(target, prepare, clip, x, y, FIT_TEXT, fit_bytes, body_px(), g.style.colors.text);
    /* The cut, then what fit() left out, past the box. */
    fill(target, prepare, (rmgui_rect_t){x + fit_w, y - dpx(2), 1, h + 2 * dpx(2)}, clip,
         g.style.colors.focus);
    draw_b(target, prepare, clip, x + dpx(FIT_W) + dpx(CANVAS_PAD), y, FIT_TEXT + fit_bytes,
           sizeof FIT_TEXT - 1u - fit_bytes, body_px(),
           g.style.colors.text_muted);
}

static void paint_prefix(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int i, h = rmgui_font_line_height(body_px());
    draw_b(target, prepare, clip, x, y, PREFIX_TEXT, sizeof PREFIX_TEXT - 1u, body_px(),
           g.style.colors.text);
    for (i = 0; i < tick_count; ++i)
        fill(target, prepare, (rmgui_rect_t){x + tick_x[i], y + h, 1, dpx(TICK_H)}, clip,
             g.style.colors.focus);
}

static void paint_dropped(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    char line[64];
    uint64_t before = SHOW(rmgui_font_dropped_glyphs)(font_b), after;
    draw_b(target, prepare, clip, x, y, MISSING_TEXT, sizeof MISSING_TEXT - 1u, body_px(),
           g.style.colors.text);
    after = rmgui_font_dropped_glyphs(font_b);
    (void)snprintf(line, sizeof line, "dropped glyphs: %llu -> %llu",
                   (unsigned long long)before, (unsigned long long)after);
    draw_b(target, prepare, clip, x, y + rmgui_font_line_height(body_px()), line,
           strlen(line), body_px(), g.style.colors.text_muted);
}

/* The same text twice: with the images the host registered, then as the
 * face's own glyphs. The registration lives only for the first draw. */
static void paint_images(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int h = rmgui_font_line_height(body_px());
    SHOW(rmgui_font_set_images)(font_b, demo_images, NULL);
    draw_b(target, prepare, clip, x, y, IMAGES_TEXT, sizeof IMAGES_TEXT - 1u, body_px(),
           g.style.colors.text);
    rmgui_font_set_images(font_b, NULL, NULL);
    draw_b(target, prepare, clip, x, y + h, IMAGES_TEXT, sizeof IMAGES_TEXT - 1u, body_px(),
           g.style.colors.text_muted);
}

static void paint_provider(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int i;
    for (i = 0; i < PROVIDER_LINES; ++i) {
        int px = dpx(PROVIDER_PX[i]);
        showcase_rmgui_font_draw(font_p, target, prepare, clip, x, y, PROVIDER_TEXT[i],
                                 strlen(PROVIDER_TEXT[i]), px, g.style.colors.text);
        y += rmgui_font_line_height(px);
    }
}

static void paint_flow(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int i, h = rmgui_font_line_height(body_px());
    /* The width both breakers were given. */
    fill(target, prepare, (rmgui_rect_t){x + dpx(FLOW_W), y, 1, flow_count * h}, clip,
         g.style.colors.focus);
    for (i = 0; i < flow_count; ++i, y += h)
        draw_b(target, prepare, clip, x, y, PARAGRAPH + flow_offsets[i],
               flow_lines[i].end - flow_offsets[i], body_px(),
               g.style.colors.text);
}

static void paint_text_roles(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    static const char *const SAMPLES[RMGUI_STYLE_TEXT_COUNT] = {
        "Body text", "Heading text", "Control text"};
    int t;
    for (t = 0; t < (int)RMGUI_STYLE_TEXT_COUNT; ++t) {
        if (role_px[t] <= 0)
            continue;
        draw_b(target, prepare, clip, x, y, SAMPLES[t], strlen(SAMPLES[t]), role_px[t],
               g.style.colors.text);
        y += rmgui_font_line_height(role_px[t]);
    }
}

/* The glyph's coverage magnified, each run of equal pixels one fill of the
 * text colour at that coverage, inside a frame. */
static void paint_glyph(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y)
{
    int zoom = dpx(GLYPH_ZOOM);
    rmgui_rect_t frame = {x - 1, y - 1, glyph_w * zoom + 2, glyph_h * zoom + 2};
    if (!glyph_drawn)
        return;
    showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(frame, clip),
                             g.style.colors.border);
    for (int j = 0; j < glyph_h; ++j) {
        const unsigned char *row = glyph_coverage + (size_t)j * (size_t)glyph_w;
        for (int i = 0; i < glyph_w;) {
            int run = 1;
            while (i + run < glyph_w && row[i + run] == row[i])
                ++run;
            if (row[i] != 0) {
                rmgui_color_t ink = g.style.colors.text;
                ink.a = (uint8_t)(ink.a * row[i] / 255);
                fill(target, prepare, (rmgui_rect_t){x + i * zoom, y + j * zoom,
                                                     run * zoom, zoom},
                     clip, ink);
            }
            i += run;
        }
    }
}

/* The label canvas `rect` split into the LAND half (top) and the WIPE half,
 * each LABEL_ROWS lines tall and as wide as the canvas's inner width. */
static void label_halves(rmgui_rect_t rect, rmgui_rect_t *land, rmgui_rect_t *wipe)
{
    int pad = dpx(CANVAS_PAD);
    int h = LABEL_ROWS * rmgui_font_line_height(body_px());

    *land = (rmgui_rect_t){rect.x + pad, rect.y + pad, rect.w - 2 * pad, h};
    *wipe = (rmgui_rect_t){rect.x + pad, rect.y + 2 * pad + h, rect.w - 2 * pad, h};
}

/* The line twice, wrapped at the halves' width: through the LAND record in
 * the top half and the WIPE record in the bottom half. */
static void paint_label(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_label_run_t runs[LABEL_RUNS_CAP];
    rmgui_label_text_t label = chat_label(&chat, runs);
    rmgui_rect_t land, wipe;

    label_halves(rect, &land, &wipe);
    fill(target, prepare, (rmgui_rect_t){rect.x + 1, wipe.y - dpx(CANVAS_PAD) / 2 - 1, rect.w - 2, 1}, clip,
         g.style.colors.border);
    ((void)SHOW(rmgui_label_glyphs_paint), showcase_rmgui_label_glyphs_paint)(target, prepare, &g.font, land, clip, body_px(), land.w, &label,
                                   &label_land, RMGUI_FIELD_GLYPHS_LAND);
    showcase_rmgui_label_glyphs_paint(target, prepare, &g.font, wipe, clip, body_px(), wipe.w, &label, &label_wipe,
                             RMGUI_FIELD_GLYPHS_WIPE);
}

static void paint_text(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                       int cell)
{
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    int x = node->rect.x + dpx(CANVAS_PAD), y = node->rect.y + dpx(CANVAS_PAD);

    (void)index;
    if (cell == CELL_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, text_viewport),
                             node->clip, &g.style);
        return;
    }
    if (cell == CELL_PARAGRAPH) {
        /* The kernel measured and flowed this node with the sheet's font;
         * its painter replays that flow. */
        ((void)SHOW(rmgui_paint_paragraph), showcase_rmgui_paint_paragraph)(target, prepare, &g.font, node, PARAGRAPH,
                                    body_px(), g.style.colors.text);
        return;
    }
    if (cell == CELL_LABEL_POST) {
        rmgui_style_resolved_t rs;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, post_button.states, &rs) == 0)
            ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip, POST_LABEL);
        return;
    }
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1)
        showcase_rmgui_draw_rect(target, prepare, clip, g.style.colors.border);
    if (cell == CELL_LABEL) {
        paint_label(target, prepare, node->rect, clip);
        return;
    }
    if (!font_b_live)
        return;
    switch (cell) {
    case CELL_SIZES:
        paint_sizes(target, prepare, clip, x, y);
        break;
    case CELL_FIT:
        paint_fit(target, prepare, clip, x, y);
        break;
    case CELL_PREFIX:
        paint_prefix(target, prepare, clip, x, y);
        break;
    case CELL_DROPPED:
        paint_dropped(target, prepare, clip, x, y);
        break;
    case CELL_IMAGES:
        paint_images(target, prepare, clip, x, y);
        break;
    case CELL_FLOW:
        paint_flow(target, prepare, clip, x, y);
        break;
    case CELL_TEXT_ROLES:
        paint_text_roles(target, prepare, clip, x, y);
        break;
    case CELL_GLYPH:
        paint_glyph(target, prepare, clip, x, y);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------ input, clock */

static int event_text(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (in->kind == RMGUI_INPUT_KIND_WHEEL) {
        r = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, text_viewport), in);
        note_result("text-viewport", r);
        return r.consumed;
    }
    if (cell != CELL_LABEL_POST)
        return 0;
    r = SHOW(rmgui_button_input)(&post_button, node_rect(index), in);
    note_result("text-label", r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        post_message();
    return r.consumed;
}

/* The Post button, and the two label halves (not clickable: their rects
 * are what the receipt names). */
static int hotspots_text(void)
{
    size_t index = 0;
    rmgui_rect_t land, wipe;

    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_LABEL_POST), &index) != 0)
        return 0;
    if (push_hotspot("text-label", POST_LABEL, g.page, node_rect(index)) != 0)
        return -1;
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_LABEL), &index) != 0)
        return 0;
    label_halves(node_rect(index), &land, &wipe);
    if (push_hotspot("text-label-land", "LAND", g.page, land) != 0)
        return -1;
    return push_hotspot("text-label-wipe", "WIPE", g.page, wipe);
}

/* The labels' glyph motion follows the clock; the readout names the edits
 * still animating, so the tree is rebuilt when an edit retires. */
static unsigned advance_text(uint16_t dt_ms)
{
    unsigned before = (unsigned)label_land.count + label_wipe.count;

    (void)SHOW(rmgui_label_glyphs_step)(&label_land, dt_ms);
    (void)rmgui_label_glyphs_step(&label_wipe, dt_ms);
    if ((unsigned)label_land.count + label_wipe.count != before)
        g.structure_dirty = 1;
    return rmgui_label_glyphs_is_moving(&label_land) || rmgui_label_glyphs_is_moving(&label_wipe)
               ? 1u
               : 0u;
}

static const page_hooks_t METRICS_TOPIC = {
    build_text, paint_text, event_text, hotspots_text, leave_text,
    advance_text, NULL, NULL};

/* ------------------------------------------------------------ FACES view */

static int build_faces(int parent)
{
    rmgui_layout_node_t node;
    size_t column = 0;
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_VBOX, 4, dpx(ROW_GAP), 0,
                &column, &node) != 0)
        return -1;
    return build_provider((int)column, &node);
}

static void paint_faces(rmgui_target_t *target, int prepare, size_t index,
                        const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);

    (void)index;
    if (cell != CELL_PROVIDER)
        return;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1)
        showcase_rmgui_draw_rect(target, prepare, clip, g.style.colors.border);
    if (font_p_live)
        paint_provider(target, prepare, clip, node->rect.x + dpx(CANVAS_PAD),
                       node->rect.y + dpx(CANVAS_PAD));
}

static void leave_faces(void)
{
    if (font_p_live)
        rmgui_font_fini(font_p);
    font_p_live = 0;
    free(font_p);
    font_p = NULL;
}

static const page_hooks_t FACES_TOPIC = {
    build_faces, paint_faces, NULL, NULL, leave_faces, NULL, NULL, NULL};

enum { TEXT_METRICS, TEXT_DOCUMENT, TEXT_FACES, TEXT_VIEW_COUNT };
static const char *const TEXT_VIEW_LABELS[TEXT_VIEW_COUNT] = {
    "METRICS", "DOCUMENT", "FACES"};
static topic_views_t text_views = {
    .labels = TEXT_VIEW_LABELS, .count = TEXT_VIEW_COUNT, .tag = TAG_TEXT_VIEWS};

static const page_hooks_t *text_topic(void)
{
    switch (text_views.selected) {
    case TEXT_DOCUMENT:
        return &DOCUMENT_TOPIC;
    case TEXT_FACES:
        return &FACES_TOPIC;
    default:
        return &METRICS_TOPIC;
    }
}

static int build_text_page(int parent)
{
    if (topic_views_build(&text_views, parent) != 0)
        return -1;
    return text_topic()->build(parent);
}

static void paint_text_page(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                            int cell)
{
    if (cell >= TOPIC_VIEW_CELL_BASE) {
        topic_views_paint(target, prepare, &text_views, node, cell);
        return;
    }
    text_topic()->paint(target, prepare, index, node, cell);
}

static int event_text_page(size_t index, int cell, const rmgui_input_t *in)
{
    const page_hooks_t *topic = text_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE)
        return topic_views_event(&text_views, cell, in, topic);
    return topic->event != NULL ? topic->event(index, cell, in) : 0;
}

static int hotspots_text_page(void)
{
    const page_hooks_t *topic = text_topic();
    if (topic_views_hotspots(&text_views) != 0)
        return -1;
    return topic->hotspots != NULL ? topic->hotspots() : 0;
}

static void leave_text_page(void)
{
    const page_hooks_t *topic = text_topic();
    if (topic->leave != NULL)
        topic->leave();
    topic_views_reset(&text_views, 0);
}

static unsigned advance_text_page(uint16_t dt_ms)
{
    const page_hooks_t *topic = text_topic();
    return topic->advance != NULL ? topic->advance(dt_ms) : 0u;
}

static int context_text_page(int x, int y)
{
    const page_hooks_t *topic = text_topic();
    return topic->context != NULL ? topic->context(x, y) : 0;
}

static int command_text_page(int command)
{
    const page_hooks_t *topic = text_topic();
    return topic->command != NULL ? topic->command(command) : 0;
}

/* The selected TEXT view; selection survives device-scale rebuilds. */
const char *text_view_label(void)
{
    return TEXT_VIEW_LABELS[text_views.selected];
}

/* Reset TEXT's view for a new top-level navigation. */
void text_view_reset(void)
{
    topic_views_reset(&text_views, 1);
}

const page_hooks_t TEXT_PAGE = {
    build_text_page, paint_text_page, event_text_page, hotspots_text_page,
    leave_text_page, advance_text_page, context_text_page, command_text_page};
