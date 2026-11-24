#include "style_internal.h"
#include "image_fill_internal.h"
#include "draw.h"
#include "skin_internal.h"
#include "draw_target.h"
#include "draw_math.h"
#include "recipe_internal.h"
#include "target_source_internal.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char rmgui__skin_lion_sheets[3][sizeof "lion-150"] = {"lion", "lion-150", "lion-200"};

static _Thread_local rmgui__skin_stamp_lookup_t skin_stamps;

rmgui__skin_stamp_lookup_t rmgui__skin_stamp_scope(rmgui__skin_stamp_lookup_t lookup)
{
    rmgui__skin_stamp_lookup_t previous = skin_stamps;
    skin_stamps = lookup;
    return previous;
}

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
    for (i = 1; ; ++i) {
        unsigned char c = (unsigned char)image->name[i];
        if (c == 0) return 1;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return 0;
    }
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

static int face_corner_radius(const rmgui_skin_binding_t *skins,
                              rmgui_style_class_t class_id, int scale_percent);

int rmgui_style_resolve_with_skins(const rmgui_style_snapshot_t *snapshot,
                    const rmgui_skin_binding_t *skins,
                    rmgui_style_class_t class_id, rmgui_style_states_t states,
                    int font_px, int scale_percent, rmgui_style_resolved_t *out)
{
    int radius;
    if (rmgui_style_resolve(snapshot, class_id, states,
                            font_px, scale_percent, out) != 0)
        return -1;
    out->skin = skins;
    out->skin_colors = skins != NULL ? &snapshot->colors : NULL;
    radius = face_corner_radius(skins, class_id, scale_percent);
    if (radius >= 0)
        out->corner_radius = radius;
    return 0;
}

