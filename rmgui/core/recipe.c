#include "recipe_internal.h"
#include "image_fill_internal.h"
#include <limits.h>
#include <stdint.h>

static int number(rmgui_recipe_number_t value,
    const rmgui_style_ext_resolved_t *properties, int scale, int *out)
{
    int64_t n;
    if (value.use_property) {
        const rmgui_style_ext_resolved_property_t *p = rmgui_style_ext_get(properties, value.property);
        if (!p || (p->kind != RMGUI_STYLE_EXT_LENGTH && p->kind != RMGUI_STYLE_EXT_INT)) return -1;
        *out = p->integer;
        return 0;
    }
    n = (int64_t)value.literal * scale;
    n = n < 0 ? -((-n + 50) / 100) : (n + 50) / 100;
    if (n < INT_MIN || n > INT_MAX) return -1;
    *out = (int)n;
    return 0;
}

static int color(rmgui_recipe_color_t value,
    const rmgui_style_ext_resolved_t *properties, rmgui_color_t *out)
{
    if (value.use_property) {
        const rmgui_style_ext_resolved_property_t *p = rmgui_style_ext_get(properties, value.property);
        if (!p || p->kind != RMGUI_STYLE_EXT_COLOR) return -1;
        *out = p->color;
    } else *out = value.literal;
    return 0;
}

static int point(rmgui_rect_t r, rmgui_draw_point_t fraction, int relative,
    rmgui_draw_point_t *out)
{
    int64_t x = (int64_t)r.w * fraction.x_q16;
    int64_t y = (int64_t)r.h * fraction.y_q16;
    if (!relative) { x += (int64_t)r.x * 65536; y += (int64_t)r.y * 65536; }
    if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX) return -1;
    *out = (rmgui_draw_point_t){(int32_t)x, (int32_t)y};
    return 0;
}

static int image_step(rmgui_target_t *target, const rmgui_recipe_step_t *step,
    rmgui_rect_t r, rmgui_rect_t clip, int scale, const rmgui_color_t c[3])
{
    if (!step->image || !step->image->pixels || step->shade_count < 1 || step->shade_count > 3 ||
        step->image->width <= 0 || step->image->height <= 0 ||
        (uint64_t)step->image->width * (unsigned)step->image->height > SIZE_MAX / 4 ||
        step->source.x < 0 || step->source.y < 0 || step->source.w <= 0 || step->source.h <= 0 ||
        (int64_t)step->source.x + step->source.w > step->image->width ||
        (int64_t)step->source.y + step->source.h > step->image->height || scale <= 0) return -1;
    if (step->op == RMGUI_RECIPE_IMAGE) {
        if (step->shade_count != 1) return -1;
        rmgui_fb_blit_masked_to(target, step->image, step->source, r, clip, r, 0, c[0]);
        return 0;
    }
    if (step->op == RMGUI_RECIPE_TILE) {
        if (step->shade_count == 3) return rmgui__draw_tile_bevel_to(target, clip, r, step->image,
            step->source, step->origin_x, step->origin_y, scale, c[0], c[1], c[2]);
        if (step->shade_count == 2) return rmgui__draw_tile_ramp_to(target, clip, r, step->image,
            step->source, step->origin_x, step->origin_y, scale, c[0], c[1]);
        return rmgui_draw_tile_to(target, clip, r, step->image, step->source,
            step->origin_x, step->origin_y, scale, c[0]);
    }
    if (step->shade_count == 3) return rmgui__draw_nine_patch_bevel_to(target, clip, r,
        step->image, step->source, &step->patch, scale, c[0], c[1], c[2]);
    if (step->shade_count == 2) return rmgui__draw_nine_patch_ramp_to(target, clip, r,
        step->image, step->source, &step->patch, scale, c[0], c[1]);
    return rmgui_draw_nine_patch_to(target, clip, r, step->image, step->source,
        &step->patch, scale, c[0]);
}

