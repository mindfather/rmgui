/* CPU-only style gates. Link the showcase objects without its CLI main.
 * Edges are adjacent luminance deltas >=8/255 or alpha deltas >=32.
 * Every pair must disagree on >=3% of pixels under both default and Latte.
 * WCAG relative-luminance bounds: normal button text >=3:1; other active
 * text-bearing surfaces/states >=2:1, including semantic accent backgrounds.
 */
#include "../showcase/rmgui_showcase_internal.h"
#include "skin_internal.h"
#include "../showcase/rmgui_showcase_chrome.h"
#include "../showcase/rmgui_showcase_skin_internal.h"
#include "../showcase/rmgui_showcase_desktop_art.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>

#define WIDTH 1180
#define HEIGHT 760
#define CELLS 9
#define CW 96
#define CH 36
#define STYLES 6
static const char *const styles[STYLES] = {
    "bevel-classic", "flat-hairline", "pixel-retro", "experience", "lion", "remix"
};
static const char *const schemes[] = {
    "default", "gruvbox-dark", "solarized-light", "catppuccin-latte"
};
static const unsigned targets[CELLS] = {
    RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_TARGET_CHOICE,
    RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_TARGET_SCROLLBAR, RMGUI_SKIN_TARGET_WINDOW,
    RMGUI_SKIN_TARGET_TAB, RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_TARGET_SCROLLBAR
};
static const unsigned parts[CELLS] = {
    RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_INDICATOR, RMGUI_SKIN_PART_RADIO_INDICATOR,
    RMGUI_SKIN_PART_THUMB, RMGUI_SKIN_PART_DECREMENT, RMGUI_SKIN_PART_CLOSE,
    RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_FILL, RMGUI_SKIN_PART_THUMB
};
static const char *const primitive_names[CELLS] = {
    "button", "checkbox", "radio", "slider-thumb", "scrollbar-arrow", "caption",
    "tab", "progress", "scrollbar-thumb"
};
static const char *const target_names[RMGUI_SKIN_TARGET_COUNT] = {
    "button", "dropdown", "slider", "choice", "list-row", "text-field", "tab",
    "window", "context-menu", "progress", "scrollbar", "panel", "backdrop"
};
static const char *const part_names[RMGUI_SKIN_PART_COUNT] = {
    "face", "body", "card", "title", "track", "fill", "thumb", "indicator",
    "decrement", "increment", "close", "minimize", "maximize", "restore",
    "close-glyph", "minimize-glyph", "maximize-glyph", "restore-glyph", "stripes",
    "shadow", "radio-indicator", "arrow-up", "arrow-down", "arrow-left", "arrow-right",
    "toolbar", "status", "tab-segment-first", "tab-segment-last",
    "thumb-horizontal", "track-horizontal", "check-mark", "radio-mark", "menu-item"
};
static int errors;
static void require(int ok, const char *name, const char *detail)
{
    if (!ok) { fprintf(stderr, "skin-styles: FAIL %s: %s\n", name, detail); ++errors; }
}
static const uint8_t *pixel(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

typedef struct {
    rmgui_rect_t rect, hole, dst;
    unsigned target, part, states;
    rmgui_style_resolved_t resolved;
    int origin_x, origin_y;
    int painted, sheet, changed;
} paint_query_t;
static paint_query_t queries[8192];
static size_t query_count;
static int recording;
int __real_rmgui_skin_paint(rmgui_fb_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __wrap_rmgui_skin_paint(rmgui_fb_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __real_rmgui_skin_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __wrap_rmgui_skin_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __real_rmgui__skin_dropdown_face_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_rect_t, rmgui_rect_t, int *);
int __wrap_rmgui_skin_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part, rmgui_style_states_t states,
    rmgui_rect_t dst, rmgui_rect_t clip, int ox, int oy)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_CPU)
        return __wrap_rmgui_skin_paint(fb->destination.cpu, rs, target, part,
                                      states, dst, clip, ox, oy);
    return __real_rmgui_skin_paint_to(fb, rs, target, part, states, dst, clip, ox, oy);
}
static uint32_t rect_hash(const rmgui_fb_t *fb, rmgui_rect_t r)
{
    uint32_t h = 2166136261u;
    int x, y;
    for (y = r.y; y < r.y + r.h; ++y)
        for (x = r.x; x < r.x + r.w; ++x) {
            const uint8_t *p = pixel(fb, x, y);
            int k;
            for (k = 0; k < 4; ++k) h = (h ^ p[k]) * 16777619u;
        }
    return h;
}
static void inset_pair(int extent, int near, int far, int scale, int *a, int *b)
{
    *a = (near * scale + 50) / 100;
    *b = (far * scale + 50) / 100;
    if (*a + *b > extent) {
        *a = (int)((int64_t)extent * *a / (*a + *b));
        *b = extent - *a;
    }
}
static rmgui_rect_t frame_hole(const rmgui_style_resolved_t *rs, unsigned target,
                               unsigned part, unsigned states, rmgui_rect_t dst)
{
    static const unsigned priority[] = {
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT
    };
    const rmgui_skin_t *chosen = NULL;
    unsigned normalized = states & RMGUI_STYLE_STATE_INACTIVE;
    size_t i;
    int scale, left, right, top, bottom;
    if (target != RMGUI_SKIN_TARGET_WINDOW || part != RMGUI_SKIN_PART_FACE || rs->skin == NULL)
        return (rmgui_rect_t){0};
    for (i = 0; i < sizeof priority / sizeof priority[0]; ++i)
        if (states & priority[i]) { normalized |= priority[i]; break; }
    for (i = 0; i < rs->skin->count; ++i) {
        const rmgui_skin_t *d = rs->skin->entries[i].declaration;
        if (d->target != target || d->part != part || d->states != normalized) continue;
        chosen = d;
        if (d->tier_percent >= rs->scale_percent) break;
    }
    if (chosen == NULL || !chosen->skip_center) return (rmgui_rect_t){0};
    scale = (rs->scale_percent * 100 + chosen->tier_percent / 2) / chosen->tier_percent;
    if (scale < 1) scale = 1;
    inset_pair(dst.w, chosen->left, chosen->right, scale, &left, &right);
    inset_pair(dst.h, chosen->top, chosen->bottom, scale, &top, &bottom);
    return (rmgui_rect_t){dst.x + left, dst.y + top, dst.w - left - right, dst.h - top - bottom};
}
static int local_skins_rect(rmgui_rect_t rect)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t node;
    if (g.page != 14 || g.skin == 0 || rect.w <= 0 || rect.h <= 0) return 0;
    for (node = 0; node < snapshot->node_count; ++node) {
        rmgui_rect_t box;
        /* SK_CELL_PLAIN..SK_CELL_ATLAS in the page-local SKINS enum. */
        if (g.roles[node].role != ROLE_EXHIBIT || g.roles[node].cell < 3 ||
            g.roles[node].cell > 5 || !snapshot->nodes[node].visible) continue;
        box = rmgui_rect_intersect(snapshot->nodes[node].rect, snapshot->nodes[node].clip);
        if (rect.x >= box.x && rect.y >= box.y &&
            rect.x + rect.w <= box.x + box.w && rect.y + rect.h <= box.y + box.h) return 1;
    }
    return 0;
}
static int audit_skin_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part, rmgui_style_states_t states,
    rmgui_rect_t dst, rmgui_rect_t clip, int ox, int oy, int *well)
{
    int capture = recording && rs != NULL &&
        (rs->skin == NULL || rs->skin == &g.assets.binding);
    rmgui_rect_t r = rmgui_rect_intersect(dst, clip);
    uint32_t before = 0;
    int result, sheet = fb == rmgui_showcase_framebuffer();
    r = rmgui_rect_intersect(r, (rmgui_rect_t){0, 0, fb->width, fb->height});
    if (capture && sheet && rs->skin == NULL && local_skins_rect(r)) capture = 0;
    if (capture && !sheet && r.w > 0 && r.h > 0) before = rect_hash(fb, r);
    if (well != NULL) {
        rmgui_target_t destination = rmgui_target_cpu(fb);
        result = __real_rmgui__skin_dropdown_face_to(&destination, rs, dst, clip, well);
    } else {
        result = __real_rmgui_skin_paint(fb, rs, target, part, states, dst, clip, ox, oy);
    }
    if (capture && r.w > 0 && r.h > 0) {
        require(query_count < sizeof queries / sizeof queries[0], "query-capacity", "paint audit overflow");
        if (query_count < sizeof queries / sizeof queries[0])
            queries[query_count++] = (paint_query_t){
                .rect = r, .hole = frame_hole(rs, target, part, states, dst), .dst = dst,
                .target = target, .part = part, .states = states, .painted = result,
                .sheet = sheet, .changed = !sheet && before != rect_hash(fb, r),
                .resolved = *rs, .origin_x = ox, .origin_y = oy};
    }
    return result;
}
int __wrap_rmgui_skin_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part, rmgui_style_states_t states,
    rmgui_rect_t dst, rmgui_rect_t clip, int ox, int oy)
{
    return audit_skin_paint(fb, rs, target, part, states, dst, clip, ox, oy, NULL);
}
int __wrap_rmgui__skin_dropdown_face_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_rect_t dst, rmgui_rect_t clip, int *well)
{
    if (fb->kind == RMGUI_TARGET_CPU)
        return audit_skin_paint(fb->destination.cpu, rs, RMGUI_SKIN_TARGET_DROPDOWN,
            RMGUI_SKIN_PART_FACE, rs->states, dst, clip, rs->skin_origin_x, rs->skin_origin_y,
            well);
    return __real_rmgui__skin_dropdown_face_to(fb, rs, dst, clip, well);
}
static int gray(const uint8_t *p) { return (p[0] * 54 + p[1] * 183 + p[2] * 19) / 256; }
static int delta(int a, int b) { return a > b ? a - b : b - a; }
static int edge(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *p = pixel(fb, x, y);
    if (x + 1 < fb->width) {
        const uint8_t *q = pixel(fb, x + 1, y);
        if (delta(gray(p), gray(q)) >= 8 || delta(p[3], q[3]) >= 32) return 1;
    }
    if (y + 1 < fb->height) {
        const uint8_t *q = pixel(fb, x, y + 1);
        if (delta(gray(p), gray(q)) >= 8 || delta(p[3], q[3]) >= 32) return 1;
    }
    return 0;
}
static int ppm(const char *path, const rmgui_fb_t *fb, int zoom)
{
    FILE *f = fopen(path, "wb");
    int x, y, failed = 0;
    if (f == NULL) return -1;
    if (fprintf(f, "P6\n%d %d\n255\n", fb->width * zoom, fb->height * zoom) < 0) failed = 1;
    for (y = 0; y < fb->height * zoom && !failed; ++y)
        for (x = 0; x < fb->width * zoom; ++x) {
            const uint8_t *p = pixel(fb, x / zoom, y / zoom);
            uint8_t rgb[3];
            int k;
            for (k = 0; k < 3; ++k) rgb[k] = (uint8_t)((p[k] * p[3] + 128 * (255 - p[3])) / 255);
            if (fwrite(rgb, 1, sizeof rgb, f) != sizeof rgb) { failed = 1; break; }
        }
    if (fclose(f) != 0) failed = 1;
    return failed ? -1 : 0;
}
static const rmgui_skin_bound_t *entry(unsigned target, unsigned part, unsigned state, unsigned tier)
{
    size_t i;
    for (i = 0; i < g.assets.binding.count; ++i) {
        const rmgui_skin_t *d = g.assets.binding.entries[i].declaration;
        if (d->target == target && d->part == part && d->states == state && d->tier_percent == tier)
            return &g.assets.binding.entries[i];
    }
    return NULL;
}
#define PART(p) (UINT64_C(1) << RMGUI_SKIN_PART_##p)
static void tuple_inventory(const char *style)
{
    static const uint64_t expected[RMGUI_SKIN_TARGET_COUNT] = {
        PART(FACE), PART(FACE), PART(TRACK) | PART(FILL) | PART(THUMB),
        PART(INDICATOR) | PART(RADIO_INDICATOR), PART(FACE), PART(FACE), PART(FACE),
        PART(FACE) | PART(BODY) | PART(CARD) | PART(TITLE) | PART(CLOSE) | PART(MINIMIZE) |
            PART(MAXIMIZE) | PART(RESTORE) | PART(CLOSE_GLYPH) | PART(MINIMIZE_GLYPH) |
            PART(MAXIMIZE_GLYPH) | PART(RESTORE_GLYPH) | PART(SHADOW),
        PART(FACE), PART(TRACK) | PART(FILL) | PART(STRIPES),
        PART(TRACK) | PART(THUMB) | PART(DECREMENT) | PART(INCREMENT) |
            PART(ARROW_UP) | PART(ARROW_DOWN) | PART(ARROW_LEFT) | PART(ARROW_RIGHT),
        PART(FACE), PART(FACE)
    };
    static const unsigned states[] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_DISABLED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT
    };
    static const unsigned tiers[] = {100, 150, 200};
    unsigned target, part, inactive;
    int authored_marks = strcmp(style, "lion") == 0 || strcmp(style, "experience") == 0;
    size_t s, t, count = 0;
    for (target = 0; target < RMGUI_SKIN_TARGET_COUNT; ++target)
        for (part = 0; part < RMGUI_SKIN_PART_COUNT; ++part) {
            uint64_t mask = expected[target];
            if (authored_marks) {
                if (target == RMGUI_SKIN_TARGET_WINDOW) mask |= PART(TOOLBAR) | PART(STATUS);
                if (target == RMGUI_SKIN_TARGET_SCROLLBAR)
                    mask |= PART(THUMB_HORIZONTAL) | PART(TRACK_HORIZONTAL);
                if (target == RMGUI_SKIN_TARGET_CHOICE) mask |= PART(CHECK_MARK) | PART(RADIO_MARK);
            }
            if (strcmp(style, "lion") == 0 && target == RMGUI_SKIN_TARGET_TAB)
                mask |= PART(TRACK) | PART(FILL) | PART(TAB_SEGMENT_FIRST) | PART(TAB_SEGMENT_LAST);
            if (strcmp(style, "lion") == 0 && target == RMGUI_SKIN_TARGET_LIST_ROW)
                mask |= PART(MENU_ITEM);
            if (!(mask & (UINT64_C(1) << part))) continue;
            for (inactive = 0; inactive <=
                 (target == RMGUI_SKIN_TARGET_WINDOW || target == RMGUI_SKIN_TARGET_BACKDROP ? 1u : 0u); ++inactive)
                for (s = 0; s < sizeof states / sizeof states[0]; ++s) {
                    unsigned state = states[s] | (inactive ? RMGUI_STYLE_STATE_INACTIVE : 0);
                    if (target == RMGUI_SKIN_TARGET_SCROLLBAR &&
                        states[s] != 0 && states[s] != RMGUI_STYLE_STATE_HOVER &&
                        states[s] != RMGUI_STYLE_STATE_PRESSED && states[s] != RMGUI_STYLE_STATE_DISABLED) continue;
                    if ((part == RMGUI_SKIN_PART_CHECK_MARK || part == RMGUI_SKIN_PART_RADIO_MARK) &&
                        (state & (RMGUI_STYLE_STATE_DEFAULT | RMGUI_STYLE_STATE_FOCUSED))) continue;
                    for (t = 0; t < sizeof tiers / sizeof tiers[0]; ++t) {
                        char tuple[160];
                        (void)snprintf(tuple, sizeof tuple, "%s/%s/%s/state%u/tier%u",
                                       style, target_names[target], part_names[part], state, tiers[t]);
                        require(entry(target, part, state, tiers[t]) != NULL, tuple, "required declaration missing");
                        ++count;
                    }
                }
        }
    printf("INVENTORY style=%s required=%zu actual=%zu capacity=%u\n",
           style, count, g.assets.binding.count, SHOWCASE_SKIN_CAPACITY);
    require(g.assets.binding.count == count &&
            g.assets.binding.count <= SHOWCASE_SKIN_CAPACITY,
            style, "complete state/part/tier inventory does not fit the declared contract");
}
#undef PART
static void declaration_art(const char *style)
{
    size_t i;
    int initial_errors = errors;
    unsigned seen[RMGUI_SKIN_TARGET_COUNT] = {0};
    for (i = 0; i < g.assets.binding.count; ++i) {
        const rmgui_skin_bound_t *b = &g.assets.binding.entries[i];
        const rmgui_skin_t *d = b->declaration;
        int x, y;
        int baked = (d->tint_kind == RMGUI_SKIN_TINT_NONE ||
            (d->tint_kind == RMGUI_SKIN_TINT_LITERAL && d->tint.r == 255 &&
             d->tint.g == 255 && d->tint.b == 255 && d->tint.a == 255)) &&
            skins_art_context(g.skin) != NULL &&
            (strcmp(style, "lion") == 0 || strcmp(style, "experience") == 0 || strcmp(style, "remix") == 0);
        seen[d->target] = 1;
        {
            int legacy_identity = strcmp(style, "experience") != 0 &&
                strcmp(style, "lion") != 0 && strcmp(style, "remix") != 0 &&
                d->target == RMGUI_SKIN_TARGET_WINDOW && d->part == RMGUI_SKIN_PART_CLOSE &&
                (d->states & RMGUI_STYLE_STATE_HOVER);
            require(d->tint_kind == RMGUI_SKIN_TINT_ROLE ||
                    d->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP ||
                    d->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL ||
                    baked || (legacy_identity && d->tint_kind == RMGUI_SKIN_TINT_LITERAL),
                    style, "material/content tint is not role-derived");
        }
        for (y = d->source.y; y < d->source.y + d->source.h; ++y)
            for (x = d->source.x; x < d->source.x + d->source.w; ++x) {
                const uint8_t *p = pixel(b->sheet, x, y);
                require(baked || (p[0] == p[1] && p[1] == p[2]),
                        style, "non-material source art has authored chroma");
                if (strcmp(style, "pixel-retro") == 0)
                    require(p[3] == 0 || p[3] == 255, style, "retro has antialiased coverage");
                if (errors != initial_errors) return;
            }
        printf("DECL style=%s target=%u part=%u state=%u tier=%u source=%d,%d,%d,%d\n",
               style, d->target, d->part, d->states, d->tier_percent,
               d->source.x, d->source.y, d->source.w, d->source.h);
        if ((d->states & RMGUI_STYLE_STATE_SELECTED) && d->tier_percent == 100 &&
            (d->mode != RMGUI_SKIN_NINE_PATCH || !(d->left | d->top | d->right | d->bottom)))
            printf("BORDERLESS style=%s target=%s part=%s inactive=%u mode=%u\n",
                style, target_names[d->target], part_names[d->part],
                !!(d->states & RMGUI_STYLE_STATE_INACTIVE), d->mode);
    }
    for (i = 0; i < RMGUI_SKIN_TARGET_COUNT; ++i)
        require(seen[i] != 0, style, "missing entire target");
    {
        const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, 100);
        require(b != NULL, style, "missing normal button at tier100");
        if (b != NULL) {
            rmgui_rect_t r = b->declaration->source;
            int midx = r.x + r.w / 2, midy = r.y + r.h / 2;
            if (strcmp(style, "flat-hairline") == 0) {
                int face = gray(pixel(b->sheet, midx, midy));
                int y, x;
                require(delta(gray(pixel(b->sheet, midx, r.y)), face) >= 8 &&
                        delta(gray(pixel(b->sheet, r.x, midy)), face) >= 8,
                        style, "flat has no one-pixel border");
                for (y = r.y + 1; y < r.y + r.h - 1; ++y)
                    for (x = r.x + 1; x < r.x + r.w - 1; ++x)
                        require(gray(pixel(b->sheet, x, y)) == face, style, "flat interior is not uniform after width1 border");
            }
            if (strcmp(style, "lion") == 0) {
                int inset = 0, y, jump = 0;
                while (inset < r.w / 2 && pixel(b->sheet, r.x + inset, r.y)[3] < 128) ++inset;
                require(inset >= 2 && inset <= 4, style, "Lion button has radius 4 rather than capsule corners");
                for (y = r.y + 2; y <= r.y + r.h / 2; ++y) {
                    int d = delta(gray(pixel(b->sheet, midx, y)), gray(pixel(b->sheet, midx, y - 1)));
                    if (d > jump) jump = d;
                }
                require(jump >= 12, style, "lion lacks sharp specular band");
            }
        }
    }
}
static void segment_and_grain_structure(void)
{
    static const unsigned tiers[] = {100, 150, 200};
    size_t tier;
    for (tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
        const rmgui_skin_bound_t *first = entry(RMGUI_SKIN_TARGET_TAB,
            RMGUI_SKIN_PART_TAB_SEGMENT_FIRST, RMGUI_STYLE_STATE_SELECTED, tiers[tier]);
        const rmgui_skin_bound_t *middle = entry(RMGUI_SKIN_TARGET_TAB,
            RMGUI_SKIN_PART_FILL, RMGUI_STYLE_STATE_SELECTED, tiers[tier]);
        const rmgui_skin_bound_t *last = entry(RMGUI_SKIN_TARGET_TAB,
            RMGUI_SKIN_PART_TAB_SEGMENT_LAST, RMGUI_STYLE_STATE_SELECTED, tiers[tier]);
        const rmgui_skin_bound_t *metal = entry(RMGUI_SKIN_TARGET_WINDOW,
            RMGUI_SKIN_PART_TOOLBAR, 0, tiers[tier]);
        if (first && middle && last) {
            rmgui_rect_t a = first->declaration->source, b = middle->declaration->source;
            rmgui_rect_t c = last->declaration->source;
            require(pixel(first->sheet, a.x, a.y)[3] < 128 &&
                    pixel(first->sheet, a.x + a.w - 1, a.y)[3] == 255 &&
                    pixel(middle->sheet, b.x, b.y)[3] == 255 &&
                    pixel(middle->sheet, b.x + b.w - 1, b.y)[3] == 255 &&
                    pixel(last->sheet, c.x, c.y)[3] == 255 &&
                    pixel(last->sheet, c.x + c.w - 1, c.y)[3] < 128,
                    "lion-segments", "joined edges round or exterior corners square");
            {
                const rmgui_skin_bound_t *caption = entry(RMGUI_SKIN_TARGET_WINDOW,
                    RMGUI_SKIN_PART_CLOSE, 0, tiers[tier]);
                const rmgui_skin_bound_t *row = entry(RMGUI_SKIN_TARGET_LIST_ROW,
                    RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_SELECTED, tiers[tier]);
                require(caption && row, "lion-aqua", "caption or selected row missing");
                if (caption) {
                    rmgui_rect_t r = caption->declaration->source;
                    int unit = ((int)tiers[tier] + 50) / 100;
                    int x = r.x + r.w / 2;
                    int middle = gray(pixel(caption->sheet, x, r.y + r.h / 2));
                    require(gray(pixel(caption->sheet, x, r.y + 2 * unit)) > middle + 16 &&
                            gray(pixel(caption->sheet, x, r.y + r.h - 3 * unit)) > middle + 8 &&
                            gray(pixel(caption->sheet, x, r.y)) < middle,
                            "lion-aqua", "traffic light lacks upper gloss, lower caustic or dark glass rim");
                }
                if (row) {
                    rmgui_rect_t r = row->declaration->source;
                    int y, maximum = 0;
                    for (y = 1; y < r.h; ++y) {
                        int d = delta(gray(pixel(row->sheet, r.x, r.y + y)),
                                      gray(pixel(row->sheet, r.x, r.y + y - 1)));
                        if (d > maximum) maximum = d;
                        require(pixel(row->sheet, r.x, r.y + y)[3] == 255 &&
                                pixel(row->sheet, r.x + r.w - 1, r.y + y)[3] == 255,
                                "lion-source-list", "selected row must have square opaque edges");
                    }
                    require(maximum <= 3 &&
                            gray(pixel(row->sheet, r.x, r.y)) >
                            gray(pixel(row->sheet, r.x, r.y + r.h - 1)) + 8,
                            "lion-source-list", "selection is not a smooth descending gradient");
                }
            }
        } else require(0, "lion-segments", "structural segment declarations missing");
        if (metal) {
            rmgui_rect_t r = metal->declaration->source;
            int y, changes = 0, maximum = 0;
            for (y = 3; y < r.h - 2; ++y) {
                int d = delta(gray(pixel(metal->sheet, r.x + r.w / 2, r.y + y)),
                              gray(pixel(metal->sheet, r.x + r.w / 2, r.y + y - 1)));
                changes += d != 0;
                if (d > maximum) maximum = d;
            }
            require(changes > 2 && maximum <= 8, "lion-grain",
                    "metal lacks bounded fine horizontal grain");
        } else require(0, "lion-grain", "toolbar material missing");
    }
}

