/* draw.c — blended pixel and run primitives (draw.h). */
#include "draw.h"
#include "draw_internal.h"

#include "draw_math.h"

rmgui_color_t rmgui_draw_blend(rmgui_color_t under, rmgui_color_t top)
{
    uint8_t px[RMGUI_FB_BYTES_PER_PIXEL] = {under.r, under.g, under.b, under.a};
    blend_over(px, top.r, top.g, top.b, top.a);
    return (rmgui_color_t){px[0], px[1], px[2], px[3]};
}

void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t color)
{
    if (fb == NULL || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + 1, color.r, color.g,
               color.b, color.a);
}

void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color)
{
    if (fb == NULL || len <= 0 || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + len, (int64_t)y + 1, color.r, color.g,
               color.b, color.a);
}

void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color)
{
    if (fb == NULL || len <= 0 || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + len, color.r, color.g,
               color.b, color.a);
}

void rmgui__draw_fill_clip(rmgui_fb_t *fb, rmgui_rect_t clip,
                            int64_t x0, int64_t y0, int64_t x1, int64_t y1,
                            rmgui_color_t color)
{
    int left, right, top, bottom;
    if (fb == NULL || color.a == 0 ||
        !rmgui__clip_span(x0, x1, clip.x, clip.w, fb->width, &left, &right) ||
        !rmgui__clip_span(y0, y1, clip.y, clip.h, fb->height, &top, &bottom))
        return;
    blend_rect(fb, left, top, right, bottom, color.r, color.g, color.b, color.a);
}

#ifndef RMGUI_CONTOUR_VISIT
#define RMGUI_CONTOUR_VISIT() ((void)0)
#endif

/* Sort only intersections: edge metadata stays in its fixed slots. */
static void crossing_set(rmgui_draw_crossing_t *p, int64_t column, int delta, int exact)
{
    p->column = column;
    p->delta = delta;
    p->exact = exact;
}

static void crossing_swap(rmgui_draw_crossing_t *a, rmgui_draw_crossing_t *b)
{
    int64_t column = a->column;
    int delta = a->delta, exact = a->exact;
    size_t edge = a->edge;
    crossing_set(a, b->column, b->delta, b->exact);
    crossing_set(b, column, delta, exact);
    a->edge = b->edge;
    b->edge = edge;
}

static void crossing_sift(rmgui_draw_crossing_t *a, size_t n, size_t root)
{
    while (root < n / 2) {
        RMGUI_CONTOUR_VISIT();
        size_t child = root * 2 + 1;
        if (child + 1 < n && a[child].column < a[child + 1].column)
            ++child;
        if (a[root].column >= a[child].column)
            return;
        crossing_swap(&a[root], &a[child]);
        root = child;
    }
}

static void crossing_heap_sort(rmgui_draw_crossing_t *a, size_t n)
{
    for (size_t i = n / 2; i != 0; --i)
        crossing_sift(a, n, i - 1);
    for (size_t i = n; i > 1; --i) {
        crossing_swap(&a[0], &a[i - 1]);
        crossing_sift(a, i - 1, 0);
    }
}

/* Coherent sample rows need only local swaps. Cap insertion work so
 * arbitrary crossings retain the heap sort's O(n log n) upper bound. */
static void crossing_sort(rmgui_draw_crossing_t *a, size_t n)
{
    size_t budget = n;
    for (size_t i = 1; i < n; ++i) {
        size_t j = i;
        while (j != 0 && a[j - 1].column > a[j].column) {
            RMGUI_CONTOUR_VISIT();
            if (budget == 0) {
                crossing_heap_sort(a, n);
                return;
            }
            --budget;
            crossing_swap(&a[j - 1], &a[j]);
            --j;
        }
    }
}

static int32_t edge_top(const rmgui_draw_crossing_t *edge)
{
    return edge->ay < edge->by ? edge->ay : edge->by;
}

static int32_t edge_bottom(const rmgui_draw_crossing_t *edge)
{
    return edge->ay > edge->by ? edge->ay : edge->by;
}

static void edge_order_sift(rmgui_draw_crossing_t *edges, size_t n, size_t root)
{
    while (root < n / 2) {
        size_t child = root * 2 + 1;
        RMGUI_CONTOUR_VISIT();
        if (child + 1 < n &&
            edge_top(&edges[edges[child].order]) < edge_top(&edges[edges[child + 1].order]))
            ++child;
        if (edge_top(&edges[edges[root].order]) >= edge_top(&edges[edges[child].order]))
            return;
        size_t order = edges[root].order;
        edges[root].order = edges[child].order;
        edges[child].order = order;
        root = child;
    }
}

static void edge_order_sort(rmgui_draw_crossing_t *edges, size_t n)
{
    for (size_t i = n / 2; i != 0; --i)
        edge_order_sift(edges, n, i - 1);
    for (size_t i = n; i > 1; --i) {
        size_t order = edges[0].order;
        edges[0].order = edges[i - 1].order;
        edges[i - 1].order = order;
        edge_order_sift(edges, i - 1, 0);
    }
}