static int step_to(rmgui_target_t *target, const rmgui_recipe_step_t *s,
    const rmgui_style_resolved_t *style, const rmgui_style_ext_resolved_t *properties,
    rmgui_rect_t bounds, rmgui_rect_t clip, rmgui_recipe_scratch_t *scratch,
    rmgui_color_t *ink)
{
    int in[4], radius[4], width, blur;
    rmgui_color_t c[3];
    rmgui_rect_t r;
    rmgui_draw_point_t from = {0}, to = {0};
    if ((unsigned)s->op > RMGUI_RECIPE_TILE_PREMUL ||
        ((s->require | s->exclude) & ~RMGUI_STYLE_STATE_ALL)) return -1;
    if ((style->states & s->require) != s->require || (style->states & s->exclude)) return 0;
    for (int i = 0; i < 4; ++i)
        if (number(s->inset[i], properties, style->scale_percent, &in[i]) ||
            number(s->radius[i], properties, style->scale_percent, &radius[i])) return -1;
    for (int i = 0; i < 3; ++i) if (color(s->color[i], properties, &c[i])) return -1;
    if (number(s->width, properties, style->scale_percent, &width) ||
        number(s->blur, properties, style->scale_percent, &blur) ||
        rmgui_rect_inset(bounds, (rmgui_insets_t){in[0], in[1], in[2], in[3]}, &r)) return -1;
    rmgui_corner_radii_t radii = {radius[0], radius[1], radius[2], radius[3]};
    switch (s->op) {
    case RMGUI_RECIPE_FILL:
        /* At half the short side the stroke's inner rectangle is empty,
         * leaving exactly the fill's outer sample coverage. */
        if (s->mode == RMGUI_DRAW_MODE_OVER && r.w > 0 && r.h > 0 &&
            radius[0] == radius[1] && radius[0] == radius[2] && radius[0] == radius[3]) {
            int smaller = r.w < r.h ? r.w : r.h;
            if (smaller <= INT32_MAX / 32768)
                return rmgui_draw_stroke_rounded_to(target, clip, r, radii,
                    smaller * 32768, c[0], s->mode);
        }
        return rmgui_draw_fill_rounded_corners_to(target, clip, r, radii, c[0], s->mode);
    case RMGUI_RECIPE_STROKE:
        if (width <= 0 || width > INT32_MAX / 65536) return -1;
        return rmgui_draw_stroke_rounded_to(target, clip, r, radii, width * 65536, c[0], s->mode);
    case RMGUI_RECIPE_GLOW:
        return rmgui_draw_glow_rounded_to(target, clip, r, radii, blur, c[0], s->mode);
    case RMGUI_RECIPE_LINEAR:
    case RMGUI_RECIPE_RADIAL:
    case RMGUI_RECIPE_CONIC:
        if (point(r, s->from, 0, &from)) return -1;
        if (s->op == RMGUI_RECIPE_CONIC)
            return rmgui_gradient_conic_to(target, clip, r, from, s->angle, s->stops, s->stop_count, s->mode);
        if (point(r, s->to, s->op == RMGUI_RECIPE_RADIAL, &to)) return -1;
        if (s->op == RMGUI_RECIPE_LINEAR)
            return rmgui_gradient_linear_to(target, clip, r, from, to, s->stops, s->stop_count, s->mode);
        return rmgui_gradient_radial_to(target, clip, r, from, to.x_q16, to.y_q16, s->stops, s->stop_count, s->mode);
    case RMGUI_RECIPE_IMAGE:
    case RMGUI_RECIPE_NINE_PATCH:
    case RMGUI_RECIPE_TILE:
        return image_step(target, s, r, clip, s->image_scale ? s->image_scale : style->scale_percent, c);
    case RMGUI_RECIPE_CONTOURS:
        if (!scratch || scratch->capacity < s->vertex_count || (s->vertex_count && !scratch->crossings)) return -1;
        return rmgui_draw_aa_contours_to(target, clip, s->vertices, s->vertex_count,
            s->rule, c[0], s->mode, scratch->crossings, scratch->capacity);
    case RMGUI_RECIPE_INK: *ink = c[0]; return 0;
    case RMGUI_RECIPE_TILE_PREMUL:
        /* Premultiplied repeating tile: unscaled, phase anchored to r. */
        if (!s->image || !s->image->pixels || s->image->width <= 0 || s->image->height <= 0 ||
            (uint64_t)s->image->width * (unsigned)s->image->height > SIZE_MAX / 4 ||
            (s->mode != RMGUI_DRAW_MODE_OVER && s->mode != RMGUI_DRAW_MODE_ADD) ||
            (s->source.w | s->source.h) != 0) return -1;
        rmgui_backdrop_tile_clipped_to(target, r, clip, s->image, s->origin_x, s->origin_y, s->mode);
        return 0;
    }
    return -1;
}

static int aliases(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    uintptr_t x, y;
    uint64_t n, m;
    if (!a || !b || a->width <= 0 || a->height <= 0 || b->width <= 0 || b->height <= 0) return 0;
    n = (uint64_t)a->width * (unsigned)a->height * 4;
    m = (uint64_t)b->width * (unsigned)b->height * 4;
    x = (uintptr_t)a->pixels; y = (uintptr_t)b->pixels;
    return x <= y ? y - x < n : x - y < m;
}