static uint8_t normalized(rmgui_style_states_t states)
{
    static const rmgui_style_states_t priority[] = {
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_SELECTED,
        RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_HOVER,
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

static int has_perimeter(const rmgui_skin_t *skin)
{
    return skin->mode == RMGUI_SKIN_NINE_PATCH &&
        (skin->left | skin->top | skin->right | skin->bottom) != 0;
}

static const rmgui_skin_bound_t *find_state(const rmgui_skin_binding_t *binding,
                    unsigned target, unsigned part, unsigned states, int percent)
{
    rmgui_skin_t key = {0};
    size_t lo = 0, hi, chosen;
    const rmgui_skin_t *skin;
    if (binding == NULL || binding->entries == NULL || binding->count == 0)
        return NULL;
    key.target = (uint8_t)target; key.part = (uint8_t)part;
    key.states = (uint8_t)states;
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

static const rmgui_skin_bound_t *find_part(const rmgui_skin_binding_t *binding,
                    unsigned target, unsigned part, unsigned states, int percent)
{
    const rmgui_skin_bound_t *selected;
    if (!(states & RMGUI_STYLE_STATE_DISABLED) &&
        (states & RMGUI_STYLE_STATE_SELECTED) &&
        (states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED))) {
        selected = find_state(binding, target, part, normalized(states), percent);
        if (selected != NULL && has_perimeter(selected->declaration)) return selected;
        states &= ~RMGUI_STYLE_STATE_SELECTED;
    }
    return find_state(binding, target, part, normalized(states), percent);
}

static int bound_scale(const rmgui_style_resolved_t *rs, const rmgui_skin_t *skin)
{
    int64_t ratio = ((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) /
        skin->tier_percent;
    return ratio < 1 ? 1 : ratio > INT_MAX ? INT_MAX : (int)ratio;
}

static int dropdown_well_width(const rmgui_skin_t *skin, int width, int scale)
{
    const char *sheet = skin->sheet;
    if (sheet != rmgui__skin_lion_sheets[0] && sheet != rmgui__skin_lion_sheets[1] &&
        sheet != rmgui__skin_lion_sheets[2]) return 0;
    int64_t left, right;
    rmgui__fill_borders(width, skin->left, skin->right, scale, &left, &right);
    return (int)right;
}

int rmgui__skin_dropdown_well(const rmgui_style_resolved_t *rs)
{
    if (rs->skin == NULL || rmgui__recipe_find(rs->recipes, RMGUI_SKIN_TARGET_DROPDOWN,
            RMGUI_SKIN_PART_FACE, rs->states) != NULL) return 0;
    const rmgui_skin_bound_t *bound = find_part(rs->skin, RMGUI_SKIN_TARGET_DROPDOWN,
        RMGUI_SKIN_PART_FACE, rs->states, rs->scale_percent);
    if (bound == NULL) return 0;
    return dropdown_well_width(bound->declaration, INT_MAX, bound_scale(rs, bound->declaration));
}

/* Largest quadrant edge, source px, face_corner_radius reads. */
#define CORNER_SCAN_MAX 64

/* The corner radius, device px, of the silhouette the bound art of
 * `class_id`'s face draws at `scale_percent`, or -1 when the class has no
 * single face silhouette or no corner-preserving art is bound.
 *
 * The art's top left quadrant holds one quarter of the rounded outline,
 * wherever its nine-patch insets fall. Row by row, the pixels of alpha below
 * 128 that run from the left edge, while no row's run exceeds the one above
 * it, are the outside. When the runs reach 0 the whole corner was seen and
 * its pixels number r^2 (1 - pi/4) whatever the anti-aliasing: r is that
 * count inverted. When a translucent outline ends the runs early, each of the
 * first CORNER_ROWS rows alone gives r = (x + t) + sqrt(2 x t) for a run x
 * on the row centred t = y + 1/2 below the top, and r is their mean. Either
 * way r is in 1/16 px, capped at the quadrant, then scaled as painting
 * scales physical corners. */
#define CORNER_ROWS 4
static int face_corner_radius(const rmgui_skin_binding_t *skins,
                              rmgui_style_class_t class_id, int scale_percent)
{
    unsigned target;
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    int width, height, outside = 0, previous, rows = 0, closed = 0, x, y;
    int64_t scale, radius_q4, rows_q4 = 0, limit_q4;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON: target = RMGUI_SKIN_TARGET_BUTTON; break;
    case RMGUI_STYLE_CLASS_DROPDOWN: target = RMGUI_SKIN_TARGET_DROPDOWN; break;
    case RMGUI_STYLE_CLASS_LIST_ROW: target = RMGUI_SKIN_TARGET_LIST_ROW; break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD: target = RMGUI_SKIN_TARGET_TEXT_FIELD; break;
    case RMGUI_STYLE_CLASS_TAB: target = RMGUI_SKIN_TARGET_TAB; break;
    case RMGUI_STYLE_CLASS_WINDOW: target = RMGUI_SKIN_TARGET_WINDOW; break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: target = RMGUI_SKIN_TARGET_CONTEXT_MENU; break;
    default: return -1;
    }
    bound = find_state(skins, target, RMGUI_SKIN_PART_FACE, 0, scale_percent);
    if (bound == NULL) return -1;
    skin = bound->declaration;
    if (skin->mode != RMGUI_SKIN_NINE_PATCH || skin->left == 0 || skin->top == 0)
        return 0;
    width = skin->source.w / 2 < CORNER_SCAN_MAX ? skin->source.w / 2 : CORNER_SCAN_MAX;
    height = skin->source.h / 2 < CORNER_SCAN_MAX ? skin->source.h / 2 : CORNER_SCAN_MAX;
    limit_q4 = 16 * (width < height ? width : height);
    for (y = 0, previous = width; y < height; ++y) {
        const uint8_t *row = bound->sheet->pixels +
            ((size_t)(skin->source.y + y) * (size_t)bound->sheet->width +
             (size_t)skin->source.x) * 4;
        for (x = 0; x < width && row[(size_t)x * 4 + 3] < 128; ++x)
            ;
        if (x == 0) {
            closed = 1;
            break;
        }
        if (x > previous) break;
        outside += previous = x;
        if (rows < CORNER_ROWS) {
            rows_q4 += 16 * (x + y) + 8 +
                isqrt_bounded((int64_t)x * (2 * y + 1) * 256, limit_q4);
            ++rows;
        }
    }
    if (closed || y == height)
        radius_q4 = isqrt_bounded((int64_t)outside * 2560000 / 2146, limit_q4);
    else
        radius_q4 = rows ? rows_q4 / rows : 0;
    if (radius_q4 > limit_q4) radius_q4 = limit_q4;
    scale = ((int64_t)scale_percent * 100 + skin->tier_percent / 2) / skin->tier_percent;
    if (scale < 1) scale = 1;
    return (int)((radius_q4 * scale + 800) / 1600);
}

/* WCAG sRGB transfer, rounded to linear Q24; painting performs no powers. */
static const uint32_t srgb_linear[256] = {
    0, 5092, 10185, 15277, 20369, 25462, 30554, 35646,
    40739, 45831, 50923, 56146, 61682, 67524, 73676, 80144,
    86931, 94043, 101483, 109255, 117364, 125813, 134607, 143749,
    153244, 163095, 173306, 183880, 194821, 206133, 217819, 229883,
    242327, 255157, 268373, 281981, 295983, 310382, 325182, 340386,
    355996, 372016, 388449, 405298, 422565, 440255, 458369, 476910,
    495881, 515286, 535127, 555406, 576126, 597291, 618902, 640963,
    663476, 686443, 709868, 733752, 758099, 782910, 808189, 833938,
    860159, 886854, 914027, 941680, 969814, 998433, 1027538, 1057133,
    1087218, 1117798, 1148873, 1180447, 1212520, 1245097, 1278179, 1311767,
    1345865, 1380475, 1415598, 1451237, 1487394, 1524071, 1561270, 1598994,
    1637244, 1676023, 1715332, 1755173, 1795550, 1836463, 1877915, 1919907,
    1962442, 2005522, 2049149, 2093324, 2138049, 2183328, 2229161, 2275550,
    2322497, 2370005, 2418074, 2466708, 2515908, 2565675, 2616012, 2666920,
    2718402, 2770458, 2823092, 2876304, 2930097, 2984472, 3039432, 3094977,
    3151110, 3207832, 3265145, 3323052, 3381553, 3440650, 3500346, 3560641,
    3621538, 3683038, 3745144, 3807855, 3871176, 3935106, 3999648, 4064803,
    4130573, 4196960, 4263965, 4331589, 4399836, 4468706, 4538200, 4608321,
    4679069, 4750448, 4822457, 4895099, 4968376, 5042288, 5116838, 5192027,
    5267856, 5344328, 5421443, 5499204, 5577611, 5656667, 5736372, 5816729,
    5897738, 5979402, 6061722, 6144699, 6228335, 6312631, 6397589, 6483210,
    6569496, 6656448, 6744068, 6832357, 6921317, 7010948, 7101253, 7192233,
    7283889, 7376223, 7469237, 7562930, 7657306, 7752366, 7848110, 7944540,
    8041658, 8139465, 8237963, 8337152, 8437035, 8537612, 8638885, 8740855,
    8843524, 8946893, 9050964, 9155737, 9261215, 9367397, 9474287, 9581885,
    9690192, 9799210, 9908940, 10019383, 10130542, 10242416, 10355008, 10468318,
    10582349, 10697100, 10812575, 10928773, 11045697, 11163346, 11281724, 11400831,
    11520668, 11641236, 11762538, 11884573, 12007344, 12130852, 12255098, 12380082,
    12505807, 12632274, 12759484, 12887438, 13016137, 13145583, 13275776, 13406719,
    13538412, 13670857, 13804054, 13938006, 14072712, 14208175, 14344396, 14481375,
    14619114, 14757615, 14896878, 15036905, 15177696, 15319253, 15461578, 15604671,
    15748533, 15893166, 16038571, 16184750, 16331702, 16479430, 16627934, 16777216
};

static unsigned lightness(rmgui_color_t c)
{
    return (unsigned)((2126ull * srgb_linear[c.r] + 7152ull * srgb_linear[c.g] +
                       722ull * srgb_linear[c.b] + 5000) / 10000);
}

static unsigned luminance_contrast(unsigned a, unsigned b)
{
    return (unsigned)(((uint64_t)(a > b ? a : b) + 838861) * 1024 /
                       ((a > b ? b : a) + 838861));
}

static unsigned ink_contrast(rmgui_color_t ink, rmgui_color_t face)
{
    return luminance_contrast(lightness(rmgui_draw_blend(face, ink)), lightness(face));
}

static unsigned covered_ink_contrast(rmgui_color_t ink, rmgui_color_t face,
                                     unsigned face_luminance)
{
    ink.a = (uint8_t)((ink.a * 250u + 127) / 255);
    return luminance_contrast(lightness(rmgui_draw_blend(face, ink)), face_luminance);
}

static rmgui_color_t muted_mix(rmgui_color_t muted, rmgui_color_t ink, unsigned amount)
{
    return (rmgui_color_t){
        (uint8_t)((muted.r * (255 - amount) + ink.r * amount + 127) / 255),
        (uint8_t)((muted.g * (255 - amount) + ink.g * amount + 127) / 255),
        (uint8_t)((muted.b * (255 - amount) + ink.b * amount + 127) / 255),
        (uint8_t)((muted.a * (255 - amount) + ink.a * amount + 127) / 255)};
}

typedef struct {
    const rmgui_fb_t *sheet;
    rmgui_rect_t fill;
    rmgui_color_t background, tint, low, middle;
    int stops;
} ink_surface_t;

static int readable_surface(const ink_surface_t *surface, rmgui_color_t candidate,
                             rmgui_color_t enabled)
{
    unsigned char pixels[64 * 4];
    for (int y = surface->fill.y; y < surface->fill.y + surface->fill.h; ++y)
        for (int x = surface->fill.x; x < surface->fill.x + surface->fill.w;) {
            int width = surface->fill.x + surface->fill.w - x;
            rmgui_fb_t row;
            if (width > 64) width = 64;
            row = (rmgui_fb_t){width, 1, pixels};
            if (rmgui__fill_sprite(&row, surface->sheet, (rmgui_rect_t){x, y, width, 1},
                3, 100, surface->tint, surface->stops >= 2 ? &surface->low : NULL,
                surface->stops == 3 ? &surface->middle : NULL, 0, 0) != 0) return 0;
            for (int i = 0; i < width; ++i) {
                rmgui_color_t face = {pixels[i * 4], pixels[i * 4 + 1],
                    pixels[i * 4 + 2], pixels[i * 4 + 3]};
                unsigned luminance, contrast;
                face = rmgui_draw_blend(surface->background, face);
                luminance = lightness(face);
                contrast = covered_ink_contrast(candidate, face, luminance);
                if (contrast < 2048 ||
                    contrast >= covered_ink_contrast(enabled, face, luminance)) return 0;
            }
            x += width;
        }
    return 1;
}

static rmgui_color_t disabled_ink(rmgui_color_t muted, rmgui_color_t enabled,
                                  rmgui_color_t face, const ink_surface_t *surface)
{
    unsigned face_luminance = lightness(face);
    unsigned limit = covered_ink_contrast(enabled, face, face_luminance), best = 1024;
    rmgui_color_t result = enabled;
    result.a = 0;
    for (unsigned amount = 0; amount < 255; ++amount) {
        rmgui_color_t candidate = muted_mix(muted, enabled, amount);
        unsigned contrast = covered_ink_contrast(candidate, face, face_luminance);
        if (contrast >= limit) continue;
        if (contrast >= 2048 && readable_surface(surface, candidate, enabled)) return candidate;
        if (contrast > best) { result = candidate; best = contrast; }
    }
    /* Equal/over-strong muted roles need fading rather than more role mixing. */
    for (unsigned alpha = 1; alpha < 255; ++alpha) {
        rmgui_color_t candidate = enabled;
        unsigned contrast;
        candidate.a = (uint8_t)((enabled.a * alpha + 127) / 255);
        contrast = covered_ink_contrast(candidate, face, face_luminance);
        if (contrast >= limit) continue;
        if (contrast >= 2048 && readable_surface(surface, candidate, enabled)) return candidate;
        if (contrast > best) { result = candidate; best = contrast; }
    }
    return result;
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

static int opaque_source(const rmgui_style_resolved_t *rs,
                           const rmgui_skin_bound_t *bound, rmgui_rect_t source)
{
    const rmgui_skin_t *skin = bound->declaration;
    if (((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) /
        skin->tier_percent > 400) return 0;
    if (skin->tint_kind == RMGUI_SKIN_TINT_LITERAL && skin->tint.a != 255) return 0;
    if (rs->skin_colors != NULL && skin->tint_kind >= RMGUI_SKIN_TINT_ROLE) {
        if (tint_role(rs->skin_colors, skin->tint_role).a != 255) return 0;
        if (skin->tint_kind >= RMGUI_SKIN_TINT_ROLE_RAMP &&
            tint_role(rs->skin_colors, skin->tint.r).a != 255) return 0;
        if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL &&
            tint_role(rs->skin_colors, skin->tint.g).a != 255) return 0;
    }
    for (int y = 0; y < source.h; ++y) {
        const uint8_t *row = bound->sheet->pixels +
            ((size_t)(source.y + y) * (size_t)bound->sheet->width +
             (size_t)source.x) * 4;
        for (int x = 0; x < source.w; ++x)
            if (row[(size_t)x * 4 + 3] != 255) return 0;
    }
    return 1;
}

int rmgui_skin_is_opaque(const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states)
{
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    if (rs == NULL || target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT) return 0;
    if (rmgui__recipe_find(rs->recipes, (unsigned)target, (unsigned)part, states)) return 0;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states, rs->scale_percent);
    if (bound == NULL) return 0;
    skin = bound->declaration;
    if (skin->mode == RMGUI_SKIN_NINE_PATCH &&
        (skin->skip_center || skin->left + skin->right >= skin->source.w ||
         skin->top + skin->bottom >= skin->source.h)) return 0;
    return opaque_source(rs, bound, skin->source);
}

int rmgui__skin_bound(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states)
{
    if (rs == NULL || target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT) return 0;
    if (rmgui__recipe_find(rs->recipes, (unsigned)target, (unsigned)part, states)) return 1;
    return find_part(rs->skin, (unsigned)target, (unsigned)part, states,
                     rs->scale_percent) != NULL;
}

rmgui_rect_t rmgui__skin_opaque_center(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states, rmgui_rect_t dst)
{
    rmgui_rect_t empty = {0, 0, 0, 0}, source;
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    int64_t scale, left, top, right, bottom;
    if (rs == NULL || dst.w <= 0 || dst.h <= 0 ||
        target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT) return empty;
    if (rmgui__recipe_find(rs->recipes, (unsigned)target, (unsigned)part, states)) return empty;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states, rs->scale_percent);
    if (bound == NULL) return empty;
    skin = bound->declaration;
    if (skin->mode != RMGUI_SKIN_NINE_PATCH || skin->skip_center) return empty;
    source = skin->source;
    source.x += skin->left; source.y += skin->top;
    source.w -= skin->left + skin->right;
    source.h -= skin->top + skin->bottom;
    if (source.w <= 0 || source.h <= 0 || !opaque_source(rs, bound, source)) return empty;
    scale = ((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) / skin->tier_percent;
    if (scale < 1) scale = 1;
    left = ((int64_t)skin->left * scale + 50) / 100;
    top = ((int64_t)skin->top * scale + 50) / 100;
    right = ((int64_t)skin->right * scale + 50) / 100;
    bottom = ((int64_t)skin->bottom * scale + 50) / 100;
    if (left + right >= dst.w || top + bottom >= dst.h ||
        (int64_t)dst.x + left > INT_MAX || (int64_t)dst.y + top > INT_MAX) return empty;
    return (rmgui_rect_t){dst.x + (int)left, dst.y + (int)top,
        dst.w - (int)(left + right), dst.h - (int)(top + bottom)};
}

#define SPRITE_CAP 416
#define INK_CAP 96
#define SPRITE_BUCKETS 512
typedef struct {
    const uint8_t *pixels;
    int sheet_width, sheet_height, width, height, scale, origin_x, origin_y;
    rmgui_rect_t source;
    rmgui_nine_patch_t patch;
    rmgui_color_t tint, low, middle;
    unsigned flags;
} sprite_key_t;
typedef struct {
    sprite_key_t key;
    size_t offset, bytes;
    uint64_t age;
    unsigned next;
} sprite_entry_t;
typedef struct { int x, width, flags; unsigned offset; } sprite_run_t;
typedef struct {
    size_t offset, pixel_bytes;
    int width, height;
    unsigned flags;
} sprite_part_t;
typedef struct {
    const uint8_t *pixels;
    int sheet_width, sheet_height;
    rmgui_rect_t fill;
    rmgui_color_t tint, low, middle, background, text, enabled, muted;
    unsigned stops, disabled;
} ink_key_t;
typedef struct {
    ink_key_t key;
    rmgui_color_t color;
    uint64_t age;
} ink_entry_t;
struct rmgui_skin_cache {
    uint8_t *pixels;
    size_t capacity;
    uint64_t clock;
    unsigned buckets[SPRITE_BUCKETS];
    sprite_entry_t entries[SPRITE_CAP];
    ink_entry_t inks[INK_CAP];
};
_Static_assert(sizeof(rmgui_skin_cache_t) <= 64u * 1024u, "bounded skin cache metadata");
static _Thread_local rmgui_skin_cache_t *sprite_scope;

rmgui_skin_cache_t *rmgui_skin_cache_create(size_t byte_capacity)
{
    rmgui_skin_cache_t *cache;
    if (byte_capacity == 0 || byte_capacity > SIZE_MAX - sizeof *cache)
        return NULL;
    cache = calloc(1, sizeof *cache + byte_capacity);
    if (cache == NULL) return NULL;
    cache->pixels = (uint8_t *)(cache + 1);
    cache->capacity = byte_capacity;
    return cache;
}

void rmgui_skin_cache_destroy(rmgui_skin_cache_t *cache)
{
    free(cache);
}

void rmgui_skin_cache_clear(rmgui_skin_cache_t *cache)
{
    if (cache == NULL) return;
    memset(cache->entries, 0, sizeof cache->entries);
    memset(cache->buckets, 0, sizeof cache->buckets);
    memset(cache->inks, 0, sizeof cache->inks);
    cache->clock = 0;
}

rmgui_skin_cache_t *rmgui_skin_cache_scope(rmgui_skin_cache_t *cache)
{
    rmgui_skin_cache_t *previous = sprite_scope;
    sprite_scope = cache;
    return previous;
}

static unsigned sprite_hash(const sprite_key_t *key)
{
    const uint8_t *bytes = (const uint8_t *)key;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof *key; ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    return hash % SPRITE_BUCKETS;
}

static void sprite_rehash(rmgui_skin_cache_t *cache)
{
    memset(cache->buckets, 0, sizeof cache->buckets);
    for (unsigned i = 0; i < SPRITE_CAP; ++i) {
        sprite_entry_t *entry = &cache->entries[i];
        unsigned bucket;
        if (entry->bytes == 0) continue;
        bucket = sprite_hash(&entry->key);
        entry->next = cache->buckets[bucket];
        cache->buckets[bucket] = i + 1;
    }
}

static int sprite_oldest(const rmgui_skin_cache_t *cache, int except)
{
    int oldest = -1;
    for (int i = 0; i < SPRITE_CAP; ++i)
        if (i != except && cache->entries[i].bytes != 0 &&
            (oldest < 0 || cache->entries[i].age < cache->entries[oldest].age))
            oldest = i;
    return oldest;
}

/* The growing entry is last in arena order, so compaction preserves its data. */
static int sprite_reserve(rmgui_skin_cache_t *cache, int index, size_t bytes)
{
    int order[SPRITE_CAP], count = 0;
    size_t used = 0;
    sprite_entry_t *entry = &cache->entries[index];
    if (bytes > cache->capacity) return -1;
    for (int i = 0; i < SPRITE_CAP; ++i) used += cache->entries[i].bytes;
    while (used - entry->bytes > cache->capacity - bytes) {
        int victim = sprite_oldest(cache, index);
        if (victim < 0) return -1;
        used -= cache->entries[victim].bytes;
        cache->entries[victim].bytes = 0;
    }
    for (int i = 0; i < SPRITE_CAP; ++i) {
        int j;
        if (cache->entries[i].bytes == 0) continue;
        j = count++;
        while (j > 0 && cache->entries[order[j - 1]].offset > cache->entries[i].offset) {
            order[j] = order[j - 1]; --j;
        }
        order[j] = i;
    }
    used = 0;
    for (int i = 0; i < count; ++i) {
        sprite_entry_t *move = &cache->entries[order[i]];
        memmove(cache->pixels + used, cache->pixels + move->offset, move->bytes);
        move->offset = used;
        used += move->bytes;
    }
    if (entry->bytes == 0) entry->offset = used;
    entry->bytes = bytes;
    return 0;
}

static int sprite_alpha(unsigned alpha)
{
    return alpha == 0 ? 0 : alpha == 255 ? 1 : 2;
}

static void sprite_run_emit(uint8_t *pixels, const uint8_t *row, int x, int width,
                             int flags, sprite_run_t *runs, size_t *count, size_t *packed)
{
    size_t bytes = (flags & 2) ? 4 : (size_t)width * 4;
    if (runs != NULL) {
        runs[*count] = (sprite_run_t){x, width, flags, (unsigned)(*packed / 4)};
        memmove(pixels + *packed, row + (size_t)x * 4, bytes);
    }
    *packed += bytes;
    ++*count;
}

static size_t sprite_runs(int width, int height, uint8_t *pixels,
                           unsigned *rows, sprite_run_t *runs, size_t *packed_bytes)
{
    size_t count = 0, packed = 0;
    for (int y = 0; y < height; ++y) {
        const uint8_t *row = pixels + (size_t)y * (size_t)width * 4;
        if (rows != NULL) rows[y] = (unsigned)count;
        for (int x = 0; x < width;) {
            int end = x + 1, kind = sprite_alpha(row[(size_t)x * 4 + 3]);
            while (end < width && sprite_alpha(row[(size_t)end * 4 + 3]) == kind)
                ++end;
            if (kind != 0) {
                int literal = x;
                for (int at = x; at < end;) {
                    int solid = at + 1;
                    while (solid < end &&
                        memcmp(row + (size_t)at * 4, row + (size_t)solid * 4, 4) == 0)
                        ++solid;
                    if (solid - at >= 4 || (at == 0 && solid == width)) {
                        if (literal < at)
                            sprite_run_emit(pixels, row, literal, at - literal, kind == 1,
                                            runs, &count, &packed);
                        sprite_run_emit(pixels, row, at, solid - at, (kind == 1) | 2,
                                        runs, &count, &packed);
                        literal = solid;
                    }
                    at = solid;
                }
                if (literal < end)
                    sprite_run_emit(pixels, row, literal, end - literal, kind == 1,
                                    runs, &count, &packed);
            }
            x = end;
        }
    }
    if (rows != NULL) rows[height] = (unsigned)count;
    if (packed_bytes != NULL) *packed_bytes = packed;
    return count;
}

static void sprite_tile_blit(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                             const uint8_t *pixels, const sprite_part_t *part)
{
    int x0, x1, y0, y1;
    int64_t left = dst.x > clip.x ? dst.x : clip.x;
    int64_t top = dst.y > clip.y ? dst.y : clip.y;
    int64_t right = (int64_t)dst.x + dst.w, bottom = (int64_t)dst.y + dst.h;
    int width = part->width, height = part->height;
    const unsigned *rows = (const unsigned *)(pixels + part->pixel_bytes);
    const sprite_run_t *runs = (const sprite_run_t *)(rows + (size_t)height + 1);
    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
    if (bottom > (int64_t)clip.y + clip.h) bottom = (int64_t)clip.y + clip.h;
    if (fb->pixels == NULL || !clip_span(left, right, fb->width, &x0, &x1) ||
        !clip_span(top, bottom, fb->height, &y0, &y1)) return;
    for (int y = y0; y < y1; ++y) {
        unsigned row = (unsigned)(((int64_t)y - dst.y) % height);
        if (rows[row + 1] - rows[row] == 1 && (runs[rows[row]].flags & 2) &&
            runs[rows[row]].x == 0 && runs[rows[row]].width == width) {
            const uint8_t *s = pixels + (size_t)runs[rows[row]].offset * 4;
            int end = y + 1;
            while (end < y1) {
                unsigned next = (unsigned)(((int64_t)end - dst.y) % height);
                if (rows[next + 1] - rows[next] != 1 || !(runs[rows[next]].flags & 2) ||
                    runs[rows[next]].x != 0 || runs[rows[next]].width != width ||
                    memcmp(s, pixels + (size_t)runs[rows[next]].offset * 4, 4) != 0)
                    break;
                ++end;
            }
            blend_rect(fb, x0, y, x1, end, s[0], s[1], s[2], s[3]);
            y = end - 1;
            continue;
        }
        if (rows[row + 1] - rows[row] == 1 && runs[rows[row]].flags == 1 &&
            runs[rows[row]].x == 0 && runs[rows[row]].width == width) {
            uint8_t *d = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x0) * 4;
            const uint8_t *s = pixels + (size_t)runs[rows[row]].offset * 4;
            size_t total = (size_t)(x1 - x0) * 4, done;
            int offset = (int)(((int64_t)x0 - dst.x) % width);
            if (y > y0) {
                unsigned previous = (unsigned)(((int64_t)y - 1 - dst.y) % height);
                if (rows[previous + 1] - rows[previous] == 1 &&
                    runs[rows[previous]].flags == 1 && runs[rows[previous]].width == width &&
                    memcmp(s, pixels + (size_t)runs[rows[previous]].offset * 4,
                           (size_t)width * 4) == 0) {
                    memcpy(d, d - (size_t)fb->width * 4, total);
                    continue;
                }
            }
            done = (size_t)(width - offset) * 4;
            if (done > total) done = total;
            memcpy(d, s + (size_t)offset * 4, done);
            if (done < total && offset != 0) {
                size_t count = (size_t)offset * 4;
                if (count > total - done) count = total - done;
                memcpy(d + done, s, count);
                done += count;
            }
            while (done < total) {
                size_t count = total - done < done ? total - done : done;
                memcpy(d + done, d, count);
                done += count;
            }
            continue;
        }
        for (int64_t base = (int64_t)x0 - ((int64_t)x0 - dst.x) % width; base < x1; base += width) {
            for (unsigned i = rows[row]; i < rows[row + 1]; ++i) {
                int64_t a = base + runs[i].x, b = a + runs[i].width;
                uint8_t *d;
                const uint8_t *s;
                if (a < x0) a = x0;
                if (b > x1) b = x1;
                if (a >= b) continue;
                d = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)a) * 4;
                s = pixels + (size_t)runs[i].offset * 4;
                if (runs[i].flags & 2) {
                    blend_rect(fb, (int)a, y, (int)b, y + 1, s[0], s[1], s[2], s[3]);
                } else {
                    s += (size_t)(a - base - runs[i].x) * 4;
                    if (runs[i].flags & 1) memcpy(d, s, (size_t)(b - a) * 4);
                    else for (; a < b; ++a, d += 4, s += 4)
                        blend_over(d, s[0], s[1], s[2], s[3]);
                }
            }
        }
    }
}

