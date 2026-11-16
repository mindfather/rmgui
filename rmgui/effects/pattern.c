/*
 * pattern.c — the tileable pattern renderers of pattern.h.
 *
 * Each piece class is rasterized into its own channel of the tile, so a
 * pixel's byte for class k is the coverage (0..255) the pieces of that class
 * have of it. Overlapping outlines of a piece are united on the sample grid
 * before coverage is resolved. A resolve pass then replaces every pixel by
 * the premultiplied mix of the class colours weighted by those coverages,
 * the background taking what no class covers. A piece is therefore never
 * composited over another: a whole piece is exactly its own colour at its
 * own alpha and an edge pixel is an area weighted mix, with no transparent
 * seam where two pieces meet.
 */
#include "pattern.h"

#include <stdint.h>
#include <string.h>

#include "draw.h"
#include "draw_math.h"

/* Piece geometry is held in 1/256 px (the resolution of the AA primitives);
 * a Q16 position is that value shifted left by 8. */
#define FX_PER_PX 256
#define FX_TO_Q16 8
/* round(65536 * sqrt(2) / 4) and round(65536 * sqrt(2)). */
#define SQRT2_QUARTER_Q16 23170
#define SQRT2_Q16 92682

/* Piece classes: the channel a class accumulates coverage in. */
#define CLASS_STAR 0
#define CLASS_CROSS 1
#define CLASS_FIELD 2
#define CLASS_LINE 0

static int tile_fits(const rmgui_fb_t *tile, int period)
{
    return tile != NULL && tile->pixels != NULL && tile->width > 0 && tile->height > 0 &&
           tile->width % period == 0 && tile->height % period == 0;
}

static void tile_clear(rmgui_fb_t *tile)
{
    memset(tile->pixels, 0,
           (size_t)tile->width * (size_t)tile->height * RMGUI_FB_BYTES_PER_PIXEL);
}

/* The premultiplied bytes of a straight colour: round(c * a / 255). */
static void premultiply(rmgui_color_t c, uint8_t out[4])
{
    out[0] = (uint8_t)((c.r * c.a + 127) / 255);
    out[1] = (uint8_t)((c.g * c.a + 127) / 255);
    out[2] = (uint8_t)((c.b * c.a + 127) / 255);
    out[3] = c.a;
}

/* The ADD colour that adds a primitive's coverage to channel `cls`. */
static rmgui_color_t class_colour(int cls)
{
    rmgui_color_t c = {0, 0, 0, 255};
    if (cls == CLASS_STAR)
        c.r = 255;
    else if (cls == CLASS_CROSS)
        c.g = 255;
    else if (cls == CLASS_FIELD)
        c.b = 255;
    return c;
}

static rmgui_draw_point_t fx_point(int64_t x_fx, int64_t y_fx)
{
    rmgui_draw_point_t p = {(int32_t)(x_fx * ((int64_t)1 << FX_TO_Q16)),
                            (int32_t)(y_fx * ((int64_t)1 << FX_TO_Q16))};
    return p;
}

static void cover_polygon(rmgui_fb_t *tile, int64_t (*xy_fx)[2], int count, int cls)
{
    rmgui_draw_point_t pts[5];
    rmgui_rect_t clip = {0, 0, tile->width, tile->height};
    for (int i = 0; i < count; ++i)
        pts[i] = fx_point(xy_fx[i][0], xy_fx[i][1]);
    rmgui_draw_aa_polygon(tile, clip, pts, count, class_colour(cls), RMGUI_DRAW_MODE_ADD);
}

/*
 * Replaces each pixel of the tile by the premultiplied mix of palette[0 ..
 * classes-1], weighted by the pixel's first `classes` bytes, and of
 * palette[classes] (the background), weighted by what remains of 255. Pieces
 * whose coverages add past 255 share the pixel in proportion instead.
 */
