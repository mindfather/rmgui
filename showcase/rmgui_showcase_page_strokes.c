#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

static const char *const CAPTIONS[3] = {
    "rmgui_draw_stroke_rounded: distinct corners, 1 px",
    "rmgui_draw_stroke_rounded: 2 px ring, ADD",
    "rmgui_draw_glow_rounded: clock-pulsed focus ring"};

static int build_strokes(int parent)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_TOPIC_STROKES, 32),
                                       RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t row_index;
    row.gap = dpx(MARGIN);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (add_paragraph(parent,
        "Rounded strokes count the same 16 x 16 samples as the other AA shapes. "
        "The focus glow leaves the button interior untouched; only its input alpha pulses with the showcase clock.",
        -1, 1, 0, 0) != 0 || node_append(&row, parent, &row_index) != 0)
        return -1;
    for (int cell = 0; cell < 3; ++cell) {
        rmgui_layout_node_t col = node_new(node_id(TAG_TOPIC_STROKES, 40u + (unsigned)cell),
                                           RMGUI_LAYOUT_NODE_KIND_VBOX);
        rmgui_layout_node_t canvas = node_new(node_id(TAG_TOPIC_STROKES, (unsigned)cell),
                                              RMGUI_LAYOUT_NODE_KIND_FIXED);
        size_t column;
        col.preferred_w = dpx(260);
        col.gap = dpx(ROW_GAP);
        col.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        canvas.preferred_w = dpx(260);
        canvas.preferred_h = dpx(158);
        if (node_append(&col, (int)row_index, &column) != 0 ||
            add_paragraph((int)column, CAPTIONS[cell], -1, 0, dpx(260), 0) != 0 ||
            exhibit_node(&canvas, (int)column, cell, NULL) != 0)
            return -1;
    }
    return 0;
}

static void text(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, int x, int y, const char *label)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, x, y, label, strlen(label),
                     body_px(), g.style.colors.text);
}

static int sample_red(rmgui_target_t *target, int prepare, rmgui_rect_t clip, int x, int y,
    const rmgui_layout_snapshot_node_t *node, int cell, rmgui_rect_t face,
    rmgui_corner_radii_t radii, int blur, rmgui_color_t color)
{
    unsigned char pixel[4];
    rmgui_fb_t fixture = {1, 1, pixel};
    rmgui_rect_t one = {0, 0, 1, 1};
    rmgui_rect_t panel = {node->rect.x - x, node->rect.y - y, node->rect.w, node->rect.h};
    rmgui_style_resolved_t rs;
    if (x < 0 || y < 0 || x >= g.fb.width || y >= g.fb.height ||
        x < clip.x || y < clip.y || x >= (int64_t)clip.x + clip.w ||
        y >= (int64_t)clip.y + clip.h)
        return -1;
    if (!prepare && target->kind == RMGUI_TARGET_CPU)
        return target->destination.cpu->pixels[
            ((size_t)y * (size_t)target->width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_fb_clear(&fixture, backdrop(&g.style));
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        rmgui_skin_paint(&fixture, &rs, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
            RMGUI_STYLE_STATE_NORMAL, panel, one, rs.skin_origin_x - x, rs.skin_origin_y - y) != 1)
        rmgui_draw_fill_rect(&fixture, one, g.style.colors.background);
    face.x -= x;
    face.y -= y;
    if (cell == 2) {
        (void)rmgui_draw_glow_rounded(&fixture, one, face, radii, blur, color, RMGUI_DRAW_MODE_OVER);
        (void)rmgui_draw_stroke_rounded(&fixture, one, face, radii,
            face.h * 32768, g.style.colors.background, RMGUI_DRAW_MODE_OVER);
        (void)rmgui_draw_stroke_rounded(&fixture, one, face, radii,
            dpx_q16(65536), g.style.colors.border_strong, RMGUI_DRAW_MODE_OVER);
    } else
        (void)rmgui_draw_stroke_rounded(&fixture, one, face, radii,
            dpx_q16((cell + 1) * 65536), color,
            cell == 0 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD);
    return pixel[0];
}

static void paint_strokes(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    rmgui_rect_t face = {node->rect.x + dpx(28), node->rect.y + dpx(26),
                         node->rect.w - dpx(56), dpx(64)};
    rmgui_corner_radii_t radii = {0, dpx(8), dpx(24), dpx(4)};
    rmgui_color_t color = g.style.colors.accent;
    char line[100];
    int status, alpha = 255, blur = dpx(8), sample_x, sample_y;
    (void)index;
    if (!node->visible || cell < 0 || cell >= 3 || face.w <= 0)
        return;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, clip) != 1)
        showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.background);
    if (cell == 2) {
        unsigned phase = g.clock_ms % 2000;
        unsigned ramp = phase <= 1000 ? phase : 2000 - phase;
        alpha = 48 + (int)(ramp * 176 / 1000);
        color.a = (uint8_t)alpha;
        radii = (rmgui_corner_radii_t){dpx(8), dpx(8), dpx(8), dpx(8)};
        if (blur > 64) blur = 64;
        status = ((void)SHOW(rmgui_draw_glow_rounded), showcase_rmgui_draw_glow_rounded)(target, prepare, clip, face, radii, blur,
                                              color, SHOW(RMGUI_DRAW_MODE_OVER));
        if (status == 0)
            status = ((void)SHOW(rmgui_draw_stroke_rounded), showcase_rmgui_draw_stroke_rounded)(target, prepare, clip, face, radii,
                face.h * 32768, g.style.colors.background, SHOW(RMGUI_DRAW_MODE_OVER));
        if (status == 0)
            status = ((void)SHOW(rmgui_draw_stroke_rounded), showcase_rmgui_draw_stroke_rounded)(target, prepare, clip, face, radii,
                dpx_q16(65536), g.style.colors.border_strong, SHOW(RMGUI_DRAW_MODE_OVER));
        text(target, prepare, face, clip, face.x + dpx(24), face.y + dpx(20), "Default button");
    } else {
        color.a = 197;
        if (cell == 1)
            radii = (rmgui_corner_radii_t){dpx(24), dpx(24), dpx(24), dpx(24)};
        status = ((void)SHOW(rmgui_draw_stroke_rounded), showcase_rmgui_draw_stroke_rounded)(target, prepare, clip, face, radii,
            dpx_q16((cell + 1) * 65536), color,
            cell == 0 ? SHOW(RMGUI_DRAW_MODE_OVER) : SHOW(RMGUI_DRAW_MODE_ADD));
    }
    sample_x = face.x + face.w / 2;
    sample_y = cell == 2 ? face.y - dpx(2) : face.y;
    if (cell == 2)
        (void)snprintf(line, sizeof line, "alpha=%d blur=%d sample R=%d rc=%d", alpha,
            blur, sample_red(target, prepare, clip, sample_x, sample_y, node, cell, face, radii, blur, color), status);
    else
        (void)snprintf(line, sizeof line, "%d px / radii %d,%d,%d,%d / R=%d rc=%d",
            dpx(cell + 1), radii.top_left, radii.top_right, radii.bottom_right,
            radii.bottom_left, sample_red(target, prepare, clip, sample_x, sample_y, node, cell, face, radii, blur, color), status);
    text(target, prepare, node->rect, clip, node->rect.x + dpx(4), node->rect.y + dpx(117), line);
}

static unsigned advance_strokes(uint16_t dt_ms)
{
    (void)dt_ms;
    return 16;
}

const page_hooks_t STROKES_TOPIC = {build_strokes, paint_strokes, NULL, NULL,
                                    NULL, advance_strokes, NULL, NULL};