static int sprite_boundary(int at, int count, int extent)
{
    int64_t numerator;
    if (at <= 0) return 0;
    if (at >= count || count <= 1 || extent <= 1) return extent;
    numerator = (int64_t)at * (extent - 1) - (extent - 1) / 2;
    return (int)((numerator + count - 2) / (count - 1));
}

static void sprite_stretch_blit(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                                 const uint8_t *pixels, const sprite_part_t *part)
{
    int width = part->width, height = part->height;
    const unsigned *rows = (const unsigned *)(pixels + part->pixel_bytes);
    const sprite_run_t *runs = (const sprite_run_t *)(rows + (size_t)height + 1);
    int stretch_x = (part->flags & 16) != 0;
    int stretch_y = (part->flags & 32) != 0;
    clip = rmgui_rect_intersect(clip, dst);
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, fb->width, fb->height});
    if (clip.w <= 0 || clip.h <= 0) return;
    for (int y = clip.y; y < clip.y + clip.h;) {
        int offset = y - dst.y;
        int row = stretch_y ? (dst.h <= 1 ? 0 :
            (int)(((int64_t)offset * (height - 1) + (dst.h - 1) / 2) / (dst.h - 1))) :
            offset % height;
        int end_y = stretch_y ? dst.y + sprite_boundary(row + 1, height, dst.h) : y + 1;
        if (end_y > clip.y + clip.h) end_y = clip.y + clip.h;
        if (rows[row + 1] - rows[row] == 1 && (runs[rows[row]].flags & 2) &&
            runs[rows[row]].x == 0 && runs[rows[row]].width == width) {
            const uint8_t *source = pixels + (size_t)runs[rows[row]].offset * 4;
            blend_rect(fb, clip.x, y, clip.x + clip.w, end_y,
                source[0], source[1], source[2], source[3]);
            y = end_y;
            continue;
        }
        for (int64_t base = stretch_x ? dst.x :
            (int64_t)clip.x - (clip.x - dst.x) % width; base < (int64_t)clip.x + clip.w;
            base += stretch_x ? dst.w : width) {
            for (unsigned i = rows[row]; i < rows[row + 1]; ++i) {
                const sprite_run_t *run = &runs[i];
                const uint8_t *source = pixels + (size_t)run->offset * 4;
                for (int at = run->x; at < run->x + run->width;) {
                    int next = run->flags & 2 ? run->x + run->width : at + 1;
                    int64_t left = base + (stretch_x ? sprite_boundary(at, width, dst.w) : at);
                    int64_t right = base + (stretch_x ? sprite_boundary(next, width, dst.w) : next);
                    if (left < clip.x) left = clip.x;
                    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
                    if (left < right)
                        blend_rect(fb, (int)left, y, (int)right, end_y,
                            source[0], source[1], source[2], source[3]);
                    if (!(run->flags & 2)) source += 4;
                    at = next;
                }
            }
        }
        y = end_y;
    }
}

