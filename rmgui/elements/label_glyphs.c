/* Animated label diffs and wrapped painting. */
#include "glyph_motion_internal.h"

static int label_valid(const rmgui_label_text_t *label)
{
    return label != NULL && (label->text != NULL || label->length == 0) &&
           (label->runs != NULL || label->run_count == 0);
}

static rmgui__glyphs_store_t label_store(rmgui_label_glyphs_t *g)
{
    rmgui__glyphs_store_t s = {g->glyph, g->ghost_color, &g->count};
    return s;
}

/* 1 when byte `at` of the label continues a UTF-8 sequence. */
static int continues_at(const rmgui_label_text_t *label, uint32_t at)
{
    return at < label->length && ((unsigned char)label->text[at] & 0xC0u) == 0x80u;
}

int rmgui_label_glyphs_note(rmgui_label_glyphs_t *glyphs, const rmgui_label_text_t *before,
                            const rmgui_label_text_t *after)
{
    uint32_t shared, prefix = 0, suffix = 0, removed, inserted;

    if (glyphs == NULL || !label_valid(before) || !label_valid(after)) return -1;
    if (glyphs->length != before->length) glyphs->count = 0;
    glyphs->length = after->length;
    shared = before->length < after->length ? before->length : after->length;
    while (prefix < shared && before->text[prefix] == after->text[prefix]) ++prefix;
    while (prefix > 0 && (continues_at(before, prefix) || continues_at(after, prefix))) --prefix;
    while (suffix < shared - prefix &&
           before->text[before->length - 1u - suffix] == after->text[after->length - 1u - suffix])
        ++suffix;
    while (suffix > 0 && (continues_at(before, before->length - suffix) ||
                          continues_at(after, after->length - suffix)))
        --suffix;
    removed = before->length - prefix - suffix;
    inserted = after->length - prefix - suffix;
    if (removed != 0 || inserted != 0) {
        rmgui__glyphs_ink_t ink = {before->runs, before->run_count, NULL, before->color};
        rmgui__glyphs_store_t s = label_store(glyphs);
        (void)rmgui__glyphs_note(&s, prefix, removed, removed > 0 ? before->text + prefix : NULL,
                                &ink, inserted);
    }
    return 0;
}

int rmgui_label_glyphs_step(rmgui_label_glyphs_t *glyphs, uint32_t dt_ms)
{
    rmgui__glyphs_store_t s;

    if (glyphs == NULL) return 0;
    s = label_store(glyphs);
    return rmgui__glyphs_age(&s, dt_ms);
}

int rmgui_label_glyphs_is_moving(const rmgui_label_glyphs_t *glyphs)
{
    return glyphs != NULL && glyphs->count > 0;
}

/* Bits of the ghosts of `p` on this row; the last row includes its end. */
static uint32_t label_row_ghosts(const rmgui__glyphs_paint_t *p, size_t start, size_t next, int more)
{
    uint32_t ghosts = 0;
    unsigned i;

    for (i = 0; i < p->count; ++i)
        if (p->glyph[i].ghost_length > 0 && p->glyph[i].at >= start &&
            (!more || p->glyph[i].at < next))
            ghosts |= (uint32_t)1u << i;
    return ghosts;
}

static int label_row_inserts(const rmgui__glyphs_paint_t *p, size_t start, size_t end)
{
    unsigned i;

    for (i = 0; i < p->count; ++i)
        if (p->glyph[i].length > 0 && p->glyph[i].at < end &&
            (uint64_t)p->glyph[i].at + p->glyph[i].length > start)
            return 1;
    return 0;
}

void rmgui_label_glyphs_paint_to(rmgui_target_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode)
{
    rmgui__glyphs_paint_t p;
    rmgui_text_line_t row;
    rmgui_rect_t visible;
    size_t start = 0, next;
    int64_t y, bottom;
    int more = 1;
    int line_height;

    if (fb == NULL || font == NULL || font_px < 1 || !label_valid(label)) return;
    visible = rmgui_rect_intersect(rect, clip);
    line_height = rmgui_font_line_height(font_px);
    if (visible.w <= 0 || visible.h <= 0) return;
    p = (rmgui__glyphs_paint_t){.fb = fb, .font = font, .clip = visible, .text = label->text,
        .length = label->length, .font_px = font_px,
        .ink = {label->runs, label->run_count, NULL, label->color}, .mode = mode};
    if (glyphs != NULL && glyphs->length == label->length &&
        (mode == RMGUI_FIELD_GLYPHS_WIPE || mode == RMGUI_FIELD_GLYPHS_LAND)) {
        p.glyph = glyphs->glyph;
        p.ghost_color = glyphs->ghost_color;
        p.count = glyphs->count;
    }
    bottom = (int64_t)visible.y + visible.h;
    for (y = rect.y; more && y < bottom; y += line_height, start = next) {
        uint32_t ghosts;
        if (rmgui_text_flow_line_prefix(label->text ? label->text : "",
                label->length, start, font_px, wrap_w,
                rmgui_font_measure_layout, rmgui_font_measure_prefix,
                font, NULL, 0, &row) != 0)
            return;
        next = row.next;
        more = next > start && (next < label->length ||
            (label->length > 0 && label->text[label->length - 1u] == '\n'));
        if (y + line_height <= visible.y) continue;
        ghosts = label_row_ghosts(&p, start, next, more);
        if ((ghosts != 0 || label_row_inserts(&p, start, row.end)) &&
            rmgui__glyphs_paint_row(&p, (uint32_t)start, (uint32_t)row.end, ghosts,
                                   rect.x, (int)y, NULL) == 0)
            continue;
        if (row.end > start)
            rmgui__glyphs_paint_text(&p, (uint32_t)start, (uint32_t)row.end, rect.x, (int)y);
    }
}

void rmgui_label_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_label_glyphs_paint_to(&target, font, rect, clip, font_px, wrap_w, label, glyphs, mode);
}
