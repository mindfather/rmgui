#include "splitter.h"
#include <limits.h>
#include "paint_internal.h"
#include "ui_internal.h"

static int overlap(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return an != 0 && bn != 0 && (x <= y ? y - x < an : x - y < bn);
}

static int valid(const rmgui_splitter_t *s)
{
    int64_t sum = 0, preferred = 0;
    size_t bytes, config;
    if (s == NULL || s->panes == NULL || s->sizes == NULL || s->work == NULL ||
        s->count < 2 || s->count > INT_MAX || s->count > SIZE_MAX / sizeof *s->panes ||
        s->count > SIZE_MAX / sizeof *s->sizes ||
        (s->axis != RMGUI_SPLITTER_HORIZONTAL && s->axis != RMGUI_SPLITTER_VERTICAL) ||
        s->gutter < 1 || s->hit_slop < 1 || s->snap < 0 || s->step < 1 ||
        s->active >= s->count - 1)
        return 0;
    bytes = s->count * sizeof *s->sizes;
    config = s->count * sizeof *s->panes;
    if (overlap(s->sizes, bytes, s->work, bytes) ||
        overlap(s->panes, config, s->sizes, bytes) ||
        overlap(s->panes, config, s->work, bytes) ||
        overlap(s, sizeof *s, s->sizes, bytes) ||
        overlap(s, sizeof *s, s->work, bytes) ||
        overlap(s, sizeof *s, s->panes, config))
        return 0;
    for (size_t i = 0; i < s->count; ++i) {
        const rmgui_splitter_pane_t *p = &s->panes[i];
        if (p->minimum < 0 || p->maximum < p->minimum || p->preferred < 1 ||
            p->preferred < p->minimum || p->preferred > p->maximum ||
            p->collapsible > 1 || (p->collapsible && p->minimum == 0) ||
            s->sizes[i] < 0 || s->sizes[i] > p->maximum ||
            (s->sizes[i] < p->minimum && !(p->collapsible && s->sizes[i] == 0)))
            return 0;
        sum += s->sizes[i];
        preferred += p->preferred;
    }
    return sum > 0 && preferred <= INT_MAX &&
        sum + (int64_t)(s->count - 1) * s->gutter <= INT_MAX;
}

int rmgui_splitter_init(rmgui_splitter_t *self, rmgui_splitter_axis_t axis,
    const rmgui_splitter_pane_t *panes, int *sizes, int *work, size_t count,
    size_t capacity, int gutter, int hit_slop, int snap, int step)
{
    rmgui_splitter_t s = {0};
    if (self == NULL || capacity < count) return -1;
    s.panes = panes; s.sizes = sizes; s.work = work; s.count = count;
    s.axis = axis; s.gutter = gutter; s.hit_slop = hit_slop;
    s.snap = snap; s.step = step;
    if (!valid(&s) || overlap(self, sizeof *self, panes, count * sizeof *panes) ||
        overlap(self, sizeof *self, sizes, count * sizeof *sizes) ||
        overlap(self, sizeof *self, work, count * sizeof *work)) return -1;
    *self = s;
    return 0;
}

static int collapsed(const rmgui_splitter_t *s, size_t i, int reset)
{
    return !reset && s->panes[i].collapsible && s->sizes[i] == 0;
}

static int weight(const rmgui_splitter_t *s, size_t i, int reset)
{
    return (reset ? s->panes[i].preferred : s->sizes[i]) - s->panes[i].minimum;
}

