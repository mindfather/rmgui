/* layout_internal.h — private seams between the layout kernel's units.
 *
 * Tree invariants every unit relies on, established by rmgui_layout_add_*:
 * links index existing nodes; a node's children are all added after it;
 * depth is bounded by caller work storage;
 * leaves have no children and a SCROLL at most one; a GRID has a declared
 * grid; bound scroll/overlay handles name declared slots; resolved overlay
 * and fitted anchors index earlier nodes.
 *
 * Cache invariants: a node's measure cache is valid exactly when its stored
 * key (measure_avail_w/_h) equals the canonical key of the request; any
 * change that can alter its measurement resets the key to
 * RMGUI__LAYOUT_NO_KEY on the node and every ancestor. A node's published
 * entry in the front snapshot is valid unless its dirty mask holds
 * RMGUI__LAYOUT_DIRTY_ARRANGE; RMGUI__LAYOUT_DIRTY_DESCENDANT on a node means
 * some node below it must be arranged again. */
#ifndef RMGUI_LAYOUT_INTERNAL_H
#define RMGUI_LAYOUT_INTERNAL_H

#include <limits.h>

#include "layout.h"

#define RMGUI__LAYOUT_DIRTY_ARRANGE 1u
#define RMGUI__LAYOUT_DIRTY_DESCENDANT 2u
#define RMGUI__LAYOUT_DIRTY_LAYOUT 4u

#define RMGUI__LAYOUT_FLAG_FOCUSABLE 1u
#define RMGUI__LAYOUT_FLAG_HIDDEN 2u
/* A LAYER with an anchored or fitted child: always re-arranged when reached,
 * because its children's placement reads other nodes' geometry. */
#define RMGUI__LAYOUT_FLAG_ANCHORS 4u
#define RMGUI__LAYOUT_FLAG_QUEUED 8u
#define RMGUI__LAYOUT_FLAG_DAMAGE 16u
#define RMGUI__LAYOUT_FLAG_DIRTY_LINK 32u
/* Temporary membership marks while comparing rebuilt paint lists. */
#define RMGUI__LAYOUT_FLAG_PAINT_PREVIOUS 64u
#define RMGUI__LAYOUT_FLAG_PAINT_NEXT 128u

#define RMGUI__LAYOUT_NO_KEY INT32_MIN

typedef enum { RMGUI_LAYOUT_AXIS_X, RMGUI_LAYOUT_AXIS_Y } rmgui_layout_axis_t;
typedef enum {
    RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP, RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL,
    RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP, RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS,
    RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS
} rmgui_layout_axis_overflow_t;

static inline int rmgui__layout_nonneg(int v) { return v < 0 ? 0 : v; }

static inline int rmgui__layout_clamp(int v, int lo, int hi)
{
    if (v < lo) return lo;
    return v > hi ? hi : v;
}

/* Clamps a 64-bit intermediate into int. */
static inline int rmgui__layout_int(int64_t v)
{
    if (v < INT_MIN) return INT_MIN;
    return v > INT_MAX ? INT_MAX : (int)v;
}

/* A measurement constraint (avail or inner extent) of
 * RMGUI__LAYOUT_UNBOUNDED on an axis imposes no limit there: every node
 * reports its natural extent on that axis (see rmgui__layout_measure_node).
 * A SCROLL node measures its content this way on each scrolling axis. */
#define RMGUI__LAYOUT_UNBOUNDED INT_MAX

/* Constraint `avail` less `used` (margins, insets), at least 0; an unbounded
 * constraint stays unbounded. */
static inline int rmgui__layout_avail_less(int avail, int64_t used)
{
    if (avail == RMGUI__LAYOUT_UNBOUNDED)
        return avail;
    return rmgui__layout_nonneg(rmgui__layout_int((int64_t)avail - used));
}

/* The per-axis policy of a combined overflow spelling (see layout.h). */
static inline rmgui_layout_axis_overflow_t
rmgui__layout_axis_policy(unsigned overflow, rmgui_layout_axis_t axis)
{
    int x = axis == RMGUI_LAYOUT_AXIS_X;
    switch (overflow) {
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_X:
        return x ? RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_Y:
        return x ? RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP : RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
    case RMGUI_LAYOUT_OVERFLOW_WRAP:
        return x ? RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_ELLIPSIS:
        return x ? RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS;
    default:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    }
}

/* Device-pixel scrollbar reserve at this kernel's explicit scale. */
static inline int rmgui__layout_bar_width(int scale_percent)
{
    int width = (RMGUI_SCROLL_BAR_WIDTH * scale_percent + 50) / 100;
    return width > 0 ? width : 1;
}