static void resolve(rmgui_fb_t *tile, uint8_t (*palette)[4], int classes)
{
    size_t pixels = (size_t)tile->width * (size_t)tile->height;
    for (size_t n = 0; n < pixels; ++n) {
        uint8_t *px = tile->pixels + n * RMGUI_FB_BYTES_PER_PIXEL;
        unsigned weight[3], sum = 0;
        for (int k = 0; k < classes; ++k) {
            weight[k] = px[k];
            sum += px[k];
        }
        unsigned divisor = sum > 255 ? sum : 255;
        unsigned background = sum > 255 ? 0 : 255 - sum;
        for (int ch = 0; ch < 4; ++ch) {
            unsigned acc = background * palette[classes][ch];
            for (int k = 0; k < classes; ++k)
                acc += weight[k] * palette[k][ch];
            px[ch] = (uint8_t)((acc + divisor / 2) / divisor);
        }
    }
}

/* ------------------------------------------------------------- zellige */

/*
 * The inset piece outlines of one cell, in 1/256 px from a star centre or a
 * cross centre. With P the cell period, q = P * sqrt(2) / 4 (half the side
 * of a star's square), m = P / 2 - q and d = half the grout:
 *   h   half side of a star's square after the inset (q - d);
 *   rp  centre-to-tip distance of the star's turned square, and of a cross
 *       arm (P / 2 less d * sqrt(2));
 *   e   half the side of the cross's centre square, and half an arm's
 *       width (m - d);
 *   a0  the distance of an arm's base from the cross centre (m + d);
 *   a1  the distance at which an arm's sides end and its point begins
 *       (rp - e).
 */
typedef struct {
    int64_t h, rp, e, a0, a1;
} zellige_geometry_t;

static zellige_geometry_t zellige_geometry(int cell_px, int grout_px)
{
    int64_t half_cell = (int64_t)cell_px * (FX_PER_PX / 2);
    int64_t q = ((int64_t)cell_px * FX_PER_PX * SQRT2_QUARTER_Q16 + 32768) >> 16;
    int64_t m = half_cell - q;
    int64_t d = (int64_t)grout_px * (FX_PER_PX / 2);
    int64_t d_diagonal = (d * SQRT2_Q16 + 32768) >> 16;
    zellige_geometry_t g;
    g.h = q - d;
    g.rp = half_cell - d_diagonal;
    g.e = m - d;
    g.a0 = m + d;
    g.a1 = g.rp - g.e;
    return g;
}

static void draw_star(rmgui_fb_t *tile, int64_t cx, int64_t cy, const zellige_geometry_t *g)
{
    int64_t diamond[4][2] = {
        {cx + g->rp, cy}, {cx, cy + g->rp}, {cx - g->rp, cy}, {cx, cy - g->rp}};
    cover_polygon_t polygon = {NULL, (const int64_t (*)[2])diamond, 4, 1};
    int first, end;
    if (!clip_span(floor_div(cy - g->rp, FX_PER_PX),
                   ceil_div(cy + g->rp, FX_PER_PX), tile->height, &first, &end))
        return;

    cover_row_t row;
    cover_spans_t square;
    cover_spans_clear(&row.out);
    int64_t columns = (int64_t)tile->width * COVER_SUB;
    for (int y = first; y < end; ++y) {
        cover_polygon_spans(&row.in, &polygon, y, 0, columns);
        cover_box_spans(&square, cx - g->h, cx + g->h, cy - g->h, cy + g->h,
                        y, 0, columns);
        /* Both spans are centred on cx: their hull is their sample union,
         * including after clipping. No sample is counted twice. */
        cover_spans_hull(&row.in, &square);
        if (!cover_row_prepare(&row))
            continue;
        for (int64_t x = row.first; x < row.end;) {
            int samples;
            int64_t next = cover_run(&row, x, &samples);
            uint8_t coverage = (uint8_t)((255 * samples + COVER_FULL / 2) / COVER_FULL);
            uint8_t *px = tile->pixels + ((size_t)y * (size_t)tile->width + (size_t)x) *
                                        RMGUI_FB_BYTES_PER_PIXEL;
            /* grout_px >= 1 leaves more than one pixel between stars, so
             * distinct stars cannot contribute to the same pixel. */
            for (; x < next; ++x, px += RMGUI_FB_BYTES_PER_PIXEL)
                px[CLASS_STAR] = coverage;
        }
    }
}

