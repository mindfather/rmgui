#include "target_effects.h"
#include "backdrop_internal.h"

#include <string.h>

static int invalid(rmgui_target_t *t, const char *operation)
{
    if (t != NULL && t->kind == RMGUI_TARGET_RECORD &&
        t->destination.record != NULL) {
        rmgui_draw_stream_t *s = t->destination.record;
        if (s->status == RMGUI_TARGET_OK) {
            s->status = s->phase == 0 ? RMGUI_TARGET_INVALID : RMGUI_TARGET_STATE;
            s->operation = operation;
        }
    }
    return -1;
}

static int mode_valid(rmgui_draw_mode_t mode)
{
    return mode == RMGUI_DRAW_MODE_OVER || mode == RMGUI_DRAW_MODE_ADD;
}

static rmgui_rect_t extent(const rmgui_target_t *t)
{
    return (rmgui_rect_t){0, 0, t->width, t->height};
}

static int record_value(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t rect, rmgui_rect_t clip, uint32_t resource, unsigned flags,
    const void *value, size_t size, size_t alignment)
{
    size_t offset = rmgui_target_payload(t, value, size, alignment);
    if (offset == SIZE_MAX)
        return -1;
    rmgui_draw_command_t *c = rmgui_target_command(t, op);
    if (c == NULL)
        return -1;
    rmgui_target_array_args_t a = {0};
    a.offset = (uint32_t)offset;
    c->rect = rect;
    c->clip = clip;
    c->resource = resource;
    c->flags = (uint16_t)flags;
    memcpy(c->data, &a, sizeof a);
    return 0;
}

static int gradient_call(rmgui_fb_t *fb, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t rect, const rmgui_target_gradient_args_t *p,
    const rmgui_gradient_stop_t *stops, rmgui_draw_mode_t mode)
{
    if (op == RMGUI_CMD_GRADIENT_LINEAR)
        return rmgui_gradient_linear(fb, clip, rect, p->from, p->to,
            stops, p->count, mode);
    if (op == RMGUI_CMD_CONIC_GRADIENT)
        return rmgui_gradient_conic(fb, clip, rect, p->from, p->to.x_q16,
            stops, p->count, mode);
    return rmgui_gradient_radial(fb, clip, rect, p->from,
        p->to.x_q16, p->to.y_q16, stops, p->count, mode);
}

static int gradient_to(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t rect, rmgui_draw_point_t from,
    rmgui_draw_point_t to, const rmgui_gradient_stop_t *stops, int count,
    rmgui_draw_mode_t mode)
{
    rmgui_target_gradient_args_t p = {from, to, 0, count};
    if (t == NULL)
        return -1;
    if (t->kind == RMGUI_TARGET_CPU)
        return gradient_call(t->destination.cpu, op, clip, rect, &p, stops, mode);
    rmgui_fb_t empty = {0};
    if (gradient_call(&empty, op, clip, rect, &p, stops, mode) != 0 ||
        (size_t)count > SIZE_MAX / sizeof *stops)
        return invalid(t, "gradient arguments");
    size_t offset = rmgui_target_payload(t, stops, (size_t)count * sizeof *stops,
        _Alignof(rmgui_gradient_stop_t));
    if (offset == SIZE_MAX)
        return -1;
    p.stops_offset = (uint32_t)offset;
    return record_value(t, op, rect, clip, UINT32_MAX, (unsigned)mode,
        &p, sizeof p, _Alignof(rmgui_target_gradient_args_t));
}

int rmgui_gradient_linear_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t from, rmgui_draw_point_t to,
    const rmgui_gradient_stop_t *stops, int count, rmgui_draw_mode_t mode)
{
    return gradient_to(t, RMGUI_CMD_GRADIENT_LINEAR, clip, rect, from, to,
        stops, count, mode);
}

