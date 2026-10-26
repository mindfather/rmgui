#include "../gpu/target_native_geometry.h"
#include "draw_internal.h"
#include "draw_math.h"

/* Q16 int32 radii round to at most 2^23 in Q8. Squared radii are <= 2^46;
 * their products fit 93 bits. Two uint64 limbs keep boundary tests exact on
 * strict C11 platforms without floating-point or extended integer types.
 */
typedef struct {
    uint64_t high, low;
} ellipse_product_t;

/* Exact product for operands <= 2^46; the cross sum fits uint64_t. */
static ellipse_product_t ellipse_product(uint64_t a, uint64_t b)
{
    uint64_t low = (a & UINT32_MAX) * (b & UINT32_MAX);
    uint64_t cross = (a >> 32) * (b & UINT32_MAX) +
                     (a & UINT32_MAX) * (b >> 32);
    ellipse_product_t result;
    result.low = low + (cross << 32);
    result.high = (a >> 32) * (b >> 32) + (cross >> 32) +
                  (result.low < low);
    return result;
}

static int ellipse_less(ellipse_product_t a, ellipse_product_t b)
{
    return a.high < b.high || (a.high == b.high && a.low < b.low);
}

/* Largest integer h with h^2 * ry^2 < rx^2 * (ry^2 - dy^2).
 * Preconditions: 0 < rx <= 2^23, 0 <= dy^2 < ry^2 <= 2^46.
 */
static int64_t ellipse_half_width(int64_t rx, uint64_t ry_squared,
    uint64_t dy_squared)
{
    ellipse_product_t limit = ellipse_product((uint64_t)(rx * rx),
        ry_squared - dy_squared);
    int64_t low = 0, high = rx;
    while (high - low > 1) {
        int64_t middle = low + (high - low) / 2;
        if (ellipse_less(ellipse_product((uint64_t)(middle * middle),
                ry_squared), limit))
            low = middle;
        else
            high = middle;
    }
    return low;
}

static void ellipse_spans(cover_row_t *row, int64_t cx, int64_t cy,
    int64_t rx, int64_t ry, int64_t y, int64_t first, int64_t end)
{
    uint64_t ry_squared = (uint64_t)(ry * ry);
    cover_spans_clear(&row->in);
    cover_spans_clear(&row->out);
    for (int j = 0; j < COVER_SUB; ++j) {
        int64_t dy = cover_sample_y(y, j) - cy;
        if (dy <= -ry || dy >= ry)
            continue;
        int64_t half = ellipse_half_width(rx, ry_squared, (uint64_t)(dy * dy));
        cover_span_set(&row->in, j,
            ceil_div(cx - half - COVER_STEP / 2, COVER_STEP),
            floor_div(cx + half - COVER_STEP / 2, COVER_STEP) + 1, first, end);
    }
}

static void ellipse_paint_row(rmgui_fb_t *fb, int y, cover_row_t *row,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    if (!cover_row_prepare(row))
        return;
    const uint8_t rgba[4] = {color.r, color.g, color.b, 255};
    uint32_t opaque;
    memcpy(&opaque, rgba, sizeof opaque);
    uint8_t *line = fb->pixels + (size_t)y * (size_t)fb->width *
                    RMGUI_FB_BYTES_PER_PIXEL;
    for (int64_t x = row->first; x < row->end;) {
        int coverage;
        int64_t end = cover_run(row, x, &coverage);
        unsigned alpha = (color.a * (unsigned)coverage + COVER_FULL / 2) /
                         COVER_FULL;
        if (alpha != 0 && mode == RMGUI_DRAW_MODE_OVER) {
            blend_rect(fb, x, y, end, (int64_t)y + 1,
                color.r, color.g, color.b, (uint8_t)alpha);
        } else if (alpha != 0) {
            uint32_t source = premul_scale(opaque, alpha);
            for (uint8_t *pixel = line + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL;
                 x < end; ++x, pixel += RMGUI_FB_BYTES_PER_PIXEL) {
                uint32_t destination;
                memcpy(&destination, pixel, sizeof destination);
                destination = premul_add(destination, source);
                memcpy(pixel, &destination, sizeof destination);
            }
        }
        x = end;
    }
}

void rmgui_draw_aa_ellipse(rmgui_fb_t *fb, rmgui_rect_t clip,
    rmgui_draw_point_t centre, int32_t rx_q16, int32_t ry_q16,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    int64_t cx = cover_q8(centre.x_q16), cy = cover_q8(centre.y_q16);
    int64_t rx = cover_q8(rx_q16), ry = cover_q8(ry_q16);
    int first, end, top, bottom;
    if (fb == NULL || fb->pixels == NULL || color.a == 0 || rx <= 0 || ry <= 0 ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) ||
        !rmgui__clip_span(floor_div(cx - rx, COVER_Q8_ONE),
            floor_div(cx + rx, COVER_Q8_ONE) + 1,
            clip.x, clip.w, fb->width, &first, &end) ||
        !rmgui__clip_span(floor_div(cy - ry, COVER_Q8_ONE),
            floor_div(cy + ry, COVER_Q8_ONE) + 1,
            clip.y, clip.h, fb->height, &top, &bottom))
        return;
    for (int y = top; y < bottom; ++y) {
        cover_row_t row;
        ellipse_spans(&row, cx, cy, rx, ry, y,
            (int64_t)first * COVER_SUB, (int64_t)end * COVER_SUB);
        ellipse_paint_row(fb, y, &row, color, mode);
    }
}
