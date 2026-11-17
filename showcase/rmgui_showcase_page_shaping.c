/* Opt-in shaping laboratory: all layout workspaces and font bytes are owned here. */
#include "rmgui_showcase_internal.h"
#include <rmgui/text_shape.h>
#include <rmgui/a11y_shaped_text.h>

#include <stdio.h>
#include <string.h>

#define SHAPE_CAPACITY 96
#define SHAPE_GLYPHS 192
#define SHAPE_LINES 8

enum {
    SHAPE_TEXT, SHAPE_DATA, SHAPE_LTR, SHAPE_RTL, SHAPE_AUTO,
    SHAPE_BRACKETS, SHAPE_LOGICAL, SHAPE_VISUAL, SHAPE_CARET_AUTO,
    SHAPE_FALLBACK, SHAPE_LIGATURE, SHAPE_LEFT, SHAPE_RIGHT,
    SHAPE_SELECT, SHAPE_PROBE, SHAPE_RESET, SHAPE_CELL_COUNT,
    SHAPE_VIEWPORT = 70, SHAPE_CONTAINER = 80
};
static const char *const labels[SHAPE_CELL_COUNT] = {
    "Shaped text: click or drag", "Logical / visual data", "LTR", "RTL", "Auto direction",
    "Bracket sample", "Logical arrows", "Visual arrows", "Auto arrows",
    "Fallback mode", "Custom fi", "Caret <", "Caret >", "Select all", "Probe fi interior", "Reset"
};
static const char *const aliases[SHAPE_CELL_COUNT] = {
    "shaping-text", "shaping-data", "shaping-ltr", "shaping-rtl", "shaping-auto",
    "shaping-brackets", "shaping-logical", "shaping-visual", "shaping-caret-auto",
    "shaping-fallback", "shaping-ligature", "shaping-left", "shaping-right",
    "shaping-select", "shaping-probe", "shaping-reset"
};
static const named_t directions[] = {
    NAMED(RMGUI_BIDI_LTR), NAMED(RMGUI_BIDI_RTL), NAMED(RMGUI_BIDI_AUTO)
};
static const named_t policies[] = {
    NAMED(RMGUI_TEXT_CARET_LOGICAL), NAMED(RMGUI_TEXT_CARET_VISUAL), NAMED(RMGUI_TEXT_CARET_AUTO)
};
static const named_t shaper_directions[] = {
    NAMED(RMGUI_SHAPER_LTR), NAMED(RMGUI_SHAPER_RTL)
};
/* Sorted cmap. Latin letters other than f/i intentionally require Noto fallback.
 * Hebrew boxes differ in size; they are not claimed to be Hebrew typography. */
static const uint32_t face_cps[] = {'?', 'f', 'i', 0x05d0, 0x05d1, 0x05d2, 0xfb01};
static const char latin_sample[] = "Roman fi (\xd7\x90\xd7\x91\xd7\x92) 123";
static const char bracket_sample[] = "\xd7\x90\xd7\x91\xd7\x92 [fi] 123";
static struct {
    unsigned char ttf[2048];
    rmgui_font_t box_font;
    rmgui_button_t buttons[SHAPE_CELL_COUNT];
    size_t nodes[SHAPE_CELL_COUNT];
    size_t viewport_node;
    uint32_t scroll;
    uint32_t codepoints[SHAPE_CAPACITY], bidi_cps[SHAPE_CAPACITY];
    size_t offsets[SHAPE_CAPACITY + 1], clusters[SHAPE_CAPACITY + 1];
    size_t visual[SHAPE_CAPACITY], bidi_visual[SHAPE_CAPACITY], bidi_clusters[SHAPE_CAPACITY + 1];
    uint8_t levels[SHAPE_CAPACITY], bidi_levels[SHAPE_CAPACITY], paragraph_level;
    rmgui_bidi_work_t bidi[SHAPE_CAPACITY], bidi_work[SHAPE_CAPACITY];
    const rmgui_font_t *fonts[SHAPE_CAPACITY], *bidi_fonts[SHAPE_CAPACITY], *chain[2];
    rmgui_fallback_run_t runs[SHAPE_CAPACITY], bidi_runs[SHAPE_CAPACITY];
    rmgui_shaped_glyph_t shaped[SHAPE_GLYPHS], scratch[SHAPE_GLYPHS];
    rmgui_text_glyph_t glyphs[SHAPE_GLYPHS];
    rmgui_text_shaped_line_t lines[SHAPE_LINES];
    rmgui_rect_t selection[SHAPE_GLYPHS];
    rmgui_text_shape_storage_t storage;
    rmgui_fallback_request_t fallback;
    rmgui_shaper_t shaper;
    rmgui_text_options_t options;
    rmgui_text_shaped_t text;
    size_t caret, anchor, selection_count, bidi_count, run_count, adapter_count;
    rmgui_shaper_direction_t adapter_direction;
    rmgui_text_affinity_t affinity;
    int entered, brackets, fallback_mode, custom, dragging, rc, snap, mirrored;
    int font_px, caret_x, caret_y;
    unsigned hits;
    char data[9][768];
} lab;

