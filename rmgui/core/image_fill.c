#include "image_fill_internal.h"

#include "draw_math.h"
#include "../gpu/draw_target.h"
#include "../gpu/target_shade.h"

typedef struct {
    int64_t start, extent, period, origin;
    int source, count, tiled;
} rmgui__fill_axis_t;

static int rmgui__fill_valid(const rmgui_target_t *fb, const rmgui_fb_t *sheet,
                              rmgui_rect_t src, int scale)
{
    return fb != NULL && sheet != NULL &&
        sheet->pixels != NULL && sheet->width > 0 && sheet->height > 0 &&
        (fb->kind != RMGUI_TARGET_CPU || (fb->destination.cpu != NULL &&
         fb->destination.cpu != sheet && fb->destination.cpu->pixels != sheet->pixels)) &&
        scale >= 1 && scale <= 400 &&
        src.x >= 0 && src.y >= 0 && src.w > 0 && src.h > 0 &&
        (int64_t)src.x + src.w <= sheet->width &&
        (int64_t)src.y + src.h <= sheet->height;
}

static int64_t rmgui__fill_scaled(int count, int scale)
{
    int64_t n = ((int64_t)count * scale + 50) / 100;
    return n > 0 ? n : 1;
}

static int rmgui__fill_sample(rmgui__fill_axis_t axis, int position)
{
    int64_t i = (int64_t)position - (axis.tiled ? axis.origin : axis.start);
    if (axis.tiled) {
        i %= axis.period;
        if (i < 0)
            i += axis.period;
        return axis.source + (int)((uint64_t)i * (uint64_t)axis.count /
                                    (uint64_t)axis.period);
    }
    return axis.source + (axis.extent <= 1 ? 0 :
        (int)((i * (axis.count - 1) + (axis.extent - 1) / 2) /
              (axis.extent - 1)));
}

static void rmgui__fill_region(rmgui_target_t *fb, rmgui_rect_t clip,
                                const rmgui_fb_t *sheet,
                                rmgui__fill_axis_t ax, rmgui__fill_axis_t ay,
                                rmgui_color_t tint, const rmgui_color_t *low,
                                const rmgui_color_t *middle)
{
    int x0, x1, y0, y1;
    int64_t left = ax.start, top = ay.start;
    int64_t right = left + ax.extent, bottom = top + ay.extent;
    if (fb->destination.cpu->pixels == NULL ||
        ax.count <= 0 || ay.count <= 0 ||
        ax.extent <= 0 || ay.extent <= 0 || clip.w <= 0 || clip.h <= 0 ||
        (tint.a == 0 && (low == NULL || low->a == 0) && (middle == NULL || middle->a == 0)))
        return;
    if (left < clip.x) left = clip.x;
    if (top < clip.y) top = clip.y;
    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
    if (bottom > (int64_t)clip.y + clip.h) bottom = (int64_t)clip.y + clip.h;
    if (!clip_span(left, right, fb->width, &x0, &x1) ||
        !clip_span(top, bottom, fb->height, &y0, &y1))
        return;
    for (int y = y0; y < y1; ++y) {
        int sy = rmgui__fill_sample(ay, y);
        for (int x = x0; x < x1; ++x) {
            rmgui_color_t color;
            int sx = rmgui__fill_sample(ax, x);
            const uint8_t *s = sheet->pixels +
                ((size_t)sy * (size_t)sheet->width + (size_t)sx) * 4;
            if (middle != NULL) {
                unsigned v = ((unsigned)s[0] * 54 + (unsigned)s[1] * 183 +
                              (unsigned)s[2] * 19) / 256;
                const rmgui_color_t *a = v <= 128 ? low : middle;
                const rmgui_color_t *b = v <= 128 ? middle : &tint;
                unsigned n = v <= 128 ? v : v - 128, dnom = v <= 128 ? 128 : 127;
                color = (rmgui_color_t){
                    (a->r * (dnom - n) + b->r * n + dnom / 2) / dnom,
                    (a->g * (dnom - n) + b->g * n + dnom / 2) / dnom,
                    (a->b * (dnom - n) + b->b * n + dnom / 2) / dnom,
                    divide_255((unsigned)s[3] *
                        ((a->a * (dnom - n) + b->a * n + dnom / 2) / dnom))};
            } else if (low != NULL) {
                unsigned v = ((unsigned)s[0] * 54 + (unsigned)s[1] * 183 +
                              (unsigned)s[2] * 19) / 256;
                color = (rmgui_color_t){
                    divide_255(low->r * (255 - v) + tint.r * v),
                    divide_255(low->g * (255 - v) + tint.g * v),
                    divide_255(low->b * (255 - v) + tint.b * v),
                    divide_255((unsigned)s[3] *
                        divide_255(low->a * (255 - v) + tint.a * v))};
            } else {
                color = (rmgui_color_t){
                    divide_255((unsigned)s[0] * tint.r),
                    divide_255((unsigned)s[1] * tint.g),
                    divide_255((unsigned)s[2] * tint.b),
                    divide_255((unsigned)s[3] * tint.a)};
            }
            uint8_t *d = fb->destination.cpu->pixels +
                ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            blend_over(d, color.r, color.g, color.b, color.a);
        }
    }
}