/* Width reserved for a vertical scrollbar / height for a horizontal one. */
static inline int rmgui__layout_reserve_w(unsigned overflow, int scale_percent)
{
    return rmgui__layout_axis_policy(overflow, RMGUI_LAYOUT_AXIS_Y) ==
           RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL ? rmgui__layout_bar_width(scale_percent) : 0;
}

static inline int rmgui__layout_reserve_h(unsigned overflow, int scale_percent)
{
    return rmgui__layout_axis_policy(overflow, RMGUI_LAYOUT_AXIS_X) ==
           RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL ? rmgui__layout_bar_width(scale_percent) : 0;
}

static inline int rmgui__layout_is_text_leaf(unsigned kind)
{
    return kind == RMGUI_LAYOUT_NODE_KIND_TEXT || kind == RMGUI_LAYOUT_NODE_KIND_BUTTON ||
           kind == RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
}

static inline int rmgui__layout_is_hidden(const rmgui_layout_entry_t *e)
{
    return (e->flags & RMGUI__LAYOUT_FLAG_HIDDEN) != 0;
}

/* A rect with negative extents raised to zero. */
static inline rmgui_rect_t rmgui__layout_rect(int x, int y, int w, int h)
{
    rmgui_rect_t r;
    r.x = x; r.y = y; r.w = rmgui__layout_nonneg(w); r.h = rmgui__layout_nonneg(h);
    return r;
}

static inline rmgui_rect_t rmgui__layout_rect_intersect(rmgui_rect_t a, rmgui_rect_t b)
{
    int64_t x0 = a.x > b.x ? a.x : b.x;
    int64_t y0 = a.y > b.y ? a.y : b.y;
    int64_t ax1 = (int64_t)a.x + a.w, bx1 = (int64_t)b.x + b.w;
    int64_t ay1 = (int64_t)a.y + a.h, by1 = (int64_t)b.y + b.h;
    int64_t x1 = ax1 < bx1 ? ax1 : bx1;
    int64_t y1 = ay1 < by1 ? ay1 : by1;
    return rmgui__layout_rect((int)x0, (int)y0, rmgui__layout_int(x1 - x0),
                              rmgui__layout_int(y1 - y0));
}