static void be16(size_t at, unsigned value)
{
    lab.ttf[at] = (unsigned char)(value >> 8);
    lab.ttf[at + 1] = (unsigned char)value;
}
static void be32(size_t at, unsigned value)
{
    be16(at, value >> 16);
    be16(at + 2, value);
}
static size_t make_face(void)
{
    static const char tags[7][5] = {"head", "hhea", "maxp", "hmtx", "cmap", "loca", "glyf"};
    unsigned count = (unsigned)NAMES_COUNT(face_cps);
    unsigned lengths[7] = {54, 36, 32, (count + 1) * 4,
        28 + count * 12, (count + 2) * 4, (count + 1) * 24};
    size_t offsets[7], end = 12 + 7 * 16;
    memset(lab.ttf, 0, sizeof lab.ttf);
    be32(0, 0x00010000);
    be16(4, 7); be16(6, 64); be16(8, 2); be16(10, 48);
    for (unsigned i = 0; i < 7; ++i) {
        end = (end + 3) & ~(size_t)3;
        offsets[i] = end;
        memcpy(lab.ttf + 12 + i * 16, tags[i], 4);
        be32(12 + i * 16 + 8, (unsigned)end);
        be32(12 + i * 16 + 12, lengths[i]);
        end += lengths[i];
    }
    if (end > sizeof lab.ttf) return 0;
    be32(offsets[0], 0x00010000); be32(offsets[0] + 12, 0x5f0f3cf5);
    be16(offsets[0] + 18, 1000); be16(offsets[0] + 40, 620);
    be16(offsets[0] + 42, 700); be16(offsets[0] + 46, 8);
    be16(offsets[0] + 48, 2); be16(offsets[0] + 50, 1);
    be32(offsets[1], 0x00010000); be16(offsets[1] + 4, 800);
    be16(offsets[1] + 6, (unsigned)-200); be16(offsets[1] + 10, 820);
    be16(offsets[1] + 14, 180); be16(offsets[1] + 16, 620);
    be16(offsets[1] + 18, 1); be16(offsets[1] + 34, count + 1);
    be32(offsets[2], 0x00010000); be16(offsets[2] + 4, count + 1);
    be16(offsets[2] + 6, 4); be16(offsets[2] + 8, 1); be16(offsets[2] + 14, 1);
    for (unsigned g = 0; g <= count; ++g) {
        unsigned w = g == count ? 620 : 200 + g * 45;
        unsigned h = 350 + g % 3 * 150;
        be16(offsets[3] + g * 4, g == count ? 760 : 600);
        be32(offsets[5] + g * 4, g * 24);
        size_t p = offsets[6] + g * 24;
        be16(p, 1); be16(p + 6, w); be16(p + 8, h); be16(p + 10, 3);
        lab.ttf[p + 14] = 0x31; lab.ttf[p + 15] = 0x21;
        lab.ttf[p + 16] = 0x11; lab.ttf[p + 17] = 0x21;
        be16(p + 18, w); be16(p + 20, (unsigned)-(int)w); be16(p + 22, h);
    }
    be32(offsets[5] + (count + 1) * 4, (count + 1) * 24);
    size_t c = offsets[4];
    be16(c + 2, 1); be16(c + 4, 3); be16(c + 6, 10);
    be32(c + 8, 12); be16(c + 12, 12); be32(c + 16, 16 + count * 12); be32(c + 24, count);
    for (unsigned i = 0; i < count; ++i) {
        be32(c + 28 + i * 12, face_cps[i]); be32(c + 32 + i * 12, face_cps[i]);
        be32(c + 36 + i * 12, i + 1);
    }
    return end;
}