int rmgui_gradient_radial_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t centre, int32_t radius_x_q16,
    int32_t radius_y_q16, const rmgui_gradient_stop_t *stops, int count,
    rmgui_draw_mode_t mode)
{
    return gradient_to(t, RMGUI_CMD_GRADIENT_RADIAL, clip, rect, centre,
        (rmgui_draw_point_t){radius_x_q16, radius_y_q16}, stops, count, mode);
}

int rmgui_gradient_conic_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t centre, int32_t angle_q16,
    const rmgui_gradient_stop_t *stops, int count, rmgui_draw_mode_t mode)
{
    return gradient_to(t, RMGUI_CMD_CONIC_GRADIENT, clip, rect, centre,
        (rmgui_draw_point_t){angle_q16, 0}, stops, count, mode);
}

static int rounded_call(rmgui_fb_t *fb, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t rect, const rmgui_target_rounded_args_t *p,
    rmgui_draw_mode_t mode)
{
    if (op == RMGUI_CMD_STROKE_ROUNDED)
        return rmgui_draw_stroke_rounded(fb, clip, rect, p->radii,
            p->value, p->color, mode);
    if (op == RMGUI_CMD_FILL_ROUNDED_CORNERS)
        return rmgui_draw_fill_rounded_corners(fb, clip, rect, p->radii,
            p->color, mode);
    return rmgui_draw_glow_rounded(fb, clip, rect, p->radii,
        p->value, p->color, mode);
}

static int rounded_to(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t rect, rmgui_corner_radii_t radii,
    int32_t value, rmgui_color_t color, rmgui_draw_mode_t mode)
{
    rmgui_target_rounded_args_t p = {radii, value, color};
    if (t == NULL)
        return -1;
    if (t->kind == RMGUI_TARGET_CPU)
        return rounded_call(t->destination.cpu, op, clip, rect, &p, mode);
    rmgui_fb_t empty = {0};
    if (rounded_call(&empty, op, clip, rect, &p, mode) != 0)
        return invalid(t, "rounded arguments");
    return record_value(t, op, rect, clip, UINT32_MAX, (unsigned)mode,
        &p, sizeof p, _Alignof(rmgui_target_rounded_args_t));
}

int rmgui_draw_stroke_rounded_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t radii, int32_t width_q16,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    return rounded_to(t, RMGUI_CMD_STROKE_ROUNDED, clip, rect, radii,
        width_q16, color, mode);
}

int rmgui_draw_glow_rounded_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t radii, int blur,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    return rounded_to(t, RMGUI_CMD_GLOW_ROUNDED, clip, rect, radii,
        blur, color, mode);
}

int rmgui_draw_fill_rounded_corners_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t radii,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    return rounded_to(t, RMGUI_CMD_FILL_ROUNDED_CORNERS, clip, rect, radii,
        0, color, mode);
}

int rmgui_draw_border_rect_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_insets_t widths,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    if (t == NULL) return -1;
    if (t->kind == RMGUI_TARGET_CPU)
        return rmgui_draw_border_rect(t->destination.cpu, clip, rect, widths, color, mode);
    rmgui_fb_t empty = {0};
    if (rmgui_draw_border_rect(&empty, clip, rect, widths, color, mode) != 0)
        return invalid(t, "border arguments");
    rmgui_target_border_args_t p = {widths, color};
    return record_value(t, RMGUI_CMD_RECT_BORDER, rect, clip, UINT32_MAX,
        (unsigned)mode, &p, sizeof p, _Alignof(rmgui_target_border_args_t));
}

static int filtered_record(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t dst, const rmgui_fb_t *sheet,
    rmgui_rect_t src, rmgui_color_t tint, const void *value,
    size_t bytes, size_t alignment)
{
    size_t offset = rmgui_target_payload(t, value, bytes, alignment);
    if (offset == SIZE_MAX) return -1;
    uint32_t id = rmgui_target_source(t, sheet, 0);
    if (id == UINT32_MAX) return -1;
    rmgui_draw_command_t *c = rmgui_target_command(t, op);
    if (c == NULL) return -1;
    rmgui_target_blit_args_t p = {src, tint, (uint32_t)offset};
    c->resource = id;
    c->rect = dst;
    c->clip = clip;
    memcpy(c->data, &p, sizeof p);
    return 0;
}