static void sprite_axis(int extent, int near, int far, int scale, int widths[3])
{
    int64_t a, b;
    rmgui__fill_borders(extent, near, far, scale, &a, &b);
    widths[0] = (int)a; widths[1] = extent - (int)(a + b); widths[2] = (int)b;
}

static unsigned sprite_uniform(const rmgui_fb_t *sheet, rmgui_rect_t source)
{
    unsigned axes = 3;
    const uint8_t *first = sheet->pixels +
        ((size_t)source.y * (size_t)sheet->width + (size_t)source.x) * 4;
    for (int y = 0; y < source.h && axes != 0; ++y) {
        const uint8_t *row = first + (size_t)y * (size_t)sheet->width * 4;
        if ((axes & 2) && memcmp(row, first, (size_t)source.w * 4) != 0) axes &= ~2u;
        for (int x = 1; x < source.w && (axes & 1); ++x)
            if (memcmp(row, row + (size_t)x * 4, 4) != 0) axes &= ~1u;
    }
    return axes;
}

static void sprite_blit(rmgui_fb_t *fb, rmgui_rect_t clip,
                         const rmgui_rect_t destinations[9], int count,
                         const rmgui_skin_cache_t *cache, const sprite_entry_t *entry)
{
    const uint8_t *base = cache->pixels + entry->offset;
    const sprite_part_t *parts = (const sprite_part_t *)base;
    for (int i = 0; i < count; ++i) {
        if (parts[i].width <= 0 || parts[i].height <= 0) continue;
        if (parts[i].flags & (16 | 32))
            sprite_stretch_blit(fb, clip, destinations[i], base + parts[i].offset, &parts[i]);
        else
            sprite_tile_blit(fb, clip, destinations[i], base + parts[i].offset, &parts[i]);
    }
}