static void lion_window_material(void)
{
    rmgui_fb_t fb = {0};
    int scale;
    require(rmgui_fb_alloc(&fb, 192, 96) == 0, "lion-window", "allocation failed");
    if (!fb.pixels) return;
    require(rmgui_showcase_select_scheme("aqua") == 0, "lion-window", "Aqua selection failed");
    for (scale = 100; scale <= 200; scale += 100) {
        rmgui_style_resolved_t active, inactive;
        rmgui_color_t ink, dim;
        rmgui_rect_t rect = {0, 0, 192, 30 * scale / 100};
        int part, y, unit = scale / 100;
        require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
            RMGUI_STYLE_CLASS_WINDOW, 0, 16, scale, &active) == 0 &&
            rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
            RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_INACTIVE, 16, scale, &inactive) == 0,
            "lion-window", "resolve failed");
        showcase_window_style(&active);
        showcase_window_style(&inactive);
        ink = rmgui__skin_title_ink(&active);
        dim = rmgui__skin_title_ink(&inactive);
        require(gray((const uint8_t *)&dim) > gray((const uint8_t *)&ink) + 16,
            "lion-title", "inactive title text does not dim");
        rmgui_fb_clear(&fb, (rmgui_color_t){0});
        require(rmgui_skin_paint(&fb, &active, RMGUI_SKIN_TARGET_WINDOW,
            RMGUI_SKIN_PART_TITLE, 0, rect, rect, 0, 0) == 1,
            "lion-title", "paint failed");
        for (y = 2 * unit + 1; y < rect.h - unit; ++y)
            require(gray(pixel(&fb, rect.w / 2, y)) -
                gray(pixel(&fb, rect.w / 2, y - 1)) <= 8,
                "lion-title", "extra embossed highlight below the top edge");
        {
            const rmgui_skin_bound_t *thumb = entry(RMGUI_SKIN_TARGET_SLIDER,
                RMGUI_SKIN_PART_THUMB, 0, (unsigned)scale);
            require(thumb != NULL, "lion-slider", "thumb missing");
            if (thumb) {
                rmgui_rect_t r = thumb->declaration->source;
                const uint8_t *p = pixel(thumb->sheet, r.x + r.w / 2, r.y + r.h / 2);
                require(p[0] > 96 && p[2] > p[0] + 40 && p[1] > p[0] + 16,
                    "lion-slider", "thumb is not soft Aqua blue");
            }
        }
        for (part = RMGUI_SKIN_PART_CLOSE; part <= RMGUI_SKIN_PART_MAXIMIZE; ++part) {
            const rmgui_skin_bound_t *a = entry(RMGUI_SKIN_TARGET_WINDOW,
                (rmgui_skin_part_t)part, 0, (unsigned)scale);
            const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_WINDOW,
                (rmgui_skin_part_t)part, RMGUI_STYLE_STATE_INACTIVE, (unsigned)scale);
            require(a && b, "lion-caption", "active/inactive marble missing");
            if (a && b) {
                rmgui_rect_t ar = a->declaration->source, br = b->declaration->source;
                const uint8_t *ap = pixel(a->sheet, ar.x + ar.w / 2, ar.y + ar.h / 2);
                const uint8_t *bp = pixel(b->sheet, br.x + br.w / 2, br.y + br.h / 2);
                int c, low = ap[0], high = ap[0], ilow = bp[0], ihigh = bp[0];
                for (c = 0; c < 3; ++c) {
                    if (ap[c] < low) low = ap[c];
                    if (ap[c] > high) high = ap[c];
                    if (bp[c] < ilow) ilow = bp[c];
                    if (bp[c] > ihigh) ihigh = bp[c];
                }
                require(high - low >= 48, "lion-caption", "marble is not saturated");
                /* A window that is not active shows plain gray controls. */
                require(ihigh - ilow < 32 && delta(gray(ap), gray(bp)) > 0,
                    "lion-caption", "inactive marble is not the plain gray face");
            }
        }
    }
    rmgui_fb_free(&fb);
}

static void scrollbar_structure(const char *style)
{
    static const unsigned tiers[] = {100, 150, 200};
    size_t tier;
    for (tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
        const rmgui_skin_bound_t *vertical = entry(RMGUI_SKIN_TARGET_SCROLLBAR,
            RMGUI_SKIN_PART_THUMB, 0, tiers[tier]);
        const rmgui_skin_bound_t *horizontal = entry(RMGUI_SKIN_TARGET_SCROLLBAR,
            RMGUI_SKIN_PART_THUMB_HORIZONTAL, 0, tiers[tier]);
        rmgui_rect_t v, h;
        require(vertical && horizontal, style, "both scrollbar orientations must be declared");
        if (!vertical || !horizontal) continue;
        v = vertical->declaration->source; h = horizontal->declaration->source;
        require(v.h > v.w && h.w > h.h, style, "thumb source aspect does not follow scroll axis");
        if (strcmp(style, "lion") == 0) {
            int x, low = 255, high = 0, saturation = 0;
            int inset = (2 * (int)tiers[tier] + 50) / 100;
            for (x = inset; x < v.w - inset; ++x) {
                const uint8_t *p = pixel(vertical->sheet, v.x + x, v.y + v.h / 2);
                int value = gray(p), min = p[0], max = p[0];
                if (value < low) low = value;
                if (value > high) high = value;
                if (p[1] < min) min = p[1];
                if (p[2] < min) min = p[2];
                if (p[1] > max) max = p[1];
                if (p[2] > max) max = p[2];
                if (max - min > saturation) saturation = max - min;
            }
            require(high - low >= 12 && saturation >= 16, style,
                    "Aqua thumb lacks saturated cross-axis highlight");
        }
    }
}

static void declaration_semantics(const char *style, rmgui_fb_t *fb)
{
    static const int tiers[] = {100, 150, 200};
    static const uint8_t transparent[CW * CH * 4] = {0};
    rmgui_rect_t rect = {0, 0, CW, CH};
    size_t count = g.assets.binding.count, bytes = (size_t)CW * CH * 4, i;
    uint8_t *reference = malloc(count * bytes);
    int scheme;
    require(reference != NULL, style, "recolour reference allocation failed");
    if (reference == NULL) return;
    for (scheme = 0; scheme < 2; ++scheme) {
        require(rmgui_showcase_select_scheme(scheme ? "catppuccin-latte" : "gruvbox-dark") == 0,
                style, "recolour scheme selection failed");
        require(g.assets.binding.count == count, style, "scheme changed tuple inventory");
        for (i = 0; i < count; ++i) {
            const rmgui_skin_bound_t *b = &g.assets.binding.entries[i];
            rmgui_skin_t d = *b->declaration;
            int t, x, y, visible = 0;
            for (y = d.source.y; y < d.source.y + d.source.h && !visible; ++y)
                for (x = d.source.x; x < d.source.x + d.source.w; ++x)
                    if (pixel(b->sheet, x, y)[3] != 0) { visible = 1; break; }
            for (t = 0; t < (scheme ? 1 : 3); ++t) {
                rmgui_style_resolved_t rs;
                require(entry(d.target, d.part, d.states, (unsigned)tiers[t]) != NULL,
                        style, "tuple missing physical source tier");
                require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_BUTTON, d.states, 16, tiers[t], &rs) == 0,
                    style, "declared tuple resolve failed");
                rmgui_fb_clear(fb, (rmgui_color_t){0});
                require(rmgui_skin_paint(fb, &rs, (rmgui_skin_target_t)d.target,
                    (rmgui_skin_part_t)d.part, d.states, rect, rect, 0, 0) == 1,
                    style, "declared tuple missing at consulted tier");
                if (!visible) require(memcmp(fb->pixels, transparent, bytes) == 0,
                        style, "transparent source modified destination");
                if (t == 0) {
                    if (!scheme) memcpy(reference + i * bytes, fb->pixels, bytes);
                    else {
                        int equal = memcmp(reference + i * bytes, fb->pixels, bytes) == 0;
                        int fixed = d.tint_kind == RMGUI_SKIN_TINT_LITERAL &&
                            strcmp(style, "lion") != 0 && strcmp(style, "experience") != 0 &&
                            strcmp(style, "remix") != 0;
                        require(!visible || fixed ? equal : !equal,
                            style, "visible role-derived art failed recolour or transparent/fixed art changed");
                    }
                }
            }
            if (scheme) printf("TUPLE style=%s target=%u part=%u state=%u source-tier=%u consulted-tiers=100,150,200 recolour=%s\n",
                style, d.target, d.part, d.states, d.tier_percent, visible ? "checked" : "transparent-no-effect");
        }
    }
    free(reference);
}
static double luminance(rmgui_color_t c);