static void rmgui__fill_borders(int extent, int near, int far, int scale,
                                 int64_t *a, int64_t *b)
{
    *a = ((int64_t)near * scale + 50) / 100;
    *b = ((int64_t)far * scale + 50) / 100;
    if (*a + *b > extent) {
        /* Valid inset sums are at most INT_MAX; the unsigned product fits
         * 64 bits even when a scaled border exceeds signed 32-bit range. */
        *a = (int64_t)((uint64_t)extent * (uint64_t)*a / (uint64_t)(*a + *b));
        *b = extent - *a;
    }
}

static int nine_patch(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                       const rmgui_fb_t *sheet, rmgui_rect_t src,
                       const rmgui_nine_patch_t *patch, int scale_percent,
                       rmgui_color_t tint, const rmgui_color_t *low,
                       const rmgui_color_t *middle)
{
    rmgui__fill_axis_t ax[3], ay[3];
    int sw[3], sh[3];
    int64_t left, right, top, bottom;
    if (!rmgui__fill_valid(fb, sheet, src, scale_percent) || patch == NULL)
        return -1;
    rmgui_nine_insets_t in = patch->insets;
    if (in.left < 0 || in.right < 0 || in.top < 0 || in.bottom < 0 ||
        (int64_t)in.left + in.right > src.w ||
        (int64_t)in.top + in.bottom > src.h)
        return -1;
    if (dst.w <= 0 || dst.h <= 0)
        return 0;
    rmgui__fill_borders(dst.w, in.left, in.right, scale_percent, &left, &right);
    rmgui__fill_borders(dst.h, in.top, in.bottom, scale_percent, &top, &bottom);
    sw[0] = in.left; sw[1] = src.w - in.left - in.right; sw[2] = in.right;
    sh[0] = in.top; sh[1] = src.h - in.top - in.bottom; sh[2] = in.bottom;
    int64_t dw[3] = {left, dst.w - left - right, right};
    int64_t dh[3] = {top, dst.h - top - bottom, bottom};
    int64_t x = dst.x, y = dst.y;
    int sx = src.x, sy = src.y;
    for (int i = 0; i < 3; ++i) {
        ax[i] = (rmgui__fill_axis_t){x, dw[i], rmgui__fill_scaled(sw[i], scale_percent), x, sx, sw[i], 0};
        ay[i] = (rmgui__fill_axis_t){y, dh[i], rmgui__fill_scaled(sh[i], scale_percent), y, sy, sh[i], 0};
        x += dw[i]; y += dh[i]; sx += sw[i]; sy += sh[i];
    }
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            int center = row == 1 && col == 1;
            int tile = center ? patch->tile_center : patch->tile_edges;
            if (center && patch->skip_center)
                continue;
            rmgui__fill_axis_t a = ax[col], b = ay[row];
            a.tiled = col == 1 && tile;
            b.tiled = row == 1 && tile;
            rmgui__fill_region(fb, clip, sheet, a, b, tint, low, middle);
        }
    }
    return 0;
}

