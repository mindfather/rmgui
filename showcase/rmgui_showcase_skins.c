#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skins.h"
#include "rmgui_showcase_skin_internal.h"
#include "rmgui_showcase_desktop_art.h"

#include <stdio.h>
#include <string.h>

#define SK_GLOBAL_SHEET_W 1024
#define SK_TIERS 3
static const int SK_TIER_PERCENT[SK_TIERS] = {100, 150, 200};

int sk_px(int logical, int tier)
{
    return (logical * tier + 50) / 100;
}

int sk_clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static uint8_t sk_u8(int v)
{
    return (uint8_t)sk_clamp(v, 0, 255);
}

static unsigned sk_isqrt(unsigned n)
{
    unsigned root = 0, bit = 1u << 30;
    while (bit > n)
        bit >>= 2;
    while (bit != 0) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

void sk_put(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
{
    uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

static rmgui_draw_point_t sk_point(rmgui_rect_t r, int fx, int fy)
{
    rmgui_draw_point_t p;
    p.x_q16 = (r.x * 64 + r.w * fx) * 1024;
    p.y_q16 = (r.y * 64 + r.h * fy) * 1024;
    return p;
}

static void sk_draw_glyph(rmgui_fb_t *fb, rmgui_rect_t r, int art,
                          rmgui_color_t ink, int tier)
{
    int32_t width = (int32_t)tier * 1114;
    int th = tier < 150 ? 1 : 2;
    int x0 = r.x + r.w * 17 / 64, x1 = r.x + r.w * 47 / 64;
    int y0 = r.y + r.h * 17 / 64, y1 = r.y + r.h * 47 / 64;
    int i;

    switch (art) {
    case RMGUI_SKIN_PART_CLOSE_GLYPH:
        rmgui_draw_aa_line(fb, r, sk_point(r, 19, 19), sk_point(r, 45, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_line(fb, r, sk_point(r, 45, 19), sk_point(r, 19, 45), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
        rmgui_draw_aa_line(fb, r, sk_point(r, 17, 44), sk_point(r, 47, 44), width,
                           RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
        for (i = 0; i < th; ++i)
            rmgui_draw_rect(fb, (rmgui_rect_t){x0 + i, y0 + i, x1 - x0 - 2 * i,
                                               y1 - y0 - 2 * i}, ink);
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x0, y0, x1 - x0, th + 1}, ink);
        break;
    default:
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x0 + th + 2, y0 - th - 1,
                                                x1 - x0 - th - 2, th}, ink);
        rmgui_draw_fill_rect(fb, (rmgui_rect_t){x1 - th, y0 - th - 1, th,
                                                y1 - y0 - th - 2}, ink);
        for (i = 0; i < th; ++i)
            rmgui_draw_rect(fb, (rmgui_rect_t){x0 + i, y0 + th + 1 + i,
                                               x1 - x0 - th - 2 - 2 * i,
                                               y1 - y0 - th - 1 - 2 * i}, ink);
        break;
    }
}

const showcase_skin_descriptor_t SHOWCASE_SKINS[] = {
    {"none", RMGUI_STYLE_SCHEME_COUNT},
    {"bevel-classic", RMGUI_STYLE_SCHEME_COUNT},
    {"flat-hairline", RMGUI_STYLE_SCHEME_COUNT},
    {"pixel-retro", RMGUI_STYLE_SCHEME_COUNT},
    {"experience", RMGUI_STYLE_SCHEME_AERO},
    {"lion", RMGUI_STYLE_SCHEME_AQUA},
    {"remix", RMGUI_STYLE_SCHEME_COUNT}
};
_Static_assert(SK_GLOBAL_COUNT == sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0],
               "skin descriptor count");
static rmgui_fb_t global_sheets[SK_GLOBAL_COUNT - 1];
static rmgui_skin_cache_t *sprite_cache;
static size_t sprite_capacity;
static sk_art_context_t global_contexts[SK_GLOBAL_COUNT - 1];
static const sk_art_context_t *building_context;
static struct {
    int active, palette;
    rmgui_skin_t declarations[RMGUI_SKIN_MAX_ENTRIES];
    rmgui_skin_set_t set;
    rmgui_skin_bound_t bound[2][RMGUI_SKIN_MAX_ENTRIES];
    rmgui_skin_binding_t binding;
} remix;

const sk_art_context_t *sk_art_context_current(void)
{
    return building_context;
}

const sk_art_context_t *skins_art_context(int skin)
{
    return skin > 0 && skin < SK_GLOBAL_COUNT && global_sheets[skin - 1].pixels ?
        &global_contexts[skin - 1] : NULL;
}

int sk_material_palette(const rmgui_style_snapshot_t *style, sk_material_palette_t *out)
{
    sk_material_palette_t p;
    rmgui_style_palette_t decorative;
    if (!style || !out) return -1;
    p.base = p.panel = style->colors.panel;
    p.surface = style->colors.raised;
    p.border = style->colors.border;
    p.shadow = style->colors.border_strong;
    p.background = style->colors.background;
    p.foreground = style->colors.text;
    p.muted = style->colors.text_muted;
    p.accent = style->colors.accent;
    p.focus = style->colors.focus;
    if (rmgui_style_palette_builtin((rmgui_style_scheme_t)style->scheme, &decorative) != 0)
        return -1;
    p.decorative_string = decorative.base[11];
    p.decorative_number = decorative.base[9];
    *out = p;
    return 0;
}

sk_art_policy_t sk_art_policy(int skin, const rmgui_skin_t *e)
{
    (void)skin;
    if (!e) return SK_ART_ROLE_ART;
    if (e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL || e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        (e->target == RMGUI_SKIN_TARGET_LIST_ROW && !(e->states & (GS | GH | GP))) ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP)
        return SK_ART_CONTENT;
    if (e->part == RMGUI_SKIN_PART_SHADOW || sk_global_glyph(e->part) || sk_global_arrow(e->part))
        return SK_ART_ROLE_ART;
    return SK_ART_MATERIAL;
}

int skins_cache_prepare(int width, int height)
{
    const size_t floor = 16u * 1024u * 1024u, limit = 96u * 1024u * 1024u;
    size_t sheet = (size_t)width * (size_t)height * 4;
    size_t capacity = sheet > (limit - 4u * 1024u * 1024u) / 2 ?
        limit : sheet * 2 + 4u * 1024u * 1024u;
    rmgui_skin_cache_t *next;
    if (capacity < floor) capacity = floor;
    if (sprite_capacity >= capacity) return 0;
    if (sprite_capacity && capacity < sprite_capacity + sprite_capacity / 2)
        capacity = sprite_capacity + sprite_capacity / 2;
    if (capacity > limit) capacity = limit;
    next = SHOW(rmgui_skin_cache_create)(capacity);
    if (next == NULL) {
        note_diagnostic("the skin sprite cache could not be allocated");
        return -1;
    }
    SHOW(rmgui_skin_cache_destroy)(sprite_cache);
    sprite_cache = next;
    sprite_capacity = capacity;
    return 0;
}

static int sk_cache_create(void)
{
    return skins_cache_prepare(g.fb.width, g.fb.height);
}

rmgui_skin_cache_t *skins_cache_begin(void)
{
    return SHOW(rmgui_skin_cache_scope)(g.assets.set.count != 0 || remix.active ? sprite_cache : NULL);
}

void skins_cache_clear(void)
{
    SHOW(rmgui_skin_cache_clear)(sprite_cache);
}

static const sk_global_style_t *const GLOBAL_STYLES[] = {
    &sk_style_bevel_classic, &sk_style_flat_hairline, &sk_style_pixel_retro,
    &sk_style_experience, &sk_style_lion, &sk_style_remix
};

typedef struct {
    uint8_t target, part, states, inactive;
} sk_global_part_t;

#define G_PART(target, part, states, inactive) \
    {RMGUI_SKIN_TARGET_##target, RMGUI_SKIN_PART_##part, states, inactive}

/* Every normalized interaction state, plus orthogonal inactive window states. */
static const sk_global_part_t GLOBAL_PARTS[] = {
    G_PART(BUTTON, FACE, G_ALL, 0),
    G_PART(DROPDOWN, FACE, G_ALL, 0),
    G_PART(SLIDER, TRACK, G_ALL, 0),
    G_PART(SLIDER, FILL, G_ALL, 0),
    G_PART(SLIDER, THUMB, G_ALL, 0),
    G_PART(CHOICE, INDICATOR, G_ALL, 0),
    G_PART(CHOICE, RADIO_INDICATOR, G_ALL, 0),
    G_PART(LIST_ROW, FACE, G_ALL, 0),
    G_PART(TEXT_FIELD, FACE, G_ALL, 0),
    G_PART(TAB, FACE, G_ALL, 0),
    G_PART(TAB, TRACK, G_ALL, 0),
    G_PART(TAB, FILL, G_ALL, 0),
    G_PART(TAB, TAB_SEGMENT_FIRST, G_ALL, 0),
    G_PART(TAB, TAB_SEGMENT_LAST, G_ALL, 0),
    G_PART(WINDOW, FACE, G_ALL, 1),
    G_PART(WINDOW, BODY, G_ALL, 1),
    G_PART(WINDOW, CARD, G_ALL, 1),
    G_PART(WINDOW, TITLE, G_ALL, 1),
    G_PART(WINDOW, CLOSE, G_ALL, 1),
    G_PART(WINDOW, MINIMIZE, G_ALL, 1),
    G_PART(WINDOW, MAXIMIZE, G_ALL, 1),
    G_PART(WINDOW, RESTORE, G_ALL, 1),
    G_PART(WINDOW, CLOSE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, MINIMIZE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, MAXIMIZE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, RESTORE_GLYPH, G_ALL, 1),
    G_PART(WINDOW, SHADOW, G_ALL, 1),
    G_PART(WINDOW, TOOLBAR, G_ALL, 1),
    G_PART(WINDOW, STATUS, G_ALL, 1),
    G_PART(CONTEXT_MENU, FACE, G_ALL, 0),
    G_PART(PROGRESS, TRACK, G_ALL, 0),
    G_PART(PROGRESS, FILL, G_ALL, 0),
    G_PART(PROGRESS, STRIPES, G_ALL, 0),
    G_PART(SCROLLBAR, TRACK, GH | GP | GD, 0),
    G_PART(SCROLLBAR, THUMB, GH | GP | GD, 0),
    G_PART(SCROLLBAR, DECREMENT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, INCREMENT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_UP, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_DOWN, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_LEFT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, ARROW_RIGHT, GH | GP | GD, 0),
    G_PART(SCROLLBAR, THUMB_HORIZONTAL, GH | GP | GD, 0),
    G_PART(SCROLLBAR, TRACK_HORIZONTAL, GH | GP | GD, 0),
    G_PART(PANEL, FACE, G_ALL, 0),
    G_PART(BACKDROP, FACE, G_ALL, 1)
};

int rmgui_showcase_skin_count(void)
{
    return (int)(sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0]);
}

const char *rmgui_showcase_skin_name(int index)
{
    return index >= 0 && index < rmgui_showcase_skin_count() ? SHOWCASE_SKINS[index].name : NULL;
}

int sk_global_glyph(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE_GLYPH &&
           part <= RMGUI_SKIN_PART_RESTORE_GLYPH;
}

int sk_global_arrow(unsigned part)
{
    return part >= RMGUI_SKIN_PART_ARROW_UP && part <= RMGUI_SKIN_PART_ARROW_RIGHT;
}

int sk_global_caption(unsigned part)
{
    return part >= RMGUI_SKIN_PART_CLOSE && part <= RMGUI_SKIN_PART_RESTORE;
}

static unsigned sk_global_role(const rmgui_skin_t *e)
{
    if (sk_global_glyph(e->part) || sk_global_arrow(e->part))
        return e->states & GD ? RMGUI_STYLE_ROLE_TEXT_MUTED : RMGUI_STYLE_ROLE_TEXT;
    if (e->part == RMGUI_SKIN_PART_SHADOW)
        return RMGUI_STYLE_ROLE_BORDER_STRONG;
    if (e->target == RMGUI_SKIN_TARGET_LIST_ROW && (e->states & GS))
        return RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_FILL ||
        (e->target == RMGUI_SKIN_TARGET_CHOICE && (e->states & GS)))
        return RMGUI_STYLE_ROLE_ACCENT;
    if (e->part == RMGUI_SKIN_PART_STRIPES)
        return RMGUI_STYLE_ROLE_TEXT;
    if (e->states & GD)
        return RMGUI_STYLE_ROLE_PANEL;
    if (e->states & GP)
        return RMGUI_STYLE_ROLE_PRESSED;
    if (e->states & GH)
        return RMGUI_STYLE_ROLE_HOVER;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW && e->part == RMGUI_SKIN_PART_FACE)
        return RMGUI_STYLE_ROLE_BORDER_STRONG;
    if (e->target == RMGUI_SKIN_TARGET_TEXT_FIELD ||
        e->target == RMGUI_SKIN_TARGET_LIST_ROW ||
        e->target == RMGUI_SKIN_TARGET_BACKDROP)
        return RMGUI_STYLE_ROLE_BACKGROUND;
    if (e->part == RMGUI_SKIN_PART_TITLE)
        return e->states & GI ? RMGUI_STYLE_ROLE_PANEL : RMGUI_STYLE_ROLE_RAISED;
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_INDICATOR ||
        e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ||
        e->part == RMGUI_SKIN_PART_BODY || e->part == RMGUI_SKIN_PART_CARD ||
        e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU || (e->states & (GS | GI)))
        return RMGUI_STYLE_ROLE_PANEL;
    return RMGUI_STYLE_ROLE_RAISED;
}