int rmgui_draw_nine_patch_filtered_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t dst, const rmgui_fb_t *sheet, rmgui_rect_t src,
    const rmgui_nine_patch_t *patch, int scale, rmgui_color_t tint)
{
    if (t == NULL) return -1;
    if (t->kind == RMGUI_TARGET_CPU)
        return rmgui_draw_nine_patch_filtered(t->destination.cpu, clip, dst,
            sheet, src, patch, scale, tint);
    rmgui_fb_t empty = {0};
    if (rmgui_draw_nine_patch_filtered(&empty, clip, dst, sheet, src, patch, scale, tint) != 0)
        return invalid(t, "filtered nine-patch arguments");
    rmgui_target_nine_args_t p = {*patch, scale};
    return filtered_record(t, RMGUI_CMD_NINE_FILTERED, clip, dst, sheet, src,
        tint, &p, sizeof p, _Alignof(rmgui_target_nine_args_t));
}

int rmgui_draw_tile_filtered_to(rmgui_target_t *t, rmgui_rect_t clip,
    rmgui_rect_t dst, const rmgui_fb_t *sheet, rmgui_rect_t src,
    int origin_x, int origin_y, int scale, rmgui_color_t tint)
{
    if (t == NULL) return -1;
    if (t->kind == RMGUI_TARGET_CPU)
        return rmgui_draw_tile_filtered(t->destination.cpu, clip, dst, sheet,
            src, origin_x, origin_y, scale, tint);
    rmgui_fb_t empty = {0};
    if (rmgui_draw_tile_filtered(&empty, clip, dst, sheet, src,
            origin_x, origin_y, scale, tint) != 0)
        return invalid(t, "filtered tile arguments");
    rmgui_target_tile_args_t p = {origin_x, origin_y, scale};
    return filtered_record(t, RMGUI_CMD_TILE_FILTERED, clip, dst, sheet, src,
        tint, &p, sizeof p, _Alignof(rmgui_target_tile_args_t));
}

static void backdrop_to(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t rect, rmgui_target_backdrop_args_t *p,
    const rmgui_backdrop_palette_t *palette, rmgui_draw_mode_t mode)
{
    if (palette == NULL || !mode_valid(mode)) {
        invalid(t, "backdrop arguments");
        return;
    }
    size_t offset = rmgui_target_payload(t, palette, sizeof *palette,
        _Alignof(rmgui_backdrop_palette_t));
    if (offset == SIZE_MAX)
        return;
    p->palette_offset = (uint32_t)offset;
    (void)record_value(t, op, rect, extent(t), UINT32_MAX, (unsigned)mode,
        p, sizeof *p, _Alignof(rmgui_target_backdrop_args_t));
}

void rmgui_backdrop_radial_to(rmgui_target_t *t, rmgui_rect_t rect,
    int center_x, int center_y, int radius, const rmgui_backdrop_palette_t *palette,
    rmgui_draw_mode_t mode)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_backdrop_radial(t->destination.cpu, rect, center_x, center_y,
            radius, palette, mode);
        return;
    }
    if (radius <= 0)
        return;
    rmgui_target_backdrop_args_t p = {0};
    p.x = center_x;
    p.y = center_y;
    p.radius = radius;
    backdrop_to(t, RMGUI_CMD_BACKDROP_RADIAL, rect, &p, palette, mode);
}

void rmgui_backdrop_noise_to(rmgui_target_t *t, rmgui_rect_t rect,
    uint32_t seed, int cell_log2, int offset_x, int offset_y,
    const rmgui_backdrop_palette_t *palette, rmgui_draw_mode_t mode)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_backdrop_noise(t->destination.cpu, rect, seed, cell_log2,
            offset_x, offset_y, palette, mode);
        return;
    }
    if (cell_log2 < 1 || cell_log2 > 8)
        return;
    rmgui_target_backdrop_args_t p = {0};
    p.seed = seed;
    p.cell_log2 = cell_log2;
    p.offset_x = offset_x;
    p.offset_y = offset_y;
    backdrop_to(t, RMGUI_CMD_BACKDROP_NOISE, rect, &p, palette, mode);
}

