/* chart_flame.c — the icicle (flame) graph layout, paint and hit test
 * (chart_flame.h). No allocation: a frame's cell is derived from the array
 * on demand, walking its ancestor chain (at most count links)
 * and summing earlier siblings per link. */
#include "chart_flame.h"

#include "draw.h"
#include "paint.h"
#include "ui_internal.h"

/* The cell of one frame: its x span and depth. x0 == x1 is an empty cell. */
typedef struct {
    int x0, x1, depth;
} flame_cell_t;

/* Depth of frame `i`, or -1 when its parent chain is invalid (out of
 * range, itself, or a cycle). The walk is bounded by the frame count. */
static int frame_depth(const rmgui_chart_frame_t *frames, size_t count,
                       size_t i)
{
    int d = 0;
    int32_t p = frames[i].parent;
    while (p >= 0) {
        if ((size_t)p >= count || (size_t)p == i)
            return -1;
        ++d;
        if ((size_t)d >= count)
            return -1;
        p = frames[p].parent;
    }
    return d;
}

/* Sum of the clamped values of the frames before `i` sharing its parent. */
static int64_t sibling_offset(const rmgui_chart_frame_t *frames, size_t i,
                              int32_t parent)
{
    int64_t off = 0;
    for (size_t j = 0; j < i; ++j) {
        if (frames[j].parent == parent && frames[j].value > 0)
            off += frames[j].value;
    }
    return off;
}

/* The cell of frame `i` over `rect` against `total`; empty when the frame
 * or any link in its chain has a non-positive value or is clamped away. */
static flame_cell_t frame_cell(const rmgui_chart_frame_t *frames,
                               size_t count, size_t i, rmgui_rect_t rect,
                               int32_t total)
{
    flame_cell_t cell = {0, 0, -1};
    int depth = frame_depth(frames, count, i);
    if (depth < 0)
        return cell;
    cell.depth = depth;
    int64_t x0 = rect.x, x1 = rect.x + rect.w;
    int64_t pval = total;
    for (int k = 0; k <= depth; ++k) {
        size_t f = i;
        for (int up = depth; up > k; --up) f = (size_t)frames[f].parent;
        int64_t v = frames[f].value;
        if (v <= 0 || pval <= 0) {
            cell.x0 = cell.x1 = (int)x0;
            return cell;
        }
        int64_t off = sibling_offset(frames, f, frames[f].parent);
        if (off > pval)
            off = pval;
        int64_t hi = off + v > pval ? pval : off + v; /* clamp overshoot */
        int64_t nx0 = x0 + off * (x1 - x0) / pval;
        int64_t nx1 = x0 + hi * (x1 - x0) / pval;
        x0 = nx0;
        x1 = nx1;
        pval = v;
    }
    cell.x0 = (int)x0;
    cell.x1 = (int)x1;
    return cell;
}

/* The deepest valid frame's depth, or -1 when no frame is paintable. */
static int max_depth(const rmgui_chart_frame_t *frames, size_t count)
{
    int max = -1;
    for (size_t i = 0; i < count; ++i) {
        int d = frame_depth(frames, count, i);
        if (d > max)
            max = d;
    }
    return max;
}

/* The top (inclusive) edge of row `d` splitting rect.h into rows+1 rows. */
static int row_edge(rmgui_rect_t rect, int d, int rows)
{
    return (int)(rect.y + ((int64_t)d * rect.h) / (rows + 1));
}

/* Each depth step blends 1/8 toward the chart surface. */
static rmgui_color_t depth_color(const rmgui_style_resolved_t *rs, int depth)
{
    rmgui_color_t c = rs->series[depth % 6];
    for (int k = 0; k < depth; ++k) {
        c.r = (uint8_t)((c.r * 224 + rs->background.r * 32) / 256);
        c.g = (uint8_t)((c.g * 224 + rs->background.g * 32) / 256);
        c.b = (uint8_t)((c.b * 224 + rs->background.b * 32) / 256);
    }
    c.a = 255;
    return c;
}

static int luminance(rmgui_color_t c)
{
    return (c.r * 54 + c.g * 183 + c.b * 19) / 256;
}

static rmgui_color_t label_ink(const rmgui_style_resolved_t *rs, rmgui_color_t fill)
{
    int face = luminance(fill);
    int text = luminance(rs->text) - face;
    int background = luminance(rs->background) - face;
    if (text < 0)
        text = -text;
    if (background < 0)
        background = -background;
    return background > text ? rs->background : rs->text;
}