static void experience_title_contract(rmgui_fb_t *fb)
{
    int scheme;
    for (scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        unsigned inactive;
        const char *name = rmgui_style_scheme_name((rmgui_style_scheme_t)scheme);
        require(rmgui_showcase_select_scheme(name) == 0, "experience-scheme", name);
        for (inactive = 0; inactive < 2; ++inactive) {
            unsigned state = inactive ? RMGUI_STYLE_STATE_INACTIVE : 0;
            const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_WINDOW,
                RMGUI_SKIN_PART_TITLE, state, 100);
            rmgui_style_resolved_t rs;
            rmgui_rect_t rect = {0, 0, fb->width, 24};
            rmgui_color_t ink;
            int x, y, low = 255, high = 0;
            double minimum = 100.0;
            require(b != NULL, "experience-title-present", name);
            if (b == NULL) return;
            require(b->declaration->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP ||
                    b->declaration->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL ||
                    (b->declaration->tint_kind == RMGUI_SKIN_TINT_LITERAL &&
                     b->declaration->tint.r == 255 && b->declaration->tint.g == 255 &&
                     b->declaration->tint.b == 255 && b->declaration->tint.a == 255 &&
                     skins_art_context(g.skin) != NULL),
                    name, "glass title is not a role-derived material");
            require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                RMGUI_STYLE_CLASS_WINDOW, state, 16, 100, &rs) == 0,
                name, "title resolve failed");
            ink = rmgui__skin_title_ink(&rs);
            rmgui_fb_clear(fb, (rmgui_color_t){0});
            require(rmgui_skin_paint(fb, &rs, RMGUI_SKIN_TARGET_WINDOW,
                RMGUI_SKIN_PART_TITLE, state, rect, rect, 0, 0) == 1,
                name, "title paint failed");
            for (y = 4; y < rect.h - 4; ++y)
                for (x = 16; x < fb->width - 16; ++x) {
                    const uint8_t *p = pixel(fb, x, y);
                    rmgui_color_t face = {
                        (uint8_t)(p[0] + ((255 - p[3]) * rs.background.r + 127) / 255),
                        (uint8_t)(p[1] + ((255 - p[3]) * rs.background.g + 127) / 255),
                        (uint8_t)(p[2] + ((255 - p[3]) * rs.background.b + 127) / 255), 255};
                    double a = luminance(ink), bg = luminance(face);
                    double ratio = a > bg ? (a + 0.05) / (bg + 0.05) :
                                           (bg + 0.05) / (a + 0.05);
                    int v = gray(p);
                    if (v < low) low = v;
                    if (v > high) high = v;
                    require(p[3] > 0, name, "glass label lane has no coverage");
                    if (ratio < minimum) minimum = ratio;
                }
            printf("TITLE scheme=%s inactive=%u minimum=%.3f bound=2.000\n", name, inactive, minimum);
            require(minimum >= 2.0, name, "actual title ink lacks2:1 contrast");
            require(high > low, name, "glass title lacks material luminance structure");
        }
    }
}

static int glyph_ink_at(const rmgui_fb_t *fb, int x, int y, rmgui_color_t ink)
{
    const uint8_t *p = pixel(fb, x, y);
    return p[3] >= 240 && p[0] == ink.r && p[1] == ink.g && p[2] == ink.b;
}

static void experience_glyph_closed_box(unsigned states, unsigned tier)
{
    const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_WINDOW,
        RMGUI_SKIN_PART_MAXIMIZE_GLYPH, states, tier);
    int x, y, minx, miny, maxx = -1, maxy = -1, sides[4] = {0};
    rmgui_rect_t r;
    char gate[128];
    const sk_art_context_t *ctx = skins_art_context(g.skin);
    rmgui_color_t ink;
    (void)snprintf(gate, sizeof gate, "experience-maximize-glyph-closed-box/tier%u/state%u", tier, states);
    require(b != NULL, gate, "missing maximize glyph");
    if (b == NULL) return;
    require(ctx != NULL, gate, "missing role-derived glyph palette");
    if (ctx == NULL) return;
    ink = gray((const uint8_t *)&ctx->palette.background) >
          gray((const uint8_t *)&ctx->palette.foreground) ?
          ctx->palette.background : ctx->palette.foreground;
    r = b->declaration->source; minx = r.w; miny = r.h;
    for (y = 0; y < r.h; ++y)
        for (x = 0; x < r.w; ++x)
            if (glyph_ink_at(b->sheet, r.x + x, r.y + y, ink)) {
                if (x < minx) minx = x;
                if (y < miny) miny = y;
                if (x > maxx) maxx = x;
                if (y > maxy) maxy = y;
            }
    if (maxx < minx || maxy < miny) { require(0, gate, "empty glyph"); return; }
    for (y = miny; y <= maxy; ++y) {
        sides[0] += glyph_ink_at(b->sheet, r.x + minx, r.y + y, ink);
        sides[1] += glyph_ink_at(b->sheet, r.x + maxx, r.y + y, ink);
    }
    for (x = minx; x <= maxx; ++x) {
        sides[2] += glyph_ink_at(b->sheet, r.x + x, r.y + miny, ink);
        sides[3] += glyph_ink_at(b->sheet, r.x + x, r.y + maxy, ink);
    }
    require(sides[0] >= maxy - miny && sides[1] >= maxy - miny &&
        sides[2] >= maxx - minx && sides[3] >= maxx - minx,
        gate, "scale/pressed offset dropped a glyph edge");
}

static void caption_contract(const char *style, rmgui_fb_t *fb)
{
    static const unsigned states[] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_INACTIVE,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_DISABLED
    };
    static const int tiers[] = {100, 150, 200};
    unsigned part;
    size_t t, state;
    for (part = RMGUI_SKIN_PART_CLOSE; part <= RMGUI_SKIN_PART_RESTORE; ++part)
        for (t = 0; t < sizeof tiers / sizeof tiers[0]; ++t) {
            uint32_t normal = 0;
            for (state = 0; state < sizeof states / sizeof states[0]; ++state) {
                rmgui_style_resolved_t rs;
                rmgui_rect_t rect;
                int x, y, minx = CW, miny = CH, maxx = -1, maxy = -1, overflow = 0;
                char name[160];
                require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_WINDOW, states[state], 16, tiers[t], &rs) == 0,
                    "caption-style-resolve", style);
                rect = (rmgui_rect_t){3, 3, part == RMGUI_SKIN_PART_CLOSE ? rs.close_size :
                    part == RMGUI_SKIN_PART_MINIMIZE ? rs.minimize_size : rs.maximize_size, 0};
                rect.h = rect.w;
                if (strcmp(style, "experience") == 0) {
                    rect.y = 0;
                    rect.w = ((part == RMGUI_SKIN_PART_CLOSE ? 42 : 24) * tiers[t] + 50) / 100;
                    rect.h = (18 * tiers[t] + 50) / 100;
                }
                rmgui_fb_clear(fb, (rmgui_color_t){0});
                require(rmgui_skin_paint(fb, &rs, RMGUI_SKIN_TARGET_WINDOW,
                    (rmgui_skin_part_t)part, states[state], rect,
                    (rmgui_rect_t){0, 0, CW, CH}, 0, 0) == 1, "caption-part-present", style);
                if (strcmp(style, "experience") == 0 && part == RMGUI_SKIN_PART_MAXIMIZE &&
                    !(states[state] & (RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_DISABLED)))
                    experience_glyph_closed_box(states[state], (unsigned)tiers[t]);
                for (y = 0; y < CH; ++y) for (x = 0; x < CW; ++x) {
                    if (!pixel(fb, x, y)[3]) continue;
                    if (x < rect.x || y < rect.y || x >= rect.x + rect.w || y >= rect.y + rect.h)
                        overflow = 1;
                    if (x < minx) minx = x;
                    if (x > maxx) maxx = x;
                    if (y < miny) miny = y;
                    if (y > maxy) maxy = y;
                }
                (void)snprintf(name, sizeof name, "caption-part-rect/%s/%s/tier%d/state%u",
                    style, part_names[part], tiers[t], states[state]);
                require(!overflow && minx <= rect.x + 1 && miny <= rect.y + 1 &&
                    maxx >= rect.x + rect.w - 2 && maxy >= rect.y + rect.h - 2,
                    name, "caption art overflows or undershoots the resolved part rect by more than1px");
                if (!states[state] || states[state] == RMGUI_STYLE_STATE_INACTIVE)
                    normal = rect_hash(fb, rect);
                else if (states[state] & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)) {
                    (void)snprintf(name, sizeof name, "caption-%s-visible/%s/%s/tier%d/inactive%d",
                        states[state] & RMGUI_STYLE_STATE_HOVER ? "hover" : "pressed",
                        style, part_names[part], tiers[t], !!(states[state] & RMGUI_STYLE_STATE_INACTIVE));
                    require(rect_hash(fb, rect) != normal, name, "interaction render equals normal");
                }
            }
        }
}

static int caption_raster(const char *out)
{
    static const char *const colors[] = {"default", "catppuccin-latte", "gruvbox-dark", "nord"};
    static const unsigned interactions[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DISABLED};
    static const int tiers[] = {100, 150, 200};
    rmgui_fb_t contact = {0};
    int s, scheme, row, tier;
    if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 ||
        rmgui_fb_alloc(&contact, 720, 480) != 0) return 1;
    for (s = 0; s < STYLES; ++s) {
        require(rmgui_showcase_select_skin(styles[s]) == 0, styles[s], "selection failed");
        for (scheme = 0; scheme < 4; ++scheme) {
            char path[1024];
            require(rmgui_showcase_select_scheme(colors[scheme]) == 0, "caption-raster", colors[scheme]);
            rmgui_fb_clear(&contact, g.style.colors.panel);
            for (row = 0; row < 10; ++row) for (tier = 0; tier < 3; ++tier) {
                rmgui_style_resolved_t rs;
                unsigned states = interactions[row % 5] | (row >= 5 ? RMGUI_STYLE_STATE_INACTIVE : 0);
                unsigned part;
                int x = tier * 240 + 3;
                require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_WINDOW, states, 16, tiers[tier], &rs) == 0,
                    "caption-raster-resolve", styles[s]);
                for (part = RMGUI_SKIN_PART_CLOSE; part <= RMGUI_SKIN_PART_RESTORE; ++part) {
                    int size = part == RMGUI_SKIN_PART_CLOSE ? rs.close_size :
                        part == RMGUI_SKIN_PART_MINIMIZE ? rs.minimize_size : rs.maximize_size;
                    rmgui_rect_t rect = {x, row * 48 + 3, size, size};
                    if (strcmp(styles[s], "experience") == 0) {
                        rect.w = ((part == RMGUI_SKIN_PART_CLOSE ? 42 : 24) * tiers[tier] + 50) / 100;
                        rect.h = (18 * tiers[tier] + 50) / 100;
                    }
                    require(rmgui_skin_paint(&contact, &rs, RMGUI_SKIN_TARGET_WINDOW,
                        (rmgui_skin_part_t)part, states, rect, (rmgui_rect_t){0,0,720,480}, 0, 0) == 1,
                        "caption-raster-face", styles[s]);
                    require(rmgui_skin_paint(&contact, &rs, RMGUI_SKIN_TARGET_WINDOW,
                        (rmgui_skin_part_t)(RMGUI_SKIN_PART_CLOSE_GLYPH + part - RMGUI_SKIN_PART_CLOSE),
                        states, rect, (rmgui_rect_t){0,0,720,480}, 0, 0) == 1,
                        "caption-raster-glyph", styles[s]);
                    x += rect.w + 3;
                }
            }
            require(snprintf(path, sizeof path, "%s/caption-%s-%s-2x.ppm", out,
                styles[s], colors[scheme]) < (int)sizeof path, "caption-raster", "path too long");
            require(ppm(path, &contact, 2) == 0, "caption-raster", "image write failed");
        }
    }
    rmgui_fb_free(&contact);
    rmgui_showcase_shutdown();
    return errors != 0;
}

static double luminance(rmgui_color_t c)
{
    double a[3] = {c.r / 255.0, c.g / 255.0, c.b / 255.0};
    int i;
    for (i = 0; i < 3; ++i) a[i] = a[i] <= 0.04045 ? a[i] / 12.92 : pow((a[i] + 0.055) / 1.055, 2.4);
    return a[0] * 0.2126 + a[1] * 0.7152 + a[2] * 0.0722;
}
static void contrast_surface(const char *style, const char *scheme, const char *name,
                             rmgui_style_class_t class_id, rmgui_skin_target_t target,
                             rmgui_skin_part_t part, unsigned state, rmgui_fb_t *fb)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t rect = {0, 0, fb->width, fb->height};
    char gate[192];
    int x, y;
    double minimum = 100.0;
    double bound = target == RMGUI_SKIN_TARGET_BUTTON && state == 0 ? 3.0 : 2.0;
    (void)snprintf(gate, sizeof gate, "%s/%s/%s/state%u", style, scheme, name, state);
    require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding, class_id, state, 16, 100, &rs) == 0,
            gate, "contrast resolve failed");
    rs.text = rmgui__skin_label_ink(&rs, target, part, state);
    rmgui_fb_clear(fb, g.style.colors.background);
    {
        int painted = rmgui_skin_paint(fb, &rs, target, part, state, rect, rect, 0, 0);
        if (!painted && (state & RMGUI_STYLE_STATE_INACTIVE) && target != RMGUI_SKIN_TARGET_WINDOW)
            rmgui_paint_box_clipped(fb, rect, rect, &rs);
        else require(painted == 1, gate, "text-bearing surface paint missing");
    }
    for (y = (fb->height - 16) / 2; y < (fb->height + 16) / 2; ++y)
        for (x = 16; x < fb->width - (target == RMGUI_SKIN_TARGET_DROPDOWN ? 24 : 16); ++x) {
            const uint8_t *p = pixel(fb, x, y);
            rmgui_color_t background = {p[0], p[1], p[2], 255};
            rmgui_color_t ink = {
                (uint8_t)((rs.text.r * rs.text.a + p[0] * (255 - rs.text.a)) / 255),
                (uint8_t)((rs.text.g * rs.text.a + p[1] * (255 - rs.text.a)) / 255),
                (uint8_t)((rs.text.b * rs.text.a + p[2] * (255 - rs.text.a)) / 255), 255
            };
            double fg = luminance(ink), bg = luminance(background);
            double ratio = fg > bg ? (fg + 0.05) / (bg + 0.05) : (bg + 0.05) / (fg + 0.05);
            if (ratio < minimum) minimum = ratio;
        }
    printf("CONTRAST style=%s scheme=%s element=%s state=%u ink=%u,%u,%u,%u minimum=%.3f bound=%.3f\n",
           style, scheme, name, state, rs.text.r, rs.text.g, rs.text.b, rs.text.a, minimum, bound);
    require(minimum >= bound, gate, "actual text ink/background contrast below documented bound");
}
static void contrast(const char *style, rmgui_fb_t *fb)
{
    static const struct {
        const char *name;
        rmgui_style_class_t class_id;
        rmgui_skin_target_t target;
        rmgui_skin_part_t part;
    } surfaces[] = {
        {"button", RMGUI_STYLE_CLASS_BUTTON, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE},
        {"dropdown", RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_PART_FACE},
        {"list-row", RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_PART_FACE},
        {"text-field", RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE},
        {"tab", RMGUI_STYLE_CLASS_TAB, RMGUI_SKIN_TARGET_TAB, RMGUI_SKIN_PART_FACE},
        {"context-menu", RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_CONTEXT_MENU, RMGUI_SKIN_PART_FACE},
        {"window-title", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE},
        {"window-body", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY},
        {"window-card", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CARD},
        {"panel", RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE}
    };
    static const unsigned states[] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_INACTIVE,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED
    };
    size_t scheme, surface, state;
    for (scheme = 0; scheme < sizeof schemes / sizeof schemes[0]; ++scheme) {
        require(rmgui_showcase_select_scheme(schemes[scheme]) == 0, style, "contrast scheme selection failed");
        for (surface = 0; surface < sizeof surfaces / sizeof surfaces[0]; ++surface)
            for (state = 0; state < sizeof states / sizeof states[0]; ++state)
                contrast_surface(style, schemes[scheme], surfaces[surface].name,
                    surfaces[surface].class_id, surfaces[surface].target, surfaces[surface].part, states[state], fb);
    }
}
static rmgui_color_t tiger_body_color(int y)
{
    int level = y % 4 == 0 ? 226 : 244;
    rmgui_color_t low = g.style.colors.border, high = g.style.colors.background;
    return (rmgui_color_t){
        (uint8_t)((low.r * (255 - level) + high.r * level + 127) / 255),
        (uint8_t)((low.g * (255 - level) + high.g * level + 127) / 255),
        (uint8_t)((low.b * (255 - level) + high.b * level + 127) / 255), 255};
}

static int exact_tiger_body(const rmgui_fb_t *fb)
{
    int x, y;
    for (y = 0; y < fb->height; ++y)
        for (x = 0; x < fb->width; ++x) {
            rmgui_color_t want = x == 0 || y == 0 || x == fb->width - 1 || y == fb->height - 1 ?
                g.style.colors.border : tiger_body_color(y);
            if (memcmp(pixel(fb, x, y), &want, 4) != 0) return 0;
        }
    return 1;
}