static int resize(rmgui_splitter_t *s, int total, int reset, int *changed)
{
    int64_t low = 0, high = 0, remaining;
    if (!valid(s) || total < 0) return -1;
    remaining = (int64_t)total - (int64_t)(s->count - 1) * s->gutter;
    for (size_t i = 0; i < s->count; ++i) if (!collapsed(s, i, reset)) {
        low += s->panes[i].minimum;
        high += s->panes[i].maximum;
    }
    /* At least one positive pane remains, preserving the initialized contract. */
    if (remaining < low || remaining > high || remaining <= 0) return -1;
    for (size_t i = 0; i < s->count; ++i)
        s->work[i] = collapsed(s, i, reset) ? 0 : s->panes[i].minimum;
    remaining -= low;
    while (remaining > 0) {
        int64_t weights = 0, used = 0, round = remaining;
        int capped = 0, uniform = 0;
        size_t eligible = 0;
        for (size_t i = 0; i < s->count; ++i)
            if (!collapsed(s, i, reset) && s->work[i] < s->panes[i].maximum) {
                weights += weight(s, i, reset);
                ++eligible;
            }
        if (weights == 0) { weights = (int64_t)eligible; uniform = 1; }
        for (size_t i = 0; i < s->count; ++i) {
            int64_t amount, room, pane_weight;
            if (collapsed(s, i, reset) || s->work[i] == s->panes[i].maximum) continue;
            pane_weight = uniform ? 1 : weight(s, i, reset);
            amount = round * pane_weight / weights;
            room = (int64_t)s->panes[i].maximum - s->work[i];
            if (amount >= room) { amount = room; capped = 1; }
            s->work[i] += (int)amount;
            used += amount;
        }
        remaining -= used;
        if (!capped) {
            for (size_t i = 0; i < s->count && remaining > 0; ++i)
                if (!collapsed(s, i, reset) && s->work[i] < s->panes[i].maximum) {
                    ++s->work[i]; --remaining;
                }
        }
    }
    for (size_t i = 0; i < s->count; ++i) {
        if (changed != NULL && s->sizes[i] != s->work[i]) *changed = 1;
        s->sizes[i] = s->work[i];
    }
    s->capture = s->touch = 0;
    s->states = (unsigned char)(s->states & ~RMGUI_STYLE_STATE_PRESSED);
    return 0;
}

int rmgui_splitter_resize(rmgui_splitter_t *s, int total) { return resize(s, total, 0, NULL); }
int rmgui_splitter_reset(rmgui_splitter_t *s, int total) { return resize(s, total, 1, NULL); }

static int geometry(const rmgui_splitter_t *s, rmgui_rect_t r)
{
    int64_t total;
    if (!valid(s) || r.w < 0 || r.h < 0 ||
        (int64_t)r.x + r.w > INT_MAX || (int64_t)r.y + r.h > INT_MAX) return 0;
    total = (int64_t)(s->count - 1) * s->gutter;
    for (size_t i = 0; i < s->count; ++i) total += s->sizes[i];
    return total == (s->axis == RMGUI_SPLITTER_HORIZONTAL ? r.w : r.h);
}

static rmgui_rect_t slice(const rmgui_splitter_t *s, rmgui_rect_t r,
    int64_t offset, int64_t extent, int hit)
{
    if (hit) {
        int64_t end = offset + extent + s->hit_slop;
        int main_size = s->axis == RMGUI_SPLITTER_HORIZONTAL ? r.w : r.h;
        offset -= s->hit_slop;
        if (offset < 0) offset = 0;
        if (end > main_size) end = main_size;
        extent = end - offset;
    }
    if (s->axis == RMGUI_SPLITTER_HORIZONTAL) {
        r.x = (int)((int64_t)r.x + offset); r.w = (int)extent;
    } else {
        r.y = (int)((int64_t)r.y + offset); r.h = (int)extent;
    }
    return r;
}

static rmgui_rect_t part(const rmgui_splitter_t *s, rmgui_rect_t r, size_t i, int divider, int hit)
{
    int64_t offset = 0;
    for (size_t j = 0; j < i; ++j) offset += (int64_t)s->sizes[j] + s->gutter;
    if (divider) offset += s->sizes[i];
    return slice(s, r, offset, divider ? s->gutter : s->sizes[i], divider && hit);
}

rmgui_rect_t rmgui_splitter_pane_rect(const rmgui_splitter_t *s, rmgui_rect_t r, size_t i)
{
    if (!geometry(s, r) || i >= s->count) return (rmgui_rect_t){0, 0, 0, 0};
    return part(s, r, i, 0, 0);
}

rmgui_rect_t rmgui_splitter_divider_rect(const rmgui_splitter_t *s, rmgui_rect_t r, size_t i, int hit)
{
    if (!geometry(s, r) || i >= s->count - 1) return (rmgui_rect_t){0, 0, 0, 0};
    return part(s, r, i, 1, hit);
}