static void tile_to(rmgui_target_t *t, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_t *shape, int shaped, rmgui_draw_mode_t mode)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        if (shaped)
            rmgui_backdrop_tile_shaped(t->destination.cpu, rect, tile,
                offset_x, offset_y, shape, mode);
        else
            rmgui_backdrop_tile(t->destination.cpu, rect, tile,
                offset_x, offset_y, mode);
        return;
    }
    if (!mode_valid(mode)) {
        invalid(t, "backdrop tile mode");
        return;
    }
    uint32_t resource = rmgui_target_source(t, tile, 0);
    if (resource == UINT32_MAX)
        return;
    rmgui_target_backdrop_tile_args_t p = {offset_x, offset_y, UINT32_MAX};
    if (shaped) {
        p.shape_resource = rmgui_target_mask(t, shape);
        if (p.shape_resource == UINT32_MAX)
            return;
    }
    (void)record_value(t, RMGUI_CMD_BACKDROP_TILE, rect, extent(t), resource,
        (unsigned)mode, &p, sizeof p, _Alignof(rmgui_target_backdrop_tile_args_t));
}

void rmgui_backdrop_tile_to(rmgui_target_t *t, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y, rmgui_draw_mode_t mode)
{
    tile_to(t, rect, tile, offset_x, offset_y, NULL, 0, mode);
}

void rmgui_backdrop_tile_clipped_to(rmgui_target_t *t, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    rmgui_draw_mode_t mode)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui__backdrop_tile_clipped(t->destination.cpu, rect, clip, tile,
            offset_x, offset_y, mode);
        return;
    }
    if (!mode_valid(mode)) {
        invalid(t, "backdrop tile mode");
        return;
    }
    clip = rmgui_rect_intersect(clip, extent(t));
    {
        rmgui_rect_t shown = rmgui_rect_intersect(rect, clip);
        if (shown.w <= 0 || shown.h <= 0)
            return;
    }
    uint32_t resource = rmgui_target_source(t, tile, 0);
    if (resource == UINT32_MAX)
        return;
    rmgui_target_backdrop_tile_args_t p = {offset_x, offset_y, UINT32_MAX};
    (void)record_value(t, RMGUI_CMD_BACKDROP_TILE, rect, clip, resource,
        (unsigned)mode, &p, sizeof p, _Alignof(rmgui_target_backdrop_tile_args_t));
}

void rmgui_backdrop_tile_shaped_to(rmgui_target_t *t, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_t *shape, rmgui_draw_mode_t mode)
{
    tile_to(t, rect, tile, offset_x, offset_y, shape, 1, mode);
}

void rmgui_backdrop_tile_nine_to(rmgui_target_t *t, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_nine_t *shape, rmgui_draw_mode_t mode)
{
    rmgui__backdrop_piece_t pieces[9];
    uint32_t resource = UINT32_MAX;
    int n, i;
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_backdrop_tile_nine(t->destination.cpu, rect, clip, tile,
            offset_x, offset_y, shape, mode);
        return;
    }
    if (!mode_valid(mode)) {
        invalid(t, "backdrop tile mode");
        return;
    }
    clip = rmgui_rect_intersect(clip, extent(t));
    n = rmgui__backdrop_nine_pieces(rect, shape, tile, offset_x, offset_y, pieces);
    for (i = 0; i < n; ++i) {
        rmgui_rect_t shown = rmgui_rect_intersect(pieces[i].rect, clip);
        rmgui_target_backdrop_tile_args_t p = {pieces[i].offset_x, pieces[i].offset_y,
            UINT32_MAX};
        if (shown.w <= 0 || shown.h <= 0)
            continue;
        if (resource == UINT32_MAX &&
            (resource = rmgui_target_source(t, tile, 0)) == UINT32_MAX)
            return;
        if (pieces[i].shape != NULL &&
            (p.shape_resource = rmgui_target_mask(t, pieces[i].shape)) == UINT32_MAX)
            return;
        if (record_value(t, RMGUI_CMD_BACKDROP_TILE, pieces[i].rect, clip, resource,
                (unsigned)mode, &p, sizeof p,
                _Alignof(rmgui_target_backdrop_tile_args_t)) != 0)
            return;
    }
}