static void client_background_contract(const char *style, rmgui_fb_t *fb)
{
    static const unsigned states[] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_INACTIVE,
        RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_DISABLED
    };
    rmgui_rect_t rect = {0, 0, fb->width, fb->height};
    size_t scheme, state;
    for (scheme = 0; scheme < sizeof schemes / sizeof schemes[0]; ++scheme) {
        require(rmgui_showcase_select_scheme(schemes[scheme]) == 0,
                style, "client scheme selection failed");
        for (state = 0; state < sizeof states / sizeof states[0]; ++state) {
            rmgui_style_resolved_t rs;
            const uint8_t *p;
            rmgui_fb_clear(fb, (rmgui_color_t){255, 0, 255, 255});
            require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_WINDOW, states[state], 16, 100, &rs) == 0,
                    style, "client resolve failed");
            require(rmgui_skin_paint(fb, &rs, RMGUI_SKIN_TARGET_WINDOW,
                    RMGUI_SKIN_PART_BODY, states[state], rect, rect, 0, 0) == 1,
                    style, "client body paint missing");
            p = pixel(fb, fb->width / 2, fb->height / 2);
            {
                rmgui_color_t want = strcmp(style, "lion") == 0 ?
                    tiger_body_color(fb->height / 2) : g.style.colors.background;
                require(memcmp(p, &want, 4) == 0,
                        style, "client body must use its exact scheme-derived document material");
                if (strcmp(style, "lion") == 0)
                    require(exact_tiger_body(fb), style, "Tiger body pinstripe phase, roles or border changed");
            }
            p = pixel(fb, 0, fb->height / 2);
            require(p[0] == g.style.colors.border.r &&
                    p[1] == g.style.colors.border.g &&
                    p[2] == g.style.colors.border.b && p[3] == 255,
                    style, "client inset border must separate the document from chrome");
        }
        printf("CLIENT style=%s scheme=%s states=%zu background=%u,%u,%u border=%u,%u,%u\n",
               style, schemes[scheme], sizeof states / sizeof states[0],
               g.style.colors.background.r, g.style.colors.background.g,
               g.style.colors.background.b, g.style.colors.border.r,
               g.style.colors.border.g, g.style.colors.border.b);
    }
}
static int interior_is_background(const rmgui_fb_t *fb, rmgui_color_t background)
{
    int x, y;
    for (y = fb->height / 2 - 2; y <= fb->height / 2 + 2; ++y)
        for (x = fb->width / 2 - 2; x <= fb->width / 2 + 2; ++x) {
            const uint8_t *p = pixel(fb, x, y);
            if (p[0] != background.r || p[1] != background.g ||
                p[2] != background.b || p[3] != background.a) return 0;
        }
    return 1;
}

static int material_key_matches(const sk_art_context_t *key,
                                const rmgui_style_snapshot_t *style)
{
    sk_material_palette_t expected;
    return key && sk_material_palette(style, &expected) == 0 &&
           memcmp(&key->palette, &expected, sizeof expected) == 0;
}

static uint32_t role_probe(rmgui_fb_t *fb, int role)
{
    rmgui_style_resolved_t rs;
    unsigned state = role == 1 ? RMGUI_STYLE_STATE_HOVER :
                     role == 0 ? RMGUI_STYLE_STATE_SELECTED : 0;
    rmgui_skin_target_t target = role == 1 ? RMGUI_SKIN_TARGET_SCROLLBAR : RMGUI_SKIN_TARGET_BUTTON;
    rmgui_skin_part_t part = role == 1 ? RMGUI_SKIN_PART_ARROW_UP : RMGUI_SKIN_PART_FACE;
    rmgui_rect_t rect = {0, 0, fb->width, fb->height};
    require(resolve(role == 1 ? RMGUI_STYLE_CLASS_SCROLLBAR : RMGUI_STYLE_CLASS_BUTTON, state, &rs) == 0,
            "role-probe", "resolve failed");
    rmgui_fb_clear(fb, (rmgui_color_t){0});
    require(rmgui_skin_paint(fb, &rs, target, part, state, rect, rect, 0, 0) == 1,
            "role-probe", "paint failed");
    return rect_hash(fb, rect);
}

static int has_horizontal_parts(void)
{
    size_t i;
    int thumb = 0, track = 0;
    for (i = 0; i < query_count; ++i) {
        if (queries[i].target != RMGUI_SKIN_TARGET_SCROLLBAR || !queries[i].painted) continue;
        thumb |= queries[i].part == RMGUI_SKIN_PART_THUMB_HORIZONTAL;
        track |= queries[i].part == RMGUI_SKIN_PART_TRACK_HORIZONTAL;
    }
    return thumb && track;
}

static int discriminate(void)
{
    static const char *const period[] = {"lion", "experience"};
    static rmgui_skin_bound_t wrong_entries[SHOWCASE_SKIN_CAPACITY];
    rmgui_fb_t fb = {0};
    rmgui_rect_t rect = {0, 0, CW, CH};
    int skin;
    if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 ||
        rmgui_fb_alloc(&fb, CW, CH) != 0) return 1;
    require(rmgui_showcase_select_skin("lion") == 0 && g.scheme == RMGUI_STYLE_SCHEME_AQUA,
            "preferred-scheme", "Lion selection did not install Aqua");
    require(rmgui_showcase_select_scheme("gruvbox-dark") == 0 &&
            rmgui_showcase_select_skin("lion") == 0 && g.scheme == RMGUI_STYLE_SCHEME_GRUVBOX_DARK,
            "preferred-scheme", "same-skin selection overwrote explicit user scheme");
    require(rmgui_showcase_select_skin("none") == 0 && g.scheme == RMGUI_STYLE_SCHEME_GRUVBOX_DARK &&
            rmgui_showcase_select_skin("experience") == 0 && g.scheme == RMGUI_STYLE_SCHEME_AERO,
            "preferred-scheme", "none changed scheme or Experience did not install Aero");
    for (skin = 0; skin < 2; ++skin) {
        rmgui_style_snapshot_t original, candidate;
        rmgui_style_resolved_t rs;
        sk_art_context_t old_key;
        uint64_t generation;
        int role;
        require(rmgui_showcase_select_skin(period[skin]) == 0 &&
                rmgui_showcase_select_scheme("catppuccin-latte") == 0,
                "discriminate", "period selection failed");
        original = g.style;
        for (role = 0; role < 3; ++role) {
            const sk_art_context_t *key = skins_art_context(g.skin);
            uint32_t before = role_probe(&fb, role);
            require(key != NULL, period[skin], "published material key missing");
            if (key == NULL) break;
            old_key = *key;
            candidate = g.style;
            if (role == 0) candidate.colors.accent.r ^= 63;
            if (role == 1) candidate.colors.text.g ^= 31;
            if (role == 2) candidate.colors.panel.b ^= 31;
            require(!material_key_matches(&old_key, &candidate),
                    period[skin], "stale role tuple escaped key oracle");
            require(install_candidate(&candidate) == 0, period[skin], "role edit failed");
            key = skins_art_context(g.skin);
            require(material_key_matches(key, &candidate) &&
                    key->generation == old_key.generation + 1,
                    period[skin], "role edit did not publish exactly one matching material generation");
            require(role_probe(&fb, role) != before, period[skin],
                    "published role tuple changed but actual painted dependency stayed stale");
            generation = key ? key->generation : 0;
            require(install_candidate(&candidate) == 0 &&
                    skins_art_context(g.skin)->generation == generation,
                    period[skin], "unchanged material tuple regenerated art");
            printf("NEGATIVE skin=%s signature=stale-%s-key verdict=FAIL actual-key=PASS\n",
                   period[skin], role == 0 ? "accent" : role == 1 ? "text" : "panel");
        }
        require(install_candidate(&original) == 0, period[skin], "role restoration failed");
        require(resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, 0, &rs) == 0,
                period[skin], "content resolve failed");
        rmgui_fb_clear(&fb, g.style.colors.background);
        require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_PANEL,
                RMGUI_SKIN_PART_FACE, 0, rect, rect, 0, 0) == 1 &&
                interior_is_background(&fb, g.style.colors.background),
                period[skin], "actual content failed exact BACKGROUND");
        {
            static rmgui_skin_t wrong_declarations[SHOWCASE_SKIN_CAPACITY];
            rmgui_skin_binding_t wrong = g.assets.binding;
            size_t i;
            for (i = 0; i < wrong.count; ++i) {
                wrong_declarations[i] = *wrong.entries[i].declaration;
                wrong_entries[i] = wrong.entries[i];
                wrong_entries[i].declaration = &wrong_declarations[i];
                if (wrong_declarations[i].target == RMGUI_SKIN_TARGET_PANEL &&
                    wrong_declarations[i].part == RMGUI_SKIN_PART_FACE) {
                    wrong_declarations[i].tint_kind = RMGUI_SKIN_TINT_LITERAL;
                    wrong_declarations[i].tint = (rmgui_color_t){231, 31, 163, 255};
                }
            }
            wrong.entries = wrong_entries;
            rs.skin = &wrong;
            rmgui_fb_clear(&fb, g.style.colors.background);
            require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_PANEL,
                    RMGUI_SKIN_PART_FACE, 0, rect, rect, 0, 0) == 1,
                    period[skin], "wrong literal-content fixture did not paint");
        }
        require(!interior_is_background(&fb, g.style.colors.background),
                period[skin], "coloured content escaped exact BACKGROUND oracle");
        printf("NEGATIVE skin=%s signature=coloured-content verdict=FAIL actual-content=PASS\n", period[skin]);
        {
            rmgui_scroll_t scroll = {0};
            size_t i;
            scroll.style = &g.style; scroll.scale_percent = 100;
            scroll.axes = RMGUI_SCROLL_AXES_X;
            scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
            rmgui_scroll_layout(&scroll, 500, 1, rect);
            (void)rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_X, 50);
            require(resolve(RMGUI_STYLE_CLASS_SCROLLBAR, 0, &rs) == 0,
                    period[skin], "horizontal resolve failed");
            query_count = 0; recording = 1;
            rmgui_scroll_paint_styled(&fb, &scroll, rect, &rs);
            recording = 0;
            require(has_horizontal_parts(), period[skin],
                    "horizontal scrollbar used vertical art");
            for (i = 0; i < query_count; ++i) {
                if (queries[i].part == RMGUI_SKIN_PART_THUMB_HORIZONTAL) queries[i].part = RMGUI_SKIN_PART_THUMB;
                if (queries[i].part == RMGUI_SKIN_PART_TRACK_HORIZONTAL) queries[i].part = RMGUI_SKIN_PART_TRACK;
            }
            require(!has_horizontal_parts(), period[skin], "vertical-art mutation escaped horizontal oracle");
            printf("NEGATIVE skin=%s signature=vertical-horizontal-art verdict=FAIL\n", period[skin]);
        }
        if (skin == 0) {
            rmgui_skin_binding_t wrong = g.assets.binding;
            size_t i, n = 0;
            require(resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &rs) == 0,
                    period[skin], "segment resolve failed");
            require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_TAB,
                    RMGUI_SKIN_PART_TAB_SEGMENT_FIRST, RMGUI_STYLE_STATE_SELECTED,
                    rect, rect, 0, 0) == 1, period[skin], "required segment missing");
            for (i = 0; i < wrong.count; ++i)
                if (wrong.entries[i].declaration->part != RMGUI_SKIN_PART_TAB_SEGMENT_FIRST ||
                    wrong.entries[i].declaration->target != RMGUI_SKIN_TARGET_TAB)
                    wrong_entries[n++] = wrong.entries[i];
            wrong.entries = wrong_entries; wrong.count = n; rs.skin = &wrong;
            require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_TAB,
                    RMGUI_SKIN_PART_TAB_SEGMENT_FIRST, RMGUI_STYLE_STATE_SELECTED,
                    rect, rect, 0, 0) == 0, period[skin], "missing segment escaped declaration oracle");
            printf("NEGATIVE skin=lion signature=missing-segment verdict=FAIL\n");
            {
                rmgui_target_t target = rmgui_target_cpu(&fb);
                static const unsigned interaction[] = {RMGUI_STYLE_STATE_FOCUSED,
                    RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED};
                uint32_t selected;
                size_t state;
                require(resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &rs) == 0,
                        period[skin], "selected segment resolve failed");
                rmgui_fb_clear(&fb, (rmgui_color_t){0});
                rmgui_tab_paint_segment_to(&target, NULL, &rs, rect, rect, "", RMGUI_TAB_SEGMENT_FIRST);
                selected = rect_hash(&fb, (rmgui_rect_t){8, 8, CW - 16, CH - 16});
                for (state = 0; state < sizeof interaction / sizeof interaction[0]; ++state) {
                    uint32_t interacting;
                    require(resolve(RMGUI_STYLE_CLASS_TAB,
                            RMGUI_STYLE_STATE_SELECTED | interaction[state], &rs) == 0,
                            period[skin], "interacting segment resolve failed");
                    rmgui_fb_clear(&fb, (rmgui_color_t){0});
                    rmgui_tab_paint_segment_to(&target, NULL, &rs, rect, rect, "", RMGUI_TAB_SEGMENT_FIRST);
                    interacting = rect_hash(&fb, (rmgui_rect_t){8, 8, CW - 16, CH - 16});
                    require(selected == interacting, period[skin], "interaction erased selected segment material");
                }
            }
        }
    }
    rmgui_fb_free(&fb);
    rmgui_showcase_shutdown();
    return errors != 0;
}

