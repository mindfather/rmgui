#include "toolbar.h"
#include "paint.h"
#include "paint_internal.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
        (int64_t)y < (int64_t)r.y + r.h;
}
static int enabled(const rmgui_toolbar_t *s, size_t i)
{
    return i < s->count && !s->items[i].disabled &&
        s->items[i].kind != RMGUI_TOOLBAR_SEPARATOR;
}
static rmgui_input_result_t report(rmgui_input_result_kind_t kind, int value)
{
    rmgui_input_result_t r = {0};
    r.kind = kind; r.value = value;
    r.consumed = r.repaint = 1;
    return r;
}
int rmgui_toolbar_init(rmgui_toolbar_t *s, rmgui_toolbar_item_t *items,
    size_t count, rmgui_rect_t *rects, rmgui_context_menu_item_t *menu,
    size_t capacity, int vertical)
{
    rmgui_toolbar_t value = {0};
    if (!s || !items || !rects || !menu || !count || count > INT_MAX ||
        count > capacity || capacity > SIZE_MAX / sizeof *menu ||
        capacity > SIZE_MAX / sizeof *rects || (vertical != 0 && vertical != 1))
        return -1;
    for (size_t i = 0; i < count; ++i)
        if (!items[i].label || items[i].extent <= 0 || items[i].disabled > 1 ||
            items[i].checked > 1 || items[i].kind < RMGUI_TOOLBAR_BUTTON ||
            items[i].kind > RMGUI_TOOLBAR_CUSTOM ||
            (items[i].kind == RMGUI_TOOLBAR_CUSTOM && !items[i].paint))
            return -1;
    value.items = items; value.count = count; value.capacity = capacity;
    value.rects = rects; value.overflow_items = menu;
    value.vertical = (uint8_t)vertical;
    value.focus = value.pressed = SIZE_MAX;
    *s = value;
    return 0;
}
int rmgui_toolbar_layout(rmgui_toolbar_t *s, rmgui_rect_t rect, int chevron_extent)
{
    int64_t total = 0, used = 0;
    size_t visible = 0;
    int available;
    if (!s || !s->items || !s->rects || !s->overflow_items ||
        s->count > s->capacity || rect.w <= 0 || rect.h <= 0 ||
        (int64_t)rect.x + rect.w > INT_MAX ||
        (int64_t)rect.y + rect.h > INT_MAX || chevron_extent <= 0)
        return -1;
    for (size_t i = 0; i < s->count; ++i) {
        if (s->items[i].extent <= 0) return -1;
        total += s->items[i].extent;
    }
    available = s->vertical ? rect.h : rect.w;
    if (total <= available) visible = s->count;
    else {
        int limit = available > chevron_extent ? available - chevron_extent : 0;
        for (size_t i = 0; i < s->count;) {
            size_t end = i + 1;
            int64_t group = s->items[i].extent;
            while (end < s->count && s->items[i].group &&
                s->items[end].group == s->items[i].group) {
                group += s->items[end].extent; ++end;
            }
            if (used + group > limit) break;
            used += group; visible = end; i = end;
        }
        while (visible && s->items[visible - 1].kind == RMGUI_TOOLBAR_SEPARATOR) {
            unsigned group = s->items[visible - 1].group;
            --visible;
            while (visible && group && s->items[visible - 1].group == group)
                --visible;
        }
    }
    s->rect = rect; s->visible = visible; used = 0;
    for (size_t i = 0; i < s->count; ++i) {
        s->rects[i] = (rmgui_rect_t){0, 0, 0, 0};
        if (i < visible) {
            s->rects[i] = rect;
            if (s->vertical) {
                s->rects[i].y += (int)used;
                s->rects[i].h = s->items[i].extent;
            } else {
                s->rects[i].x += (int)used;
                s->rects[i].w = s->items[i].extent;
            }
            used += s->items[i].extent;
        } else {
            s->overflow_items[i - visible] = (rmgui_context_menu_item_t){
                s->items[i].label, (int)i,
                (uint8_t)(s->items[i].disabled ||
                    s->items[i].kind == RMGUI_TOOLBAR_SEPARATOR),
                (uint8_t)(s->items[i].kind == RMGUI_TOOLBAR_SEPARATOR)};
        }
    }
    s->chevron = (rmgui_rect_t){0, 0, 0, 0};
    if (visible < s->count) {
        int extent = chevron_extent < available ? chevron_extent : available;
        s->chevron = rect;
        if (s->vertical) { s->chevron.y += rect.h - extent; s->chevron.h = extent; }
        else { s->chevron.x += rect.w - extent; s->chevron.w = extent; }
        /* Inputs were validated at binding and above; the generated model is valid. */
        if (rmgui_context_menu_init(&s->overflow, s->overflow_items,
                s->count - visible) != 0) return -1;
    } else s->open = 0;
    if (!enabled(s, s->focus) || s->focus >= visible) {
        s->focus = SIZE_MAX;
        for (size_t i = 0; i < visible; ++i)
            if (enabled(s, i)) { s->focus = i; break; }
    }
    return 0;
}
int rmgui_toolbar_node(const rmgui_toolbar_t *s, size_t item, uint64_t id,
    rmgui_layout_node_t *out)
{
    rmgui_layout_node_t node = {0};
    if (!s || !out || !id || item >= s->visible) return -1;
    node.id = id;
    node.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    node.preferred_w = s->rects[item].w;
    node.preferred_h = s->rects[item].h;
    node.focusable = enabled(s, item) && item == s->focus;
    node.text = s->items[item].label;
    *out = node;
    return 0;
}
static rmgui_input_result_t activate(rmgui_toolbar_t *s, size_t i)
{
    if (!enabled(s, i)) return report(RMGUI_INPUT_RESULT_REFUSED, 0);
    if (s->items[i].kind == RMGUI_TOOLBAR_TOGGLE) s->items[i].checked ^= 1;
    return report(RMGUI_INPUT_RESULT_ACTION, (int)i);
}
static void rove(rmgui_toolbar_t *s, int forward, int edge)
{
    size_t n = s->visible;
    if (!n) { s->focus = SIZE_MAX; return; }
    size_t start = edge || s->focus >= n ? (forward ? n - 1 : 0) : s->focus;
    for (size_t step = 1; step <= n; ++step) {
        size_t i = forward ? (start + step) % n : (start + n - step) % n;
        if (enabled(s, i)) { s->focus = i; return; }
    }
}
rmgui_input_result_t rmgui_toolbar_input(rmgui_toolbar_t *s,
    rmgui_rect_t popup, const rmgui_style_resolved_t *style, const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    if (!s || !in) return r;
    if (s->states & RMGUI_STYLE_STATE_DISABLED) {
        s->pressed = SIZE_MAX; s->open = 0;
        return r;
    }
    if (s->open && style) {
        r = rmgui_context_menu_input(&s->overflow, style, popup, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION) {
            s->open = 0;
            return activate(s, (size_t)r.value);
        }
        if (r.kind == RMGUI_INPUT_RESULT_CANCEL) s->open = 0;
        if (r.consumed) return r;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY) {
        rmgui_input_key_t key = in->u.key.key;
        if (key == RMGUI_INPUT_KEY_HOME || key == RMGUI_INPUT_KEY_END ||
            key == (s->vertical ? RMGUI_INPUT_KEY_UP : RMGUI_INPUT_KEY_LEFT) ||
            key == (s->vertical ? RMGUI_INPUT_KEY_DOWN : RMGUI_INPUT_KEY_RIGHT)) {
            rove(s, key == RMGUI_INPUT_KEY_HOME || key == RMGUI_INPUT_KEY_RIGHT ||
                key == RMGUI_INPUT_KEY_DOWN,
                key == RMGUI_INPUT_KEY_HOME || key == RMGUI_INPUT_KEY_END);
            return report(RMGUI_INPUT_RESULT_NONE, 0);
        }
        if (key == RMGUI_INPUT_KEY_ENTER || key == RMGUI_INPUT_KEY_SPACE)
            return s->focus < s->visible ? activate(s, s->focus) : r;
        if (key == (s->vertical ? RMGUI_INPUT_KEY_RIGHT : RMGUI_INPUT_KEY_DOWN) &&
            s->visible < s->count) {
            s->open = 1; return report(RMGUI_INPUT_RESULT_OPEN, 0);
        }
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (contains(s->chevron, in->u.pointer.x, in->u.pointer.y)) {
            s->open ^= 1; return report(s->open ? RMGUI_INPUT_RESULT_OPEN :
                RMGUI_INPUT_RESULT_CANCEL, 0);
        }
        for (size_t i = 0; i < s->visible; ++i)
            if (contains(s->rects[i], in->u.pointer.x, in->u.pointer.y)) {
                if (!enabled(s, i)) return report(RMGUI_INPUT_RESULT_REFUSED, 0);
                s->focus = s->pressed = i;
                r = report(RMGUI_INPUT_RESULT_NONE, 0); r.captured = 1; return r;
            }
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        size_t i = s->pressed; s->pressed = SIZE_MAX;
        if (i < s->visible && contains(s->rects[i], in->u.pointer.x, in->u.pointer.y))
            return activate(s, i);
    } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN) {
        s->states |= RMGUI_STYLE_STATE_FOCUSED; r.repaint = 1;
    } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT ||
        in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        s->pressed = SIZE_MAX;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT)
            s->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
        r.repaint = 1;
    }
    return r;
}
void rmgui_toolbar_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_toolbar_t *s, const rmgui_style_resolved_t *styles,
    const rmgui_style_resolved_t *chevron, rmgui_rect_t clip)
{
    if (!target || !s || !styles || !chevron) return;
    for (size_t i = 0; i < s->visible; ++i) {
        const rmgui_style_resolved_t *style = &styles[i];
        rmgui_rect_t r = s->rects[i];
        if (s->items[i].kind == RMGUI_TOOLBAR_CUSTOM)
            s->items[i].paint(target, font, style, r, clip, s->items[i].user);
        else if (s->items[i].kind == RMGUI_TOOLBAR_SEPARATOR)
            rmgui__paint_rule_to(target,
                r.x + (s->vertical ? r.w / 4 : r.w / 2),
                r.y + (s->vertical ? r.h / 2 : r.h / 4),
                s->vertical ? r.w / 2 : 1,
                s->vertical ? 1 : r.h / 2, clip, style->separator);
        else {
            rmgui_paint_box_clipped_to(target, r, clip, style);
            rmgui_paint_text_to(target, font, r, clip, r.x + style->padding_x,
                r.y + (r.h - style->line_height) / 2, s->items[i].label,
                strlen(s->items[i].label), style->font_px, style->text);
        }
    }
    if (s->visible < s->count) {
        rmgui_rect_t r = s->chevron;
        rmgui_paint_box_clipped_to(target, r, clip, chevron);
        rmgui_paint_text_to(target, font, r, clip, r.x + chevron->padding_x,
            r.y + (r.h - chevron->line_height) / 2, ">", 1,
            chevron->font_px, chevron->text);
    }
}
void rmgui_toolbar_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_toolbar_t *s, const rmgui_style_resolved_t *styles,
    const rmgui_style_resolved_t *chevron, rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_toolbar_paint_to(&target, font, s, styles, chevron, clip);
}