static int emboss_valid(const rmgui_target_emboss_args_t *p)
{
    return (unsigned)p->direction <= RMGUI_EMBOSS_LIGHT_NW &&
        (unsigned)p->relief <= RMGUI_EMBOSS_RECESSED;
}

void rmgui_draw_emboss_to(rmgui_target_t *t, rmgui_rect_t rect,
    const rmgui_mask_t *mask, int depth_px, rmgui_emboss_direction_t direction,
    rmgui_emboss_relief_t relief, rmgui_color_t light, rmgui_color_t dark,
    rmgui_rect_t clip)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_draw_emboss(t->destination.cpu, rect, mask, depth_px,
            direction, relief, light, dark, clip);
        return;
    }
    rmgui_target_emboss_args_t p = {depth_px, direction, relief, light, dark};
    if (!emboss_valid(&p)) {
        invalid(t, "emboss enums");
        return;
    }
    if (depth_px <= 0)
        return;
    uint32_t resource = rmgui_target_mask(t, mask);
    if (resource != UINT32_MAX)
        (void)record_value(t, RMGUI_CMD_EMBOSS, rect, clip, resource, 0,
            &p, sizeof p, _Alignof(rmgui_target_emboss_args_t));
}

static int particles_valid(const rmgui_particle_t *pool, size_t count,
    rmgui_motion_ease_t fade)
{
    if ((unsigned)fade > RMGUI_MOTION_EASE_OUT_BACK || (count != 0 && pool == NULL))
        return 0;
    for (size_t i = 0; i < count; ++i)
        if (pool[i].shape > RMGUI_PARTICLE_SHAPE_DOT)
            return 0;
    return 1;
}

void rmgui_particle_paint_to(rmgui_target_t *t, rmgui_rect_t clip,
    const rmgui_particle_t *pool, size_t count, rmgui_draw_mode_t mode,
    rmgui_motion_ease_t fade, uint16_t streak_ms)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_particle_paint(t->destination.cpu, clip, pool, count,
            mode, fade, streak_ms);
        return;
    }
    if (!mode_valid(mode) || count > UINT32_MAX ||
        count > SIZE_MAX / sizeof *pool || !particles_valid(pool, count, fade)) {
        invalid(t, "particle arguments");
        return;
    }
    size_t offset = rmgui_target_payload(t, pool, count * sizeof *pool,
        _Alignof(rmgui_particle_t));
    if (offset == SIZE_MAX)
        return;
    rmgui_target_particles_args_t p = {0};
    p.pool_offset = (uint32_t)offset;
    p.count = (uint32_t)count;
    p.fade = fade;
    p.streak_ms = streak_ms;
    (void)record_value(t, RMGUI_CMD_PARTICLES, extent(t), clip, UINT32_MAX,
        (unsigned)mode, &p, sizeof p, _Alignof(rmgui_target_particles_args_t));
}

void rmgui_mask_fill_to(rmgui_target_t *t, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mask_t *shape, rmgui_color_t color)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_mask_fill(t->destination.cpu, rect, clip, shape, color);
        return;
    }
    uint32_t resource = rmgui_target_mask(t, shape);
    if (resource == UINT32_MAX)
        return;
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_MASK_FILL);
    if (c != NULL) {
        rmgui_target_basic_args_t p = {0};
        p.color = color;
        c->rect = rect;
        c->clip = clip;
        c->resource = resource;
        memcpy(c->data, &p, sizeof p);
    }
}