static int output_overlap(const rmgui_splitter_t *s, const void *p, size_t bytes)
{
    return overlap(p, bytes, s, sizeof *s) ||
        overlap(p, bytes, s->panes, s->count * sizeof *s->panes) ||
        overlap(p, bytes, s->sizes, s->count * sizeof *s->sizes) ||
        overlap(p, bytes, s->work, s->count * sizeof *s->work);
}

int rmgui_splitter_layout(const rmgui_splitter_t *s,
    rmgui_layout_node_t *container, rmgui_layout_node_t *panes, size_t capacity)
{
    size_t bytes;
    if (!valid(s) || container == NULL || panes == NULL || capacity < s->count ||
        s->count > SIZE_MAX / sizeof *panes || s->gutter > INT16_MAX) return -1;
    bytes = s->count * sizeof *panes;
    if (overlap(container, sizeof *container, panes, bytes) ||
        output_overlap(s, container, sizeof *container) || output_overlap(s, panes, bytes)) return -1;
    /* These leaf kinds interpret maximum as content size / scale, not an
     * exact outer extent. Put them inside an ordinary pane container. */
    for (size_t i = 0; i < s->count; ++i)
        if (panes[i].kind == RMGUI_LAYOUT_NODE_KIND_BUTTON ||
            (panes[i].kind == RMGUI_LAYOUT_NODE_KIND_IMAGE &&
             panes[i].image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE)) return -1;
    container->kind = s->axis == RMGUI_SPLITTER_HORIZONTAL ?
        RMGUI_LAYOUT_NODE_KIND_HBOX : RMGUI_LAYOUT_NODE_KIND_VBOX;
    container->pad_l = container->pad_t = container->pad_r = container->pad_b = 0;
    container->gap = s->gutter;
    container->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    container->main_align = RMGUI_LAYOUT_MAIN_ALIGN_START;
    container->overflow = RMGUI_LAYOUT_OVERFLOW_CLIP;
    for (size_t i = 0; i < s->count; ++i) {
        panes[i].flex = 0; panes[i].hidden = 0;
        panes[i].mar_l = panes[i].mar_t = panes[i].mar_r = panes[i].mar_b = 0;
        if (s->axis == RMGUI_SPLITTER_HORIZONTAL) {
            panes[i].preferred_w = panes[i].min_w = panes[i].max_w = s->sizes[i];
            panes[i].max_bound |= RMGUI_LAYOUT_BOUND_W;
        } else {
            panes[i].preferred_h = panes[i].min_h = panes[i].max_h = s->sizes[i];
            panes[i].max_bound |= RMGUI_LAYOUT_BOUND_H;
        }
    }
    return 0;
}

static size_t hit_divider(const rmgui_splitter_t *s, rmgui_rect_t r, int x, int y)
{
    int64_t offset = 0;
    for (size_t i = 0; i < s->count - 1; ++i) {
        offset += s->sizes[i];
        if (rmgui__paint_contains(slice(s, r, offset, s->gutter, 1), x, y)) return i;
        offset += s->gutter;
    }
    return s->count;
}

static int pane_accepts(const rmgui_splitter_pane_t *p, int size)
{
    return (size >= p->minimum && size <= p->maximum) || (size == 0 && p->collapsible);
}

static int pair_move(rmgui_splitter_t *s, size_t i, int64_t desired)
{
    const rmgui_splitter_pane_t *a = &s->panes[i], *b = &s->panes[i + 1];
    int sum = s->sizes[i] + s->sizes[i + 1];
    int64_t low = a->minimum, high = a->maximum, chosen = s->sizes[i];
    int left = a->collapsible && pane_accepts(b, sum);
    int right = b->collapsible && pane_accepts(a, sum);
    if ((int64_t)sum - b->maximum > low) low = (int64_t)sum - b->maximum;
    if ((int64_t)sum - b->minimum < high) high = (int64_t)sum - b->minimum;
    if (left && desired <= s->snap) chosen = 0;
    else if (right && desired >= (int64_t)sum - s->snap) chosen = sum;
    else if (low <= high) chosen = desired < low ? low : desired > high ? high : desired;
    else if (left && right) chosen = desired <= sum / 2 ? 0 : sum;
    else if (left) chosen = 0;
    else if (right) chosen = sum;
    if (chosen == s->sizes[i]) return 0;
    s->sizes[i] = (int)chosen; s->sizes[i + 1] = sum - (int)chosen;
    return 1;
}