static void sk_global_tint(int skin, rmgui_skin_t *e)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE;
    e->tint_role = (uint8_t)sk_global_role(e);
    if (skin < SK_EXPERIENCE && e->target == RMGUI_SKIN_TARGET_WINDOW &&
        e->part == RMGUI_SKIN_PART_CLOSE && (e->states & GH) && !(e->states & (GI | GD))) {
        e->tint_kind = RMGUI_SKIN_TINT_LITERAL;
        e->tint_role = 0;
        e->tint = (rmgui_color_t){232, 74, 63, 255};
    }
    if (skin < SK_EXPERIENCE && e->target == RMGUI_SKIN_TARGET_WINDOW &&
        sk_global_caption(e->part) && (e->states & (GI | GD)))
        e->tint_role = RMGUI_STYLE_ROLE_TEXT_MUTED;
}

void sk_role_ramp(rmgui_skin_t *e, unsigned low_role, unsigned high_role)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_RAMP;
    e->tint_role = (uint8_t)high_role;
    e->tint = (rmgui_color_t){(uint8_t)low_role, 0, 0, 255};
}

void sk_role_bevel(rmgui_skin_t *e, unsigned edge_a, unsigned face, unsigned edge_b)
{
    e->tint_kind = RMGUI_SKIN_TINT_ROLE_BEVEL;
    e->tint_role = (uint8_t)face;
    e->tint = (rmgui_color_t){(uint8_t)edge_a, (uint8_t)edge_b, 0, 255};
}