static void invert(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip)
{
    if (fb == NULL || fb->pixels == NULL || rect.w <= 0 || rect.h <= 0 ||
        clip.w <= 0 || clip.h <= 0)
        return;
    int64_t x0 = rect.x > clip.x ? rect.x : clip.x;
    int64_t y0 = rect.y > clip.y ? rect.y : clip.y;
    int64_t x1 = (int64_t)rect.x + rect.w, y1 = (int64_t)rect.y + rect.h;
    int64_t cx1 = (int64_t)clip.x + clip.w, cy1 = (int64_t)clip.y + clip.h;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb->width) x1 = fb->width;
    if (y1 > fb->height) y1 = fb->height;
    if (x0 >= x1 || y0 >= y1)
        return;
    for (int64_t y = y0; y < y1; ++y) {
        unsigned char *px = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x0) * 4;
        for (int64_t x = x0; x < x1; ++x, px += 4) {
            px[0] ^= 255;
            px[1] ^= 255;
            px[2] ^= 255;
        }
    }
}

void rmgui_invert_to(rmgui_target_t *t, rmgui_rect_t rect, rmgui_rect_t clip)
{
    if (t == NULL)
        return;
    if (t->kind == RMGUI_TARGET_CPU) {
        invert(t->destination.cpu, rect, clip);
        return;
    }
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_INVERT);
    if (c != NULL) {
        c->rect = rect;
        c->clip = clip;
    }
}

static int array_span(const rmgui_draw_stream_t *s, size_t offset,
    size_t count, size_t size, size_t alignment)
{
    return offset <= s->payload_bytes && count <= (s->payload_bytes - offset) / size &&
        s->payload != NULL && ((uintptr_t)(s->payload + offset) & (alignment - 1)) == 0;
}

static int payload(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,
    void *out, size_t size, size_t alignment)
{
    rmgui_target_array_args_t a;
    memcpy(&a, c->data, sizeof a);
    if (!array_span(s, a.offset, 1, size, alignment))
        return 0;
    memcpy(out, s->payload + a.offset, size);
    return 1;
}

static int mask_kind(const rmgui_draw_stream_t *s, uint32_t id)
{
    return id < s->resource_count &&
        s->resources[id].kind == RMGUI_RESOURCE_PINNED_MASK &&
        s->resources[id].borrowed != NULL;
}

static int source_kind(const rmgui_draw_stream_t *s, uint32_t id)
{
    if (id >= s->resource_count)
        return 0;
    const rmgui_draw_resource_t *r = &s->resources[id];
    return ((r->kind == RMGUI_RESOURCE_PINNED_RGBA ||
             r->kind == RMGUI_RESOURCE_CAPTURE_RGBA) && r->borrowed != NULL) ||
        r->kind == RMGUI_RESOURCE_SNAPSHOT_RGBA;
}