int rmgui_recipe_paint_to(rmgui_target_t *target, const rmgui_recipe_t *recipe,
    const rmgui_style_resolved_t *style, const rmgui_style_ext_resolved_t *properties,
    rmgui_rect_t bounds, rmgui_rect_t clip, rmgui_recipe_scratch_t *scratch, rmgui_color_t *ink)
{
    rmgui_fb_t empty = {0};
    rmgui_target_t dry = rmgui_target_cpu(&empty);
    rmgui_color_t selected;
    if (!target || !recipe || !style || style->scale_percent < 1 || style->scale_percent > 400 ||
        (recipe->count && !recipe->steps) || recipe->count > SIZE_MAX / sizeof *recipe->steps ||
        bounds.w < 0 || bounds.h < 0 || (style->states & ~RMGUI_STYLE_STATE_ALL) ||
        (target->kind != RMGUI_TARGET_CPU && target->kind != RMGUI_TARGET_RECORD) ||
        (target->kind == RMGUI_TARGET_CPU && (!target->destination.cpu ||
            target->destination.cpu->width < 0 || target->destination.cpu->height < 0 ||
            (uint64_t)target->destination.cpu->width * (unsigned)target->destination.cpu->height > SIZE_MAX / 4 ||
            (target->destination.cpu->width && target->destination.cpu->height &&
                !target->destination.cpu->pixels)))) return -1;
    selected = style->text;
    for (size_t i = 0; i < recipe->count; ++i) {
        const rmgui_recipe_step_t *s = &recipe->steps[i];
        if (target->kind == RMGUI_TARGET_CPU &&
            ((s->op >= RMGUI_RECIPE_IMAGE && s->op <= RMGUI_RECIPE_TILE) || s->op == RMGUI_RECIPE_TILE_PREMUL) &&
            (style->states & s->require) == s->require && !(style->states & s->exclude) &&
            aliases(target->destination.cpu, s->image)) return -1;
        if (step_to(&dry, s, style, properties, bounds, clip, scratch, &selected)) return -1;
    }
    selected = style->text;
    for (size_t i = 0; i < recipe->count; ++i)
        if (step_to(target, &recipe->steps[i], style, properties, bounds, clip, scratch, &selected)) return -1;
    if (target->kind == RMGUI_TARGET_RECORD && (!target->destination.record || target->destination.record->status != RMGUI_TARGET_OK)) return -1;
    if (ink) *ink = selected;
    return 0;
}

int rmgui_style_ext_bind_recipes(rmgui_style_ext_t *ext, size_t class_id,
    const rmgui_recipe_set_t *set)
{
    if (!rmgui_style_ext_class(ext, class_id)) return -1;
    if (set) {
        if ((set->count && !set->parts) || set->count > SIZE_MAX / sizeof *set->parts) return -1;
        for (size_t i = 0; i < set->count; ++i) {
            const rmgui_recipe_part_t *p = &set->parts[i];
            if (!p->recipe || (p->states & ~RMGUI_STYLE_STATE_ALL)) return -1;
            for (size_t j = 0; j < i; ++j)
                if (p->target == set->parts[j].target && p->part == set->parts[j].part &&
                    p->states == set->parts[j].states) return -1;
        }
    }
    ext->classes[class_id - RMGUI_STYLE_CLASS_COUNT].recipes = set;
    return 0;
}

int rmgui_style_resolve_recipes(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_ext_t *ext, size_t class_id, rmgui_style_class_t geometry,
    rmgui_style_states_t states, int font_px, int scale,
    rmgui_style_ext_resolved_t *properties, rmgui_style_resolved_t *out)
{
    const rmgui_style_ext_class_t *c = rmgui_style_ext_class(ext, class_id);
    rmgui_style_resolved_t result;
    if (!c || !properties || !out ||
        rmgui_style_resolve(snapshot, geometry, states, font_px, scale, &result)) return -1;
    if (rmgui_style_resolve_class(snapshot, ext, class_id, states, font_px, scale, properties)) return -1;
    result.recipes = c->recipes;
    result.recipe_properties = properties;
    *out = result;
    return 0;
}

const rmgui_recipe_t *rmgui__recipe_find(const rmgui_recipe_set_t *set,
    unsigned target, unsigned part, rmgui_style_states_t states)
{
    const rmgui_recipe_t *selected = NULL;
    unsigned best = 0;
    if (!set || !set->parts) return NULL;
    for (size_t i = 0; i < set->count; ++i) {
        const rmgui_recipe_part_t *p = &set->parts[i];
        unsigned bits = 0, mask = p->states;
        if (p->target != target || p->part != part || (states & mask) != mask) continue;
        for (; mask; mask >>= 1) bits += mask & 1u;
        if (!selected || bits > best) { selected = p->recipe; best = bits; }
    }
    return selected;
}

rmgui_color_t rmgui__recipe_ink(const rmgui_recipe_t *recipe,
    const rmgui_style_resolved_t *style)
{
    rmgui_color_t ink = style->text;
    for (size_t i = 0; i < recipe->count; ++i) {
        const rmgui_recipe_step_t *s = &recipe->steps[i];
        if (s->op == RMGUI_RECIPE_INK && (style->states & s->require) == s->require &&
            !(style->states & s->exclude)) {
            rmgui_color_t selected;
            if (color(s->color[0], style->recipe_properties, &selected) == 0) ink = selected;
        }
    }
    return ink;
}