static void sk_global_geometry(int skin, rmgui_skin_t *e, int *w, int *h,
                               int *ix, int *iy)
{
    const sk_global_style_t *s = GLOBAL_STYLES[skin - 1];
    int radius = s->radius;
    *w = s->width;
    *h = s->height;
    *ix = *iy = radius > s->border ? radius : s->border;
    if (sk_global_arrow(e->part)) {
        *w = *h = 18;
        *ix = *iy = 0;
    } else if (sk_global_caption(e->part) || sk_global_glyph(e->part)) {
        *w = *h = s->caption;
        *ix = *iy = 0;
    } else if (e->part == RMGUI_SKIN_PART_THUMB) {
        *w = s->thumb;
        *h = skin == SK_LION ? s->thumb : s->height;
        *ix = *iy = skin == SK_LION ? s->thumb / 2 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_INDICATOR ||
               e->part == RMGUI_SKIN_PART_RADIO_INDICATOR) {
        *w = *h = skin == SK_LION ? 20 : 18;
        *ix = *iy = e->part == RMGUI_SKIN_PART_RADIO_INDICATOR ? *h / 2 :
                    skin == SK_LION ? 6 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_DECREMENT ||
               e->part == RMGUI_SKIN_PART_INCREMENT) {
        *w = *h = 18;
        *ix = *iy = skin == SK_LION ? 8 : s->border + 1;
    } else if (e->part == RMGUI_SKIN_PART_TRACK ||
               e->part == RMGUI_SKIN_PART_FILL) {
        *h = e->target == RMGUI_SKIN_TARGET_SLIDER ? 8 : 16;
        *w = skin == SK_LION ? 24 : 16;
        *ix = *iy = skin == SK_LION ? *h / 2 : s->border;
        if (e->target == RMGUI_SKIN_TARGET_PROGRESS &&
            e->part == RMGUI_SKIN_PART_FILL &&
            (skin == SK_RETRO || skin == SK_EXPERIENCE || skin == SK_LION)) {
            *w = skin == SK_LION ? *h + s->tile : s->tile;
            e->tile_center = e->tile_edges = 1;
            *ix = skin == SK_LION ? *h / 2 : 0;
        }
    } else if (e->part == RMGUI_SKIN_PART_BODY ||
               e->target == RMGUI_SKIN_TARGET_BACKDROP ||
               e->part == RMGUI_SKIN_PART_STRIPES) {
        *w = *h = s->tile;
        *ix = *iy = 0;
        e->mode = RMGUI_SKIN_TILE;
    } else if (e->part == RMGUI_SKIN_PART_SHADOW) {
        *w = *h = 32;
        *ix = *iy = 12;
        e->skip_center = 1;
    } else if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
               (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE)) {
        *w = 32;
        *h = e->part == RMGUI_SKIN_PART_TITLE ? 28 : 32;
        *ix = *iy = skin >= SK_EXPERIENCE ? 10 : s->border;
        e->skip_center = e->part == RMGUI_SKIN_PART_FACE;
    } else if (e->target == RMGUI_SKIN_TARGET_PANEL ||
               e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
               e->part == RMGUI_SKIN_PART_CARD) {
        *w = *h = skin == SK_LION ? 24 : 20;
        *ix = *iy = skin == SK_LION ? 8 : s->border + 1;
    }
    if (*ix > (*w - 1) / 2)
        *ix = (*w - 1) / 2;
    if (*iy > (*h - 1) / 2)
        *iy = (*h - 1) / 2;
}