int rmgui__target_effect_valid(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    if (s == NULL || c == NULL)
        return 0;
    rmgui_fb_t empty = {0};
    switch ((rmgui_target_op_t)c->op) {
    case RMGUI_CMD_GRADIENT_LINEAR: case RMGUI_CMD_GRADIENT_RADIAL:
    case RMGUI_CMD_CONIC_GRADIENT: {
        rmgui_target_gradient_args_t p;
        if (c->flags > 1 || c->resource != UINT32_MAX ||
            !payload(s, c, &p, sizeof p, _Alignof(rmgui_target_gradient_args_t)) ||
            p.count < 1 ||
            (c->op == RMGUI_CMD_CONIC_GRADIENT && p.to.y_q16 != 0) ||
            !array_span(s, p.stops_offset, (size_t)p.count,
                sizeof(rmgui_gradient_stop_t), _Alignof(rmgui_gradient_stop_t)))
            return 0;
        return gradient_call(&empty, (rmgui_target_op_t)c->op, c->clip, c->rect,
            &p, (const rmgui_gradient_stop_t *)(s->payload + p.stops_offset),
            (rmgui_draw_mode_t)c->flags) == 0;
    }
    case RMGUI_CMD_STROKE_ROUNDED: case RMGUI_CMD_GLOW_ROUNDED:
    case RMGUI_CMD_FILL_ROUNDED_CORNERS: {
        rmgui_target_rounded_args_t p;
        return c->flags <= 1 && c->resource == UINT32_MAX &&
            payload(s, c, &p, sizeof p, _Alignof(rmgui_target_rounded_args_t)) &&
            (c->op != RMGUI_CMD_FILL_ROUNDED_CORNERS || p.value == 0) &&
            rounded_call(&empty, (rmgui_target_op_t)c->op, c->clip, c->rect,
                &p, (rmgui_draw_mode_t)c->flags) == 0;
    }
    case RMGUI_CMD_RECT_BORDER: {
        rmgui_target_border_args_t p;
        return c->flags <= 1 && c->resource == UINT32_MAX &&
            payload(s, c, &p, sizeof p, _Alignof(rmgui_target_border_args_t)) &&
            rmgui_draw_border_rect(&empty, c->clip, c->rect, p.widths, p.color,
                (rmgui_draw_mode_t)c->flags) == 0;
    }
    case RMGUI_CMD_BACKDROP_RADIAL: case RMGUI_CMD_BACKDROP_NOISE: {
        rmgui_target_backdrop_args_t p;
        if (c->flags > 1 || c->resource != UINT32_MAX ||
            !payload(s, c, &p, sizeof p, _Alignof(rmgui_target_backdrop_args_t)) ||
            !array_span(s, p.palette_offset, 1, sizeof(rmgui_backdrop_palette_t),
                _Alignof(rmgui_backdrop_palette_t)))
            return 0;
        return c->op == RMGUI_CMD_BACKDROP_RADIAL ? p.radius > 0 :
            p.cell_log2 >= 1 && p.cell_log2 <= 8;
    }
    case RMGUI_CMD_BACKDROP_TILE: {
        rmgui_target_backdrop_tile_args_t p;
        return c->flags <= 1 && source_kind(s, c->resource) &&
            payload(s, c, &p, sizeof p, _Alignof(rmgui_target_backdrop_tile_args_t)) &&
            (p.shape_resource == UINT32_MAX || mask_kind(s, p.shape_resource));
    }
    case RMGUI_CMD_EMBOSS: {
        rmgui_target_emboss_args_t p;
        return c->flags == 0 && mask_kind(s, c->resource) &&
            payload(s, c, &p, sizeof p, _Alignof(rmgui_target_emboss_args_t)) &&
            p.depth_px > 0 && emboss_valid(&p);
    }
    case RMGUI_CMD_PARTICLES: {
        rmgui_target_particles_args_t p;
        return c->flags <= 1 && c->resource == UINT32_MAX &&
            payload(s, c, &p, sizeof p, _Alignof(rmgui_target_particles_args_t)) &&
            array_span(s, p.pool_offset, p.count, sizeof(rmgui_particle_t),
                _Alignof(rmgui_particle_t)) &&
            particles_valid((const rmgui_particle_t *)(s->payload + p.pool_offset),
                p.count, p.fade);
    }
    case RMGUI_CMD_MASK_FILL:
        return c->flags == 0 && mask_kind(s, c->resource);
    case RMGUI_CMD_INVERT:
        return c->flags == 0 && c->resource == UINT32_MAX;
    default:
        return 0;
    }
}

static const rmgui_fb_t *source(const rmgui_draw_stream_t *s, uint32_t id,
    rmgui_fb_t *view)
{
    const rmgui_draw_resource_t *r = &s->resources[id];
    if (r->kind != RMGUI_RESOURCE_SNAPSHOT_RGBA)
        return r->borrowed;
    *view = (rmgui_fb_t){r->width, r->height, s->payload + r->offset};
    return view;
}