/* The adapter remains in logical cluster order, even when run->direction is RTL.
 * It uses the real synthetic U+FB01 face glyph, not a fabricated glyph index. */
static int fi_shape(void *user, const rmgui_shaper_run_t *run,
                    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count)
{
    size_t simple_count = 0;
    (void)user;
    if (!run || !count || SHOW(rmgui_shaper_simple)(NULL, run, NULL, 0, &simple_count) != 0)
        return -1;
    size_t merges = 0;
    if (run->font == &lab.box_font)
        for (size_t i = 0; i + 1 < run->length; ++i)
            if (run->text[i] == 'f' && run->text[i + 1] == 'i') { ++merges; ++i; }
    if (!output) { *count = simple_count - merges; return 0; }
    /* simple writes the unmerged run first; workspace has the queried glyph
     * capacity. The generic adapter's output contract only requires the final
     * count, so use a separate caller-owned array for this intermediate. */
    if (simple_count > SHAPE_GLYPHS || capacity < simple_count - merges) return -1;
    static rmgui_shaped_glyph_t temporary[SHAPE_GLYPHS];
    if (SHOW(rmgui_shaper_simple)(NULL, run, temporary, SHAPE_GLYPHS, &simple_count) != 0) return -1;
    size_t n = 0;
    for (size_t i = 0; i < simple_count; ++i) {
        rmgui_shaped_glyph_t glyph = temporary[i];
        if (run->font == &lab.box_font && i + 1 < simple_count && glyph.codepoint == 'f' &&
            temporary[i + 1].codepoint == 'i' && glyph.end == temporary[i + 1].cluster) {
            glyph.glyph = (uint32_t)NAMES_COUNT(face_cps);
            glyph.codepoint = 0xfb01;
            glyph.end = temporary[++i].end;
            glyph.advance_x = rmgui_font_measure(&lab.box_font, "\xef\xac\x81", 3, run->font_px);
        }
        output[n++] = glyph;
    }
    *count = n;
    return 0;
}
static const rmgui_font_t *resolve_latin(void *user, const uint32_t *cps, size_t count, int px)
{
    (void)user;
    for (size_t i = 0; i < count; ++i)
        if (!rmgui_font_covers(&g.font, cps[i], px)) return NULL;
    return &g.font;
}
static void defaults(void)
{
    lab.options.paragraph = SHOW(RMGUI_BIDI_AUTO);
    lab.options.caret_policy = SHOW(RMGUI_TEXT_CARET_AUTO);
    lab.affinity = SHOW(RMGUI_TEXT_AFFINITY_AFTER);
    lab.brackets = 0; lab.fallback_mode = 0; lab.custom = 1;
    lab.caret = lab.anchor = 0; lab.hits = 0; lab.dragging = 0;
}
static int enter(void)
{
    if (lab.entered) return 0;
    size_t bytes = make_face();
    if (!bytes || rmgui_font_init(&lab.box_font, lab.ttf, bytes) != 0) return -1;
    lab.storage = (rmgui_text_shape_storage_t){
        .codepoints = lab.codepoints, .offsets = lab.offsets, .clusters = lab.clusters,
        .visual = lab.visual, .levels = lab.levels, .bidi = lab.bidi,
        .fonts = lab.fonts, .runs = lab.runs, .capacity = SHAPE_CAPACITY,
        .shaped = lab.shaped, .scratch = lab.scratch, .glyphs = lab.glyphs,
        .glyph_capacity = SHAPE_GLYPHS, .lines = lab.lines, .line_capacity = SHAPE_LINES
    };
    lab.chain[0] = &lab.box_font; lab.chain[1] = &g.font;
    lab.shaper = (rmgui_shaper_t){fi_shape, NULL};
    lab.options.storage = &lab.storage;
    lab.options.language = "en";
    defaults();
    lab.entered = 1;
    return 0;
}
static void append_number(char *line, size_t capacity, size_t value)
{
    size_t n = strlen(line);
    if (n < capacity) (void)snprintf(line + n, capacity - n, " %zu", value);
}
static void probe(void)
{
    lab.snap = 0;
    if (!lab.custom || lab.rc) return;
    for (size_t i = 0; i < lab.text.glyph_count; ++i) {
        const rmgui_shaped_glyph_t *g = &lab.text.glyphs[i].glyph;
        if (g->codepoint != 0xfb01 || g->end - g->cluster != 2) continue;
        int a, ay, b, by, start, sy, end, ey;
        size_t moved;
        rmgui_text_affinity_t affinity;
        if (SHOW(rmgui_text_caret)(&lab.text, g->cluster + 1, SHOW(RMGUI_TEXT_AFFINITY_AFTER), &a, &ay) ||
            SHOW(rmgui_text_caret)(&lab.text, g->cluster + 1, SHOW(RMGUI_TEXT_AFFINITY_BEFORE), &b, &by) ||
            SHOW(rmgui_text_caret)(&lab.text, g->cluster, RMGUI_TEXT_AFFINITY_AFTER, &start, &sy) ||
            SHOW(rmgui_text_caret)(&lab.text, g->end, RMGUI_TEXT_AFFINITY_BEFORE, &end, &ey) ||
            SHOW(rmgui_text_move)(&lab.text, g->cluster, RMGUI_TEXT_AFFINITY_AFTER, 1,
                SHOW(RMGUI_TEXT_CARET_LOGICAL), &moved, &affinity)) { lab.rc = -1; return; }
        lab.snap = a == start && ay == sy && b == end && by == ey && moved == g->end;
        if (!lab.snap) lab.rc = -1;
        return;
    }
}
static void update_selection(void)
{
    size_t start = lab.anchor < lab.caret ? lab.anchor : lab.caret;
    size_t end = lab.anchor < lab.caret ? lab.caret : lab.anchor;
    lab.selection_count = 0;
    if (lab.rc) return;
    size_t core_count = 0;
    lab.rc = SHOW(rmgui_text_selection)(&lab.text, start, end, NULL, 0, &core_count);
    if (!lab.rc) lab.rc = SHOW(rmgui_a11y_text_selection)(&lab.text, start, end,
        lab.selection, NAMES_COUNT(lab.selection), &lab.selection_count);
    if (!lab.rc && core_count != lab.selection_count) lab.rc = -1;
    if (!lab.rc) lab.rc = SHOW(rmgui_text_caret)(&lab.text, lab.caret, lab.affinity, &lab.caret_x, &lab.caret_y);
}
static int reshape(void)
{
    const char *text = lab.brackets ? bracket_sample : latin_sample;
    size_t length = strlen(text);
    lab.font_px = dpx(28);
    lab.adapter_count = 0;
    lab.fallback = (rmgui_fallback_request_t){.fonts = lab.chain,
        .font_count = lab.fallback_mode == 1 ? 1 : 2,
        .resolver = lab.fallback_mode == 1 ? resolve_latin : NULL};
    lab.options.fallback = lab.fallback_mode == 2 ? NULL : &lab.fallback;
    lab.options.shaper = lab.custom ? &lab.shaper : NULL;
    lab.rc = SHOW(rmgui_text_shape)(&lab.box_font, text, length, lab.font_px, 0, &lab.options, &lab.text);
    if (!lab.rc) {
        rmgui_target_t cpu = rmgui_target_cpu(&g.fb);
        lab.rc = SHOW(rmgui_text_shape_prepare_to)(&lab.text, &cpu);
    }
    if (lab.rc) return lab.rc;
    if (lab.caret > length) lab.caret = length;
    if (lab.anchor > length) lab.anchor = length;
    /* Decode this trusted demonstration string for an independent, visible
     * bidi receipt; do not mistake glyph/byte counts for codepoint indices. */
    size_t n = 0;
    for (size_t i = 0; i < length;) {
        unsigned char c = (unsigned char)text[i++];
        uint32_t cp = c;
        if (c >= 0xc0) cp = ((uint32_t)(c & 31) << 6) | ((unsigned char)text[i++] & 63u);
        lab.bidi_cps[n] = cp;
        lab.bidi_clusters[n] = n;
        ++n;
    }
    lab.bidi_clusters[n] = n;
    lab.bidi_count = n;
    lab.rc = SHOW(rmgui_bidi_resolve)(lab.bidi_cps, n, lab.options.paragraph,
        lab.bidi_work, SHAPE_CAPACITY, lab.bidi_levels, SHAPE_CAPACITY, &lab.paragraph_level);
    if (!lab.rc) lab.rc = SHOW(rmgui_bidi_reorder)(lab.bidi_work, lab.bidi_levels, n,
        lab.paragraph_level, lab.bidi_visual, SHAPE_CAPACITY);
    lab.run_count = 0;
    if (!lab.rc && lab.options.fallback)
        lab.rc = SHOW(rmgui_fallback_resolve)(&lab.fallback, lab.bidi_cps, n,
            lab.bidi_clusters, n, lab.font_px, lab.bidi_fonts, SHAPE_CAPACITY,
            lab.bidi_runs, SHAPE_CAPACITY, &lab.run_count);
    lab.adapter_direction = lab.paragraph_level ? SHOW(RMGUI_SHAPER_RTL) : SHOW(RMGUI_SHAPER_LTR);
    rmgui_shaper_run_t adapter_run = {.text = "fi", .length = 2, .font = &lab.box_font,
        .font_px = lab.font_px, .direction = lab.adapter_direction, .language = "en"};
    static rmgui_shaped_glyph_t adapter_output[2], adapter_scratch[2];
    if (!lab.rc) lab.rc = SHOW(rmgui_shaper_shape)(lab.options.shaper, &adapter_run,
        adapter_output, NAMES_COUNT(adapter_output), adapter_scratch, NAMES_COUNT(adapter_scratch), &lab.adapter_count);
    lab.mirrored = 0;
    (void)snprintf(lab.data[0], sizeof lab.data[0], "Logical text (Hebrew names): %s",
        lab.brackets ? "ALEF BET GIMEL [fi] 123" : "Roman fi (ALEF BET GIMEL) 123");
    (void)snprintf(lab.data[1], sizeof lab.data[1], "Logical codepoints:");
    (void)snprintf(lab.data[2], sizeof lab.data[2], "Resolved levels:");
    (void)snprintf(lab.data[3], sizeof lab.data[3], "Visual logical indices:");
    (void)snprintf(lab.data[4], sizeof lab.data[4], "Paint-order byte clusters:");
    (void)snprintf(lab.data[5], sizeof lab.data[5], "Font by glyph (B=boxes N=Noto):");
    for (size_t i = 0; i < n; ++i) {
        size_t at = strlen(lab.data[1]);
        (void)snprintf(lab.data[1] + at, sizeof lab.data[1] - at, " %04X", (unsigned)lab.bidi_cps[i]);
        append_number(lab.data[2], sizeof lab.data[2], lab.bidi_levels[i]);
        append_number(lab.data[3], sizeof lab.data[3], lab.bidi_visual[i]);
        if ((lab.bidi_levels[i] & 1) && SHOW(rmgui_bidi_mirror)(lab.bidi_cps[i]) != lab.bidi_cps[i])
            ++lab.mirrored;
    }
    for (size_t i = 0; i < lab.text.glyph_count; ++i) {
        append_number(lab.data[4], sizeof lab.data[4], lab.text.glyphs[i].glyph.cluster);
        size_t at = strlen(lab.data[5]);
        (void)snprintf(lab.data[5] + at, sizeof lab.data[5] - at, " %c",
            lab.text.glyphs[i].font == &lab.box_font ? 'B' : 'N');
    }
    (void)snprintf(lab.data[6], sizeof lab.data[6], "Mirror '[' -> U+%04X at odd levels; active mirrored brackets=%d",
        (unsigned)SHOW(rmgui_bidi_mirror)('['), lab.mirrored);
    probe();
    update_selection();
    return lab.rc;
}
static void receipt(void)
{
    emit_value("shaping-range", "caret=%zu anchor=%zu affinity=%d rects=%zu snap=%d hits=%u rc=%d",
        lab.caret, lab.anchor, (int)lab.affinity, lab.selection_count, lab.snap, lab.hits, lab.rc);
    emit_value("shaping-bidi", "glyphs=%zu mirrors=%d resolver=%u rc=%d",
        lab.text.glyph_count, lab.mirrored, (unsigned)(lab.fallback_mode == 1), lab.rc);
    emit_value("shaping", "direction=%s policy=%s fallback=%d custom=%d rc=%d",
        name_tail(named(directions, NAMES_COUNT(directions), lab.options.paragraph), 11),
        name_tail(named(policies, NAMES_COUNT(policies), lab.options.caret_policy), 17),
        lab.fallback_mode, lab.custom, lab.rc);
}
static int row(int parent, unsigned id, size_t *out)
{
    rmgui_layout_node_t node;
    node_init(&node, node_id(TAG_EXHIBIT, SHAPE_CONTAINER + id), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.gap = dpx(4); node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(&node, parent, out);
}
static int cell(int parent, int id)
{
    rmgui_layout_node_t node;
    rmgui_style_resolved_t style;
    node_init(&node, node_id(TAG_EXHIBIT, (unsigned)id), id < SHAPE_LTR ?
        RMGUI_LAYOUT_NODE_KIND_FIXED : RMGUI_LAYOUT_NODE_KIND_BUTTON);
    if (id < SHAPE_LTR) node.preferred_h = dpx(id == SHAPE_TEXT ? 104 : 220);
    else {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &style)) return -1;
        node.preferred_w = rmgui_button_measure(&g.font, &style, labels[id], 0).w;
        node.preferred_h = dpx(30);
    }
    node.focusable = id != SHAPE_DATA;
    return exhibit_node(&node, parent, id, &lab.nodes[id]);
}
static int build(int parent)
{
    size_t index;
    if (enter() || reshape()) return -1;
    if (add_paragraph(parent, "Reorder, shape, hit and select logical UTF-8 clusters.", -1, 1, 0, 0)) return -1;
    rmgui_layout_node_t viewport, column;
    rmgui_scroll_t scroll = {0};
    size_t body;
    node_init(&viewport, node_id(TAG_EXHIBIT, SHAPE_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &lab.scroll)) return -1;
    viewport.scroll = lab.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, SHAPE_VIEWPORT, &lab.viewport_node)) return -1;
    node_init(&column, node_id(TAG_EXHIBIT, SHAPE_CONTAINER + 10), RMGUI_LAYOUT_NODE_KIND_VBOX);
    column.gap = dpx(6);
    column.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&column, (int)lab.viewport_node, &body)) return -1;
    parent = (int)body;
    if (row(parent, 0, &index)) return -1;
    for (int id = SHAPE_LTR; id <= SHAPE_BRACKETS; ++id) if (cell((int)index, id)) return -1;
    if (row(parent, 1, &index)) return -1;
    for (int id = SHAPE_LOGICAL; id <= SHAPE_LIGATURE; ++id) if (cell((int)index, id)) return -1;
    if (cell(parent, SHAPE_TEXT) || row(parent, 2, &index)) return -1;
    for (int id = SHAPE_LEFT; id < SHAPE_CELL_COUNT; ++id) if (cell((int)index, id)) return -1;
    if (cell(parent, SHAPE_DATA)) return -1;
    return add_paragraph(parent,
        "Boxes are generated at page entry; Noto supplies Latin and brackets. Fallback cycles ordered / resolver / off. "
        "Drag or Shift+arrows selects; fi is one cluster. Arabic joining needs a host shaper (for example HarfBuzz); "
        "the simple adapter handles cmap/kerning, not complex-script joining.", -1, 0, 0, 0);
}
static void line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                 int number, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        node->rect.x + dpx(10), node->rect.y + dpx(8) + number * (body_px() + dpx(3)),
        text, strlen(text), body_px(), g.style.colors.text);
}
static void paint(rmgui_target_t *target, int prepare, size_t index,
                  const rmgui_layout_snapshot_node_t *node, int id)
{
    (void)index;
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    if (id == SHAPE_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, lab.scroll),
            node->clip, &g.style);
    } else if (id == SHAPE_TEXT) {
        if (prepare && lab.font_px != dpx(28)) (void)reshape();
        showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.panel);
        char status[256];
        (void)snprintf(status, sizeof status, "%s / %s / fallback %s / fi %s / byte %zu (%d,%d)",
            name_tail(named(directions, NAMES_COUNT(directions), lab.options.paragraph), 11),
            name_tail(named(policies, NAMES_COUNT(policies), lab.options.caret_policy), 17),
            lab.fallback_mode == 0 ? "ordered" : lab.fallback_mode == 1 ? "resolver" : "OFF (tofu)",
            lab.custom ? "merged" : "simple", lab.caret, lab.caret_x, lab.caret_y);
        line(target, prepare, node, 0, status);
        int x = node->rect.x + dpx(12), y = node->rect.y + dpx(38);
        if (!lab.rc) {
            for (size_t i = 0; i < lab.selection_count; ++i) {
                rmgui_rect_t r = lab.selection[i]; r.x += x; r.y += y;
                showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(r, clip), g.style.colors.hover);
            }
            if (prepare) (void)SHOW(rmgui_text_shape_prepare_to)(&lab.text, target);
            else (void)SHOW(rmgui_text_shape_draw_to)(&lab.text, target, show_scope_clip(target, clip),
                show_local_x(target, x), show_local_y(target, y), g.style.colors.text);
            rmgui_rect_t caret = {x + lab.caret_x, y + lab.caret_y, dpx(2), lab.font_px + 2};
            showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(caret, clip), g.style.colors.focus);
        }
        (void)snprintf(status, sizeof status, "selection pieces=%zu; ligature interior snap=%s; click/drag or Left/Right, Shift extends",
            lab.selection_count, lab.snap ? "PASS" : lab.custom ? "FAIL" : "not merged");
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
            x, y + dpx(37), status, strlen(status), body_px(), g.style.colors.text_muted);
    } else if (id == SHAPE_DATA) {
        for (int i = 0; i < 7; ++i) line(target, prepare, node, i, lab.data[i]);
        (void)snprintf(lab.data[7], sizeof lab.data[7], "fonts=%zu runs; boxes cover A:%d alef:%d; paragraph level=%u; rc=%d",
            lab.run_count, SHOW(rmgui_font_covers)(&lab.box_font, 'A', lab.font_px),
            SHOW(rmgui_font_covers)(&lab.box_font, 0x05d0, lab.font_px), lab.paragraph_level, lab.rc);
        line(target, prepare, node, 7, lab.data[7]);
        (void)snprintf(lab.data[8], sizeof lab.data[8], "Adapter fi: 2 bytes -> %zu glyph(s), %s; logical clusters; both affinities snap",
            lab.adapter_count, named(shaper_directions, NAMES_COUNT(shaper_directions), lab.adapter_direction));
        line(target, prepare, node, 8, lab.data[8]);
    } else if (id >= SHAPE_LTR && id < SHAPE_CELL_COUNT) {
        unsigned states = lab.buttons[id].states;
        if ((id >= SHAPE_LTR && id <= SHAPE_AUTO && lab.options.paragraph == (rmgui_bidi_paragraph_t)directions[id - SHAPE_LTR].value) ||
            (id >= SHAPE_LOGICAL && id <= SHAPE_CARET_AUTO && lab.options.caret_policy == (rmgui_text_caret_policy_t)policies[id - SHAPE_LOGICAL].value) ||
            (id == SHAPE_BRACKETS && lab.brackets) || (id == SHAPE_LIGATURE && lab.custom)) states |= RMGUI_STYLE_STATE_PRESSED;
        rmgui_style_resolved_t style;
        if (!resolve(RMGUI_STYLE_CLASS_BUTTON, states, &style))
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, labels[id]);
    }
}
static void move_caret(int direction, int extend)
{
    if (!lab.rc) lab.rc = SHOW(rmgui_text_move)(&lab.text, lab.caret, lab.affinity,
        direction, lab.options.caret_policy, &lab.caret, &lab.affinity);
    if (!extend) lab.anchor = lab.caret;
    update_selection();
}
static void action(int id)
{
    if (id >= SHAPE_LTR && id <= SHAPE_AUTO)
        lab.options.paragraph = (rmgui_bidi_paragraph_t)directions[id - SHAPE_LTR].value;
    else if (id >= SHAPE_LOGICAL && id <= SHAPE_CARET_AUTO)
        lab.options.caret_policy = (rmgui_text_caret_policy_t)policies[id - SHAPE_LOGICAL].value;
    else if (id == SHAPE_BRACKETS) { lab.brackets = !lab.brackets; lab.caret = lab.anchor = 0; }
    else if (id == SHAPE_FALLBACK) lab.fallback_mode = (lab.fallback_mode + 1) % 3;
    else if (id == SHAPE_LIGATURE) lab.custom = !lab.custom;
    else if (id == SHAPE_LEFT || id == SHAPE_RIGHT) { move_caret(id == SHAPE_LEFT ? -1 : 1, 0); return; }
    else if (id == SHAPE_SELECT) { lab.anchor = 0; lab.caret = lab.text.length; }
    else if (id == SHAPE_RESET) defaults();
    (void)reshape();
    if (id == SHAPE_PROBE && lab.snap) {
        const char *fi = strstr(lab.text.text, "fi");
        lab.anchor = (size_t)(fi - lab.text.text);
        lab.caret = lab.anchor + 1;
        lab.affinity = SHOW(RMGUI_TEXT_AFFINITY_AFTER);
        update_selection();
    }
}
static int event(size_t index, int id, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    if (!in) return 0;
    if (id == SHAPE_VIEWPORT || in->kind == RMGUI_INPUT_KIND_WHEEL) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, lab.scroll), in);
    } else if (id == SHAPE_TEXT) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
            (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE && lab.dragging)) {
            rmgui_rect_t rect = node_rect(index);
            if (!lab.rc) lab.rc = SHOW(rmgui_text_hit)(&lab.text,
                in->u.pointer.x - rect.x - dpx(12), in->u.pointer.y - rect.y - dpx(38), &lab.caret, &lab.affinity);
            size_t accessible_offset = 0;
            rmgui_text_affinity_t accessible_affinity;
            if (!lab.rc) lab.rc = SHOW(rmgui_a11y_text_offset)(&lab.text,
                in->u.pointer.x - rect.x - dpx(12), in->u.pointer.y - rect.y - dpx(38),
                &accessible_offset, &accessible_affinity);
            if (!lab.rc && (accessible_offset != lab.caret || accessible_affinity != lab.affinity)) lab.rc = -1;
            if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
                if (!(in->u.pointer.mods & RMGUI_INPUT_MOD_SHIFT)) lab.anchor = lab.caret;
                lab.dragging = 1;
            }
            ++lab.hits;
            result.consumed = result.repaint = 1;
        } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            lab.dragging = 0; result.consumed = result.repaint = 1;
        } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT || in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
            lab.dragging = 0;
        } else if (in->kind == RMGUI_INPUT_KIND_KEY) {
            int extend = (in->u.key.mods & RMGUI_INPUT_MOD_SHIFT) != 0;
            if (in->u.key.key == RMGUI_INPUT_KEY_LEFT || in->u.key.key == RMGUI_INPUT_KEY_RIGHT) {
                move_caret(in->u.key.key == RMGUI_INPUT_KEY_LEFT ? -1 : 1, extend);
                result.consumed = result.repaint = 1;
            } else if (in->u.key.key == RMGUI_INPUT_KEY_HOME || in->u.key.key == RMGUI_INPUT_KEY_END) {
                lab.caret = in->u.key.key == RMGUI_INPUT_KEY_HOME ? 0 : lab.text.length;
                lab.affinity = SHOW(RMGUI_TEXT_AFFINITY_AFTER);
                if (!extend) lab.anchor = lab.caret;
                result.consumed = result.repaint = 1;
            }
        }
        result.captured = lab.dragging != 0;
        result.cursor = RMGUI_CURSOR_TEXT;
        update_selection();
    } else if (id >= SHAPE_LTR && id < SHAPE_CELL_COUNT) {
        result = rmgui_button_input(&lab.buttons[id], node_rect(index), in);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) action(id);
    }
    if (result.consumed) receipt();
    note_result("shaping", result);
    if (result.repaint || result.consumed) damage_full();
    return result.consumed;
}
static int hotspots(void)
{
    const rmgui_layout_snapshot_node_t *viewport = rmgui_layout_snapshot_node(&g.kernel, lab.viewport_node);
    if (viewport && viewport->visible && push_hotspot("shaping-scroll", "Shaping page scroll", g.page,
        rmgui_rect_intersect(viewport->rect, viewport->clip))) return -1;
    for (int id = 0; id < SHAPE_CELL_COUNT; ++id) {
        const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, lab.nodes[id]);
        if (node && node->visible) {
            rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
            if (push_hotspot("shaping", labels[id], g.page, clip) ||
                push_hotspot(aliases[id], labels[id], g.page, clip)) return -1;
        }
    }
    const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, lab.nodes[SHAPE_TEXT]);
    if (node && node->visible && !lab.rc)
        for (size_t i = 0; i < lab.text.glyph_count; ++i) {
            const rmgui_text_glyph_t *glyph = &lab.text.glyphs[i];
            if (glyph->glyph.codepoint != 0xfb01) continue;
            rmgui_rect_t r = {node->rect.x + dpx(12) + glyph->x, node->rect.y + dpx(38) + glyph->y,
                glyph->glyph.advance_x, lab.font_px + 2};
            if (push_hotspot("shaping-hit-fi", "Hit the fi cluster", g.page, rmgui_rect_intersect(r, node->clip))) return -1;
            break;
        }
    return 0;
}
static void leave(void)
{
    rmgui_font_fini(&lab.box_font);
    memset(&lab, 0, sizeof lab);
}
const page_hooks_t SHAPING_PAGE = {build, paint, event, hotspots, leave, NULL, NULL, NULL};