static int sk_global_set(int skin, rmgui_skin_t *scratch, rmgui_skin_set_t *set,
                         int *height)
{
    static const uint8_t states[] = {0, GH, GP, GF, GD, GS, GA};
    int x = 0, y = 0, row = 0;
    size_t p, count = 0;
    if (strlen(SHOWCASE_SKINS[skin].name) >= SHOW(RMGUI_SKIN_NAME_CAP))
        return -1;
    for (p = 0; p < sizeof GLOBAL_PARTS / sizeof GLOBAL_PARTS[0]; ++p) {
        const sk_global_part_t *part = &GLOBAL_PARTS[p];
        if ((part->part == RMGUI_SKIN_PART_TOOLBAR || part->part == RMGUI_SKIN_PART_STATUS) &&
            skin != SK_LION && skin != SK_EXPERIENCE)
            continue;
        if ((part->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL ||
             part->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL) &&
            skin != SK_LION && skin != SK_EXPERIENCE)
            continue;
        if (part->target == RMGUI_SKIN_TARGET_TAB && part->part != RMGUI_SKIN_PART_FACE &&
            skin != SK_LION)
            continue;
        unsigned inactive;
        for (inactive = 0; inactive <= part->inactive; ++inactive) {
            size_t s;
            for (s = 0; s < sizeof states / sizeof states[0]; ++s) {
                int t;
                if (states[s] != 0 && !(part->states & states[s]))
                    continue;
                for (t = 0; t < SK_TIERS; ++t) {
                    rmgui_skin_t e = {0};
                    int w, h, ix, iy, tier = SK_TIER_PERCENT[t];
                    if (count == SHOW(RMGUI_SKIN_MAX_ENTRIES)) {
                        note_diagnostic("the built-in skin has too many declarations");
                        return -1;
                    }
                    e.target = part->target;
                    e.part = part->part;
                    e.states = states[s] | (inactive ? GI : 0);
                    e.tier_percent = (uint16_t)tier;
                    (void)snprintf(e.sheet, sizeof e.sheet, "%s", SHOWCASE_SKINS[skin].name);
                    sk_global_geometry(skin, &e, &w, &h, &ix, &iy);
                    sk_global_tint(skin, &e);
                    if (GLOBAL_STYLES[skin - 1]->configure != NULL)
                        GLOBAL_STYLES[skin - 1]->configure(&e, &w, &h, &ix, &iy);
                    (void)named(SKIN_TINT_NAMES, 5, e.tint_kind);
                    w = sk_px(w, tier);
                    h = sk_px(h, tier);
                    if (x + w > SK_GLOBAL_SHEET_W) {
                        x = 0;
                        y += row + 1;
                        row = 0;
                    }
                    e.source = (rmgui_rect_t){x, y, w, h};
                    x += w + 1;
                    if (h > row)
                        row = h;
                    e.left = e.right = (uint16_t)sk_px(ix, tier);
                    e.top = e.bottom = (uint16_t)sk_px(iy, tier);
                    scratch[count++] = e;
                }
            }
        }
    }
    *height = y + row;
    *set = (rmgui_skin_set_t){scratch, count};
    return 0;
}