static int surface_roles(void)
{
    static const struct {
        const char *name;
        rmgui_style_class_t class_id;
        rmgui_skin_target_t target;
        rmgui_skin_part_t part;
    } surfaces[] = {
        {"modal-dialog", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {"popup", RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {"tooltip", RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {"settings", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {"context-menu", RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_CONTEXT_MENU, RMGUI_SKIN_PART_FACE},
        {"window-body", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY},
        {"window-card", RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CARD},
        {"tab-panel", RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {"input-field", RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE}
    };
    static const unsigned states[] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_INACTIVE
    };
    rmgui_fb_t fb = {0};
    rmgui_rect_t rect = {0, 0, CW, CH};
    size_t scheme, surface, state;
    int skin;
    if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 ||
        rmgui_fb_alloc(&fb, CW, CH) != 0) return 1;
    for (skin = -1; skin < STYLES; ++skin) {
        const char *name = skin < 0 ? "none" : styles[skin];
        require(rmgui_showcase_select_skin(name) == 0, name, "role skin selection failed");
        for (scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
            const char *scheme_name = rmgui_style_scheme_name((rmgui_style_scheme_t)scheme);
            rmgui_style_snapshot_t wrong;
            const rmgui_style_field_t *field = NULL, *raised = NULL;
            rmgui_style_resolved_t rs;
            size_t row;
            char gate[160];
            require(rmgui_showcase_select_scheme(scheme_name) == 0,
                    name, "role scheme selection failed");
            for (surface = 0; surface < sizeof surfaces / sizeof surfaces[0]; ++surface)
                for (state = 0; state < sizeof states / sizeof states[0]; ++state) {
                    (void)snprintf(gate, sizeof gate, "%s/%s/%s/%u",
                        name, scheme_name, surfaces[surface].name, states[state]);
                    require(resolve(surfaces[surface].class_id, states[state], &rs) == 0,
                            gate, "role resolve failed");
                    rmgui_fb_clear(&fb, (rmgui_color_t){255, 0, 255, 255});
                    if (!rmgui_skin_paint(&fb, &rs, surfaces[surface].target,
                            surfaces[surface].part, states[state], rect, rect, 0, 0))
                        rmgui_paint_box_clipped(&fb, rect, rect, &rs);
                    require(strcmp(name, "lion") == 0 && surfaces[surface].part == RMGUI_SKIN_PART_BODY ?
                            exact_tiger_body(&fb) : interior_is_background(&fb, g.style.colors.background),
                            gate, "painted interior is not its exact scheme BACKGROUND or Tiger pinstripe");
                    require(memcmp(&rs.text, &g.style.colors.text, sizeof rs.text) == 0 ||
                            (states[state] & (RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_INACTIVE)),
                            gate, "active surface ink is not scheme foreground TEXT");
                }
            wrong = g.style;
            for (row = 0; row < rmgui_style_schema_field_count(); ++row) {
                const rmgui_style_field_t *candidate = rmgui_style_schema_field(row);
                if (candidate->offset == offsetof(rmgui_style_snapshot_t, context_menu.background))
                    field = candidate;
                if (candidate->offset == offsetof(rmgui_style_snapshot_t, colors.raised))
                    raised = candidate;
            }
            require(field != NULL && raised != NULL &&
                    rmgui_style_field_set_reference(&wrong, field, raised) == 0 &&
                    rmgui_style_resolve(&wrong, RMGUI_STYLE_CLASS_CONTEXT_MENU,
                                       0, 16, 100, &rs) == 0,
                    name, "wrong-role negative control setup failed");
            rmgui_fb_clear(&fb, (rmgui_color_t){255, 0, 255, 255});
            rmgui_paint_box_clipped(&fb, rect, rect, &rs);
            require(!interior_is_background(&fb, g.style.colors.background),
                    name, "wrong RAISED role escaped painted-interior audit");
            printf("ROLES skin=%s scheme=%s surfaces=%zu states=%zu negative-control=rejected\n",
                   name, scheme_name, sizeof surfaces / sizeof surfaces[0],
                   sizeof states / sizeof states[0]);
        }
    }
    rmgui_fb_free(&fb);
    rmgui_showcase_shutdown();
    return errors != 0;
}


static void interaction_parity(const char *style, const rmgui_style_resolved_t *rs,
    unsigned target, unsigned part, unsigned states, const rmgui_fb_t *actual,
    rmgui_fb_t *replay, rmgui_skin_cache_t *cache)
{
    rmgui_draw_command_t commands[8]; rmgui_draw_resource_t resources[4];
    unsigned char payload[1024];
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 8,
        .resources = resources, .resource_capacity = 4,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_rect_t rect = {0, 0, actual->width, actual->height};
    rmgui_target_t record = rmgui_target_record(&stream, rect.w, rect.h);
    rmgui_skin_cache_t *previous;
    rmgui_fb_clear(replay, g.style.colors.background);
    require(rmgui_skin_paint_to(&record, rs, (rmgui_skin_target_t)target,
        (rmgui_skin_part_t)part, states, rect, rect, 0, 0) &&
        rmgui_target_finish(&stream) == RMGUI_TARGET_OK &&
        rmgui_target_submit(&stream, replay, NULL, 0) == RMGUI_TARGET_OK &&
        memcmp(actual->pixels, replay->pixels, (size_t)rect.w * rect.h * 4) == 0,
        style, "selected interaction direct and record geometry agree");
    previous = rmgui_skin_cache_scope(cache);
    for (int warm = 0; warm < 2; ++warm) {
        rmgui_fb_clear(replay, g.style.colors.background);
        require(rmgui_skin_paint(replay, rs, (rmgui_skin_target_t)target,
            (rmgui_skin_part_t)part, states, rect, rect, 0, 0) &&
            memcmp(actual->pixels, replay->pixels, (size_t)rect.w * rect.h * 4) == 0,
            style, "selected interaction direct and cold/warm cache agree");
    }
    (void)rmgui_skin_cache_scope(previous);
}

static void selected_interactions(const char *style, const char *out)
{
    static const unsigned targets[] = {RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_TARGET_TAB,
        RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_TARGET_LIST_ROW};
    static const unsigned parts[] = {RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_FACE,
        RMGUI_SKIN_PART_INDICATOR, RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_FACE};
    static const unsigned cues[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_HOVER |
        RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_PRESSED};
    rmgui_fb_t selected = {0}, interaction = {0}, contact = {0}, replay = {0};
    rmgui_skin_cache_t *cache = rmgui_skin_cache_create(131072);
    rmgui_rect_t rect = {0, 0, 96, 48};
    char path[1024];
    if (rmgui_fb_alloc(&selected, rect.w, rect.h) != 0 ||
        rmgui_fb_alloc(&interaction, rect.w, rect.h) != 0 ||
        rmgui_fb_alloc(&contact, rect.w * 8, rect.h * 5) != 0 ||
        rmgui_fb_alloc(&replay, rect.w, rect.h) != 0 || cache == NULL) { ++errors; return; }
    for (size_t t = 0; t < sizeof targets / sizeof targets[0]; ++t) {
        rmgui_style_resolved_t rs;
        uint32_t hashes[4] = {0};
        require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
            RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_SELECTED, 14, 100, &rs) == 0,
            style, "selected interaction resolve");
        for (size_t c = 0; c < sizeof cues / sizeof cues[0]; ++c) {
            rmgui_fb_clear(&interaction, g.style.colors.background);
            require(rmgui_skin_paint(&interaction, &rs, (rmgui_skin_target_t)targets[t],
                (rmgui_skin_part_t)parts[t], rs.states | cues[c], rect, rect, 0, 0),
                style, "selected interaction paint");
            rmgui_fb_blit(&contact, &interaction, (int)c * rect.w, (int)t * rect.h);
            interaction_parity(style, &rs, targets[t], parts[t], rs.states | cues[c],
                &interaction, &replay, cache);
            if (c < 4) hashes[c] = rect_hash(&interaction, rect);
            if (c == 0 || c == 3 || c == 5)
                memcpy(selected.pixels, interaction.pixels, (size_t)rect.w * rect.h * 4);
            if (c == 1 || c == 2 || c == 7)
                require(memcmp(pixel(&contact, rect.w / 2, (int)t * rect.h + rect.h / 2),
                    pixel(&interaction, rect.w / 2, rect.h / 2), 4) == 0,
                    style, "selected hover and press retain the selected interior");
            if (c == 4 || c == 6)
                require(memcmp(selected.pixels, interaction.pixels, (size_t)rect.w * rect.h * 4) == 0,
                    style, "selected focus and disabled art are not overpainted by hover or press");
            if (c == 7) {
                uint32_t pressed = rect_hash(&interaction, rect);
                require(pressed == hashes[2], style, "pressed cue takes priority over focus");
                if (t == 0 && strcmp(style, "experience") == 0)
                    require(pressed != hashes[3], style, "focused selected press has visible feedback");
                printf("FOCUSED_PRESS style=%s target=%u focus=%08x pressed=%08x\n",
                    style, targets[t], hashes[3], pressed);
            }
        }
        if (t == 0 && strcmp(style, "experience") == 0)
            require(hashes[0] != hashes[1] && hashes[1] != hashes[2] && hashes[0] != hashes[2],
                style, "selected, hovered selected and pressed selected have distinct cues");
        printf("SELECTED style=%s target=%u plain=%08x hover=%08x press=%08x\n",
            style, targets[t], hashes[0], hashes[1], hashes[2]);
    }
    require(snprintf(path, sizeof path, "%s/%s-selected-interactions.ppm", out, style) < (int)sizeof path &&
        ppm(path, &contact, 1) == 0, style, "selected interaction contact sheet");
    rmgui_fb_free(&selected); rmgui_fb_free(&interaction); rmgui_fb_free(&contact);
    rmgui_fb_free(&replay); rmgui_skin_cache_destroy(cache);
}

static int gloss_end(const rmgui_fb_t *fb, rmgui_rect_t rect)
{
    int row = -1, strongest = 0, x = rect.x + rect.w / 2;
    for (int y = rect.h / 8; y < rect.h * 2 / 3; ++y) {
        int drop = gray(pixel(fb, x, rect.y + y - 1)) - gray(pixel(fb, x, rect.y + y));
        if (drop > strongest) { strongest = drop; row = y; }
    }
    return row;
}

static void capsule_proportions(const char *out)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t clip = {0, 0, 240, 160};
    if (rmgui_fb_alloc(&fb, clip.w, clip.h) != 0) { ++errors; return; }
    for (int scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs;
        rmgui_rect_t short_rect = {0, 0, 96 * scale / 100, 28 * scale / 100};
        rmgui_rect_t tall_rect = {0, 0, 114 * scale / 100, 64 * scale / 100};
        int short_end, tall_end;
        const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, (unsigned)scale);
        require(b != NULL && b->declaration->top == b->declaration->bottom &&
            b->declaration->source.h > 2 * b->declaration->top &&
            (b->declaration->source.h - 2 * b->declaration->top) % 2 == 0,
            "capsule", "symmetric slices put the half-height seam between centre rows");
        if (b != NULL) {
            rmgui_rect_t r = b->declaration->source;
            int inset = 0;
            while (inset < r.w / 2 && pixel(b->sheet, r.x + inset, r.y)[3] < 128) ++inset;
            require(inset >= 2 * scale / 100 && inset <= 4 * scale / 100,
                "lion-radius", "button radius is 4 logical pixels at every scale");
        }
        char path[1024];
        require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
            RMGUI_STYLE_CLASS_BUTTON, 0, 14, scale, &rs) == 0, "capsule", "resolve");
        rmgui_fb_clear(&fb, g.style.colors.background);
        require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, 0, short_rect, clip, 0, 0), "capsule", "short paint");
        short_end = gloss_end(&fb, short_rect);
        require(snprintf(path, sizeof path, "%s/lion-short-%d.ppm", out, scale) < (int)sizeof path &&
            ppm(path, &fb, 1) == 0, "capsule", "short sample");
        rmgui_fb_clear(&fb, g.style.colors.background);
        require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, 0, tall_rect, clip, 0, 0), "capsule", "tall paint");
        tall_end = gloss_end(&fb, tall_rect);
        require(snprintf(path, sizeof path, "%s/lion-tall-%d.ppm", out, scale) < (int)sizeof path &&
            ppm(path, &fb, 1) == 0, "capsule", "tall sample");
        printf("CAPSULE scale=%d short=%d/%d tall=%d/%d\n",
            scale, short_end, short_rect.h, tall_end, tall_rect.h);
        require(short_end > 0 && tall_end > 0 &&
            delta(tall_end, (short_end * tall_rect.h + short_rect.h / 2) / short_rect.h) <= 1,
            "capsule", "short and tall gloss boundaries have equal height fractions");
        for (int height = 18; height <= 24; height += 6) {
            rmgui_rect_t rect = {0, 0, short_rect.w, height * scale / 100};
            rmgui_fb_clear(&fb, g.style.colors.background);
            require(rmgui_skin_paint(&fb, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, rect, clip, 0, 0) &&
                delta(gloss_end(&fb, rect), rect.h / 2) <= 1,
                "capsule", "short and reference buttons keep the half-height gloss boundary");
        }
    }
    rmgui_fb_free(&fb);
}

static void lion_selected_glass(void)
{
    for (int scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs;
        const rmgui_skin_bound_t *b = entry(RMGUI_SKIN_TARGET_TAB,
            RMGUI_SKIN_PART_TAB_SEGMENT_FIRST, RMGUI_STYLE_STATE_SELECTED, (unsigned)scale);
        require(b != NULL && rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
            RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, 14, scale, &rs) == 0,
            "lion-selected", "selected segment setup");
        if (b != NULL) {
            rmgui_rect_t r = b->declaration->source;
            const unsigned char *fill = pixel(b->sheet, r.x + r.w / 2, r.y + r.h / 2);
            rmgui_color_t ink = rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_TAB,
                RMGUI_SKIN_PART_TAB_SEGMENT_FIRST, RMGUI_STYLE_STATE_SELECTED);
            int luminance = (54 * ink.r + 183 * ink.g + 19 * ink.b) / 256;
            printf("LION_SELECTED scale=%d fill=%u,%u,%u luminance=%d label=%d\n",
                scale, fill[0], fill[1], fill[2], gray(fill), luminance);
            require(gray(fill) >= 175 && gray(fill) <= 215 && fill[2] > fill[0] &&
                fill[2] > fill[1] && luminance <= 80,
                "lion-selected", "selected segment keeps dark ink on pale blue glass");
        }
    }
}

static int art(const char *out)
{
    static const char *const structure_schemes[] = {"default", "catppuccin-latte"};
    rmgui_fb_t sheets[2][STYLES] = {{{0}}}, face = {0}, contact = {0};
    int s, c, a, b, scheme, minimum = CW * CELLS * CH, min_a = 0, min_b = 1, min_scheme = 0;
    char path[1024];
    if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
    require(rmgui_showcase_skin_count() == STYLES + 1, "names", "builtin skin count is not7");
    require(strcmp(rmgui_showcase_skin_name(0), "none") == 0, "names", "index0 is not none");
    if (rmgui_fb_alloc(&contact, CW * CELLS, CH * STYLES * 2) != 0 || rmgui_fb_alloc(&face, CW, CH) != 0) return 1;
    for (s = 0; s < STYLES; ++s) {
        rmgui_style_resolved_t rs;
        require(strcmp(rmgui_showcase_skin_name(s + 1), styles[s]) == 0, "names", styles[s]);
        require(rmgui_showcase_select_skin(styles[s]) == 0, styles[s], "selection failed");
        {
            size_t image, retained = 0;
            for (image = 0; image < g.assets.image_count; ++image) {
                const rmgui_skin_image_t *asset = &g.assets.images[image];
                int builtin;
                for (builtin = 1; builtin < rmgui_showcase_skin_count(); ++builtin)
                    if (strcmp(asset->name, rmgui_showcase_skin_name(builtin)) == 0) ++retained;
                if (strcmp(asset->name, styles[s]) == 0)
                    printf("ATLAS style=%s width=%d height=%d rgba-bytes=%zu\n", styles[s],
                           asset->sheet->width, asset->sheet->height,
                           (size_t)asset->sheet->width * (size_t)asset->sheet->height * 4);
            }
            require(retained == 1, styles[s], "ordinary style switch retained other builtin atlases");
            require(rmgui_showcase_export() == 0 && rmgui_showcase_export_ok(),
                    styles[s], "resource evidence export failed roundtrip");
            printf("EXPORT style=%s measured-bytes=%zu\n", styles[s], strlen(rmgui_showcase_export_text()));
        }
        tuple_inventory(styles[s]);
        declaration_art(styles[s]);
        selected_interactions(styles[s], out);
        if (strcmp(styles[s], "lion") == 0) {
            segment_and_grain_structure();
            lion_window_material();
            capsule_proportions(out);
            lion_selected_glass();
        }
        if (strcmp(styles[s], "lion") == 0 || strcmp(styles[s], "experience") == 0)
            scrollbar_structure(styles[s]);
        caption_contract(styles[s], &face);
        if (strcmp(styles[s], "experience") == 0) experience_title_contract(&face);
        declaration_semantics(styles[s], &face);
        for (scheme = 0; scheme < 2; ++scheme) {
            rmgui_fb_t *sheet = &sheets[scheme][s];
            require(rmgui_showcase_select_scheme(structure_schemes[scheme]) == 0,
                    "structural-scheme", "scheme selection failed");
            if (rmgui_fb_alloc(sheet, CW * CELLS, CH) != 0) return 1;
            rmgui_fb_clear(sheet, g.style.colors.background);
            require(rmgui_style_resolve_with_skins(&g.style, &g.assets.binding, RMGUI_STYLE_CLASS_BUTTON,
                    0, 16, 100, &rs) == 0, styles[s], "resolve failed");
            for (c = 0; c < CELLS; ++c) {
                rmgui_rect_t r = {CW * c + 2, 2, CW - 4, CH - 4};
                if (targets[c] == RMGUI_SKIN_TARGET_CHOICE || parts[c] == RMGUI_SKIN_PART_CLOSE ||
                    parts[c] == RMGUI_SKIN_PART_DECREMENT) { r.w = 28; r.h = 28; }
                if (targets[c] == RMGUI_SKIN_TARGET_SLIDER) r.w = 20;
                require(rmgui_skin_paint(sheet, &rs, (rmgui_skin_target_t)targets[c],
                        (rmgui_skin_part_t)parts[c], 0, r, r, 0, 0) == 1, styles[s], primitive_names[c]);
                if (parts[c] == RMGUI_SKIN_PART_DECREMENT)
                    require(rmgui_skin_paint(sheet, &rs, RMGUI_SKIN_TARGET_SCROLLBAR,
                            RMGUI_SKIN_PART_ARROW_UP, 0, r, r, 0, 0) == 1,
                            styles[s], "scrollbar-arrow direction glyph");
            }
            rmgui_fb_blit(&contact, sheet, 0, (scheme * STYLES + s) * CH);
        }
        contrast(styles[s], &face);
        client_background_contract(styles[s], &face);
    }
    for (scheme = 0; scheme < 2; ++scheme)
        for (a = 0; a < STYLES; ++a)
            for (b = a + 1; b < STYLES; ++b) {
                int x, y, different = 0, total = CW * CELLS * CH;
                for (y = 0; y < CH; ++y)
                    for (x = 0; x < CW * CELLS; ++x)
                        if (edge(&sheets[scheme][a], x, y) != edge(&sheets[scheme][b], x, y))
                            ++different;
                printf("STRUCTURE scheme=%s left=%s right=%s disagreement=%d total=%d threshold=3%%\n",
                       structure_schemes[scheme], styles[a], styles[b], different, total);
                require(different * 100 >= total * 3, "grayscale-edge-map", "style pair below3% structural disagreement");
                if (different < minimum) {
                    minimum = different; min_a = a; min_b = b; min_scheme = scheme;
                }
            }
    printf("STRUCTURE_MINIMUM scheme=%s left=%s right=%s disagreement=%d total=%d threshold=3%%\n",
           structure_schemes[min_scheme], styles[min_a], styles[min_b], minimum, CW * CELLS * CH);
    require(snprintf(path, sizeof path, "%s/primitive-contact-4x.ppm", out) < (int)sizeof path,
            "contact", "path too long");
    require(ppm(path, &contact, 4) == 0, "contact", "PPM write failed");
    for (scheme = 0; scheme < 2; ++scheme)
        for (s = 0; s < STYLES; ++s) rmgui_fb_free(&sheets[scheme][s]);
    rmgui_fb_free(&contact); rmgui_fb_free(&face);
    rmgui_showcase_shutdown();
    return errors != 0;
}

