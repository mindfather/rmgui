/* Icicle (flame) charts: on-demand and caller-prepared layouts. */
#include "chart_flame.h"

#include "draw.h"
#include "paint.h"
#include "ui_internal.h"

#include <limits.h>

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

/* A channel moves monotonically by at least one until it stops. At 258
 * steps all channels are stable, and 258 is a multiple of the palette size. */
enum { FLAME_COLOR_STABLE = 258, FLAME_COLOR_COUNT = FLAME_COLOR_STABLE + 6 };

typedef struct {
    unsigned char ready[FLAME_COLOR_COUNT];
    rmgui_color_t colors[FLAME_COLOR_COUNT];
} flame_palette_t;

/* Each depth step blends 1/8 toward the chart surface. */
static rmgui_color_t depth_color(const rmgui_style_resolved_t *rs, int depth)
{
    rmgui_color_t c = rs->series[depth % 6];
    for (int k = 0; k < depth; ++k) {
        rmgui_color_t next = {
            (uint8_t)((c.r * 224 + rs->background.r * 32) / 256),
            (uint8_t)((c.g * 224 + rs->background.g * 32) / 256),
            (uint8_t)((c.b * 224 + rs->background.b * 32) / 256), 255};
        if (next.r == c.r && next.g == c.g && next.b == c.b)
            break;
        c = next;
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

static void paint_cell(rmgui_target_t *target, rmgui_rect_t box, rmgui_rect_t bounds,
                       int depth, const rmgui_style_resolved_t *rs,
                       rmgui_font_t *font, int font_px, const rmgui_chart_frame_t *frame,
                       flame_palette_t *palette)
{
    rmgui_rect_t inner = rmgui_rect_intersect(box, bounds);
    if (inner.w <= 0 || inner.h <= 0)
        return;
    rmgui_color_t fill;
    if (palette != NULL) {
        int key = depth < FLAME_COLOR_STABLE ? depth : FLAME_COLOR_STABLE + depth % 6;
        if (!palette->ready[key]) {
            palette->colors[key] = depth_color(rs, key);
            palette->ready[key] = 1;
        }
        fill = palette->colors[key];
    } else {
        fill = depth_color(rs, depth);
    }
    rmgui_draw_fill_rect_to(target, inner, fill);
    if (font != NULL && frame->text != NULL && frame->text_len > 0 &&
        font_px >= 1 && box.x <= INT_MAX - 2) {
        int lh = rmgui_font_line_height(font_px);
        int64_t ty = (int64_t)box.y + (box.h - (int64_t)lh) / 2;
        if (ty >= INT_MIN && ty <= INT_MAX)
            rmgui_paint_text_to(target, font, box, bounds, box.x + 2, (int)ty,
                               frame->text, frame->text_len, font_px, label_ink(rs, fill));
    }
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
        paint_cell(fb, box, bounds, cell.depth, rs, font, font_px, &frames[i], NULL);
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

/* While preparing, rect.x holds a sibling prefix and rect.y the sum
 * accumulated for this frame's children. rect.h links temporary paths. */
enum { FLAME_PENDING = -3, FLAME_ACTIVE = -2, FLAME_INVALID = -1 };

static int sibling_prefix(int *sum, int value, int limit)
{
    int off = *sum;
    int left = limit - off;
    *sum += value < left ? value : left;
    return off;
}

/* Legacy treats each distinct negative parent as its own root group.
 * Stable radix passes group the nonstandard roots without an unbounded
 * table or comparison sort. The ordinary -1 group needs no sort. */
static void negative_root_prefixes(const rmgui_chart_frame_t *frames,
                                   rmgui_chart_flame_cell_t *cells, int head, int total)
{
    enum { BITS = 4, BINS = 1 << BITS };
    for (unsigned shift = 0; shift < 32; shift += BITS) {
        int heads[BINS], tails[BINS];
        for (int b = 0; b < BINS; ++b)
            heads[b] = -1;
        for (int i = head; i >= 0; i = cells[i].rect.h) {
            unsigned b = ((uint32_t)frames[i].parent >> shift) & (BINS - 1u);
            if (heads[b] < 0)
                heads[b] = i;
            else
                cells[tails[b]].rect.h = i;
            tails[b] = i;
        }
        int *next = &head;
        for (int b = 0; b < BINS; ++b) {
            if (heads[b] >= 0) {
                *next = heads[b];
                next = &cells[tails[b]].rect.h;
            }
        }
        *next = -1;
    }
    int32_t parent = -1;
    int sum = 0;
    for (int i = head; i >= 0; i = cells[i].rect.h) {
        if (frames[i].parent != parent) {
            parent = frames[i].parent;
            sum = 0;
        }
        cells[i].rect.x = sibling_prefix(&sum, frames[i].value, total);
    }
}

static void flame_prefixes(const rmgui_chart_frame_t *frames, size_t count,
                           rmgui_chart_flame_cell_t *cells, int total)
{
    for (size_t i = 0; i < count; ++i)
        cells[i] = (rmgui_chart_flame_cell_t){{0, 0, 0, 0}, FLAME_PENDING};

    int roots = 0, head = -1;
    int *next = &head;
    for (size_t i = 0; i < count; ++i) {
        int32_t parent = frames[i].parent;
        int value = frames[i].value;
        if (value <= 0)
            continue;
        if (parent == -1) {
            cells[i].rect.x = sibling_prefix(&roots, value, total);
        } else if (parent < 0) {
            *next = (int)i;
            next = &cells[i].rect.h;
        } else if ((size_t)parent < count && frames[parent].value > 0) {
            cells[i].rect.x = sibling_prefix(&cells[parent].rect.y, value,
                                             frames[parent].value);
        }
    }
    *next = -1;
    if (head >= 0)
        negative_root_prefixes(frames, cells, head, total);
}

static int flame_spans(const rmgui_chart_frame_t *frames, size_t count,
                       rmgui_chart_flame_cell_t *cells, int width, int total)
{
    int deepest = -1;
    for (size_t i = 0; i < count; ++i) {
        if (cells[i].depth != FLAME_PENDING)
            continue;
        /* Walk toward a known parent, linking the path in reverse so
         * every frame is resolved once, parent before child. Finding an
         * active parent means the entire current path leads to a cycle. */
        int at = (int)i, path = -1;
        while (at >= 0 && (size_t)at < count && cells[at].depth == FLAME_PENDING) {
            cells[at].depth = FLAME_ACTIVE;
            cells[at].rect.h = path;
            path = at;
            at = frames[at].parent;
        }

        int depth = FLAME_INVALID, limit = total;
        rmgui_rect_t span = {0, 0, width, 0};
        if (at < 0) {
            depth = 0;
        } else if ((size_t)at < count && cells[at].depth >= 0) {
            depth = cells[at].depth + 1;
            span = cells[at].rect;
            limit = frames[at].value;
        }

        while (path >= 0) {
            rmgui_chart_flame_cell_t *cell = &cells[path];
            int next = cell->rect.h;
            int value = frames[path].value;
            if (depth < 0) {
                cell->rect = (rmgui_rect_t){0, 0, 0, 0};
                cell->depth = FLAME_INVALID;
            } else {
                if (span.w > 0 && limit > 0 && value > 0) {
                    int off = cell->rect.x;
                    int hi = value < limit - off ? off + value : limit;
                    int left = (int)((int64_t)off * span.w / limit);
                    int right = (int)((int64_t)hi * span.w / limit);
                    span.x += left;
                    span.w = right - left;
                } else {
                    span.w = 0;
                }
                limit = value;
                cell->rect = span;
                cell->depth = depth;
                if (depth > deepest)
                    deepest = depth;
                ++depth;
            }
            path = next;
        }
    }
    return deepest;
}

int rmgui_chart_flame_layout_prepare(rmgui_chart_flame_layout_t *layout,
    const rmgui_chart_flame_view_t *flame, int width, int height,
    rmgui_chart_flame_cell_t *cells, size_t capacity)
{
    if (layout == NULL)
        return -1;
    *layout = (rmgui_chart_flame_layout_t){0};
    if (!flame_valid(flame) || width <= 0 || height <= 0 || capacity < flame->count ||
        (flame->count != 0 && cells == NULL))
        return -1;

    flame_prefixes(flame->frames, flame->count, cells, flame->total);
    int rows = flame_spans(flame->frames, flame->count, cells, width, flame->total);
    rmgui_rect_t rect = {0, 0, width, height};
    for (size_t i = 0; i < flame->count; ++i) {
        int d = cells[i].depth;
        if (d >= 0) {
            cells[i].rect.y = row_edge(rect, d, rows);
            cells[i].rect.h = row_edge(rect, d + 1, rows) - cells[i].rect.y;
        }
    }
    *layout = (rmgui_chart_flame_layout_t){flame->frames, cells, flame->count, width, height};
    return 0;
}

void rmgui_chart_flame_paint_prepared_to(rmgui_target_t *target, int x, int y,
    rmgui_rect_t clip, const rmgui_style_resolved_t *rs, rmgui_font_t *font, int font_px,
    const rmgui_chart_flame_layout_t *layout)
{
    if (target == NULL || rs == NULL || layout == NULL || layout->count == 0 ||
        (int64_t)x + layout->width > INT_MAX || (int64_t)y + layout->height > INT_MAX)
        return;
    rmgui_rect_t bounds = rmgui_rect_intersect(clip,
        (rmgui_rect_t){x, y, layout->width, layout->height});
    if (bounds.w <= 0 || bounds.h <= 0)
        return;

    flame_palette_t palette;
    for (size_t i = 0; i < sizeof palette.ready; ++i)
        palette.ready[i] = 0;
    for (size_t i = 0; i < layout->count; ++i) {
        rmgui_chart_flame_cell_t cell = layout->cells[i];
        if (cell.rect.w <= 0 || cell.rect.h <= 0)
            continue;
        cell.rect.x += x;
        cell.rect.y += y;
        paint_cell(target, cell.rect, bounds, cell.depth, rs, font, font_px,
                   &layout->frames[i], &palette);
    }
}

void rmgui_chart_flame_paint_prepared(rmgui_fb_t *fb, int x, int y, rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs, rmgui_font_t *font, int font_px,
    const rmgui_chart_flame_layout_t *layout)
{
    if (fb == NULL)
        return;
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_flame_paint_prepared_to(&target, x, y, clip, rs, font, font_px, layout);
}

int rmgui_chart_flame_hit_prepared(const rmgui_chart_flame_layout_t *layout,
    int x, int y, size_t *idx)
{
    if (layout == NULL || idx == NULL || x < 0 || y < 0 ||
        x >= layout->width || y >= layout->height)
        return -1;
    for (size_t i = 0; i < layout->count; ++i) {
        rmgui_rect_t rect = layout->cells[i].rect;
        if (x >= rect.x && y >= rect.y && x - rect.x < rect.w && y - rect.y < rect.h) {
            *idx = i;
            return 0;
        }
    }
    return -1;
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