int rmgui__target_effect_replay(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_fb_t *dst)
{
    if (s == NULL || c == NULL || dst == NULL)
        return -1;
    rmgui_target_array_args_t a;
    memcpy(&a, c->data, sizeof a);
    rmgui_draw_mode_t mode = (rmgui_draw_mode_t)c->flags;
    switch ((rmgui_target_op_t)c->op) {
    case RMGUI_CMD_GRADIENT_LINEAR: case RMGUI_CMD_GRADIENT_RADIAL:
    case RMGUI_CMD_CONIC_GRADIENT: {
        rmgui_target_gradient_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        return gradient_call(dst, (rmgui_target_op_t)c->op, c->clip, c->rect, &p,
            (const rmgui_gradient_stop_t *)(s->payload + p.stops_offset), mode);
    }
    case RMGUI_CMD_STROKE_ROUNDED: case RMGUI_CMD_GLOW_ROUNDED:
    case RMGUI_CMD_FILL_ROUNDED_CORNERS: {
        rmgui_target_rounded_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        return rounded_call(dst, (rmgui_target_op_t)c->op, c->clip, c->rect, &p, mode);
    }
    case RMGUI_CMD_RECT_BORDER: {
        rmgui_target_border_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        return rmgui_draw_border_rect(dst, c->clip, c->rect, p.widths, p.color, mode);
    }
    case RMGUI_CMD_BACKDROP_RADIAL: case RMGUI_CMD_BACKDROP_NOISE: {
        rmgui_target_backdrop_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        const rmgui_backdrop_palette_t *palette =
            (const rmgui_backdrop_palette_t *)(s->payload + p.palette_offset);
        if (c->op == RMGUI_CMD_BACKDROP_RADIAL)
            rmgui_backdrop_radial(dst, rmgui_rect_intersect(c->rect,c->clip),
                p.x, p.y, p.radius, palette, mode);
        else
            rmgui_backdrop_noise(dst, rmgui_rect_intersect(c->rect,c->clip),
                p.seed, p.cell_log2,
                p.offset_x, p.offset_y, palette, mode);
        return 0;
    }
    case RMGUI_CMD_BACKDROP_TILE: {
        rmgui_target_backdrop_tile_args_t p;
        rmgui_fb_t view;
        memcpy(&p, s->payload + a.offset, sizeof p);
        const rmgui_fb_t *tile = source(s, c->resource, &view);
        if (p.shape_resource == UINT32_MAX)
            rmgui__backdrop_tile_clipped(dst, c->rect, c->clip, tile,
                p.offset_x, p.offset_y, mode);
        else
            rmgui__backdrop_tile_shaped_clipped(dst, c->rect, c->clip, tile,
                p.offset_x, p.offset_y,
                s->resources[p.shape_resource].borrowed, mode);
        return 0;
    }
    case RMGUI_CMD_EMBOSS: {
        rmgui_target_emboss_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        rmgui_draw_emboss(dst, c->rect, s->resources[c->resource].borrowed,
            p.depth_px, p.direction, p.relief, p.light, p.dark, c->clip);
        return 0;
    }
    case RMGUI_CMD_PARTICLES: {
        rmgui_target_particles_args_t p;
        memcpy(&p, s->payload + a.offset, sizeof p);
        rmgui_particle_paint(dst, c->clip,
            (const rmgui_particle_t *)(s->payload + p.pool_offset),
            p.count, mode, p.fade, p.streak_ms);
        return 0;
    }
    case RMGUI_CMD_MASK_FILL: {
        rmgui_target_basic_args_t p;
        memcpy(&p, c->data, sizeof p);
        rmgui_mask_fill(dst, c->rect, c->clip,
            s->resources[c->resource].borrowed, p.color);
        return 0;
    }
    case RMGUI_CMD_INVERT:
        invert(dst, c->rect, c->clip);
        return 0;
    default:
        return -1;
    }
}