static int raw(const char *path, rmgui_fb_t *fb)
{
    FILE *f = fopen(path, "rb");
    size_t bytes = (size_t)WIDTH * HEIGHT * 4;
    int failed;
    if (f == NULL || rmgui_fb_alloc(fb, WIDTH, HEIGHT) != 0) { if (f != NULL) fclose(f); return -1; }
    failed = fread(fb->pixels, 1, bytes, f) != bytes || fgetc(f) != EOF;
    if (fclose(f) != 0) failed = 1;
    return failed ? -1 : 0;
}
static int inside(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x - r.x < r.w && y - r.y < r.h;
}
static int query_occludes(const paint_query_t *q, int x, int y)
{
    if (!q->sheet || !inside(q->rect, x, y) || inside(q->hole, x, y)) return 0;
    /* Sparse glyph layers are not opaque face rectangles. Border samples
     * remain eligible; the exact glyph lookup is asserted independently. */
    if ((q->target == RMGUI_SKIN_TARGET_WINDOW &&
         q->part >= RMGUI_SKIN_PART_CLOSE_GLYPH && q->part <= RMGUI_SKIN_PART_RESTORE_GLYPH) ||
        (q->target == RMGUI_SKIN_TARGET_SCROLLBAR &&
         q->part >= RMGUI_SKIN_PART_ARROW_UP && q->part <= RMGUI_SKIN_PART_ARROW_RIGHT)) return 0;
    return 1;
}
static int settings_view(int open);
static int about_receipt(const char *path, char scheme[64], int *open)
{
    FILE *f = fopen(path, "r");
    static char line[4096];
    int summary = 0, style = 0, settings = 0, failed;
    if (f == NULL) return -1;
    while (fgets(line, sizeof line, f) != NULL) {
        const char *p;
        if (strstr(line, "rmgui-showcase: target=") == line)
            summary += strstr(line, " page=22 ") != NULL;
        if (strstr(line, "rmgui-showcase: STYLE ") == line) {
            p = strstr(line, " scheme=");
            style += p != NULL && sscanf(p + 8, "%63s", scheme) == 1 && strstr(line, " skin=") == NULL;
        }
        if (strstr(line, "rmgui-showcase: SETTINGS ") == line) {
            p = strstr(line, " open=");
            settings += p != NULL && sscanf(p + 6, "%d", open) == 1;
        }
    }
    failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    return !failed && summary == 1 && style == 1 && settings == 1 ? 0 : -1;
}
static int baseline(const char *before, const char *after, const char *old_receipt, const char *new_receipt)
{
    rmgui_fb_t old = {0}, now = {0};
    static const char *const fields[] = {
        "RMGUI_SKIN_PART_COUNT", "RMGUI_STYLE_DEFAULT_MAX_BYTES"
    };
    static const char *const current[] = {"31", "262144"};
    const rmgui_layout_snapshot_t *snapshot;
    rmgui_rect_t a[2] = {{0}};
    char old_scheme[64] = "", new_scheme[64] = "";
    int old_open = -1, new_open = -1;
    int x, y, changed = 0, outside = 0, row;
    size_t node;
    require(about_receipt(old_receipt, old_scheme, &old_open) == 0 &&
            about_receipt(new_receipt, new_scheme, &new_open) == 0 &&
            strcmp(old_scheme, new_scheme) == 0 && old_open == new_open,
            "none-baseline", "receipts do not identify matching ABOUT/none scenes");
    if (errors || rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
    require(rmgui_showcase_select_page(22) == 0 && rmgui_showcase_select_scheme(new_scheme) == 0 &&
            rmgui_showcase_select_skin("none") == 0 && rmgui_showcase_frame() == 0 &&
            settings_view(new_open) == 0, "none-baseline", "ABOUT reconstruction failed");
    snapshot = rmgui_layout_snapshot(&g.kernel);
    for (row = 0; row < 2; ++row) {
        char expected[96];
        int found = 0;
        (void)snprintf(expected, sizeof expected, "%s = %s", fields[row], current[row]);
        for (node = 0; node < snapshot->node_count; ++node) {
            rmgui_layout_node_t declared = node_declared(node);
            if (declared.text != NULL && strcmp(declared.text, expected) == 0) {
                a[row] = snapshot->nodes[node].rect;
                ++found;
            }
        }
        require(found == 1, "none-baseline", "authorized ABOUT metadata row/value is not unique");
    }
    if (errors || raw(before, &old) != 0 || raw(after, &now) != 0) return 1;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x)
            if (memcmp(pixel(&old, x, y), pixel(&now, x, y), 4) != 0) {
                int authorized = 0;
                for (row = 0; row < 2; ++row)
                    if (inside(a[row], x, y)) authorized = 1;
                if (authorized) ++changed; else ++outside;
            }
    require(outside == 0, "none-baseline", "pixels outside three authorized ABOUT metadata rows changed");
    printf("NONE_BASELINE authorized=ABOUT-part-count,entry-capacity,style-bytes changed=%d outside=%d\n",
           changed, outside);
    rmgui_fb_free(&old); rmgui_fb_free(&now);
    rmgui_showcase_shutdown();
    return errors != 0;
}
static int click(const char *name)
{
    int i, x = 0, y = 0;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        char found[128];
        const char *center = strstr(line, "center=");
        if (sscanf(line, "hotspot=%127s", found) == 1 && strcmp(found, name) == 0 &&
            center != NULL && sscanf(center + 7, "%d,%d", &x, &y) == 2) {
            rmgui_showcase_pointer_move(x, y);
            if (rmgui_showcase_frame() != 0) return -1;
            rmgui_showcase_pointer_button(x, y, 1);
            rmgui_showcase_pointer_button(x, y, 0);
            return rmgui_showcase_frame();
        }
    }
    return -1;
}
static int settings_view(int open)
{
    if (settings_is_shown() && !settings_is_open() && click("settings") != 0) return -1;
    if (settings_is_open() != open && click("settings") != 0) return -1;
    if (open && click("interface-tab") != 0) return -1;
    return settings_is_open() == open && settings_is_shown() == open ? 0 : -1;
}
static int scene_count(int page) { return page == 12 ? 5 : page == 0 || page == 1 ? 3 : 2; }
static int scene_settings(int page, int scene) { return scene == 1 || (page == 0 && scene == 2); }
static const char *scene_name(int page, int scene)
{
    if (scene == 0) return "closed";
    if (scene == 1) return "settings";
    if (page == 0) return "settings-skin-popup";
    if (page == 1) return "dropdown-popup";
    return scene == 2 ? "overlay-popup" : scene == 3 ? "overlay-modal" : "overlay-tooltip";
}
static int overlay_node(rmgui_layout_overlay_mode_t mode)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    for (i = 0; i < snapshot->overlay_count; ++i)
        if (snapshot->overlay_layers[i].mode == mode) return snapshot->overlay_layers[i].node;
    return -1;
}
static int hover(const char *name)
{
    int i;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *center = strstr(line, "center=");
        char found[128];
        int x, y;
        if (sscanf(line, "hotspot=%127s", found) == 1 && strcmp(found, name) == 0 &&
            center != NULL && sscanf(center + 7, "%d,%d", &x, &y) == 2) {
            rmgui_showcase_pointer_move(x, y);
            return rmgui_showcase_frame();
        }
    }
    return -1;
}
static int scene_apply(int page, int scene)
{
    if (scene < 2) return 0;
    if (page == 0) return g.choice_dropdown[CHOICE_SKIN].open ? 0 : click("skin");
    if (page == 1) return g.dropdown.open ? 0 : click("live-specimen");
    if (scene == 2)
        return overlay_node(RMGUI_LAYOUT_OVERLAY_MODE_POPUP) >= 0 ? 0 : click("place");
    if (scene == 3)
        return overlay_node(RMGUI_LAYOUT_OVERLAY_MODE_MODAL) >= 0 ? 0 : click("modal-open");
    /* This page's tooltip is driven immediately by POINTER_ENTER, not a timer. */
    return hover("tooltip-anchor");
}
static int queried_rect(unsigned target, unsigned part, rmgui_rect_t rect)
{
    size_t i;
    int x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
    for (i = 0; i < query_count; ++i)
        if (queries[i].sheet && queries[i].target == target && queries[i].part == part &&
            inside(queries[i].rect, x, y)) return 1;
    return 0;
}
static void scene_assert(int page, int scene)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int count = 0, matched = 0, i;
    if (page == 7 && scene == 0) {
        require(g.live_specimen >= 0, "context-menu", "live specimen missing");
        if (g.live_specimen >= 0)
            require(queried_rect(RMGUI_SKIN_TARGET_CONTEXT_MENU, RMGUI_SKIN_PART_FACE,
                                g.specimens[g.live_specimen].rect), "context-menu", "live menu face was not consulted");
    }
    if (scene < 2) return;
    if (page == 0) {
        require(g.choice_dropdown[CHOICE_SKIN].open, "settings-skin-popup", "Skin popup is closed");
        for (i = 0; (size_t)i < snapshot->node_count; ++i)
            if (g.roles[i].role == ROLE_CHOICE_OPTION && g.roles[i].cell == CHOICE_SKIN &&
                snapshot->nodes[i].visible) {
                ++count;
                matched += queried_rect(RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_PART_MENU_ITEM, snapshot->nodes[i].rect);
            }
        require(count == rmgui_showcase_skin_count() && matched == count,
                "settings-skin-popup", "named option faces were not painted");
    } else if (page == 1) {
        require(g.dropdown.open, "dropdown-popup", "live dropdown popup is closed");
        for (i = 0; i < g.specimen_count; ++i)
            if (g.specimen_meta[i].purpose == SPEC_OPTION) {
                ++count;
                matched += queried_rect(RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_PART_MENU_ITEM, g.specimens[i].rect);
            }
        require(count > 0 && matched == count, "dropdown-popup", "live option rows were not painted");
    } else {
        int node = overlay_node(scene == 2 ? RMGUI_LAYOUT_OVERLAY_MODE_POPUP :
                                scene == 3 ? RMGUI_LAYOUT_OVERLAY_MODE_MODAL : RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP);
        require(node >= 0, scene_name(page, scene), "conditional overlay layer missing");
        count = 1;
        if (node >= 0) matched = queried_rect(scene == 3 ? RMGUI_SKIN_TARGET_BACKDROP : RMGUI_SKIN_TARGET_PANEL,
                    RMGUI_SKIN_PART_FACE, snapshot->nodes[node].rect);
        require(matched == count, scene_name(page, scene), "named overlay chrome was not consulted");
    }
    printf("CONDITIONAL name=%s expected-elements=%d queried-elements=%d\n", scene_name(page, scene), count, matched);
}
static int same_rect(rmgui_rect_t a, rmgui_rect_t b);

static int role_scene_surface(int page, int scene, const paint_query_t *q)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t node;
    if (page == 12) {
        int overlay;
        if (scene == 3) {
            /* The overlay page's named modal-dialog is cell 13. */
            return rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, 13), &node) == 0 &&
                   same_rect(q->dst, snapshot->nodes[node].rect);
        }
        overlay = overlay_node(scene == 2 ? RMGUI_LAYOUT_OVERLAY_MODE_POPUP :
                                            RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP);
        return overlay >= 0 && same_rect(q->dst, snapshot->nodes[overlay].rect);
    }
    if (page == 7)
        return g.live_specimen >= 0 &&
               same_rect(q->dst, g.specimens[g.live_specimen].rect);
    if (page == 1) {
        int specimen;
        for (specimen = 0; specimen < g.specimen_count; ++specimen)
            if (g.specimen_meta[specimen].purpose == SPEC_OPTION &&
                same_rect(q->dst, g.specimens[specimen].rect)) return 1;
        return 0;
    }
    for (node = 0; node < snapshot->node_count; ++node) {
        rmgui_rect_t r = snapshot->nodes[node].rect;
        if (scene == 2 && g.roles[node].role == ROLE_CHOICE_OPTION &&
            g.roles[node].cell == CHOICE_SKIN && same_rect(q->dst, r)) return 1;
        if (scene == 1 && g.roles[node].role == ROLE_SETTINGS &&
            q->target == RMGUI_SKIN_TARGET_WINDOW && same_rect(q->dst, r)) return 1;
    }
    return 0;
}

static int surface_scene_roles(void)
{
    static const struct { int page, scene; } scenes[] = {
        {0, 1}, {0, 2}, {1, 2}, {7, 0}, {12, 2}, {12, 3}, {12, 4}
    };
    int skin;
    size_t scheme, scene;
    for (skin = -1; skin < STYLES; ++skin)
        for (scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme)
            for (scene = 0; scene < sizeof scenes / sizeof scenes[0]; ++scene) {
                const char *name = skin < 0 ? "none" : styles[skin];
                const char *scheme_name = rmgui_style_scheme_name((rmgui_style_scheme_t)scheme);
                const rmgui_fb_t *fb;
                size_t query;
                int sampled = 0;
                char gate[160];
                (void)snprintf(gate, sizeof gate, "%s/%s/%s", name, scheme_name,
                    scenes[scene].page == 7 ? "context-menu" :
                    scene_name(scenes[scene].page, scenes[scene].scene));
                if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
                require(rmgui_showcase_select_page(scenes[scene].page) == 0 &&
                        rmgui_showcase_select_skin(name) == 0 &&
                        rmgui_showcase_select_scheme(scheme_name) == 0 &&
                        rmgui_showcase_frame() == 0 &&
                        settings_view(scene_settings(scenes[scene].page, scenes[scene].scene)) == 0 &&
                        scene_apply(scenes[scene].page, scenes[scene].scene) == 0,
                        gate, "role scene setup failed");
                query_count = 0; recording = 1;
                require(rmgui_showcase_repaint() == 0, gate, "role scene repaint failed");
                recording = 0;
                fb = rmgui_showcase_framebuffer();
                for (query = 0; query < query_count; ++query) {
                    const paint_query_t *q = &queries[query];
                    const uint8_t *p;
                    int settings = scenes[scene].page == 0 && scenes[scene].scene == 1 &&
                        q->target == RMGUI_SKIN_TARGET_WINDOW;
                    int x = q->dst.x + (settings ? 8 : 6), y = q->dst.y + q->dst.h / 2;
                    /* Popup rows paint a skin's menu-item face where it has one. */
                    int menu = q->target == RMGUI_SKIN_TARGET_LIST_ROW &&
                        q->part == RMGUI_SKIN_PART_MENU_ITEM && q->painted;
                    if (!q->sheet || (q->part != RMGUI_SKIN_PART_FACE && !menu) ||
                        (!settings && (q->states != 0 ||
                         (q->target != RMGUI_SKIN_TARGET_PANEL &&
                          q->target != RMGUI_SKIN_TARGET_CONTEXT_MENU &&
                          q->target != RMGUI_SKIN_TARGET_LIST_ROW))) ||
                        q->dst.w < 20 || q->dst.h < 16 ||
                        !inside(q->rect, x, y) ||
                        !role_scene_surface(scenes[scene].page, scenes[scene].scene, q)) continue;
                    p = pixel(fb, x, y);
                    require(p[0] == g.style.colors.background.r &&
                            p[1] == g.style.colors.background.g &&
                            p[2] == g.style.colors.background.b && p[3] == 255,
                            gate, "actual scene surface interior is not BACKGROUND");
                    ++sampled;
                }
                require(sampled > 0, gate, "role scene painted no content surfaces");
                printf("ROLE-SCENE name=%s samples=%d\n", gate, sampled);
                rmgui_showcase_shutdown();
            }
    return errors != 0;
}

static void crop_primitives(rmgui_fb_t *contact, const rmgui_fb_t *source,
                            unsigned seen[STYLES + 1][CELLS], int row)
{
    int c;
    size_t i;
    for (c = 0; c < CELLS; ++c) {
        if (seen[row][c]) continue;
        for (i = 0; i < query_count; ++i) {
            paint_query_t q = queries[i];
            int x, y, w, h;
            if (!q.sheet || q.target != targets[c] || q.part != parts[c] ||
                q.rect.w < 4 || q.rect.h < 4) continue;
            w = q.rect.w < CW ? q.rect.w : CW;
            h = q.rect.h < CH ? q.rect.h : CH;
            for (y = 0; y < h; ++y)
                for (x = 0; x < w; ++x)
                    memcpy(contact->pixels + ((size_t)(row * CH + y) * (size_t)contact->width +
                           (size_t)(c * CW + x)) * 4, pixel(source, q.rect.x + x, q.rect.y + y), 4);
            printf("CROP row=%d style=%s column=%d primitive=%s rect=%d,%d,%d,%d\n",
                   row, row ? styles[row - 1] : "none", c, primitive_names[c],
                   q.rect.x, q.rect.y, w, h);
            seen[row][c] = 1;
            break;
        }
    }
}
static int arrow_contact(rmgui_fb_t *contact, unsigned seen[STYLES + 1][CELLS])
{
    static rmgui_style_snapshot_t style;
    int row;
    for (row = 0; row <= STYLES; ++row) {
        rmgui_fb_t probe = {0};
        rmgui_scroll_t scroll = {0};
        rmgui_style_resolved_t rs;
        rmgui_rect_t all = {0, 0, 32, 96}, arrow;
        const char *name = row ? styles[row - 1] : "none";
        size_t i;
        int x, y, glyph = 0;
        if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 || rmgui_fb_alloc(&probe, all.w, all.h) != 0) return -1;
        require(rmgui_showcase_select_skin(name) == 0, "scrollbar-arrow-probe", "style selection failed");
        style = g.style;
        style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
        scroll.style = &style; scroll.scale_percent = 100;
        scroll.axes = RMGUI_SCROLL_AXES_Y; scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
        rmgui_scroll_layout(&scroll, 1, 500, all);
        require(rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_Y, 50),
                "scrollbar-arrow-probe", "probe did not move away from endpoints");
        require(rmgui_style_resolve_with_skins(&style, row ? &g.assets.binding : NULL,
                    RMGUI_STYLE_CLASS_SCROLLBAR, 0, 16, 100, &rs) == 0,
                "scrollbar-arrow-probe", "resolve failed");
        rmgui_fb_clear(&probe, style.colors.background);
        query_count = 0; recording = 1;
        rmgui_scroll_paint_styled(&probe, &scroll, all, &rs);
        recording = 0;
        for (i = 0; i < query_count; ++i)
            if (queries[i].part == RMGUI_SKIN_PART_ARROW_UP && queries[i].painted == 1) glyph = 1;
        require(!row || glyph, "scrollbar-arrow-probe", "real styled scrollbar did not paint the direction glyph");
        arrow = scroll.vertical.decrement;
        require(arrow.w > 0 && arrow.h > 0 && arrow.w <= CW && arrow.h <= CH,
                "scrollbar-arrow-probe", "decrement arrow has no crop geometry");
        if (arrow.w > 0 && arrow.h > 0 && arrow.w <= CW && arrow.h <= CH) {
            for (y = 0; y < arrow.h; ++y)
                for (x = 0; x < arrow.w; ++x)
                    memcpy(contact->pixels + ((size_t)(row * CH + y) * (size_t)contact->width +
                           (size_t)(4 * CW + x)) * 4, pixel(&probe, arrow.x + x, arrow.y + y), 4);
            seen[row][4] = 1;
        }
        printf("PROBE name=scrollbar-arrow style=%s painter=rmgui_scroll_paint_styled layout=both offset=50 rect=%d,%d,%d,%d\n",
               name, arrow.x, arrow.y, arrow.w, arrow.h);
        rmgui_fb_free(&probe); rmgui_showcase_shutdown();
    }
    return errors ? -1 : 0;
}
static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static int owned_perimeter(size_t current, size_t owners[4])
{
    const paint_query_t *q = &queries[current];
    rmgui_rect_t d = q->dst;
    rmgui_rect_t edges[4] = {
        {d.x, d.y, d.w, 1}, {d.x, d.y + d.h - 1, d.w, 1},
        {d.x, d.y, 1, d.h}, {d.x + d.w - 1, d.y, 1, d.h}
    };
    int edge;
    if (q->target != RMGUI_SKIN_TARGET_PANEL || q->part != RMGUI_SKIN_PART_FACE ||
        !same_rect(q->rect, d) || d.w <= 1 || d.h <= 1) return 0;
    for (edge = 0; edge < 4; ++edge) {
        size_t i;
        for (i = current + 1; i < query_count; ++i) {
            const paint_query_t *next = &queries[i];
            if (next->sheet && next->target == q->target && next->part == q->part &&
                next->states == q->states && same_rect(next->dst, d) && same_rect(next->rect, edges[edge])) break;
        }
        if (i == query_count) return 0;
        owners[edge] = i;
    }
    return 1;
}
/* Extension-class painting (the Widgets, Models and Controls pages) hands the
 * library painters a style that carries no skin binding. Such a style is
 * unskinned by contract, the skin entry points return 0 for it without
 * painting, and the painter draws its own fill and border; there is no
 * declaration to find. Skin-bound styles on those pages are still audited. */