static int toolbar_presentation_valid(const rmgui_toolbar_t *toolbar,
    const rmgui_toolbar_styles_t *styles)
{
    return toolbar && toolbar->items && toolbar->rects && toolbar->count &&
        toolbar->visible <= toolbar->count && toolbar->count <= toolbar->capacity &&
        styles && styles->items && styles->chevron;
}

int rmgui_toolbar_prepare(const rmgui_ui_t *ui, const rmgui_toolbar_t *toolbar,
    const rmgui_toolbar_styles_t *styles)
{
    if (!ui || !ui->target || !toolbar_presentation_valid(toolbar, styles)) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    for (size_t i = 0; i < toolbar->visible; ++i) {
        const rmgui_toolbar_item_t *item = &toolbar->items[i];
        if (item->kind == RMGUI_TOOLBAR_SEPARATOR || item->kind == RMGUI_TOOLBAR_CUSTOM) continue;
        if (!item->label || rmgui__ui_prepare_text(ui, item->label, strlen(item->label),
                styles->items[i].font_px) != 0) return -1;
    }
    return toolbar->visible < toolbar->count ?
        rmgui__ui_prepare_text(ui, ">", 1, styles->chevron->font_px) : 0;
}

int rmgui_toolbar_draw(const rmgui_ui_t *ui, const rmgui_toolbar_t *toolbar,
    const rmgui_toolbar_styles_t *styles)
{
    if (!ui || !ui->target || !toolbar_presentation_valid(toolbar, styles)) return -1;
    rmgui_toolbar_paint_to(ui->target, ui->font, toolbar, styles->items, styles->chevron, ui->clip);
    return 0;
}