rmgui_color_t sk_grey(int value, int alpha)
{
    uint8_t v = sk_u8(value);
    return (rmgui_color_t){v, v, v, sk_u8(alpha)};
}

int sk_global_radius(int skin, const rmgui_skin_t *e, int w, int h)
{
    int radius = GLOBAL_STYLES[skin - 1]->radius;
    if (e->part == RMGUI_SKIN_PART_RADIO_INDICATOR)
        return (w < h ? w : h) / 2;
    if (skin == SK_BEVEL || skin == SK_FLAT)
        return 0;
    if (sk_global_caption(e->part))
        return skin == SK_LION ? h / 2 : skin == SK_RETRO ? 4 : 3;
    if (e->part == RMGUI_SKIN_PART_THUMB)
        return skin == SK_LION ? (w < h ? w : h) / 2 : skin == SK_RETRO ? 4 : 2;
    if (e->part == RMGUI_SKIN_PART_INDICATOR)
        return skin == SK_LION ? 6 : skin == SK_RETRO ? 4 : 2;
    if (e->part == RMGUI_SKIN_PART_TRACK || e->part == RMGUI_SKIN_PART_FILL)
        return skin == SK_LION ? h / 2 : skin == SK_RETRO ? 2 : 3;
    if (e->target == RMGUI_SKIN_TARGET_WINDOW &&
        (e->part == RMGUI_SKIN_PART_FACE || e->part == RMGUI_SKIN_PART_TITLE))
        return skin >= SK_EXPERIENCE ? 8 : 0;
    if (e->target == RMGUI_SKIN_TARGET_PANEL ||
        e->target == RMGUI_SKIN_TARGET_CONTEXT_MENU ||
        e->part == RMGUI_SKIN_PART_CARD)
        return skin == SK_LION ? 8 : radius;
    return radius;
}

/* A hard stair mask for retro, a subpixel circular mask for rounded styles. */
int sk_global_cover(int skin, int x, int y, int w, int h, int radius,
                           int top_only)
{
    int ex = x < w - 1 - x ? x : w - 1 - x;
    int ey = top_only ? y : y < h - 1 - y ? y : h - 1 - y;
    int dx, dy, distance;
    if (radius <= 0 || ex >= radius || ey >= radius)
        return 255;
    if (skin == SK_RETRO)
        return ex + ey < radius ? 0 : 255;
    dx = 16 * radius - (16 * ex + 8);
    dy = 16 * radius - (16 * ey + 8);
    distance = (int)sk_isqrt((unsigned)(dx * dx + dy * dy));
    return sk_clamp((16 * radius - distance + 8) * 255 / 16, 0, 255);
}