static int sprite_paint(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                         const rmgui_fb_t *sheet, rmgui_rect_t source,
                         const rmgui_nine_patch_t *patch, int scale,
                         rmgui_color_t tint, const rmgui_color_t *low,
                         const rmgui_color_t *middle, int origin_x, int origin_y)
{
    rmgui_skin_cache_t *cache = sprite_scope;
    sprite_key_t key;
    sprite_entry_t *entry;
    sprite_part_t parts[9] = {{0}};
    rmgui_rect_t sources[9] = {{0}}, destinations[9] = {{0}};
    unsigned tile_axes[9] = {0}, bucket;
    size_t bytes, used;
    int count = patch == NULL ? 1 : 9, index = -1;
    if ((int64_t)dst.x + dst.w <= clip.x || (int64_t)clip.x + clip.w <= dst.x ||
        (int64_t)dst.y + dst.h <= clip.y || (int64_t)clip.y + clip.h <= dst.y)
        return 1;
    if (cache == NULL || scale < 1 || scale > 400 ||
        (int64_t)dst.x + dst.w > INT_MAX || (int64_t)dst.y + dst.h > INT_MAX) return 0;
    memset(&key, 0, sizeof key);
    key.pixels = sheet->pixels; key.sheet_width = sheet->width;
    key.sheet_height = sheet->height; key.scale = scale;
    key.source = source; key.tint = tint;
    if (low != NULL) { key.low = *low; key.flags |= 2; }
    if (middle != NULL) { key.middle = *middle; key.flags |= 4; }
    if (patch == NULL) {
        int64_t px = ((int64_t)source.w * scale + 50) / 100;
        int64_t py = ((int64_t)source.h * scale + 50) / 100;
        int64_t ox = ((int64_t)origin_x - dst.x) % (px > 0 ? px : 1);
        int64_t oy = ((int64_t)origin_y - dst.y) % (py > 0 ? py : 1);
        if (px > INT_MAX || py > INT_MAX || ox < INT_MIN || ox > INT_MAX ||
            oy < INT_MIN || oy > INT_MAX) return 0;
        key.width = px > 0 ? (int)px : 1; key.height = py > 0 ? (int)py : 1;
        key.origin_x = (int)ox; key.origin_y = (int)oy;
        parts[0].width = key.width; parts[0].height = key.height;
        sources[0] = source; destinations[0] = dst; tile_axes[0] = 3;
    } else {
        int sw[3], sh[3], dw[3], dh[3], x = dst.x, y = dst.y;
        int sx = source.x, sy = source.y;
        key.patch.insets = patch->insets;
        key.patch.tile_edges = patch->tile_edges;
        key.patch.tile_center = patch->tile_center;
        key.patch.skip_center = patch->skip_center;
        key.flags |= 1;
        sw[0] = patch->insets.left; sw[2] = patch->insets.right;
        sh[0] = patch->insets.top; sh[2] = patch->insets.bottom;
        sw[1] = source.w - sw[0] - sw[2]; sh[1] = source.h - sh[0] - sh[2];
        sprite_axis(dst.w, sw[0], sw[2], scale, dw);
        sprite_axis(dst.h, sh[0], sh[2], scale, dh);
        key.width = dw[0] + dw[2]; key.height = dh[0] + dh[2];
        for (int row = 0; row < 3; sy += sh[row], y += dh[row], ++row) {
            x = dst.x; sx = source.x;
            for (int col = 0; col < 3; sx += sw[col], x += dw[col], ++col) {
                int i = row * 3 + col, center = row == 1 && col == 1;
                int tile = center ? patch->tile_center : patch->tile_edges;
                int64_t width = col == 1 ? (tile ? ((int64_t)sw[col] * scale + 50) / 100 :
                    sw[col]) : dw[col];
                int64_t height = row == 1 ? (tile ? ((int64_t)sh[row] * scale + 50) / 100 :
                    sh[row]) : dh[row];
                if ((center && patch->skip_center) || sw[col] <= 0 || sh[row] <= 0 ||
                    (col != 1 && dw[col] <= 0) || (row != 1 && dh[row] <= 0)) continue;
                if (width > INT_MAX || height > INT_MAX) return 0;
                sources[i] = (rmgui_rect_t){sx, sy, sw[col], sh[row]};
                destinations[i] = (rmgui_rect_t){x, y, dw[col], dh[row]};
                parts[i].width = width > 0 ? (int)width : 1;
                parts[i].height = height > 0 ? (int)height : 1;
                parts[i].flags = (col == 1 && !tile ? 16u : 0u) |
                    (row == 1 && !tile ? 32u : 0u);
                tile_axes[i] = (col == 1 && tile ? 1u : 0u) | (row == 1 && tile ? 2u : 0u);
            }
        }
    }
    if (++cache->clock == 0) rmgui_skin_cache_clear(cache);
    bucket = sprite_hash(&key);
    for (unsigned link = cache->buckets[bucket]; link != 0;) {
        entry = &cache->entries[link - 1];
        if (memcmp(&entry->key, &key, sizeof key) == 0) {
            entry->age = cache->clock;
            sprite_blit(fb, clip, destinations, count, cache, entry);
            return 1;
        }
        link = entry->next;
    }
    bytes = (size_t)count * sizeof(sprite_part_t);
    for (int i = 0; i < count; ++i) {
        uint64_t area, bound;
        unsigned uniform;
        if (parts[i].width <= 0 || parts[i].height <= 0) continue;
        uniform = sprite_uniform(sheet, sources[i]);
        if (uniform & 1) { parts[i].width = 1; parts[i].flags &= ~16u; }
        if (uniform & 2) { parts[i].height = 1; parts[i].flags &= ~32u; }
        area = (uint64_t)parts[i].width * (uint64_t)parts[i].height;
        if (area > UINT_MAX) return 0;
        bound = area * (4 + sizeof(sprite_run_t)) +
            ((uint64_t)parts[i].height + 1) * sizeof(unsigned) + 7;
        if (bound > cache->capacity || bytes > cache->capacity - (size_t)bound) return 0;
        bytes += (size_t)bound;
    }
    for (int i = 0; i < SPRITE_CAP; ++i)
        if (cache->entries[i].bytes == 0) { index = i; break; }
    if (index < 0) index = sprite_oldest(cache, -1);
    entry = &cache->entries[index];
    entry->bytes = 0;
    if (sprite_reserve(cache, index, bytes) != 0) {
        sprite_rehash(cache);
        return 0;
    }
    entry->key = key; entry->age = cache->clock;
    used = (size_t)count * sizeof(sprite_part_t);
    for (int i = 0; i < count; ++i) {
        rmgui_fb_t sprite;
        unsigned *rows;
        sprite_run_t *runs;
        size_t pixels, packed, run_count, metadata;
        if (parts[i].width <= 0 || parts[i].height <= 0) continue;
        parts[i].offset = used;
        pixels = (size_t)parts[i].width * (size_t)parts[i].height * 4;
        sprite = (rmgui_fb_t){parts[i].width, parts[i].height, cache->pixels + entry->offset + used};
        memset(sprite.pixels, 0, pixels);
        if (rmgui__fill_sprite(&sprite, sheet, sources[i], tile_axes[i], scale,
            tint, low, middle, key.origin_x, key.origin_y) != 0) goto fail;
        rows = (unsigned *)(sprite.pixels + pixels);
        runs = (sprite_run_t *)(rows + (size_t)parts[i].height + 1);
        run_count = sprite_runs(parts[i].width, parts[i].height, sprite.pixels, rows, runs, &packed);
        metadata = ((size_t)parts[i].height + 1) * sizeof(unsigned) + run_count * sizeof(sprite_run_t);
        memmove(sprite.pixels + packed, rows, metadata);
        parts[i].pixel_bytes = packed;
        used += (packed + metadata + 7) & ~(size_t)7;
    }
    memcpy(cache->pixels + entry->offset, parts, (size_t)count * sizeof(sprite_part_t));
    entry->bytes = used;
    sprite_rehash(cache);
    sprite_blit(fb, clip, destinations, count, cache, entry);
    return 1;
fail:
    entry->bytes = 0;
    sprite_rehash(cache);
    return 0;
}