void rmgui_chart_flame_paint_to(rmgui_target_t *fb, rmgui_rect_t rect,
                             rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             rmgui_font_t *font, int font_px,
                             const rmgui_chart_frame_t *frames, size_t count,
                             int32_t total)
{
    if (fb == NULL || rs == NULL || frames == NULL ||
        count == 0 || count > INT32_MAX || total <= 0 || rect.w <= 0 || rect.h <= 0)
        return;
    int rows = max_depth(frames, count);
    if (rows < 0)
        return;
    rmgui_rect_t bounds = rmgui_rect_intersect(clip, rect);
    for (size_t i = 0; i < count; ++i) {
        flame_cell_t cell = frame_cell(frames, count, i, rect, total);
        if (cell.depth < 0 || cell.x1 <= cell.x0)
            continue;
        int y0 = row_edge(rect, cell.depth, rows);
        int y1 = row_edge(rect, cell.depth + 1, rows);
        rmgui_rect_t box = {cell.x0, y0, cell.x1 - cell.x0, y1 - y0};
        rmgui_rect_t inner = rmgui_rect_intersect(box, bounds);
        if (inner.w <= 0 || inner.h <= 0)
            continue;
        rmgui_color_t fill = depth_color(rs, cell.depth);
        rmgui_draw_fill_rect_to(fb, inner, fill);
        if (font != NULL && frames[i].text != NULL && frames[i].text_len > 0 &&
            font_px >= 1) {
            int lh = rmgui_font_line_height(font_px);
            int ty = y0 + (y1 - y0 - lh) / 2;
            rmgui_paint_text_to(fb, font, box, bounds, box.x + 2, ty,
                             frames[i].text, frames[i].text_len, font_px,
                             label_ink(rs, fill));
        }
    }
}

void rmgui_chart_flame_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_rect_t clip, const rmgui_style_resolved_t *rs,
                             rmgui_font_t *font, int font_px,
                             const rmgui_chart_frame_t *frames, size_t count,
                             int32_t total)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_flame_paint_to(&target, rect, clip, rs, font, font_px, frames, count, total);
}


int rmgui_chart_flame_hit(const rmgui_rect_t *rect,
                          const rmgui_chart_frame_t *frames, size_t count,
                          int32_t total, int x, int y, size_t *idx)
{
    if (rect == NULL || frames == NULL || idx == NULL || count == 0 || count > INT32_MAX ||
        total <= 0 || rect->w <= 0 || rect->h <= 0)
        return -1;
    if (x < rect->x || x >= rect->x + rect->w || y < rect->y ||
        y >= rect->y + rect->h)
        return -1;
    int rows = max_depth(frames, count);
    if (rows < 0)
        return -1;
    int d = -1;
    for (int k = 0; k <= rows; ++k)
        if (y >= row_edge(*rect, k, rows) && y < row_edge(*rect, k + 1, rows))
            d = k;
    for (size_t i = 0; i < count; ++i) {
        flame_cell_t cell = frame_cell(frames, count, i, *rect, total);
        if (cell.depth == d && x >= cell.x0 && x < cell.x1) {
            *idx = i;
            return 0;
        }
    }
    return -1;
}

static int flame_valid(const rmgui_chart_flame_view_t *flame)
{
    return flame != NULL && flame->total > 0 && flame->count <= INT32_MAX &&
           (flame->count == 0 || flame->frames != NULL);
}

int rmgui_chart_flame_prepare(const rmgui_ui_t *ui, const rmgui_chart_flame_view_t *flame)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !flame_valid(flame))
        return -1;
    if (!rmgui__ui_has_record_font(ui) || flame->count == 0)
        return 0;
    if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    for (size_t i = 0; i < flame->count; ++i)
        if (rmgui__ui_prepare_text(ui, flame->frames[i].text, flame->frames[i].text_len,
                                   style.font_px) != 0)
            return -1;
    return 0;
}

int rmgui_chart_flame_draw(const rmgui_ui_t *ui, const rmgui_chart_flame_view_t *flame,
                           rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !flame_valid(flame) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_flame_paint_to(ui->target, rect, ui->clip, &style, ui->font, style.font_px,
                               flame->frames, flame->count, flame->total);
    return 0;
}
