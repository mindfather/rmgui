#include "style_internal.h"
#include "image_fill_internal.h"
#include "draw.h"
#include "skin_internal.h"
#include "../gpu/draw_target.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int fail(char *error, size_t cap, const char *message)
{
    if (error != NULL && cap != 0)
        (void)snprintf(error, cap, "%s", message);
    return -1;
}

static int image_valid(const rmgui_skin_image_t *image)
{
    size_t i;
    if (image->name == NULL || image->name[0] < 'a' || image->name[0] > 'z' ||
        image->sheet == NULL || image->sheet->pixels == NULL ||
        image->sheet->width <= 0 || image->sheet->height <= 0 ||
        (uint64_t)image->sheet->width * (uint64_t)image->sheet->height > SIZE_MAX / 4)
        return 0;
    for (i = 1; i < RMGUI_SKIN_NAME_CAP; ++i) {
        unsigned char c = (unsigned char)image->name[i];
        if (c == 0) return 1;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return 0;
    }
    return 0;
}

int rmgui_skin_bind(const rmgui_skin_set_t *set,
                    const rmgui_skin_image_t *images, size_t image_count,
                    rmgui_skin_bound_t *scratch, size_t capacity,
                    rmgui_skin_binding_t *out, char *error, size_t error_cap)
{
    size_t i, j;
    if (out == NULL || !rmgui__skin_set_valid(set))
        return fail(error, error_cap, "invalid or unsorted skin declarations");
    if ((image_count != 0 && images == NULL) ||
        (set->count != 0 && scratch == NULL) || capacity < set->count)
        return fail(error, error_cap, "missing image table or skin scratch capacity");
    for (i = 0; i < image_count; ++i) {
        if (!image_valid(&images[i]))
            return fail(error, error_cap, "invalid skin image name or sheet");
        for (j = 0; j < i; ++j)
            if (strcmp(images[i].name, images[j].name) == 0)
                return fail(error, error_cap, "duplicate skin image name");
    }
    for (i = 0; i < set->count; ++i) {
        const rmgui_skin_t *s = &set->entries[i];
        const rmgui_fb_t *sheet = NULL;
        for (j = 0; j < image_count; ++j)
            if (strcmp(s->sheet, images[j].name) == 0) {
                sheet = images[j].sheet;
                break;
            }
        if (sheet == NULL)
            return fail(error, error_cap, "missing named skin sheet");
        if ((int64_t)s->source.x + s->source.w > sheet->width ||
            (int64_t)s->source.y + s->source.h > sheet->height)
            return fail(error, error_cap, "skin source exceeds sheet bounds");
        scratch[i] = (rmgui_skin_bound_t){s, sheet};
    }
    *out = (rmgui_skin_binding_t){scratch, set->count};
    if (error != NULL && error_cap != 0) error[0] = 0;
    return 0;
}

int rmgui_style_resolve_with_skins(const rmgui_style_snapshot_t *snapshot,
                    const rmgui_skin_binding_t *skins,
                    rmgui_style_class_t class_id, rmgui_style_states_t states,
                    int font_px, int scale_percent, rmgui_style_resolved_t *out)
{
    if (rmgui_style_resolve(snapshot, class_id, states,
                            font_px, scale_percent, out) != 0)
        return -1;
    out->skin = skins;
    out->skin_colors = skins != NULL ? &snapshot->colors : NULL;
    return 0;
}

static uint8_t normalized(rmgui_style_states_t states)
{
    static const rmgui_style_states_t priority[] = {
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_SELECTED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT
    };
    size_t i;
    uint8_t selected = (uint8_t)(states & RMGUI_STYLE_STATE_INACTIVE);
    for (i = 0; i < sizeof priority / sizeof priority[0]; ++i)
        if ((states & priority[i]) != 0)
            return (uint8_t)(selected | priority[i]);
    return selected;
}