static int skin_tints(const rmgui_skin_t *skin,
    const rmgui_style_colors_t *colors, rmgui_color_t *tint,
    rmgui_color_t *low, rmgui_color_t *face)
{
    *tint = (rmgui_color_t){255, 255, 255, 255};
    *low = (rmgui_color_t){0, 0, 0, 255};
    *face = (rmgui_color_t){128, 128, 128, 255};
    if (skin->tint_kind == RMGUI_SKIN_TINT_LITERAL) *tint = skin->tint;
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE && colors != NULL)
        *tint = tint_role(colors, skin->tint_role);
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL) {
        if (colors != NULL) {
            *low = tint_role(colors, skin->tint.r);
            *face = tint_role(colors, skin->tint_role);
            *tint = tint_role(colors, skin->tint.g);
            if (54u * low->r * low->r + 183u * low->g * low->g + 19u * low->b * low->b >
                54u * tint->r * tint->r + 183u * tint->g * tint->g + 19u * tint->b * tint->b) {
                rmgui_color_t swap = *low; *low = *tint; *tint = swap;
            }
        }
        return 3;
    }
    if (skin->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP) {
        if (colors != NULL) {
            *low = tint_role(colors, skin->tint.r);
            *tint = tint_role(colors, skin->tint_role);
        }
        return 2;
    }
    return 1;
}
int rmgui_skin_recipe(const rmgui_style_resolved_t *rs, rmgui_skin_target_t target,
    rmgui_skin_part_t part, rmgui_style_states_t states, int origin_x, int origin_y,
    rmgui_recipe_step_t *out)
{
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    rmgui_recipe_step_t step = {0};
    rmgui_color_t tint, low, face;
    int stops;
    int64_t scale;
    if (!rs || !out || target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT || (states & ~RMGUI_STYLE_STATE_ALL) ||
        rs->scale_percent < 1 || rs->scale_percent > 400) return -1;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states, rs->scale_percent);
    if (!bound) return -1;
    skin = bound->declaration;
    scale = ((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) / skin->tier_percent;
    if (scale < 1) scale = 1;
    stops = skin_tints(skin, rs->skin_colors, &tint, &low, &face);
    step.op = skin->mode == RMGUI_SKIN_TILE ? RMGUI_RECIPE_TILE : RMGUI_RECIPE_NINE_PATCH;
    step.image = bound->sheet;
    step.source = skin->source;
    step.patch = (rmgui_nine_patch_t){{skin->left, skin->top, skin->right, skin->bottom},
        skin->tile_edges, skin->tile_center, skin->skip_center};
    step.image_scale = (int)scale;
    step.origin_x = origin_x; step.origin_y = origin_y;
    step.shade_count = stops;
    step.color[0].literal = stops >= 2 ? low : tint;
    step.color[1].literal = stops == 3 ? face : tint;
    step.color[2].literal = tint;
    *out = step;
    return 0;
}