static int tile(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                 const rmgui_fb_t *sheet, rmgui_rect_t src,
                 int origin_x, int origin_y, int scale_percent,
                 rmgui_color_t tint, const rmgui_color_t *low,
                 const rmgui_color_t *middle)
{
    if (!rmgui__fill_valid(fb, sheet, src, scale_percent))
        return -1;
    if (dst.w <= 0 || dst.h <= 0 || clip.w <= 0 || clip.h <= 0)
        return 0;
    int64_t left = dst.x > clip.x ? dst.x : clip.x;
    int64_t top = dst.y > clip.y ? dst.y : clip.y;
    int64_t right = (int64_t)dst.x + dst.w, bottom = (int64_t)dst.y + dst.h;
    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
    if (bottom > (int64_t)clip.y + clip.h) bottom = (int64_t)clip.y + clip.h;
    int x0, x1, y0, y1;
    if (!clip_span(left, right, fb->width, &x0, &x1) ||
        !clip_span(top, bottom, fb->height, &y0, &y1))
        return 0;
    rmgui__fill_axis_t ax = {x0, x1 - x0, rmgui__fill_scaled(src.w, scale_percent), origin_x, src.x, src.w, 1};
    rmgui__fill_axis_t ay = {y0, y1 - y0, rmgui__fill_scaled(src.h, scale_percent), origin_y, src.y, src.h, 1};
    rmgui__fill_region(fb, (rmgui_rect_t){x0, y0, x1 - x0, y1 - y0}, sheet, ax, ay, tint, low, middle);
    return 0;
}

int rmgui_draw_nine_patch(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                          const rmgui_fb_t *sheet, rmgui_rect_t src,
                          const rmgui_nine_patch_t *patch, int scale_percent,
                          rmgui_color_t tint)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    return nine_patch(&target, clip, dst, sheet, src, patch, scale_percent, tint, NULL, NULL);
}

int rmgui_draw_tile(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                    const rmgui_fb_t *sheet, rmgui_rect_t src,
                    int origin_x, int origin_y, int scale_percent,
                    rmgui_color_t tint)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    return tile(&target, clip, dst, sheet, src, origin_x, origin_y, scale_percent, tint, NULL, NULL);
}

int rmgui__draw_nine_patch_ramp_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                               const rmgui_fb_t *sheet, rmgui_rect_t src,
                               const rmgui_nine_patch_t *patch, int scale_percent,
                               rmgui_color_t low, rmgui_color_t high)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_RECORD) {
        rmgui_target_shade_args_t a = {.scale = scale_percent, .stops = 2,
            .low = low, .high = high};
        if (patch != NULL)
            a.patch = *patch;
        return rmgui__target_shade_record(fb, RMGUI_CMD_NINE_SHADE, clip, dst,
            sheet, src, patch != NULL ? &a : NULL);
    }
    return nine_patch(fb, clip, dst, sheet, src, patch, scale_percent, high, &low, NULL);
}

int rmgui__draw_tile_ramp_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                         const rmgui_fb_t *sheet, rmgui_rect_t src,
                         int origin_x, int origin_y, int scale_percent,
                         rmgui_color_t low, rmgui_color_t high)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_RECORD) {
        rmgui_target_shade_args_t a = {.scale = scale_percent,
            .origin_x = origin_x, .origin_y = origin_y, .stops = 2,
            .low = low, .high = high};
        return rmgui__target_shade_record(fb, RMGUI_CMD_TILE_SHADE, clip, dst,
            sheet, src, &a);
    }
    return tile(fb, clip, dst, sheet, src, origin_x, origin_y, scale_percent, high, &low, NULL);
}

int rmgui__draw_nine_patch_bevel_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                                const rmgui_fb_t *sheet, rmgui_rect_t src,
                                const rmgui_nine_patch_t *patch, int scale_percent,
                                rmgui_color_t low, rmgui_color_t face, rmgui_color_t high)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_RECORD) {
        rmgui_target_shade_args_t a = {.scale = scale_percent, .stops = 3,
            .low = low, .middle = face, .high = high};
        if (patch != NULL)
            a.patch = *patch;
        return rmgui__target_shade_record(fb, RMGUI_CMD_NINE_SHADE, clip, dst,
            sheet, src, patch != NULL ? &a : NULL);
    }
    return nine_patch(fb, clip, dst, sheet, src, patch, scale_percent, high, &low, &face);
}

int rmgui__draw_tile_bevel_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                          const rmgui_fb_t *sheet, rmgui_rect_t src,
                          int origin_x, int origin_y, int scale_percent,
                          rmgui_color_t low, rmgui_color_t face, rmgui_color_t high)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_RECORD) {
        rmgui_target_shade_args_t a = {.scale = scale_percent,
            .origin_x = origin_x, .origin_y = origin_y, .stops = 3,
            .low = low, .middle = face, .high = high};
        return rmgui__target_shade_record(fb, RMGUI_CMD_TILE_SHADE, clip, dst,
            sheet, src, &a);
    }
    return tile(fb, clip, dst, sheet, src, origin_x, origin_y, scale_percent, high, &low, &face);
}