static size_t contour_crossings(size_t n, size_t active, int64_t y,
    rmgui_draw_crossing_t *out, size_t *horizontal)
{
    *horizontal = n;
    for (size_t pos = 0; pos < active; ++pos) {
        size_t i = out[pos].edge;
        RMGUI_CONTOUR_VISIT();
        int64_t ax = out[i].ax, ay = out[i].ay;
        int64_t bx = out[i].bx, by = out[i].by;
        if (ay == by) {
            if (y == ay && ax != bx) {
                out[i].horizontal_next = *horizontal;
                *horizontal = i;
            }
            crossing_set(&out[pos], floor_div(ax - 8, 16), 0, 0);
            continue;
        }
        int delta = by > ay ? 1 : -1;
        if (ay > by) {
            int64_t t = ax; ax = bx; bx = t;
            t = ay; ay = by; by = t;
        }
        int64_t d = (by - ay) * 16;
        int64_t numerator = (ax - 8) * (by - ay) + (y - ay) * (bx - ax);
        int inside = y >= ay && y < by;
        crossing_set(&out[pos], floor_div(numerator, d),
            inside ? delta : 0, inside && numerator % d == 0);
    }
    crossing_sort(out, active);
    return active;
}

static int64_t contour_boundary_winding(size_t active,
    int64_t x, int64_t y, rmgui_draw_crossing_t *edges)
{
    for (size_t pos = 0; pos < active; ++pos) {
        size_t i = edges[pos].edge;
        edges[edges[i].contour].winding = 0;
        edges[edges[i].contour].boundary = 0;
    }
    for (size_t pos = 0; pos < active; ++pos) {
        size_t i = edges[pos].edge;
        RMGUI_CONTOUR_VISIT();
        int64_t ax = edges[i].ax, ay = edges[i].ay;
        int64_t bx = edges[i].bx, by = edges[i].by;
        rmgui_draw_crossing_t *contour = &edges[edges[i].contour];
        int64_t cross = (bx - ax) * (y - ay) - (by - ay) * (x - ax);
        if (cross == 0 && x >= (ax < bx ? ax : bx) && x <= (ax > bx ? ax : bx) &&
            y >= (ay < by ? ay : by) && y <= (ay > by ? ay : by))
            contour->boundary = 1;
        if (ay <= y && by > y && cross > 0) ++contour->winding;
        if (by <= y && ay > y && cross < 0) --contour->winding;
    }
    int64_t total = 0;
    for (size_t pos = 0; pos < active; ++pos) {
        size_t i = edges[pos].edge;
        rmgui_draw_crossing_t *contour = &edges[edges[i].contour];
        if (!contour->boundary) total += contour->winding;
        contour->winding = 0;
    }
    return total;
}

static int contour_filled(int64_t winding, rmgui_draw_fill_rule_t rule)
{
    return rule == RMGUI_DRAW_FILL_NONZERO ? winding != 0 : winding % 2 != 0;
}

static void contour_add_span(uint16_t *coverage, int first, int end)
{
    while (first < end) {
        int pixel = first / 16;
        int stop = (pixel + 1) * 16 < end ? (pixel + 1) * 16 : end;
        coverage[pixel] = (uint16_t)(coverage[pixel] + stop - first);
        first = stop;
    }
}

static void contour_cover_spans(size_t active,
    rmgui_draw_crossing_t *crossings, size_t count, int64_t y,
    int64_t first, int64_t end, rmgui_draw_fill_rule_t rule, uint16_t *coverage)
{
    size_t edge = 0;
    int64_t winding = 0, cursor = first;
    while (edge < count && crossings[edge].column < first)
        winding += crossings[edge++].delta;
    while (cursor < end) {
        int64_t column = edge < count ? crossings[edge].column : end;
        int64_t stop = column < end ? column : end;
        if (cursor < stop) {
            if (contour_filled(winding, rule))
                contour_add_span(coverage, (int)(cursor - first), (int)(stop - first));
            cursor = stop;
        }
        if (cursor == end)
            break;
        int exact = 0;
        int64_t after = winding;
        while (edge < count && crossings[edge].column == column) {
            exact |= crossings[edge].exact;
            after += crossings[edge++].delta;
        }
        int64_t sample = exact ?
            contour_boundary_winding(active, cursor * 16 + 8, y, crossings) : winding;
        if (contour_filled(sample, rule))
            ++coverage[(size_t)(cursor - first) / 16];
        winding = after;
        ++cursor;
    }
}