int rmgui_splitter_set(rmgui_splitter_t *s, size_t divider, int leading_size)
{
    if (!valid(s) || divider >= s->count - 1 || leading_size < 0) return -1;
    (void)pair_move(s, divider, leading_size);
    s->active = divider;
    s->capture = s->touch = 0;
    s->states = (unsigned char)(s->states & ~RMGUI_STYLE_STATE_PRESSED);
    return 0;
}

static void flag(rmgui_splitter_t *s, unsigned bit, int on)
{
    s->states = (unsigned char)(on ? s->states | bit : s->states & ~bit);
}

rmgui_input_result_t rmgui_splitter_input(rmgui_splitter_t *s,
    rmgui_rect_t rect, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    unsigned char before;
    int changed = 0, x = 0, y = 0, pointer = 0, press = 0, release = 0;
    int enabled;
    size_t hit = 0, old_active;
    if (in == NULL || !geometry(s, rect)) return result;
    before = s->states; old_active = s->active;
    enabled = !(s->states & RMGUI_STYLE_STATE_DISABLED);
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (s->capture && s->touch) break;
        x = in->u.pointer.x; y = in->u.pointer.y; pointer = 1;
        press = in->kind == RMGUI_INPUT_KIND_POINTER_PRESS;
        release = in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
        break;
    case RMGUI_INPUT_KIND_TOUCH_DOWN:
    case RMGUI_INPUT_KIND_TOUCH_MOVE:
    case RMGUI_INPUT_KIND_TOUCH_UP:
        if (s->capture && (!s->touch || s->touch_id != in->u.touch.id)) break;
        x = in->u.touch.x; y = in->u.touch.y; pointer = 1;
        press = in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN;
        release = in->kind == RMGUI_INPUT_KIND_TOUCH_UP;
        break;
    case RMGUI_INPUT_KIND_TOUCH_CANCEL:
        if (s->touch && s->touch_id == in->u.touch.id) s->capture = s->touch = 0;
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!s->touch) s->capture = 0;
        flag(s, RMGUI_STYLE_STATE_HOVER, 0);
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
        flag(s, RMGUI_STYLE_STATE_FOCUSED, 1); result.consumed = 1; break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        flag(s, RMGUI_STYLE_STATE_FOCUSED, 0); s->capture = s->touch = 0;
        result.consumed = 1; break;
    case RMGUI_INPUT_KIND_KEY:
        if (enabled) {
            int64_t desired = s->sizes[s->active];
            int used = 1;
            switch (in->u.key.key) {
            case RMGUI_INPUT_KEY_HOME: desired = INT_MIN; break;
            case RMGUI_INPUT_KEY_END: desired = INT_MAX; break;
            case RMGUI_INPUT_KEY_LEFT:
                if (s->axis == RMGUI_SPLITTER_HORIZONTAL) desired -= s->step; else used = 0;
                break;
            case RMGUI_INPUT_KEY_RIGHT:
                if (s->axis == RMGUI_SPLITTER_HORIZONTAL) desired += s->step; else used = 0;
                break;
            case RMGUI_INPUT_KEY_UP:
                if (s->axis == RMGUI_SPLITTER_VERTICAL) desired -= s->step; else used = 0;
                break;
            case RMGUI_INPUT_KEY_DOWN:
                if (s->axis == RMGUI_SPLITTER_VERTICAL) desired += s->step; else used = 0;
                break;
            default: used = 0; break;
            }
            if (used) { changed = pair_move(s, s->active, desired); result.consumed = 1; }
        }
        break;
    default: break;
    }
    if (!enabled) s->capture = s->touch = 0;
    if (pointer) {
        hit = hit_divider(s, rect, x, y);
        flag(s, RMGUI_STYLE_STATE_HOVER, hit < s->count);
        result.consumed = (unsigned char)(hit < s->count || s->capture);
        if (press && hit < s->count && !enabled) result.kind = RMGUI_INPUT_RESULT_REFUSED;
        if (press && hit < s->count && enabled && !s->capture) {
            s->active = hit;
            flag(s, RMGUI_STYLE_STATE_FOCUSED, 1);
            if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && in->u.pointer.clicks >= 2) {
                int total = s->axis == RMGUI_SPLITTER_HORIZONTAL ? rect.w : rect.h;
                (void)resize(s, total, 1, &changed);
            } else {
                s->capture = 1;
                s->touch = (unsigned char)(in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN);
                if (s->touch) s->touch_id = in->u.touch.id;
                s->drag_origin = s->axis == RMGUI_SPLITTER_HORIZONTAL ? x : y;
                s->drag_size = s->sizes[s->active];
            }
        }
        if (s->capture) {
            int coordinate = s->axis == RMGUI_SPLITTER_HORIZONTAL ? x : y;
            changed |= pair_move(s, s->active, (int64_t)s->drag_size + coordinate - s->drag_origin);
            if (release) s->capture = s->touch = 0;
        }
    }
    flag(s, RMGUI_STYLE_STATE_PRESSED, s->capture);
    if (changed) { result.kind = RMGUI_INPUT_RESULT_CHANGE; result.value = (int)s->active; }
    result.captured = s->capture;
    result.repaint = (unsigned char)(changed || before != s->states || old_active != s->active);
    if (enabled && ((s->states & RMGUI_STYLE_STATE_HOVER) || s->capture))
        result.cursor = s->axis == RMGUI_SPLITTER_HORIZONTAL ? RMGUI_CURSOR_RESIZE_EW : RMGUI_CURSOR_RESIZE_NS;
    return result;
}