static void sk_global_caption_ring(rmgui_fb_t *fb, rmgui_rect_t r, int tier)
{
    int x, y, bw = sk_px(1, tier);
    for (y = bw; y < r.h - bw; ++y)
        for (x = bw; x < r.w - bw; ++x) {
            int outer = sk_global_cover(SK_EXPERIENCE, x - bw, y - bw,
                r.w - 2 * bw, r.h - 2 * bw, sk_px(2, tier), 0);
            int inner = 0;
            int alpha;
            if (x >= 2 * bw && y >= 2 * bw &&
                x < r.w - 2 * bw && y < r.h - 2 * bw)
                inner = sk_global_cover(SK_EXPERIENCE, x - 2 * bw, y - 2 * bw,
                    r.w - 4 * bw, r.h - 4 * bw, bw, 0);
            alpha = outer * (255 - inner) / 255;
            if (alpha != 0)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, alpha));
        }
}

void sk_global_draw_glyph(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y, tier = e->tier_percent;
    int art = e->part;
    if (skin == SK_LION && !(e->states & (GH | GP)))
        return;
    if (skin != SK_RETRO) {
        sk_draw_glyph(fb, r, art, sk_grey(255, 255), tier);
        if (skin == SK_EXPERIENCE)
            sk_global_caption_ring(fb, r, tier);
        return;
    }
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 18 / r.w, ly = y * 18 / r.h;
            int on = 0;
            switch (e->part) {
            case RMGUI_SKIN_PART_CLOSE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 5 && ly <= 12 &&
                     (lx == ly || lx + ly == 17);
                break;
            case RMGUI_SKIN_PART_MINIMIZE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 11 && ly <= 12;
                break;
            case RMGUI_SKIN_PART_MAXIMIZE_GLYPH:
                on = lx >= 5 && lx <= 12 && ly >= 5 && ly <= 12 &&
                     (lx == 5 || lx == 12 || ly <= 6 || ly == 12);
                break;
            default:
                on = (lx >= 4 && lx <= 10 && ly >= 7 && ly <= 13 &&
                      (lx == 4 || lx == 10 || ly == 7 || ly == 13)) ||
                     (lx >= 7 && lx <= 13 && ly >= 4 && ly <= 10 &&
                      (ly == 4 || lx == 13));
                break;
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, 255));
        }
}

void sk_global_draw_arrow(int skin, rmgui_fb_t *fb, const rmgui_skin_t *e)
{
    rmgui_rect_t r = e->source;
    int x, y;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x) {
            int lx = x * 18 / r.w, ly = y * 18 / r.h;
            int dx, on;
            if (e->part == RMGUI_SKIN_PART_ARROW_DOWN)
                ly = 17 - ly;
            else if (e->part == RMGUI_SKIN_PART_ARROW_LEFT) {
                int swap = lx;
                lx = ly;
                ly = swap;
            } else if (e->part == RMGUI_SKIN_PART_ARROW_RIGHT) {
                int swap = lx;
                lx = ly;
                ly = 17 - swap;
            }
            dx = lx > 9 ? lx - 9 : 9 - lx;
            switch (skin) {
            case SK_BEVEL:
                on = ly >= 6 && ly <= 11 && dx <= ly - 6;
                break;
            case SK_FLAT:
                on = dx <= 4 && ly == 6 + dx;
                break;
            case SK_RETRO:
                on = (ly >= 4 && ly <= 9 && dx <= (ly - 4) / 2 * 2 + 1) ||
                     (ly >= 9 && ly <= 13 && dx <= 1);
                break;
            case SK_EXPERIENCE:
                on = dx <= 4 && ly >= 5 + dx && ly <= 6 + dx;
                break;
            default:
                on = dx + (ly > 6 ? ly - 6 : 6 - ly) <= 1 ||
                     (lx >= 5 && lx <= 7 && ly >= 8 && ly <= 10 &&
                      (lx == 6 || ly == 9)) ||
                     (lx >= 11 && lx <= 13 && ly >= 8 && ly <= 10 &&
                      (lx == 12 || ly == 9));
                break;
            }
            if (on)
                sk_put(fb, r.x + x, r.y + y, sk_grey(255, 255));
        }
}


static int sk_global_referenced(const rmgui_skin_set_t *set, int skin)
{
    size_t i;
    for (i = 0; i < set->count; ++i)
        if (strcmp(set->entries[i].sheet, SHOWCASE_SKINS[skin].name) == 0)
            return 1;
    return 0;
}

static int sk_global_index(const char *name)
{
    int skin;
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin)
        if (strcmp(name, SHOWCASE_SKINS[skin].name) == 0)
            return skin;
    return 0;
}

