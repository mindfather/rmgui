#include "model_internal.h"
#include <limits.h>
#include <string.h>

static int model_valid(const rmgui_model_t *m)
{
    return m && m->get && m->find && m->count < SIZE_MAX &&
        (m->prefix || m->fixed_height > 0);
}
static int height(const rmgui_model_t *m, size_t i, int64_t *out)
{
    int64_t n;
    if (!model_valid(m) || i > m->count) return -1;
    if (m->prefix) {
        if (m->prefix(m->user, i, &n) != 0 || n < 0 || (i == 0 && n)) return -1;
    } else {
        if (i > (uint64_t)INT64_MAX / (unsigned)m->fixed_height) return -1;
        n = (int64_t)i * m->fixed_height;
    }
    *out = n;
    return 0;
}
static int row_get(const rmgui_model_t *m, size_t row, rmgui_model_row_t *out)
{
    rmgui_model_row_t value;
    if (!model_valid(m) || row >= m->count ||
        m->get(m->user, row, 0, &value) || value.id == RMGUI_MODEL_NO_ID ||
        (!value.text && value.length)) return -1;
    *out = value;
    return 0;
}
int rmgui_model_init(rmgui_model_t *out, void *user, size_t count, int fixed,
    rmgui_model_get_fn get, rmgui_model_find_fn find, rmgui_model_prefix_fn prefix)
{
    rmgui_model_t m = {0};
    int64_t total;
    m.user = user; m.count = count; m.fixed_height = fixed;
    m.get = get; m.find = find; m.prefix = prefix; m.generation = 1;
    if (!out || !model_valid(&m) || height(&m, count, &total)) return -1;
    *out = m;
    return 0;
}
static int mark(rmgui_model_t *m, size_t first, size_t n, unsigned fields)
{
    if (!model_valid(m) || !n || m->generation == UINT64_MAX) return -1;
    m->changed_first = first; m->changed_count = n;
    m->changed_fields = fields; ++m->generation;
    return 0;
}
int rmgui_model_rows_inserted(rmgui_model_t *m, size_t first, size_t n)
{
    if (!model_valid(m) || first > m->count || n >= SIZE_MAX - m->count ||
        (!m->prefix && m->count + n > (uint64_t)INT64_MAX / (unsigned)m->fixed_height) ||
        mark(m, first, n, RMGUI_MODEL_ALL_FIELDS)) return -1;
    m->count += n;
    return 0;
}
int rmgui_model_rows_removed(rmgui_model_t *m, size_t first, size_t n)
{
    if (!model_valid(m) || first > m->count || n > m->count - first ||
        mark(m, first, n, RMGUI_MODEL_ALL_FIELDS)) return -1;
    m->count -= n;
    return 0;
}
int rmgui_model_rows_changed(rmgui_model_t *m, size_t first, size_t n, unsigned fields)
{
    if (!model_valid(m) || first > m->count || n > m->count - first ||
        !fields || (fields & ~RMGUI_MODEL_ALL_FIELDS)) return -1;
    return mark(m, first, n, fields);
}
int rmgui_model_rows_moved(rmgui_model_t *m, size_t first, size_t n, size_t to)
{
    if (!model_valid(m) || !n || first > m->count || n > m->count - first ||
        to > m->count - n) return -1;
    return mark(m, first < to ? first : to, n + (first < to ? to - first : first - to),
        RMGUI_MODEL_ALL_FIELDS);
}
int rmgui_model_view_init(rmgui_model_view_t *out, rmgui_model_t *m,
    rmgui_model_selection_t mode, uint64_t *ids, size_t capacity)
{
    rmgui_model_view_t v = {0};
    if (!out || !model_valid(m) || mode < RMGUI_MODEL_SELECT_NONE ||
        mode > RMGUI_MODEL_SELECT_EXTENDED || (!ids && capacity)) return -1;
    v.model = m; v.selection = mode; v.selected = ids; v.selected_capacity = capacity;
    v.focus = v.anchor = v.hover = v.pressed = RMGUI_MODEL_NO_ID;
    *out = v;
    for (size_t i = 0; i < capacity; ++i) ids[i] = RMGUI_MODEL_NO_ID;
    return 0;
}
static int view_valid(const rmgui_model_view_t *v)
{
    return v && model_valid(v->model) && v->selected_count <= v->selected_capacity &&
        (!v->selected_capacity || v->selected) && v->scroll_y >= 0 && v->scroll_x >= 0;
}
static int seek(const rmgui_model_t *m, int64_t y, size_t *out, size_t *queries)
{
    size_t lo = 0, hi = m->count;
    int64_t h;
    if (!m->prefix) {
        uint64_t i = (uint64_t)y / (unsigned)m->fixed_height;
        *out = i < m->count ? (size_t)i : m->count;
        return 0;
    }
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (queries) ++*queries;
        if (height(m, mid + 1, &h)) return -1;
        if (h <= y) lo = mid + 1; else hi = mid;
    }
    *out = lo;
    return 0;
}
int rmgui__model_visible_span(rmgui_model_view_t *v, rmgui_rect_t rect,
    int offset, int length, size_t *first, size_t *end)
{
    size_t a = 0, b = 0, queries = 0;
    if (!view_valid(v) || !first || !end || rect.w <= 0 || rect.h <= 0 ||
        v->scroll_y > INT64_MAX - rect.h) return -1;
    if (length > 0) {
        int64_t top = v->scroll_y + offset;
        int64_t bottom = top + length, h;
        if (seek(v->model, top, &a, &queries)) return -1;
        b = a;
        while (b < v->model->count) {
            if (height(v->model, b, &h)) return -1;
            ++queries;
            if (h >= bottom) break;
            ++b;
        }
    }
    v->first = a;
    v->end = b;
    v->rows_visited = b - a;
    v->prefix_queries = queries;
    *first = a;
    *end = b;
    return 0;
}
int rmgui_model_visible(rmgui_model_view_t *v, rmgui_rect_t rect, size_t *first, size_t *end)
{
    return rmgui__model_visible_span(v, rect, 0, rect.h, first, end);
}
int rmgui_model_row_rect(const rmgui_model_view_t *v, rmgui_rect_t rect,
    size_t row, rmgui_rect_t *out)
{
    int64_t top, bottom, y;
    if (!view_valid(v) || !out || row >= v->model->count ||
        height(v->model, row, &top) || height(v->model, row + 1, &bottom) ||
        bottom <= top || bottom - top > INT_MAX) return -1;
    y = top - v->scroll_y;
    if (y < (int64_t)INT_MIN - rect.y || y > (int64_t)INT_MAX - rect.y) return -1;
    *out = (rmgui_rect_t){rect.x, (int)(rect.y + y), rect.w, (int)(bottom - top)};
    return 0;
}
int rmgui_model_hit(rmgui_model_view_t *v, rmgui_rect_t rect, int x, int y, size_t *out)
{
    size_t row;
    int64_t delta = (int64_t)y - rect.y;
    if (!view_valid(v) || !out || x < rect.x || (int64_t)x >= (int64_t)rect.x + rect.w ||
        delta < 0 || delta >= rect.h || v->scroll_y > INT64_MAX - delta) return -1;
    if (seek(v->model, v->scroll_y + delta, &row, NULL) || row >= v->model->count) return -1;
    *out = row;
    return 0;
}
static int locate(const rmgui_model_t *m, uint64_t id, size_t *out)
{
    size_t row = RMGUI_MODEL_NO_ROW;
    if (id != RMGUI_MODEL_NO_ID && (m->find(m->user, id, &row) ||
        (row != RMGUI_MODEL_NO_ROW && row >= m->count))) return -1;
    *out = row;
    return 0;
}
static size_t selected_slot(const rmgui_model_view_t *v, uint64_t id)
{
    uint64_t hash = id;
    size_t slot;
    if (!v->selected_capacity || id == RMGUI_MODEL_NO_ID) return v->selected_capacity;
    hash ^= hash >> 30; hash *= UINT64_C(0xbf58476d1ce4e5b9);
    hash ^= hash >> 27; hash *= UINT64_C(0x94d049bb133111eb);
    hash ^= hash >> 31;
    slot = (size_t)(hash % v->selected_capacity);
    for (size_t i = 0; i < v->selected_capacity; ++i) {
        if (v->selected[slot] == id || v->selected[slot] == RMGUI_MODEL_NO_ID) return slot;
        if (++slot == v->selected_capacity) slot = 0;
    }
    return v->selected_capacity;
}
int rmgui_model_is_selected(const rmgui_model_view_t *v, uint64_t id)
{
    size_t slot;
    if (!view_valid(v) || !v->selected_count) return 0;
    slot = selected_slot(v, id);
    return slot < v->selected_capacity && v->selected[slot] == id;
}
static void selected_add(rmgui_model_view_t *v, uint64_t id)
{
    size_t slot = selected_slot(v, id);
    if (slot < v->selected_capacity && v->selected[slot] != id) {
        v->selected[slot] = id; ++v->selected_count;
    }
}
static void selected_remove(rmgui_model_view_t *v, size_t slot)
{
    v->selected[slot] = RMGUI_MODEL_NO_ID; --v->selected_count;
    for (size_t n = 0; n < v->selected_capacity; ++n) {
        uint64_t id;
        if (++slot == v->selected_capacity) slot = 0;
        id = v->selected[slot];
        if (id == RMGUI_MODEL_NO_ID) break;
        v->selected[slot] = RMGUI_MODEL_NO_ID; --v->selected_count;
        selected_add(v, id);
    }
}
int rmgui_model_sync(rmgui_model_view_t *v)
{
    size_t row, i = 0;
    rmgui_model_view_t copy;
    if (!view_valid(v)) return -1;
    copy = *v;
    for (size_t j = 0; j < v->selected_capacity; ++j)
        if (locate(v->model, v->selected[j], &row)) return -1;
    if (locate(v->model, v->focus, &row)) return -1;
    if (row == RMGUI_MODEL_NO_ROW) copy.focus = RMGUI_MODEL_NO_ID;
    if (locate(v->model, v->anchor, &row)) return -1;
    if (row == RMGUI_MODEL_NO_ROW) copy.anchor = RMGUI_MODEL_NO_ID;
    while (i < v->selected_capacity) {
        if (locate(v->model, v->selected[i], &row)) return -1;
        if (v->selected[i] != RMGUI_MODEL_NO_ID && row == RMGUI_MODEL_NO_ROW)
            selected_remove(v, i);
        else ++i;
    }
    copy.selected_count = v->selected_count;
    copy.hover = copy.pressed = RMGUI_MODEL_NO_ID; copy.dragging = 0;
    *v = copy;
    return 0;
}
int rmgui_model_select(rmgui_model_view_t *v, size_t row, unsigned mods)
{
    rmgui_model_row_t item, current;
    size_t a = row, b = row, need, usable;
    int range, toggle, append, old;
    if (!view_valid(v) || v->disabled || row_get(v->model, row, &item)) return -1;
    if (item.states & RMGUI_STYLE_STATE_DISABLED) return -1;
    range = v->selection == RMGUI_MODEL_SELECT_EXTENDED && (mods & RMGUI_INPUT_MOD_SHIFT);
    toggle = v->selection == RMGUI_MODEL_SELECT_MULTI ||
        (v->selection == RMGUI_MODEL_SELECT_EXTENDED && (mods & RMGUI_INPUT_MOD_CTRL) && !range);
    append = range && (mods & RMGUI_INPUT_MOD_CTRL);
    old = rmgui_model_is_selected(v, item.id);
    if (range) {
        if (locate(v->model, v->anchor, &a)) return -1;
        if (a == RMGUI_MODEL_NO_ROW) a = row;
        if (a > b) { size_t t = a; a = b; b = t; }
    }
    need = append ? v->selected_count : 0;
    usable = v->selected_capacity > 1 ? v->selected_capacity / 2 : v->selected_capacity;
    if (v->selection != RMGUI_MODEL_SELECT_NONE) {
        if (toggle) need = v->selected_count + (old ? 0 : 1);
        else for (size_t i = a; i <= b; ++i) {
            if (row_get(v->model, i, &current)) return -1;
            if (!(current.states & RMGUI_STYLE_STATE_DISABLED) &&
                (!append || !rmgui_model_is_selected(v, current.id))) {
                if (need == SIZE_MAX) return -1;
                ++need;
            }
        }
        if (need > usable) return -1;
        if (toggle) {
            if (old) selected_remove(v, selected_slot(v, item.id));
            else selected_add(v, item.id);
        } else {
            if (!append) {
                for (size_t i = 0; i < v->selected_capacity; ++i) v->selected[i] = RMGUI_MODEL_NO_ID;
                v->selected_count = 0;
            }
            for (size_t i = a; i <= b; ++i) {
                if (row_get(v->model, i, &current)) return -1;
                if (!(current.states & RMGUI_STYLE_STATE_DISABLED)) selected_add(v, current.id);
            }
        }
    }
    v->focus = item.id;
    if (!range) v->anchor = item.id;
    return 0;
}
int rmgui_model_scroll_into_view(rmgui_model_view_t *v, rmgui_rect_t rect, size_t row)
{
    int64_t top, bottom, scroll;
    if (!view_valid(v) || rect.h <= 0 || row >= v->model->count ||
        height(v->model, row, &top) || height(v->model, row + 1, &bottom) || bottom <= top)
        return -1;
    scroll = v->scroll_y;
    if (top < scroll) scroll = top;
    else if (bottom - scroll > rect.h) scroll = bottom - rect.h;
    v->scroll_y = scroll < 0 ? 0 : scroll;
    return 0;
}
static int key_row(rmgui_model_view_t *v, rmgui_rect_t rect, const rmgui_input_t *in,
    size_t *row, int *activate)
{
    size_t n = v->model->count, r;
    int64_t pos, total;
    if (!n) return 1;
    if (locate(v->model, v->focus, &r)) return -1;
    if (r == RMGUI_MODEL_NO_ROW) r = 0;
    switch (in->u.key.key) {
    case RMGUI_INPUT_KEY_UP: if (r) --r; break;
    case RMGUI_INPUT_KEY_DOWN: if (r + 1 < n) ++r; break;
    case RMGUI_INPUT_KEY_HOME: r = 0; break;
    case RMGUI_INPUT_KEY_END: r = n - 1; break;
    case RMGUI_INPUT_KEY_PAGE_UP:
    case RMGUI_INPUT_KEY_PAGE_DOWN:
        if (height(v->model, r, &pos) || height(v->model, n, &total)) return -1;
        if (in->u.key.key == RMGUI_INPUT_KEY_PAGE_UP) pos = pos > rect.h ? pos - rect.h : 0;
        else pos = total - pos > rect.h ? pos + rect.h : total - 1;
        if (seek(v->model, pos, &r, &v->prefix_queries)) return -1;
        break;
    case RMGUI_INPUT_KEY_ENTER:
    case RMGUI_INPUT_KEY_SPACE: *activate = 1; break;
    default: return 1;
    }
    *row = r;
    return 0;
}
int rmgui_model_input(rmgui_model_view_t *v, rmgui_rect_t rect,
    const rmgui_input_t *in, const rmgui_model_painter_t *painter, rmgui_model_result_t *out)
{
    rmgui_model_view_t copy;
    rmgui_model_result_t res = {0};
    rmgui_model_row_t item;
    size_t row = RMGUI_MODEL_NO_ROW;
    unsigned mods = 0;
    int choose = 0, activate = 0;
    if (!view_valid(v) || !in || !out || rect.w <= 0 || rect.h <= 0) return -1;
    copy = *v; res.id = RMGUI_MODEL_NO_ID; res.row = RMGUI_MODEL_NO_ROW;
    if (copy.disabled) { copy.pressed = RMGUI_MODEL_NO_ID; copy.dragging = 0; }
    if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN) copy.focused = 1;
    else if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) copy.focused = 0;
    else if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        copy.hover = copy.pressed = RMGUI_MODEL_NO_ID; copy.dragging = 0;
    } else if (!copy.disabled && in->kind == RMGUI_INPUT_KIND_WHEEL) {
        int64_t total, delta = (int64_t)in->u.wheel.notches_y * 48;
        if (height(copy.model, copy.model->count, &total)) return -1;
        total = total > rect.h ? total - rect.h : 0;
        if (delta < 0) copy.scroll_y = copy.scroll_y < -delta ? 0 : copy.scroll_y + delta;
        else copy.scroll_y = total - copy.scroll_y < delta ? total : copy.scroll_y + delta;
        if (copy.scroll_y > total) copy.scroll_y = total;
        res.input.consumed = 1;
    } else if (!copy.disabled && in->kind == RMGUI_INPUT_KIND_KEY) {
        int rc = key_row(&copy, rect, in, &row, &activate);
        if (rc < 0) return -1;
        if (!rc) { choose = !activate; mods = in->u.key.mods; res.input.consumed = 1; }
        if (!rc && in->u.key.key == RMGUI_INPUT_KEY_SPACE &&
            ((copy.selection == RMGUI_MODEL_SELECT_EXTENDED &&
              (mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_SHIFT))) ||
             copy.selection == RMGUI_MODEL_SELECT_MULTI)) {
            activate = 0; choose = 1;
        }
    } else if (!copy.disabled && in->kind == RMGUI_INPUT_KIND_TEXT && copy.model->match) {
        size_t after;
        if ((!in->u.text.utf8 && in->u.text.length) || locate(copy.model, copy.focus, &after) ||
            copy.model->match(copy.model->user, after, in->u.text.utf8, in->u.text.length, &row)) return -1;
        if (row != RMGUI_MODEL_NO_ROW) choose = 1;
        res.input.consumed = 1;
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
        in->kind == RMGUI_INPUT_KIND_POINTER_MOVE || in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int hit = rmgui_model_hit(&copy, rect, in->u.pointer.x, in->u.pointer.y, &row) == 0;
        if (hit && row_get(copy.model, row, &item)) return -1;
        if (hit && rmgui__model_claim_active(&copy, painter, in) &&
            !(item.states & RMGUI_STYLE_STATE_DISABLED)) {
            rmgui_rect_t cell;
            if (rmgui_model_row_rect(&copy, rect, row, &cell)) return -1;
            if (rmgui__model_claim(v, painter, in, &item, row, 0, cell, out)) return 0;
        }
        copy.hover = hit ? item.id : RMGUI_MODEL_NO_ID;
        res.input.consumed = (unsigned char)(hit || copy.pressed != RMGUI_MODEL_NO_ID);
        if (copy.disabled && hit && in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
            res.input.kind = RMGUI_INPUT_RESULT_REFUSED;
        else if (!copy.disabled && hit && in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            copy.pressed = item.id; copy.press_x = in->u.pointer.x; copy.press_y = in->u.pointer.y;
            copy.dragging = 0; choose = 1; mods = in->u.pointer.mods;
            activate = in->u.pointer.clicks >= 2;
        } else if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE && copy.pressed != RMGUI_MODEL_NO_ID) {
            int64_t dx = (int64_t)in->u.pointer.x - copy.press_x;
            int64_t dy = (int64_t)in->u.pointer.y - copy.press_y;
            if (!copy.dragging && (dx >= 4 || dx <= -4 || dy >= 4 || dy <= -4)) {
                copy.dragging = 1; res.event = RMGUI_MODEL_EVENT_DRAG; res.id = copy.pressed;
            }
            if (hit && copy.dragging) {
                rmgui_rect_t rr;
                if (rmgui_model_row_rect(&copy, rect, row, &rr)) return -1;
                res.destination = row + ((int64_t)in->u.pointer.y - rr.y >= rr.h / 2);
                res.insertion = (rmgui_rect_t){rect.x,
                    res.destination == row ? rr.y : rr.y + rr.h - 2, rect.w, 2};
            }
        } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            copy.pressed = RMGUI_MODEL_NO_ID; copy.dragging = 0;
        }
    }
    if (choose || activate) {
        if (row_get(copy.model, row, &item) || rmgui_model_scroll_into_view(&copy, rect, row)) return -1;
        if (choose) {
            if (in->kind == RMGUI_INPUT_KIND_KEY && (mods & RMGUI_INPUT_MOD_CTRL) &&
                !(mods & RMGUI_INPUT_MOD_SHIFT) && in->u.key.key != RMGUI_INPUT_KEY_SPACE)
                copy.focus = item.id;
            else if (rmgui_model_select(&copy, row, mods)) return -1;
        }
        res.event = activate ? RMGUI_MODEL_EVENT_ACTIVATE : RMGUI_MODEL_EVENT_SELECT;
        res.input.kind = activate ? RMGUI_INPUT_RESULT_ACTIVATE : RMGUI_INPUT_RESULT_CHANGE;
        res.id = item.id; res.row = row;
    }
    res.input.captured = copy.pressed != RMGUI_MODEL_NO_ID;
    res.input.repaint = (unsigned char)(memcmp(v, &copy, sizeof copy) != 0 || choose ||
        (copy.dragging && in->kind == RMGUI_INPUT_KIND_POINTER_MOVE));
    *v = copy; *out = res;
    return 0;
}