static int unbound_extension_style(int page, const paint_query_t *q)
{
    const char *label = page_label_of(page);
    return q->resolved.skin == NULL && !q->painted &&
        (strcmp(label, "Widgets") == 0 || strcmp(label, "Models") == 0 ||
         strcmp(label, "Controls") == 0);
}
static int optional_horizontal_fallback(size_t index)
{
    const paint_query_t *q = &queries[index];
    unsigned fallback;
    size_t i;
    if (g.skin == SK_LION || g.skin == SK_EXPERIENCE || q->painted ||
        q->target != RMGUI_SKIN_TARGET_SCROLLBAR) return 0;
    if (q->part == RMGUI_SKIN_PART_THUMB_HORIZONTAL) fallback = RMGUI_SKIN_PART_THUMB;
    else if (q->part == RMGUI_SKIN_PART_TRACK_HORIZONTAL) fallback = RMGUI_SKIN_PART_TRACK;
    else return 0;
    for (i = index + 1; i < query_count; ++i)
        if (queries[i].target == q->target && queries[i].part == fallback &&
            queries[i].painted && queries[i].states == q->states &&
            same_rect(queries[i].dst, q->dst)) return 1;
    return 0;
}

static int coverage(const char *out)
{
    rmgui_fb_t contact = {0};
    unsigned seen[STYLES + 1][CELLS] = {{0}};
    unsigned visible_body[STYLES][4] = {{0}}, visible_caption[STYLES][4] = {{0}};
    unsigned exposed[STYLES][4] = {{0}};
    char contact_path[1024];
    int s, scheme, page, view, c;
    if (rmgui_fb_alloc(&contact, CW * CELLS, CH * (STYLES + 1)) != 0) return 1;
    if (arrow_contact(&contact, seen) != 0) { rmgui_fb_free(&contact); return 1; }
    for (s = 0; s < STYLES; ++s)
        for (scheme = 0; scheme < 4; ++scheme)
            for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page)
                for (view = 0; view < scene_count(page); ++view) {
                    rmgui_fb_t plain = {0}, styled = {0}, reference = {0};
                    static rmgui_rect_t texts[1024];
                    char path[1024], name[256];
                    int nt = 0, t;
                    size_t i;
                    rmgui_rect_t settings_rect = {0};
                    size_t settings_first = (size_t)-1;
                    const char *mode = scene_name(page, view);
                    if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
                    require(rmgui_showcase_select_page(page) == 0 &&
                            rmgui_showcase_select_scheme(schemes[scheme]) == 0 &&
                            rmgui_showcase_select_skin("none") == 0 &&
                            rmgui_showcase_frame() == 0, "coverage", "scene setup failed");
                    require(settings_view(scene_settings(page, view)) == 0, "coverage", "requested Settings visibility was not established");
                    rmgui_showcase_pointer_leave();
                    (void)rmgui_showcase_advance(2000);
                    require(rmgui_showcase_frame() == 0, "coverage", "settled frame failed");
                    require(scene_apply(page, view) == 0, mode, "conditional scene did not open");
                    query_count = 0; recording = 1;
                    require(rmgui_showcase_repaint() == 0, "coverage", "none repaint failed");
                    recording = 0;
                    if (scheme == 0) crop_primitives(&contact, rmgui_showcase_framebuffer(), seen, 0);
                    if (rmgui_fb_alloc(&plain, WIDTH, HEIGHT) != 0 ||
                        rmgui_fb_alloc(&styled, WIDTH, HEIGHT) != 0) return 1;
                    memcpy(plain.pixels, rmgui_showcase_pixels(), (size_t)WIDTH * HEIGHT * 4);
                    require(rmgui_showcase_select_skin(styles[s]) == 0 &&
                            rmgui_showcase_select_scheme(schemes[scheme]) == 0 &&
                            rmgui_showcase_frame() == 0, "coverage", "style selection failed");
                    require(scene_apply(page, view) == 0, mode, "style switch lost conditional scene");
                    query_count = 0;
                    recording = 1;
                    require(rmgui_showcase_repaint() == 0, "coverage", "whole repaint failed");
                    recording = 0;
                    require(query_count > 0, "coverage", "page has no intercepted paint queries");
                    scene_assert(page, view);
                    {
                        const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
                        size_t node;
                        for (node = 0; node < snapshot->node_count && nt < 1024; ++node) {
                            rmgui_layout_node_t declared = node_declared(node);
                            if (declared.kind == RMGUI_LAYOUT_NODE_KIND_TEXT && declared.text != NULL &&
                                snapshot->nodes[node].visible) texts[nt++] = snapshot->nodes[node].rect;
                            if (g.roles[node].role == ROLE_SETTINGS && snapshot->nodes[node].visible)
                                settings_rect = snapshot->nodes[node].rect;
                        }
                        for (node = 0; node < query_count; ++node)
                            if (queries[node].target == RMGUI_SKIN_TARGET_WINDOW &&
                                queries[node].part == RMGUI_SKIN_PART_FACE &&
                                same_rect(queries[node].dst, settings_rect)) { settings_first = node; break; }
                    }
                    memcpy(styled.pixels, rmgui_showcase_pixels(), (size_t)WIDTH * HEIGHT * 4);
                    if (scheme == 0) crop_primitives(&contact, &styled, seen, s + 1);
                    if (rmgui_fb_alloc(&reference, WIDTH, HEIGHT) != 0) return 1;
                    for (i = 0; i < query_count; ++i) {
                        paint_query_t q = queries[i];
                        int x, y, samples = 0, changed = 0, opaque = 0, matched = 0;
                        size_t owners[4];
                        (void)snprintf(name, sizeof name, "%s/%s/page%d/%s/%s/%s/instance%zu",
                                       styles[s], schemes[scheme], page, mode, target_names[q.target], part_names[q.part], i);
                        if (optional_horizontal_fallback(i)) {
                            printf("FALLBACK name=%s optional-horizontal=vertical-declaration\n", name);
                            continue;
                        }
                        if (unbound_extension_style(page, &q)) {
                            printf("EXTENSION name=%s unbound-style=unskinned-by-contract\n", name);
                            continue;
                        }
                        if (!q.painted && (q.part == RMGUI_SKIN_PART_CHECK_MARK || q.part == RMGUI_SKIN_PART_RADIO_MARK)) {
                            printf("FALLBACK name=%s optional-mark=procedural\n", name);
                            continue;
                        }
                        if (!q.painted && q.part == RMGUI_SKIN_PART_MENU_ITEM) {
                            printf("FALLBACK name=%s optional-menu-item=list-row-face\n", name);
                            continue;
                        }
                        require(q.painted == 1, name, "consulted tuple has no declaration");
                        if (!q.sheet) {
                            printf("LAYER name=%s state=%u painted=%d changed=%d\n", name, q.states, q.painted, q.changed);
                            require(q.changed, name, "layer art changed no non-text pixels");
                            continue;
                        }
                        if (owned_perimeter(i, owners)) {
                            printf("OWNERSHIP name=%s chrome=perimeter child-instances=%zu,%zu,%zu,%zu\n",
                                   name, owners[0], owners[1], owners[2], owners[3]);
                            continue;
                        }
                        rmgui_fb_fill_rect(&reference, q.rect, (rmgui_color_t){0});
                        (void)__real_rmgui_skin_paint(&reference, &q.resolved,
                            (rmgui_skin_target_t)q.target, (rmgui_skin_part_t)q.part,
                            q.states, q.dst, q.rect, q.origin_x, q.origin_y);
                        for (y = q.rect.y; y < q.rect.y + q.rect.h; ++y)
                            for (x = q.rect.x; x < q.rect.x + q.rect.w; ++x) {
                                size_t j;
                                int masked = 0;
                                if (i < settings_first && inside(settings_rect, x, y)) masked = 1;
                                if (x - q.rect.x >= 4 && x < q.rect.x + q.rect.w - 4 &&
                                    y - q.rect.y >= 3 && y < q.rect.y + q.rect.h - 3 &&
                                    !(q.target == RMGUI_SKIN_TARGET_WINDOW && q.part == RMGUI_SKIN_PART_BODY &&
                                      (x - q.rect.x) % 4 == 0 && (y - q.rect.y) % 4 == 0)) continue;
                                for (t = 0; t < nt; ++t)
                                    if (inside(texts[t], x, y)) { masked = 1; break; }
                                for (j = i + 1; !masked && j < query_count; ++j)
                                    if (query_occludes(&queries[j], x, y)) masked = 1;
                                if (masked) continue;
                                ++samples;
                                if (memcmp(pixel(&plain, x, y), pixel(&styled, x, y), 3) != 0) ++changed;
                                if (pixel(&reference, x, y)[3] == 255) {
                                    ++opaque;
                                    matched += memcmp(pixel(&reference, x, y), pixel(&styled, x, y), 4) == 0;
                                }
                            }
                        printf("ELEMENT name=%s state=%u rect=%d,%d,%d,%d nontext=%d changed=%d\n",
                               name, q.states, q.rect.x, q.rect.y, q.rect.w, q.rect.h, samples, changed);
                        if (strcmp(styles[s], "lion") == 0 && q.target == RMGUI_SKIN_TARGET_TAB &&
                            q.part == RMGUI_SKIN_PART_TRACK)
                            require(samples == 0, name, "segmented strip exposes its track between segments");
                        if ((changed > 0 || matched > 0) && q.target == RMGUI_SKIN_TARGET_WINDOW) {
                            if (q.part == RMGUI_SKIN_PART_BODY) ++visible_body[s][scheme];
                            if (q.part >= RMGUI_SKIN_PART_CLOSE && q.part <= RMGUI_SKIN_PART_RESTORE)
                                ++visible_caption[s][scheme];
                        }
                        if (changed > 0 || matched > 0) {
                            if ((q.target == RMGUI_SKIN_TARGET_WINDOW &&
                                 (q.part == RMGUI_SKIN_PART_TOOLBAR || q.part == RMGUI_SKIN_PART_STATUS)) ||
                                (q.target == RMGUI_SKIN_TARGET_TAB &&
                                 (q.part == RMGUI_SKIN_PART_TRACK || q.part == RMGUI_SKIN_PART_FILL ||
                                  q.part == RMGUI_SKIN_PART_TAB_SEGMENT_FIRST || q.part == RMGUI_SKIN_PART_TAB_SEGMENT_LAST)) ||
                                (q.target == RMGUI_SKIN_TARGET_SCROLLBAR &&
                                 (q.part == RMGUI_SKIN_PART_THUMB_HORIZONTAL || q.part == RMGUI_SKIN_PART_TRACK_HORIZONTAL)))
                                exposed[s][scheme] |= 1u << q.part;
                        }
                        /* A later painted rectangle can fully occlude a part.
                         * Its lookup remains required; only visible chrome is compared. */
                        if (samples > 0 && !changed && opaque > 0)
                            require(matched > 0, name, "no exposed opaque declaration pixel matches final content");
                    }
                    if (out != NULL) {
                        require(snprintf(path, sizeof path, "%s/%s-%s-p%d-%s.ppm", out, styles[s], schemes[scheme], page, mode) < (int)sizeof path,
                                "coverage", "path too long");
                        require(ppm(path, &styled, 1) == 0, "coverage", "screenshot write failed");
                    }
                    rmgui_fb_free(&plain); rmgui_fb_free(&styled); rmgui_fb_free(&reference);
                    rmgui_showcase_shutdown();
                }
    for (s = 0; s < STYLES; ++s)
        for (scheme = 0; scheme < 4; ++scheme) {
            if (strcmp(styles[s], "lion") == 0 || strcmp(styles[s], "experience") == 0) {
                unsigned required = (1u << RMGUI_SKIN_PART_TOOLBAR) | (1u << RMGUI_SKIN_PART_STATUS) |
                    (1u << RMGUI_SKIN_PART_THUMB_HORIZONTAL) | (1u << RMGUI_SKIN_PART_TRACK_HORIZONTAL);
                if (strcmp(styles[s], "lion") == 0)
                    required |= (1u << RMGUI_SKIN_PART_FILL) |
                        (1u << RMGUI_SKIN_PART_TAB_SEGMENT_FIRST) | (1u << RMGUI_SKIN_PART_TAB_SEGMENT_LAST);
                require((exposed[s][scheme] & required) == required, styles[s],
                        "toolbar/status/segments/horizontal art lacked exposed scene evidence");
            }
            require(visible_body[s][scheme] > 0 && visible_caption[s][scheme] > 0,
                    styles[s], "window BODY/caption chrome was never visibly sampled");
            printf("VISIBILITY style=%s scheme=%s body-elements=%u caption-elements=%u sampling=border-and-body-grid4\n",
                   styles[s], schemes[scheme], visible_body[s][scheme], visible_caption[s][scheme]);
        }
    for (s = 0; s <= STYLES; ++s)
        for (c = 0; c < CELLS; ++c)
            require(seen[s][c] != 0, "screenshot-contact", "named primitive crop was never painted");
    if (out != NULL) {
        require(snprintf(contact_path, sizeof contact_path, "%s/primitive-screenshots-4x.ppm", out) < (int)sizeof contact_path,
                "screenshot-contact", "path too long");
        require(ppm(contact_path, &contact, 4) == 0, "screenshot-contact", "4x contact sheet write failed");
    }
    rmgui_fb_free(&contact);
    return errors != 0;
}
static void inventory_emit(int page, int view, const char *interaction)
{
    size_t i;
    static const unsigned priority[] = {
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT
    };
    for (i = 0; i < query_count; ++i) {
        paint_query_t q = queries[i];
        unsigned state = q.states & RMGUI_STYLE_STATE_INACTIVE;
        size_t p;
        for (p = 0; p < sizeof priority / sizeof priority[0]; ++p)
            if (q.states & priority[p]) { state |= priority[p]; break; }
        printf("QUERY page=%d settings=%d interaction=%s target=%u part=%u target-name=%s part-name=%s states=%u normalized=%u rect=%d,%d,%d,%d sheet=%d\n",
               page, view, interaction, q.target, q.part, target_names[q.target], part_names[q.part], q.states, state,
               q.rect.x, q.rect.y, q.rect.w, q.rect.h, q.sheet);
    }
    query_count = 0;
}
static int inventory(void)
{
    int page, view;
    for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page)
        for (view = 0; view < scene_count(page); ++view) {
            static const char *const names[] = {"live-specimen", "disabled-toggle", "skin", "scheme", "font"};
            size_t n;
            if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
            require(rmgui_showcase_select_page(page) == 0 &&
                    rmgui_showcase_select_skin("none") == 0 && rmgui_showcase_frame() == 0,
                    "inventory", "page setup failed");
            require(settings_view(scene_settings(page, view)) == 0, "inventory", "requested Settings visibility was not established");
            require(scene_apply(page, view) == 0, "inventory", "conditional scene did not open");
            recording = 1; query_count = 0;
            require(rmgui_showcase_repaint() == 0, "inventory", "normal repaint failed");
            inventory_emit(page, view, "normal");
            for (n = 0; n < sizeof names / sizeof names[0]; ++n) {
                int i;
                for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
                    const char *line = rmgui_showcase_hotspot_line(i);
                    const char *center = strstr(line, "center=");
                    char found[128];
                    int x, y;
                    if (sscanf(line, "hotspot=%127s", found) != 1 || strcmp(found, names[n]) != 0 ||
                        center == NULL || sscanf(center + 7, "%d,%d", &x, &y) != 2) continue;
                    rmgui_showcase_pointer_move(x, y);
                    require(rmgui_showcase_frame() == 0, "inventory", "hover frame failed");
                    inventory_emit(page, view, "hover");
                    rmgui_showcase_pointer_button(x, y, 1);
                    require(rmgui_showcase_frame() == 0, "inventory", "press frame failed");
                    inventory_emit(page, view, "pressed");
                    rmgui_showcase_pointer_button(x, y, 0);
                    require(rmgui_showcase_frame() == 0, "inventory", "release frame failed");
                    inventory_emit(page, view, names[n]);
                    rmgui_showcase_pointer_leave();
                    require(rmgui_showcase_frame() == 0, "inventory", "leave frame failed");
                    inventory_emit(page, view, "focused-selected");
                    break;
                }
            }
            recording = 0;
            rmgui_showcase_shutdown();
        }
    return errors != 0;
}
static int caption_glyph_at(int x, int y)
{
    size_t i;
    for (i = 0; i < query_count; ++i)
        if (queries[i].sheet && queries[i].target == RMGUI_SKIN_TARGET_WINDOW &&
            queries[i].part == RMGUI_SKIN_PART_CLOSE_GLYPH && inside(queries[i].rect, x, y)) return 1;
    return 0;
}
static int pairing(void)
{
    static const char *const global[] = {"lion", "experience", "lion", "experience"};
    static const char *const explicit[] = {"desk-legacy", "desk-legacy", "desk-experience", "desk-lion"};
    static const int hover_only[] = {1, 0, 0, 1};
    static const int pages[] = {6, 23};
    int p, c;
    for (p = 0; p < 2; ++p)
        for (c = 0; c < 4; ++c) {
            const char *close_name = p ? "desk-close-volume" : "desk-close-notes";
            const char *title_name = p ? "desk-title-volume" : "desk-title-notes";
            int i, x = -1, y = -1;
            char gate[192];
            (void)snprintf(gate, sizeof gate, "pairing/page%d/%s/%s", pages[p], global[c], explicit[c]);
            if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
            require(rmgui_showcase_select_page(6) == 0 &&
                    rmgui_showcase_select_skin(global[c]) == 0 && rmgui_showcase_frame() == 0 &&
                    settings_view(0) == 0 && click(explicit[c]) == 0 &&
                    rmgui_showcase_select_page(pages[p]) == 0 && rmgui_showcase_frame() == 0 &&
                    click(title_name) == 0, gate, "desktop pairing setup failed");
            /* Move focus off the desktop: keyboard focus legitimately reveals glyphs. */
            require(settings_view(1) == 0 && settings_view(0) == 0, "pairing", "host focus setup failed");
            rmgui_showcase_pointer_leave();
            (void)rmgui_showcase_advance(2000);
            require(rmgui_showcase_frame() == 0, "pairing", "rest frame failed");
            for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
                const char *line = rmgui_showcase_hotspot_line(i);
                const char *center = strstr(line, "center=");
                char name[128];
                if (sscanf(line, "hotspot=%127s", name) == 1 && strcmp(name, close_name) == 0 &&
                    center != NULL && sscanf(center + 7, "%d,%d", &x, &y) == 2) break;
            }
            require(x >= 0 && y >= 0, "pairing", "active close control hotspot missing");
            query_count = 0; recording = 1;
            require(rmgui_showcase_repaint() == 0, "pairing", "rest repaint failed");
            recording = 0;
            require(caption_glyph_at(x, y) == !(p ? c % 2 == 0 : hover_only[c]), gate,
                    "paired or explicitly selected caption glyph visibility is wrong at rest");
            rmgui_showcase_pointer_move(x, y);
            require(rmgui_showcase_frame() == 0, "pairing", "hover frame failed");
            query_count = 0; recording = 1;
            require(rmgui_showcase_repaint() == 0, "pairing", "hover repaint failed");
            recording = 0;
            require(caption_glyph_at(x, y), gate, "hovered caption glyph was not painted");
            printf("PAIRING page=%d global=%s explicit=%s hover-only=%d rest-and-hover=checked\n",
                   pages[p], global[c], explicit[c], p ? c % 2 == 0 : hover_only[c]);
            rmgui_showcase_shutdown();
        }
    return errors != 0;
}
static rmgui_color_t shell_glass_stop(const desktop_art_t *art,
                                     desktop_chrome_role_t role, unsigned weight)
{
    rmgui_color_t a = art->chrome[role], b = g.style.colors.text;
    if ((unsigned)b.r + b.g + b.b > (unsigned)g.style.colors.background.r +
        g.style.colors.background.g + g.style.colors.background.b) b = g.style.colors.background;
    return (rmgui_color_t){(uint8_t)(((256 - weight) * a.r + weight * b.r) / 256),
        (uint8_t)(((256 - weight) * a.g + weight * b.g) / 256),
        (uint8_t)(((256 - weight) * a.b + weight * b.b) / 256), a.a};
}