static rmgui_color_t tint_role(const rmgui_style_colors_t *colors, unsigned role)
{
    switch (role) {
    case RMGUI_STYLE_ROLE_BACKGROUND: return colors->background;
    case RMGUI_STYLE_ROLE_PANEL: return colors->panel;
    case RMGUI_STYLE_ROLE_RAISED: return colors->raised;
    case RMGUI_STYLE_ROLE_HOVER: return colors->hover;
    case RMGUI_STYLE_ROLE_PRESSED: return colors->pressed;
    case RMGUI_STYLE_ROLE_TEXT: return colors->text;
    case RMGUI_STYLE_ROLE_TEXT_MUTED: return colors->text_muted;
    case RMGUI_STYLE_ROLE_BORDER: return colors->border;
    case RMGUI_STYLE_ROLE_BORDER_STRONG: return colors->border_strong;
    case RMGUI_STYLE_ROLE_ACCENT: return colors->accent;
    case RMGUI_STYLE_ROLE_FOCUS: return colors->focus;
    default: return (rmgui_color_t){255, 255, 255, 255};
    }
}

static const rmgui_skin_bound_t *find_part(const rmgui_skin_binding_t *binding,
                    unsigned target, unsigned part, unsigned states, int percent)
{
    rmgui_skin_t key = {0};
    size_t lo = 0, hi, chosen;
    const rmgui_skin_t *skin;
    if (binding == NULL || binding->entries == NULL || binding->count == 0)
        return NULL;
    key.target = (uint8_t)target; key.part = (uint8_t)part;
    key.states = normalized(states);
    hi = binding->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rmgui__skin_compare(binding->entries[mid].declaration, &key) < 0) lo = mid + 1;
        else hi = mid;
    }
    if (lo == binding->count) return NULL;
    chosen = lo;
    skin = binding->entries[chosen].declaration;
    if (skin->target != key.target || skin->part != key.part || skin->states != key.states)
        return NULL;
    while (skin->tier_percent < percent && chosen + 1 < binding->count) {
        const rmgui_skin_t *next = binding->entries[chosen + 1].declaration;
        if (next->target != key.target || next->part != key.part || next->states != key.states)
            break;
        skin = next; ++chosen;
    }
    return &binding->entries[chosen];
}

static unsigned lightness(rmgui_color_t c)
{
    return (54u * c.r * c.r + 183u * c.g * c.g + 19u * c.b * c.b) / 256;
}

static unsigned ink_contrast(rmgui_color_t ink, rmgui_color_t face)
{
    unsigned a = lightness(rmgui_draw_blend(face, ink)), b = lightness(face);
    return ((a > b ? a : b) + 3251) * 1024 / ((a > b ? b : a) + 3251);
}

rmgui_color_t rmgui__skin_title_ink(const rmgui_style_resolved_t *rs)
{
    const rmgui_skin_bound_t *b = find_part(rs->skin, RMGUI_SKIN_TARGET_WINDOW,
        RMGUI_SKIN_PART_TITLE, rs->states, rs->scale_percent);
    const rmgui_skin_t *e;
    const uint8_t *p;
    unsigned v;
    rmgui_color_t low, high, face, text, background;
    if (b == NULL || rs->skin_colors == NULL) return rs->text;
    e = b->declaration;
    if (e->tint_kind != RMGUI_SKIN_TINT_ROLE_RAMP) return rs->text;
    p = b->sheet->pixels + ((size_t)(e->source.y + e->source.h / 2) *
        (size_t)b->sheet->width + (size_t)(e->source.x + e->source.w / 2)) * 4;
    v = (54u * p[0] + 183u * p[1] + 19u * p[2]) / 256;
    low = tint_role(rs->skin_colors, e->tint.r);
    high = tint_role(rs->skin_colors, e->tint_role);
    face = (rmgui_color_t){
        (uint8_t)((low.r * (255 - v) + high.r * v + 127) / 255),
        (uint8_t)((low.g * (255 - v) + high.g * v + 127) / 255),
        (uint8_t)((low.b * (255 - v) + high.b * v + 127) / 255),
        (uint8_t)((low.a * (255 - v) + high.a * v + 127) / 255)};
    face.a = (uint8_t)((face.a * p[3] + 127) / 255);
    background = rs->skin_colors->background;
    text = rs->skin_colors->text;
    face = rmgui_draw_blend(background, face);
    return ink_contrast(background, face) > ink_contrast(text, face) ? background : text;
}

static int overlaps(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    uintptr_t x = (uintptr_t)a->pixels, y = (uintptr_t)b->pixels;
    uint64_t an, bn;
    if (a == b) return 1;
    if (a->pixels == NULL || b->pixels == NULL ||
        a->width <= 0 || a->height <= 0 || b->width <= 0 || b->height <= 0)
        return 0;
    an = (uint64_t)a->width * (uint64_t)a->height * 4;
    bn = (uint64_t)b->width * (uint64_t)b->height * 4;
    return x <= y ? (uint64_t)(y - x) < an : (uint64_t)(x - y) < bn;
}