static int paint_bound_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                    const rmgui_skin_bound_t *bound, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y, int border_only,
                    int *well)
{
    const rmgui_skin_t *skin;
    int scale, stops;
    rmgui_color_t tint, low, face;
    const rmgui_color_t *a = NULL, *b = NULL;
    rmgui_nine_patch_t patch;
    skin = bound->declaration;
    if (border_only && skin->mode != RMGUI_SKIN_NINE_PATCH) return 0;
    if (fb->kind == RMGUI_TARGET_CPU && overlaps(fb->destination.cpu, bound->sheet)) return 0;
    scale = bound_scale(rs, skin);
    if (well != NULL) *well = dropdown_well_width(skin, dst.w, scale);
    patch = (rmgui_nine_patch_t){
        {skin->left, skin->top, skin->right, skin->bottom},
        skin->tile_edges, skin->tile_center, skin->skip_center};
    if (border_only) patch.skip_center = 1;
    stops = skin_tints(skin, rs->skin_colors, &tint, &low, &face);
    if (stops >= 2) a = &low;
    if (stops == 3) b = &face;
    if (fb->kind == RMGUI_TARGET_CPU &&
        sprite_paint(fb->destination.cpu, clip, dst, bound->sheet, skin->source,
        skin->mode == RMGUI_SKIN_TILE ? NULL : &patch, scale, tint, a, b,
        origin_x, origin_y))
        return 1;
    rmgui_recipe_step_t step = {0};
    step.op = skin->mode == RMGUI_SKIN_TILE ? RMGUI_RECIPE_TILE : RMGUI_RECIPE_NINE_PATCH;
    step.image = bound->sheet;
    step.source = skin->source;
    step.patch = patch;
    step.image_scale = scale;
    step.origin_x = origin_x;
    step.origin_y = origin_y;
    step.shade_count = stops;
    step.color[0].literal = stops >= 2 ? low : tint;
    step.color[1].literal = stops == 3 ? face : tint;
    step.color[2].literal = tint;
    const rmgui_recipe_t recipe = {&step, 1};
    if (fb->kind == RMGUI_TARGET_RECORD && skin_stamps) {
        const rmgui_source_stamp_t *stamp = skin_stamps(bound->sheet);
        if (stamp && rmgui__target_source_owned(fb, bound->sheet, stamp) == UINT32_MAX)
            return 0;
    }
    return rmgui_recipe_paint_to(fb, &recipe, rs, NULL, dst, clip, NULL, NULL) == 0;
}

static void state_perimeter_to(rmgui_target_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_skin_bound_t *bound,
    rmgui_rect_t dst, rmgui_rect_t clip, int origin_x, int origin_y)
{
    const rmgui_skin_t *skin = bound->declaration;
    int64_t scale, cap, left, top, right, bottom;
    int64_t x = dst.x, y = dst.y, end_x = x + dst.w, end_y = y + dst.h;
    if (!has_perimeter(skin)) return;
    scale = ((int64_t)rs->scale_percent * 100 + skin->tier_percent / 2) /
        skin->tier_percent;
    if (scale < 1) scale = 1;
    cap = ((int64_t)rs->scale_percent * 2 + 50) / 100;
    if (cap < 1) cap = 1;
    left = ((int64_t)skin->left * scale + 50) / 100;
    top = ((int64_t)skin->top * scale + 50) / 100;
    right = ((int64_t)skin->right * scale + 50) / 100;
    bottom = ((int64_t)skin->bottom * scale + 50) / 100;
    if (left > cap) left = cap;
    if (top > cap) top = cap;
    if (right > cap) right = cap;
    if (bottom > cap) bottom = cap;
    if (left + right > dst.w) {
        left = (int64_t)dst.w * left / (left + right);
        right = dst.w - left;
    }
    if (top + bottom > dst.h) {
        top = (int64_t)dst.h * top / (top + bottom);
        bottom = dst.h - top;
    }
    int64_t bands[4][4] = {
        {x, y, end_x, y + top}, {x, end_y - bottom, end_x, end_y},
        {x, y + top, x + left, end_y - bottom},
        {end_x - right, y + top, end_x, end_y - bottom}
    };
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, fb->width, fb->height});
    for (int i = 0; i < 4; ++i) {
        int64_t a = bands[i][0], b = bands[i][1];
        int64_t c = bands[i][2], d = bands[i][3];
        if (a < clip.x) a = clip.x;
        if (b < clip.y) b = clip.y;
        if (c > (int64_t)clip.x + clip.w) c = (int64_t)clip.x + clip.w;
        if (d > (int64_t)clip.y + clip.h) d = (int64_t)clip.y + clip.h;
        if (a >= c || b >= d) continue;
        (void)paint_bound_to(fb, rs, bound, dst,
            (rmgui_rect_t){(int)a, (int)b, (int)(c - a), (int)(d - b)},
            origin_x, origin_y, 1, NULL);
    }
}