/* Bind a fully built replacement before retiring any published surface. */
static int sk_prepare_set(const rmgui_skin_set_t *set,
                          const rmgui_style_snapshot_t *candidate, int shell_skin,
                          char *error, size_t error_cap)
{
    rmgui_fb_t pending[SK_GLOBAL_COUNT - 1] = {{0}};
    sk_art_context_t contexts[SK_GLOBAL_COUNT - 1];
    sk_material_palette_t palette;
    rmgui_skin_image_t images[SHOWCASE_MAX_IMAGES];
    rmgui_skin_binding_t binding = {0};
    rmgui_skin_binding_t preview = {0};
    static rmgui_skin_t scratch[RMGUI_SKIN_MAX_ENTRIES];
    unsigned half = g.assets.bound_half ^ 1u;
    size_t count = 0, i;
    int skin, changed = 0, reuse;
    if (sk_material_palette(candidate, &palette) != 0) goto fail;
    for (i = 0; i < g.assets.image_count; ++i)
        if (!sk_global_index(g.assets.images[i].name)) {
            if (count == SHOWCASE_MAX_IMAGES) goto fail;
            images[count++] = g.assets.images[i];
        }
    memcpy(contexts, global_contexts, sizeof contexts);
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1, height;
        rmgui_skin_set_t built;
        sk_material_palette_t skin_palette = palette;
        if (!sk_global_referenced(set, skin) && !(remix.active && skin == SK_REMIX)) continue;
        if (skin == SK_REMIX && remix.palette)
            skin_palette.accent = remix.palette == 1 ? palette.focus : palette.muted;
        if (count == SHOWCASE_MAX_IMAGES) goto fail;
        if (!global_sheets[index].pixels ||
            ((skin == SK_LION || skin == SK_EXPERIENCE || skin == SK_REMIX) &&
             memcmp(&contexts[index].palette, &skin_palette, sizeof skin_palette))) {
            if (sk_global_set(skin, scratch, &built, &height) != 0 ||
                rmgui_fb_alloc(&pending[index], SK_GLOBAL_SHEET_W, height) != 0)
                goto fail;
            memset(pending[index].pixels, 0, (size_t)SK_GLOBAL_SHEET_W * (size_t)height * 4);
            contexts[index].skin = skin;
            contexts[index].palette = skin_palette;
            ++contexts[index].generation;
            building_context = &contexts[index];
            for (i = 0; i < built.count; ++i)
                GLOBAL_STYLES[index]->paint(skin, &pending[index], &built.entries[i]);
            building_context = NULL;
            changed = 1;
        }
        images[count++] = (rmgui_skin_image_t){SHOWCASE_SKINS[skin].name,
            pending[index].pixels ? &pending[index] : &global_sheets[index]};
    }
    reuse = !changed && set == &g.assets.set && g.assets.bound &&
        g.assets.binding.count == set->count && set->count &&
        g.assets.binding.entries[0].declaration == set->entries &&
        (!remix.active || remix.binding.count != 0);
    if (!reuse && set->count && SHOW(rmgui_skin_bind)(set, images, count,
        g.assets.bound_entries[half], RMGUI_SKIN_MAX_ENTRIES, &binding, error, error_cap) != 0)
        goto fail;
    if (!reuse && remix.active && SHOW(rmgui_skin_bind)(&remix.set, images, count,
        remix.bound[half], RMGUI_SKIN_MAX_ENTRIES, &preview, error, error_cap) != 0)
        goto fail;
    if (shell_skin == SK_LION || shell_skin == SK_EXPERIENCE) {
        const desktop_art_t *art = desktop_art_current();
        if (art && desktop_art_prepare(shell_skin, &palette, art->scale_percent,
            art->wallpaper->width, art->wallpaper->height, error, error_cap) != 0)
            goto fail;
    }
    if (reuse) return 0;
    assets_unbind();
    if (shell_skin != SK_LION && shell_skin != SK_EXPERIENCE) desktop_art_shutdown();
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1;
        if (pending[index].pixels) {
            rmgui_fb_free(&global_sheets[index]);
            global_sheets[index] = pending[index];
            global_contexts[index] = contexts[index];
        }
        if (!sk_global_referenced(set, skin) && !(remix.active && skin == SK_REMIX)) {
            rmgui_fb_free(&global_sheets[index]);
        }
    }
    for (i = 0; i < count; ++i) {
        skin = sk_global_index(images[i].name);
        if (skin) images[i].sheet = &global_sheets[skin - 1];
    }
    for (i = 0; i < binding.count; ++i) {
        skin = sk_global_index(g.assets.bound_entries[half][i].declaration->sheet);
        if (skin) g.assets.bound_entries[half][i].sheet = &global_sheets[skin - 1];
    }
    if (remix.active) {
        for (i = 0; i < preview.count; ++i)
            remix.bound[half][i].sheet = &global_sheets[SK_REMIX - 1];
        remix.binding = preview;
    }
    memcpy(g.assets.images, images, count * sizeof images[0]);
    g.assets.image_count = count;
    g.assets.binding = binding;
    g.assets.bound_half = half;
    g.assets.bound = set->count != 0;
    return 0;