static void draw_cross(rmgui_fb_t *tile, int64_t cx, int64_t cy, const zellige_geometry_t *g)
{
    static const int axis[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    int64_t centre[4][2] = {
        {cx - g->e, cy - g->e}, {cx + g->e, cy - g->e},
        {cx + g->e, cy + g->e}, {cx - g->e, cy + g->e}};
    cover_polygon(tile, centre, 4, CLASS_FIELD);
    for (int k = 0; k < 4; ++k) {
        /* An arm in (along, across) coordinates; across is along turned by
         * 90 degrees. */
        int64_t local[5][2] = {
            {g->a0, -g->e}, {g->a0, g->e}, {g->a1, g->e}, {g->rp, 0}, {g->a1, -g->e}};
        int64_t arm[5][2];
        for (int i = 0; i < 5; ++i) {
            arm[i][0] = cx + axis[k][0] * local[i][0] - axis[k][1] * local[i][1];
            arm[i][1] = cy + axis[k][1] * local[i][0] + axis[k][0] * local[i][1];
        }
        cover_polygon(tile, arm, 5, CLASS_CROSS);
    }
}

int rmgui_pattern_zellige(rmgui_fb_t *tile, int cell_px, int grout_px,
                          const rmgui_pattern_zellige_colors_t *colors)
{
    if (colors == NULL || cell_px < 1 || grout_px < 1 ||
        (int64_t)cell_px < 4 * (int64_t)grout_px || !tile_fits(tile, cell_px) ||
        (int64_t)tile->width + cell_px > INT32_MAX / 65536 ||
        (int64_t)tile->height + cell_px > INT32_MAX / 65536)
        return -1;

    uint8_t palette[4][4];
    premultiply(colors->star, palette[CLASS_STAR]);
    premultiply(colors->cross, palette[CLASS_CROSS]);
    premultiply(colors->field, palette[CLASS_FIELD]);
    premultiply(colors->grout, palette[3]);

    zellige_geometry_t g = zellige_geometry(cell_px, grout_px);
    tile_clear(tile);
    int cells_x = tile->width / cell_px, cells_y = tile->height / cell_px;
    int64_t period = (int64_t)cell_px * FX_PER_PX;
    for (int j = 0; j <= cells_y; ++j) {
        for (int i = 0; i <= cells_x; ++i) {
            draw_star(tile, i * period, j * period, &g);
            if (i < cells_x && j < cells_y)
                draw_cross(tile, i * period + period / 2, j * period + period / 2, &g);
        }
    }
    resolve(tile, palette, 3);
    return 0;
}

/* --------------------------------------------------------------- hatch */

int rmgui_pattern_hatch(rmgui_fb_t *tile, int spacing_px, int width_px, rmgui_color_t line,
                        rmgui_color_t field)
{
    if (spacing_px < 1 || width_px < 1 ||
        (int64_t)width_px * SQRT2_Q16 >= (int64_t)spacing_px * 65536 ||
        !tile_fits(tile, spacing_px) ||
        (int64_t)tile->width + tile->height + 2 * (int64_t)spacing_px +
            width_px + 1 > INT32_MAX / 65536)
        return -1;

    uint8_t palette[2][4];
    premultiply(line, palette[CLASS_LINE]);
    premultiply(field, palette[1]);

    tile_clear(tile);
    rmgui_rect_t clip = {0, 0, tile->width, tile->height};
    /* The line x - y = k * spacing, run past the tile at both ends so its
     * square ends fall outside. Lines beyond k = -h/s - 1 or w/s + 1 do not
     * reach the tile. */
    int64_t overrun = width_px + 1;
    for (int k = -(tile->height / spacing_px) - 1; k <= tile->width / spacing_px + 1; ++k) {
        int64_t x0 = (int64_t)k * spacing_px;
        rmgui_draw_point_t from = fx_point((x0 - overrun) * FX_PER_PX, -overrun * FX_PER_PX);
        rmgui_draw_point_t to = fx_point((x0 + tile->height + overrun) * FX_PER_PX,
                                         ((int64_t)tile->height + overrun) * FX_PER_PX);
        rmgui_draw_aa_line(tile, clip, from, to, (int32_t)((int64_t)width_px << 16),
                           RMGUI_DRAW_CAP_BUTT, class_colour(CLASS_LINE),
                           RMGUI_DRAW_MODE_ADD);
    }
    resolve(tile, palette, 1);
    return 0;
}