static int paint_splitter(rmgui_target_t *target,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_splitter_t *s)
{
    const rmgui_style_ext_resolved_property_t *line, *background, *focus;
    int64_t offset = 0;
    if (target == NULL || style == NULL || !geometry(s, rect)) return -1;
    line = rmgui_style_ext_get_name(style, "line");
    if (line == NULL || line->kind != RMGUI_STYLE_EXT_COLOR) return -1;
    background = rmgui_style_ext_get_name(style, "background");
    focus = rmgui_style_ext_get_name(style, "focus");
    clip = rmgui_rect_intersect(rect, clip);
    for (size_t i = 0; i < s->count - 1; ++i) {
        offset += s->sizes[i];
        rmgui_rect_t r = slice(s, rect, offset, s->gutter, 0), stroke = r;
        offset += s->gutter;
        if (background && background->kind == RMGUI_STYLE_EXT_COLOR)
            rmgui__paint_rule_to(target, r.x, r.y, r.w, r.h, clip, background->color);
        if (s->axis == RMGUI_SPLITTER_HORIZONTAL) { stroke.x += r.w / 2; stroke.w = 1; }
        else { stroke.y += r.h / 2; stroke.h = 1; }
        rmgui__paint_rule_to(target, stroke.x, stroke.y, stroke.w, stroke.h, clip, line->color);
        if (i == s->active && (s->states & RMGUI_STYLE_STATE_FOCUSED) &&
            focus && focus->kind == RMGUI_STYLE_EXT_COLOR)
            rmgui__paint_outline_to(target, r, clip, focus->color);
    }
    return 0;
}

void rmgui_splitter_paint_to(rmgui_target_t *target,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_splitter_t *s)
{
    (void)paint_splitter(target, style, rect, clip, s);
}

void rmgui_splitter_paint(rmgui_fb_t *fb,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_splitter_t *s)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_splitter_paint_to(&target, style, rect, clip, s);
}

int rmgui_splitter_draw(const rmgui_ui_t *ui, const rmgui_splitter_t *splitter,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t box)
{
    if (!ui) return -1;
    return paint_splitter(ui->target, style, box, ui->clip, splitter);
}