fail:
    building_context = NULL;
    for (skin = 0; skin < SK_GLOBAL_COUNT - 1; ++skin) rmgui_fb_free(&pending[skin]);
    if (error && error_cap && !error[0])
        (void)snprintf(error, error_cap, "skin art preparation failed");
    return -1;
}

int skins_prepare_candidate(const rmgui_style_snapshot_t *candidate, char *error, size_t error_cap)
{
    if (error && error_cap) error[0] = '\0';
    return sk_prepare_set(&g.assets.set, candidate, g.skin, error, error_cap);
}

int skins_remix_preview_begin(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int height;
    if (remix.active) return 0;
    if (sk_cache_create() != 0 ||
        sk_global_set(SK_REMIX, remix.declarations, &remix.set, &height) != 0)
        return -1;
    remix.active = 1;
    if (skins_prepare_candidate(&g.style, error, sizeof error) == 0) return 0;
    remix.active = 0;
    note_diagnostic(error);
    return -1;
}

void skins_remix_preview_end(void)
{
    remix.active = 0;
    remix.binding = (rmgui_skin_binding_t){0};
}

const rmgui_skin_binding_t *skins_remix_preview_binding(void)
{
    return remix.active ? &remix.binding : NULL;
}

const char *skins_remix_palette_name(void)
{
    static const char *const names[] = {"accent", "focus", "text-muted"};
    return names[remix.palette];
}

int skins_remix_palette_cycle(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int previous = remix.palette;
    remix.palette = (remix.palette + 1) % 3;
    if (skins_prepare_candidate(&g.style, error, sizeof error) == 0) return 0;
    remix.palette = previous;
    note_diagnostic(error);
    return -1;
}


int skins_select_candidate(int skin, const rmgui_style_snapshot_t *candidate)
{
    unsigned stage = g.assets.declaration_half ^ 1u;
    rmgui_skin_set_t set = {0};
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int height;
    if (skin < 0 || skin >= rmgui_showcase_skin_count() || !candidate ||
        SHOW(rmgui_style_validate)(candidate, error, sizeof error) != 0) {
        note_diagnostic(error[0] ? error : "no such skin");
        return -1;
    }
    if (skin != 0 && (sk_cache_create() != 0 ||
        sk_global_set(skin, g.assets.declarations[stage], &set, &height) != 0))
        return -1;
    if (sk_prepare_set(&set, candidate, skin, error, sizeof error) != 0) {
        note_diagnostic(error);
        return -1;
    }
    g.assets.set = set;
    g.assets.declaration_half = stage;
    g.skin = skin;
    if (memcmp(&g.style, candidate, sizeof g.style) != 0)
        ++g.style_generation;
    g.style = *candidate;
    g.structure_dirty = 1;
    if (!skin && !remix.active) {
        SHOW(rmgui_skin_cache_destroy)(sprite_cache);
        sprite_cache = NULL;
        sprite_capacity = 0;
    }
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SKIN);
    return 0;
}

int install_skin(int skin)
{
    return skins_select_candidate(skin, &g.style);
}

int rmgui_showcase_select_skin(const char *name)
{
    int skin;
    if (!g.ready || name == NULL)
        return -1;
    for (skin = 0; skin < rmgui_showcase_skin_count(); ++skin)
        if (strcmp(name, SHOWCASE_SKINS[skin].name) == 0)
            break;
    if (settings_select_skin(skin) != 0)
        return -1;
    return rmgui_showcase_frame();
}

int skins_import_selection(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int selected = 0, mixed = 0;
    size_t i;
    if (g.assets.set.count != 0 && sk_cache_create() != 0)
        return 0;
    for (i = 0; i < g.assets.set.count; ++i) {
        int current = sk_global_index(g.assets.set.entries[i].sheet);
        if (i == 0)
            selected = current;
        else if (current != selected)
            mixed = 1;
    }
    if (sk_prepare_set(&g.assets.set, &g.style, mixed ? 0 : selected, error, sizeof error) != 0) {
        note_diagnostic(error);
        return 0;
    }
    return mixed ? 0 : selected;
}

void skins_shutdown(void)
{
    int i;
    assets_unbind();
    skins_remix_preview_end();
    SHOW(rmgui_skin_cache_destroy)(sprite_cache);
    sprite_cache = NULL;
    sprite_capacity = 0;
    for (i = 0; i < SK_GLOBAL_COUNT - 1; ++i)
        rmgui_fb_free(&global_sheets[i]);
    memset(global_contexts, 0, sizeof global_contexts);
    desktop_art_shutdown();
}