int rmgui_draw_aa_contours(rmgui_fb_t *fb, rmgui_rect_t clip,
    const rmgui_draw_vertex_t *v, size_t n, rmgui_draw_fill_rule_t rule,
    rmgui_color_t color, rmgui_draw_mode_t mode,
    rmgui_draw_crossing_t *crossings, size_t capacity)
{
    if (fb == NULL || (n != 0 && (v == NULL || crossings == NULL || !v[0].move)) ||
        capacity < n || (uint64_t)n > INT64_MAX ||
        (rule != RMGUI_DRAW_FILL_NONZERO && rule != RMGUI_DRAW_FILL_EVEN_ODD) ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return -1;
    if (n == 0 || color.a == 0 || fb->pixels == NULL)
        return 0;
    int64_t x0 = INT64_MAX, y0 = INT64_MAX, x1 = INT64_MIN, y1 = INT64_MIN;
    size_t first = 0;
    for (size_t i = 0; i < n; ++i) {
        int64_t x = cover_q8(v[i].point.x_q16), y = cover_q8(v[i].point.y_q16);
        if (v[i].move) first = i;
        size_t next = i + 1 < n && !v[i + 1].move ? i + 1 : first;
        crossings[i].ax = (int32_t)x;
        crossings[i].ay = (int32_t)y;
        crossings[i].bx = (int32_t)cover_q8(v[next].point.x_q16);
        crossings[i].by = (int32_t)cover_q8(v[next].point.y_q16);
        crossings[i].contour = first;
        crossings[i].order = i;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    int left, right, top, bottom;
    if (!rmgui__clip_span(floor_div(x0, 256), floor_div(x1, 256) + 1,
            clip.x, clip.w, fb->width, &left, &right) ||
        !rmgui__clip_span(floor_div(y0, 256), floor_div(y1, 256) + 1,
            clip.y, clip.h, fb->height, &top, &bottom))
        return 0;
    const uint8_t rgba[4] = {color.r, color.g, color.b, 255};
    uint32_t opaque;
    memcpy(&opaque, rgba, sizeof opaque);
    edge_order_sort(crossings, n);
    size_t active = 0, scheduled = 0;
    for (int y = top; y < bottom; ++y) {
        int64_t sample_top = (int64_t)y * 256 + 8;
        int64_t sample_bottom = sample_top + 240;
        size_t retained = 0;
        for (size_t pos = 0; pos < active; ++pos) {
            RMGUI_CONTOUR_VISIT();
            size_t i = crossings[pos].edge;
            if (edge_bottom(&crossings[i]) >= sample_top)
                crossings[retained++].edge = i;
        }
        active = retained;
        while (scheduled < n && edge_top(&crossings[crossings[scheduled].order]) <= sample_bottom) {
            size_t i = crossings[scheduled++].order;
            if (edge_bottom(&crossings[i]) >= sample_top)
                crossings[active++].edge = i;
        }
        if (active == 0)
            continue;
        for (int tile = left; tile < right;) {
            int width = right - tile < 1024 ? right - tile : 1024;
            uint16_t coverage[1024] = {0};
            for (int sy = 0; sy < 16; ++sy) {
                int64_t sample_y = (int64_t)y * 256 + 8 + 16 * sy;
                size_t horizontal;
                size_t count = contour_crossings(n, active, sample_y, crossings, &horizontal);
                if (horizontal == n) {
                    contour_cover_spans(active, crossings, count, sample_y,
                        (int64_t)tile * 16, (int64_t)(tile + width) * 16, rule, coverage);
                    continue;
                }
                size_t edge = 0;
                int64_t winding = 0;
                for (int sx = 0; sx < width * 16; ++sx) {
                    int64_t k = (int64_t)tile * 16 + sx;
                    while (edge < count && crossings[edge].column < k)
                        winding += crossings[edge++].delta;
                    int boundary = 0;
                    for (size_t e = edge; e < count && crossings[e].column == k; ++e)
                        boundary |= crossings[e].exact > 0;
                    for (size_t e = horizontal; e != n && !boundary;
                            e = crossings[e].horizontal_next) {
                        const rmgui_draw_crossing_t *h = &crossings[e];
                        int64_t lo = h->ax < h->bx ? h->ax : h->bx;
                        int64_t hi = h->ax > h->bx ? h->ax : h->bx;
                        boundary = k >= ceil_div(lo - 8, 16) && k <= floor_div(hi - 8, 16);
                    }
                    int64_t sample_winding = boundary ?
                        contour_boundary_winding(active, k * 16 + 8, sample_y, crossings) : winding;
                    int inside = rule == RMGUI_DRAW_FILL_NONZERO ? sample_winding != 0 :
                        sample_winding % 2 != 0;
                    if (inside)
                        ++coverage[sx / 16];
                }
            }
            for (int x = 0; x < width; ++x) {
                unsigned alpha = (color.a * coverage[x] + 128u) / 256u;
                uint8_t *pixel = fb->pixels +
                    ((size_t)y * (size_t)fb->width + (size_t)(tile + x)) * 4;
                if (mode == RMGUI_DRAW_MODE_OVER) {
                    blend_over(pixel, color.r, color.g, color.b, (uint8_t)alpha);
                } else {
                    uint32_t d;
                    memcpy(&d, pixel, sizeof d);
                    d = premul_add(d, premul_scale(opaque, alpha));
                    memcpy(pixel, &d, sizeof d);
                }
            }
            tile += width;
        }
    }
    return 0;
}