static int period_mesh_underlays(const char *skin, rmgui_rect_t desktop, rmgui_rect_t bar)
{
    const desktop_art_t *art = desktop_art_current();
    rmgui_fb_t expected = {0};
    rmgui_rect_t track = {0};
    rmgui_color_t socket_base;
    int i, clients = 0, globes = 0;
    if (!art || !art->wallpaper || rmgui_fb_alloc(&expected, WIDTH, HEIGHT) != 0) return -1;
    if (strcmp(skin, "experience") == 0) {
        socket_base = shell_glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 256);
        socket_base = (rmgui_color_t){
            (uint8_t)((224u * socket_base.r + 32u * g.style.colors.accent.r) / 256u),
            (uint8_t)((224u * socket_base.g + 32u * g.style.colors.accent.g) / 256u),
            (uint8_t)((224u * socket_base.b + 32u * g.style.colors.accent.b) / 256u), 255};
        rmgui_draw_vgrad_stop_t stops[] = {
            {0, shell_glass_stop(art, DESKTOP_CHROME_NAV_TOP, 112)},
            {bar.h / 2 - 1, shell_glass_stop(art, DESKTOP_CHROME_NAV_MIDDLE, 192)},
            {bar.h / 2, shell_glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)},
            {bar.h - 1, shell_glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)}
        };
        rmgui_fb_blit_filtered(&expected, art->wallpaper,
            (rmgui_rect_t){0, 0, art->wallpaper->width, art->wallpaper->height}, desktop, desktop);
        for (int y = 0; y < bar.h; ++y) {
            rmgui_color_t color = rmgui_draw_vgrad_color(stops, 4, y);
            color.a = (uint8_t)(176 + 48 * y / (bar.h - 1));
            rmgui_draw_fill_rect(&expected, (rmgui_rect_t){bar.x, bar.y + y, bar.w, 1}, color);
        }
    }
    if (strcmp(skin, "lion") == 0) {
        rmgui_style_resolved_t rs;
        rmgui_fb_clear(&expected, g.style.colors.background);
        for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
            const char *line = rmgui_showcase_desktop_line(i);
            const char *client = strstr(line, "client=");
            if (strncmp(line, "shell_window=4 ", 15) == 0 && client)
                (void)sscanf(client + 7, "%d,%d,%d,%d", &track.x, &track.y, &track.w, &track.h);
        }
        if (track.w > 0 && track.h > 0)
            require(resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0 &&
                    rmgui_skin_paint(&expected, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY,
                        0, track, track, track.x, track.y) == 1,
                    skin, "Track Info source material oracle failed");
    }
    for (i = 0; i < rmgui_showcase_mesh_item_count(); ++i) {
        rmgui_showcase_mesh_item_t item;
        int x, y, samples = 0, different = 0;
        require(rmgui_showcase_mesh_item(i, &item) == 0, skin, "missing shell insertion");
        if (item.icon) ++clients; else ++globes;
        if (strcmp(skin, "experience") == 0 && item.icon >= 3) {
            int height = bar.h - 2, skip = item.rect.y - bar.y - 1;
            rmgui_draw_vgrad_stop_t stops[] = {
                {-skip, shell_glass_stop(art, DESKTOP_CHROME_NAV_TOP, 144)},
                {height / 2 - 1 - skip, shell_glass_stop(art, DESKTOP_CHROME_NAV_MIDDLE, 192)},
                {height / 2 - skip, shell_glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)},
                {height - 1 - skip, shell_glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)}
            };
            rmgui_draw_vgrad(&expected, item.rect, stops, 4);
        }
        for (y = item.clip.y; y < item.clip.y + item.clip.h; ++y)
            for (x = item.clip.x; x < item.clip.x + item.clip.w; ++x) {
                const uint8_t *want = strcmp(skin, "experience") != 0 && item.icon &&
                    !(strcmp(skin, "lion") == 0 && item.icon == 1 && inside(track, x, y)) ?
                    (const uint8_t *)&g.style.colors.background : pixel(&expected, x, y);
                if (!item.icon && strcmp(skin, "experience") == 0) {
                    int dx = 2 * (x - item.rect.x) + 1 - item.rect.w;
                    int dy = 2 * (y - item.rect.y) + 1 - item.rect.h;
                    int inner = item.rect.w - 6 * g.scale_percent / 100;
                    int outer = item.rect.w + 6 * g.scale_percent / 100;
                    int distance = dx * dx + dy * dy;
                    const uint8_t *socket = pixel(item.underlay, x - item.rect.x, y - item.rect.y);
                    if (distance < inner * inner) {
                        ++samples;
                        different += memcmp(socket, &socket_base, 4) != 0;
                        continue;
                    }
                    if (distance <= outer * outer) continue;
                }
                ++samples;
                different += memcmp(pixel(item.underlay, x - item.rect.x, y - item.rect.y), want, 4) != 0;
            }
        require(different == 0, skin, "shell mesh underlay is not named client/taskbar layer");
        printf("UNPLATED skin=%s icon=%d source=%s samples=%d different=%d evidence=%s\n",
            skin, item.icon, strcmp(skin, "experience") == 0 ?
                (item.icon >= 3 ? "task-button-glass" : item.icon ? "tray-glass" : "taskbar-glass") :
                item.icon ? "client-BACKGROUND" : "taskbar-glass", samples, different,
            samples ? "visible" : "clipped-not-counted");
    }
    require(clients > 0 && globes == (strcmp(skin, "experience") == 0), skin,
            "period actual insertion census is wrong");
    rmgui_fb_free(&expected);
    return errors ? -1 : 0;
}

static int taskbar_unplated(void)
{
    int s, scheme;
    for (s = -1; s < STYLES; ++s)
        for (scheme = 0; scheme < 4; ++scheme) {
            const char *skin = s < 0 ? "none" : styles[s];
            rmgui_fb_t expected = {0};
            rmgui_style_resolved_t rs;
            rmgui_desktop_style_resolved_t shell;
            rmgui_rect_t bar, desktop;
            const char *line;
            int i, meshes = 0;
            if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0) return 1;
            require(rmgui_showcase_select_page(23) == 0 &&
                    rmgui_showcase_select_skin(skin) == 0 &&
                    rmgui_showcase_select_scheme(schemes[scheme]) == 0 &&
                    rmgui_showcase_frame() == 0 && settings_view(0) == 0,
                    skin, "unplated taskbar setup failed");
            rmgui_showcase_pointer_leave();
            (void)rmgui_showcase_advance(2000);
            rmgui_showcase_mesh_presenter(1);
            require(rmgui_showcase_repaint() == 0, skin, "presenter repaint failed");
            line = strstr(rmgui_showcase_desktop_line(0), "taskbar=");
            if (line == NULL || sscanf(line, "taskbar=%d,%d,%d,%d",
                    &bar.x, &bar.y, &bar.w, &bar.h) != 4) return 1;
            line = strstr(rmgui_showcase_desktop_line(0), "desktop=");
            if (line == NULL || sscanf(line, "desktop=%d,%d,%d,%d",
                    &desktop.x, &desktop.y, &desktop.w, &desktop.h) != 4) return 1;
            if (strcmp(skin, "lion") == 0 || strcmp(skin, "experience") == 0) {
                require(period_mesh_underlays(skin, desktop, bar) == 0, skin, "period underlay oracle failed");
                rmgui_showcase_shutdown();
                continue;
            }
            if (rmgui_fb_alloc(&expected, WIDTH, HEIGHT) != 0 ||
                resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
                rmgui_style_resolve_desktop(&g.style, 100, &shell) != 0) return 1;
            if (rmgui_skin_paint(&expected, &rs, RMGUI_SKIN_TARGET_BACKDROP,
                    RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL, desktop, desktop,
                    rs.skin_origin_x, rs.skin_origin_y) != 1) {
                rmgui_color_t background = shell.background;
                background.a = 255;
                rmgui_draw_fill_rect(&expected, desktop, background);
            }
            if (rmgui_skin_paint(&expected, &rs,
                    RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE,
                    RMGUI_STYLE_STATE_NORMAL, bar, bar,
                    rs.skin_origin_x, rs.skin_origin_y) != 1) {
                rmgui_draw_vgrad_stop_t stops[] = {
                    {0, shell.taskbar_highlight}, {1, shell.taskbar_top},
                    {bar.h / 2, shell.taskbar_middle}, {bar.h - 1, shell.taskbar_bottom}
                };
                rmgui_draw_vgrad(&expected, bar, stops, 4);
            }
            for (i = 0; i < rmgui_showcase_mesh_item_count(); ++i) {
                rmgui_showcase_mesh_item_t item;
                int x, y, different = 0;
                require(rmgui_showcase_mesh_item(i, &item) == 0, skin, "missing insertion");
                if (item.icon == 0) continue;
                ++meshes;
                for (y = 0; y < item.rect.h; ++y)
                    for (x = 0; x < item.rect.w; ++x)
                        if (memcmp(pixel(item.underlay, x, y),
                                   pixel(&expected, item.rect.x + x, item.rect.y + y), 4) != 0)
                            ++different;
                require(different == 0, skin, "mesh underlay contains pixels other than taskbar band");
                printf("UNPLATED skin=%s scheme=%s icon=%d pixels=%d different=%d\n",
                       skin, schemes[scheme], item.icon, item.rect.w * item.rect.h, different);
            }
            require(meshes == 4, skin, "unplated check did not observe all four mesh slots");
            rmgui_fb_free(&expected);
            rmgui_showcase_shutdown();
        }
    return errors != 0;
}


int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "lion") == 0) {
        if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 ||
            rmgui_showcase_select_skin("lion") != 0) return 1;
        capsule_proportions(argv[2]);
        lion_selected_glass();
        rmgui_showcase_shutdown();
        return errors != 0;
    }
    if (argc == 2 && strcmp(argv[1], "discriminate") == 0) return discriminate();
    if (argc == 2 && strcmp(argv[1], "caption") == 0) {
        rmgui_fb_t face = {0};
        int s;
        if (rmgui_showcase_init(WIDTH, HEIGHT, 100) != 0 ||
            rmgui_fb_alloc(&face, CW, CH) != 0) return 1;
        for (s = 0; s < STYLES; ++s) {
            require(rmgui_showcase_select_skin(styles[s]) == 0, styles[s], "selection failed");
            caption_contract(styles[s], &face);
            if (strcmp(styles[s], "lion") == 0) lion_window_material();
            if (strcmp(styles[s], "experience") == 0) experience_title_contract(&face);
        }
        rmgui_fb_free(&face);
        rmgui_showcase_shutdown();
        return errors != 0;
    }
    if (argc == 1) {
        const char *tmp = getenv("TMPDIR");
        char out[1024];
        int length = snprintf(out, sizeof out, "%s/SkinStyles", tmp != NULL ? tmp : "/tmp");
        if (length < 0 || length >= (int)sizeof out) return 1;
        if (surface_roles() != 0 || surface_scene_roles() != 0) return 1;
        if (discriminate() != 0) return 1;
        if (mkdir(out, 0700) != 0 && errno != EEXIST) return 1;
        if (art(out) != 0) return 1;
        if (pairing() != 0) return 1;
        if (taskbar_unplated() != 0) return 1;
        return coverage(NULL);
    }
    if (argc == 2 && strcmp(argv[1], "inventory") == 0) return inventory();
    if (argc == 2 && strcmp(argv[1], "pairing") == 0) return pairing();
    if (argc == 2 && strcmp(argv[1], "taskbar") == 0) return taskbar_unplated();
    if (argc == 2 && strcmp(argv[1], "roles") == 0) {
        int role_error = surface_roles();
        return surface_scene_roles() || role_error;
    }
    if (argc == 3 && strcmp(argv[1], "art") == 0) return art(argv[2]);
    if (argc == 3 && strcmp(argv[1], "caption-raster") == 0) return caption_raster(argv[2]);
    if (argc == 3 && strcmp(argv[1], "coverage") == 0)
        return coverage(strcmp(argv[2], "-") == 0 ? NULL : argv[2]);
    if (argc == 6 && strcmp(argv[1], "baseline") == 0)
        return baseline(argv[2], argv[3], argv[4], argv[5]);
    fprintf(stderr, "usage: %s [art|coverage|caption-raster OUT] | inventory | caption | pairing | taskbar | roles | baseline OLD.raw NEW.raw OLD.txt NEW.txt\n", argv[0]);
    return 2;
}