static inline int rmgui__layout_rect_equal(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

/* Largest corner radius rmgui__layout_contains_rounded honours. */
#define RMGUI__LAYOUT_ROUNDED_RADIUS_MAX 64

/* 1 when the pixel (x, y) lies inside `box` with its corners rounded to
 * `radius` (clamped to 0 .. RMGUI__LAYOUT_ROUNDED_RADIUS_MAX and half the
 * shorter side), tested at the pixel center; 0 otherwise. */
static inline int rmgui__layout_contains_rounded(rmgui_rect_t box, int radius, int x, int y)
{
    int64_t dx, dy;
    if (x < box.x || y < box.y || x >= (int64_t)box.x + box.w ||
        y >= (int64_t)box.y + box.h)
        return 0;
    if (radius < 0)
        radius = 0;
    if (radius > RMGUI__LAYOUT_ROUNDED_RADIUS_MAX)
        radius = RMGUI__LAYOUT_ROUNDED_RADIUS_MAX;
    if (radius > box.w / 2)
        radius = box.w / 2;
    if (radius > box.h / 2)
        radius = box.h / 2;
    dx = (int64_t)x - box.x;
    dy = (int64_t)y - box.y;
    if (dx >= box.w / 2)
        dx = box.w - 1 - dx;
    if (dy >= box.h / 2)
        dy = box.h - 1 - dy;
    if (dx >= radius || dy >= radius)
        return 1;
    dx = 2 * (radius - dx) - 1;
    dy = 2 * (radius - dy) - 1;
    return dx * dx + dy * dy <= 4 * radius * radius;
}

/* The snapshot arrangement writes: the one not currently published. */
static inline rmgui_layout_snapshot_t *rmgui__layout_back(rmgui_layout_t *k)
{
    return &k->snapshots[k->front ^ 1u];
}

/* Reserves caller-owned scratch slots for one synchronous traversal frame.
 * The caller restores work_used to its saved value on every return. */
static inline int *rmgui__layout_work(rmgui_layout_t *k, size_t count)
{
    int *result;
    if (count > k->work_capacity - k->work_used)
        return NULL;
    result = k->work + k->work_used;
    k->work_used += count;
    return result;
}

/* Adds one node to the current snapshot write set at most once. */
void rmgui__layout_touch(rmgui_layout_t *k, size_t index);

/* Records that node `index` must be arranged again and, when
 * `measure_changed`, that its measurement and every ancestor's must be
 * recomputed; ancestors learn that a descendant needs arranging. */
void rmgui__layout_mark(rmgui_layout_t *k, size_t index, int measure_changed);
/* Invalidates one attached semantic record after layout focus changes. */
void rmgui__layout_a11y_focus(rmgui_layout_t *k, size_t index);
/* Index of the node with `id`, or -1. */
int rmgui__layout_find(const rmgui_layout_t *k, uint64_t id);

/* The outer ceiling one axis' maximum puts on a node (BUTTON adds its
 * insets and scaled scrollbar reserve back to its content-box maximum).
 * Valid only when the axis bound is enabled in max_bound. */
int rmgui__layout_max_outer_w(const rmgui_layout_entry_t *e, int scale_percent);
int rmgui__layout_max_outer_h(const rmgui_layout_entry_t *e, int scale_percent);
/* Largest integer scale of an IMAGE inside (box_w, box_h), at least 1. An
 * RMGUI__LAYOUT_UNBOUNDED axis does not limit it; with neither axis limiting
 * (max_bound included) it is 1. */
int rmgui__layout_image_scale(const rmgui_layout_entry_t *e, int box_w, int box_h);
/* Grid column widths; widths has the declared column_count slots. */
int rmgui__layout_grid_columns(rmgui_layout_t *k, size_t idx, int inner_w,
                               int *widths, size_t *out_count);
/* Grid row heights; heights has at least the node's child_count slots. */
int rmgui__layout_grid_rows(rmgui_layout_t *k, size_t idx, const int *widths,
                            size_t columns, int inner_h, int *heights, int *out_rows);
/* Outer size of node `idx` under an (avail_w, avail_h) constraint, cached
 * per canonical key. -1 only when the text callback fails.
 * An RMGUI__LAYOUT_UNBOUNDED axis yields the natural extent there:
 * preferred, min and max_bound sizes apply as under any constraint; boxes
 * and LAYERs sum or take the largest natural extent of their children, and
 * a wrap HBOX keeps every child on one row; a grid's FIXED and INTRINSIC
 * columns keep their widths and FLEXIBLE columns receive no share (they
 * have no basis); WRAP text does not wrap (the text callback sees max_w 0)
 * and ELLIPSIS text is not truncated; IMAGE (all fits but INTEGER_SCALE)
 * and GRAPHIC fit their aspect to the bounded axis, or take the source
 * size when both axes are unbounded; INTEGER_SCALE follows
 * rmgui__layout_image_scale; a nested SCROLL takes its content's natural
 * extent. */
int rmgui__layout_measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                               int *out_w, int *out_h);

/* Both callbacks use the same node override, or the binding's default. */
static inline const void *rmgui__layout_text_userdata(const rmgui_layout_t *k,
                                                     const rmgui_layout_entry_t *e)
{
    return e->text_measure_userdata ? e->text_measure_userdata : k->measure_text_ud;
}

/* One text-callback measurement; -1 on callback failure or a negative size. */
int rmgui__layout_measure_text(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                               const char *text, int max_w, int *out_w, int *out_h);
/* Size of a text leaf's text inside content width `max_w` under its
 * horizontal overflow policy; RMGUI__LAYOUT_UNBOUNDED is no limit. */
int rmgui__layout_measure_text_leaf(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                                    int max_w, int *out_w, int *out_h);
/* Widest UTF-8 prefix whose width plus the width of U+2026 fits
 * `max_w`, the two measured as separate runs, as rmgui_paint_paragraph
 * paints them: *out_bytes is the prefix length and *out_ellipsis 1, or
 * both 0 when U+2026 alone does not fit. */
int rmgui__layout_measure_ellipsis(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                                   int max_w, int natural_h, int *out_w, int *out_h,
                                   size_t *out_bytes, uint8_t *out_ellipsis);
/* Restores writes from a refused pass, or initializes the back snapshot
 * for a structural change. Successful passes synchronize only their writes. */
void rmgui__layout_snapshot_sync(rmgui_layout_t *k);
/* Resets the back entries of the subtree at `idx` to their ids alone and
 * marks each node's own arrangement invalid. */
void rmgui__layout_hide_subtree(rmgui_layout_t *k, size_t idx);
/* Fills the back snapshot's header, paint order and overlay layers, then
 * publishes it. -1 leaves the front snapshot published. */
int rmgui__layout_publish(rmgui_layout_t *k, size_t root, rmgui_rect_t bounds);
/* Frontmost POPUP or MODAL overlay layer of `snapshot`, or NULL. */
const rmgui_layout_overlay_layer_t *
rmgui__layout_overlay_front(const rmgui_layout_snapshot_t *snapshot);

#endif /* RMGUI_LAYOUT_INTERNAL_H */