int rmgui_skin_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y)
{
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    int scale;
    int64_t ratio;
    rmgui_color_t tint = {255, 255, 255, 255};
    if (fb == NULL || rs == NULL || rs->skin == NULL ||
        (fb->kind == RMGUI_TARGET_CPU && fb->destination.cpu == NULL) ||
        rs->skin->entries == NULL || rs->skin->count == 0 ||
        target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT ||
        dst.w <= 0 || dst.h <= 0 || clip.w <= 0 || clip.h <= 0)
        return 0;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states, rs->scale_percent);
    if (bound == NULL) return 0;
    skin = bound->declaration;
    if (fb->kind == RMGUI_TARGET_CPU && overlaps(fb->destination.cpu, bound->sheet)) return 0;
    ratio = ((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) /
            skin->tier_percent;
    scale = ratio < 1 ? 1 : ratio > INT_MAX ? INT_MAX : (int)ratio;
    if (skin->tint_kind == RMGUI_SKIN_TINT_LITERAL) tint = skin->tint;
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE && rs->skin_colors != NULL)
        tint = tint_role(rs->skin_colors, skin->tint_role);
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL) {
        rmgui_color_t low = {0, 0, 0, 255}, face = {128, 128, 128, 255};
        rmgui_color_t high = {255, 255, 255, 255};
        rmgui_nine_patch_t patch = {
            {skin->left, skin->top, skin->right, skin->bottom},
            skin->tile_edges, skin->tile_center, skin->skip_center
        };
        if (rs->skin_colors != NULL) {
            low = tint_role(rs->skin_colors, skin->tint.r);
            face = tint_role(rs->skin_colors, skin->tint_role);
            high = tint_role(rs->skin_colors, skin->tint.g);
            if (54u * low.r * low.r + 183u * low.g * low.g + 19u * low.b * low.b >
                54u * high.r * high.r + 183u * high.g * high.g + 19u * high.b * high.b) {
                rmgui_color_t swap = low; low = high; high = swap;
            }
        }
        if (skin->mode == RMGUI_SKIN_TILE)
            return rmgui__draw_tile_bevel_to(fb, clip, dst, bound->sheet, skin->source,
                       origin_x, origin_y, scale, low, face, high) == 0;
        return rmgui__draw_nine_patch_bevel_to(fb, clip, dst, bound->sheet, skin->source,
                   &patch, scale, low, face, high) == 0;
    }
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP) {
        rmgui_color_t low = {0, 0, 0, 255}, high = {255, 255, 255, 255};
        rmgui_nine_patch_t patch = {
            {skin->left, skin->top, skin->right, skin->bottom},
            skin->tile_edges, skin->tile_center, skin->skip_center
        };
        if (rs->skin_colors != NULL) {
            low = tint_role(rs->skin_colors, skin->tint.r);
            high = tint_role(rs->skin_colors, skin->tint_role);
        }
        if (skin->mode == RMGUI_SKIN_TILE)
            return rmgui__draw_tile_ramp_to(fb, clip, dst, bound->sheet, skin->source,
                       origin_x, origin_y, scale, low, high) == 0;
        return rmgui__draw_nine_patch_ramp_to(fb, clip, dst, bound->sheet, skin->source,
                   &patch, scale, low, high) == 0;
    }
    if (skin->mode == RMGUI_SKIN_TILE)
        return rmgui_draw_tile_to(fb, clip, dst, bound->sheet, skin->source,
                               origin_x, origin_y, scale, tint) == 0;
    {
        rmgui_nine_patch_t patch = {
            {skin->left, skin->top, skin->right, skin->bottom},
            skin->tile_edges, skin->tile_center, skin->skip_center
        };
        return rmgui_draw_nine_patch_to(fb, clip, dst, bound->sheet, skin->source,
                                     &patch, scale, tint) == 0;
    }
}

int rmgui_skin_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y)
{
    rmgui_target_t destination = rmgui_target_cpu(fb);
    if (fb == NULL) return 0;
    return rmgui_skin_paint_to(&destination, rs, target, part, states, dst,
                               clip, origin_x, origin_y);
}