static int skin_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y, int *well)
{
    const rmgui_skin_bound_t *bound, *perimeter;
    rmgui_style_states_t perimeter_state;
    int painted;
    if (fb != NULL && rs != NULL) {
        const rmgui_recipe_t *recipe = rmgui__recipe_find(rs->recipes,
            (unsigned)target, (unsigned)part, states);
        if (recipe != NULL) {
            rmgui_style_resolved_t selected = *rs;
            selected.states = states;
            if (rmgui_recipe_paint_to(fb, recipe, &selected, rs->recipe_properties,
                dst, clip, rs->recipe_scratch, NULL) != 0)
                rmgui_target_refuse(fb, "registered class recipe");
            return 1;
        }
    }
    if (fb == NULL || rs == NULL || rs->skin == NULL ||
        (fb->kind == RMGUI_TARGET_CPU && fb->destination.cpu == NULL) ||
        rs->skin->entries == NULL || rs->skin->count == 0 ||
        target < 0 || target >= RMGUI_SKIN_TARGET_COUNT ||
        part < 0 || part >= RMGUI_SKIN_PART_COUNT ||
        dst.w <= 0 || dst.h <= 0 || clip.w <= 0 || clip.h <= 0) return 0;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states, rs->scale_percent);
    if (bound == NULL) return 0;
    painted = paint_bound_to(fb, rs, bound, dst, clip, origin_x, origin_y, 0, well);
    if (!painted || (states & RMGUI_STYLE_STATE_DISABLED) ||
        !(states & RMGUI_STYLE_STATE_SELECTED) ||
        !(bound->declaration->states & RMGUI_STYLE_STATE_SELECTED)) return painted;
    perimeter_state = states & RMGUI_STYLE_STATE_PRESSED ? RMGUI_STYLE_STATE_PRESSED :
        states & RMGUI_STYLE_STATE_FOCUSED ? RMGUI_STYLE_STATE_FOCUSED :
        states & RMGUI_STYLE_STATE_HOVER ? RMGUI_STYLE_STATE_HOVER : 0;
    if (perimeter_state == 0) return painted;
    perimeter_state |= states & RMGUI_STYLE_STATE_INACTIVE;
    perimeter = find_part(rs->skin, (unsigned)target, (unsigned)part,
        perimeter_state, rs->scale_percent);
    if (perimeter != NULL)
        state_perimeter_to(fb, rs, perimeter, dst, clip, origin_x, origin_y);
    return painted;
}

int rmgui_skin_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y)
{
    return skin_paint_to(fb, rs, target, part, states, dst, clip, origin_x, origin_y, NULL);
}

int rmgui__skin_dropdown_face_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_rect_t dst, rmgui_rect_t clip, int *well)
{
    *well = 0;
    int painted = skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_PART_FACE,
        rs->states, dst, clip, rs->skin_origin_x, rs->skin_origin_y, well);
    if (!painted) *well = 0;
    return painted;
}

static rmgui_color_t surface_ink(const rmgui_style_resolved_t *rs,
                                const ink_surface_t *surface, unsigned disabled)
{
    unsigned char pixel[4] = {0};
    rmgui_fb_t fb = {1, 1, pixel};
    rmgui_rect_t source = surface->fill;
    rmgui_color_t face, ink, background = surface->background;
    source.x += source.w / 2; source.y += source.h / 2;
    source.w = source.h = 1;
    if (rmgui__fill_sprite(&fb, surface->sheet, source, 3, 100, surface->tint,
        surface->stops >= 2 ? &surface->low : NULL,
        surface->stops == 3 ? &surface->middle : NULL, 0, 0) != 0 ||
        pixel[3] == 0) return rs->text;
    face = (rmgui_color_t){pixel[0], pixel[1], pixel[2], pixel[3]};
    face = rmgui_draw_blend(background, face);
    ink = rs->skin_colors->text;
    if (ink_contrast(background, face) > ink_contrast(ink, face))
        ink = background;
    if (disabled)
        return disabled_ink(rs->skin_colors->text_muted, ink, face, surface);
    return ink_contrast(ink, face) > ink_contrast(rs->text, face) ? ink : rs->text;
}

static rmgui_color_t skin_ink(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states, int well)
{
    const rmgui_skin_bound_t *bound;
    const rmgui_skin_t *skin;
    rmgui_rect_t source;
    rmgui_color_t tint, low, middle;
    int stops;
    rmgui_skin_cache_t *cache = sprite_scope;
    ink_key_t key;
    ink_surface_t surface;
    rmgui_color_t color;
    int index = 0;
    const rmgui_recipe_t *recipe = rmgui__recipe_find(rs->recipes,
        (unsigned)target, (unsigned)part, states);
    if (!well && recipe != NULL) {
        rmgui_style_resolved_t selected = *rs;
        selected.states = states;
        return rmgui__recipe_ink(recipe, &selected);
    }
    if (rs->skin_colors == NULL || rs->text.a == 0) return rs->text;
    bound = find_part(rs->skin, (unsigned)target, (unsigned)part, states,
                      rs->scale_percent);
    if (bound == NULL) return rs->text;
    skin = bound->declaration;
    source = skin->source;
    if (skin->mode == RMGUI_SKIN_NINE_PATCH) {
        if (skin->skip_center || skin->left + skin->right >= source.w ||
            skin->top + skin->bottom >= source.h) return rs->text;
        source.y += skin->top;
        source.h -= skin->top + skin->bottom;
        if (well) {
            source.x += source.w - skin->right;
            source.w = skin->right;
        } else {
            source.x += skin->left;
            source.w -= skin->left + skin->right;
        }
    } else if (well) {
        return rs->text;
    }
    surface.fill = source;
    memset(&key, 0, sizeof key);
    key.pixels = bound->sheet->pixels;
    key.sheet_width = bound->sheet->width; key.sheet_height = bound->sheet->height;
    key.fill = source;
    key.text = rs->text; key.enabled = rs->skin_colors->text;
    key.muted = rs->skin_colors->text_muted;
    key.disabled = (states & RMGUI_STYLE_STATE_DISABLED) != 0;
    stops = skin_tints(skin, rs->skin_colors, &tint, &low, &middle);
    surface.sheet = bound->sheet; surface.background = rs->skin_colors->background;
    surface.tint = tint; surface.low = low; surface.middle = middle; surface.stops = stops;
    key.tint = tint; key.low = low; key.middle = middle;
    key.background = surface.background; key.stops = (unsigned)stops;
    if (cache != NULL) {
        if (++cache->clock == 0) {
            rmgui_skin_cache_clear(cache);
            cache->clock = 1;
        }
        for (int i = 0; i < INK_CAP; ++i) {
            if (cache->inks[i].age != 0 &&
                memcmp(&cache->inks[i].key, &key, sizeof key) == 0) {
                cache->inks[i].age = cache->clock;
                return cache->inks[i].color;
            }
            if (cache->inks[i].age < cache->inks[index].age) index = i;
        }
    }
    color = surface_ink(rs, &surface, key.disabled);
    if (cache != NULL) {
        cache->inks[index].key = key;
        cache->inks[index].color = color;
        cache->inks[index].age = cache->clock;
    }
    return color;
}

rmgui_color_t rmgui__skin_label_ink(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states)
{
    return skin_ink(rs, target, part, states, 0);
}

rmgui_color_t rmgui__skin_dropdown_well_ink(const rmgui_style_resolved_t *rs)
{
    rmgui_style_resolved_t view = *rs;
    rmgui_color_t ink;
    view.text = rs->chevron;
    ink = skin_ink(&view, RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_PART_FACE,
                   rs->states, 1);
    if (ink.r != rs->chevron.r || ink.g != rs->chevron.g || ink.b != rs->chevron.b)
        ink.a = rs->chevron.a;
    return ink;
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
