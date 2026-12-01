#include "menubar.h"
#include "paint.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
        (int64_t)y < (int64_t)r.y + r.h;
}
static uint32_t folded(uint32_t c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}
static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value)
{
    rmgui_input_result_t r = {0};
    r.kind = kind; r.value = value; r.consumed = r.repaint = 1;
    return r;
}
int rmgui_menubar_init(rmgui_menubar_t *s, const rmgui_menubar_item_t *items,
    size_t count, rmgui_rect_t *rects, size_t capacity)
{
    rmgui_menubar_t value = {0};
    rmgui_context_menu_t scratch;
    if (!s || !items || !rects || !count || count > INT_MAX ||
        count > capacity || capacity > SIZE_MAX / sizeof *rects) return -1;
    for (size_t i = 0; i < count; ++i) {
        uint32_t c = folded(items[i].mnemonic);
        if (!items[i].label || items[i].width <= 0 || items[i].disabled > 1 ||
            (c && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) ||
            rmgui_context_menu_init(&scratch, items[i].items, items[i].count) != 0)
            return -1;
    }
    value.items = items; value.count = count; value.rects = rects;
    value.capacity = capacity; value.focus = value.open = SIZE_MAX;
    *s = value;
    return 0;
}
int rmgui_menubar_layout(rmgui_menubar_t *s, rmgui_rect_t rect)
{
    int64_t width = 0;
    if (!s || !s->items || !s->rects || s->count > s->capacity ||
        rect.w <= 0 || rect.h <= 0 || (int64_t)rect.x + rect.w > INT_MAX ||
        (int64_t)rect.y + rect.h > INT_MAX) return -1;
    for (size_t i = 0; i < s->count; ++i) {
        if (s->items[i].width <= 0) return -1;
        width += s->items[i].width;
    }
    if (width > rect.w) return -1;
    width = 0;
    for (size_t i = 0; i < s->count; ++i) {
        s->rects[i] = (rmgui_rect_t){rect.x + (int)width, rect.y,
            s->items[i].width, rect.h};
        width += s->items[i].width;
    }
    return 0;
}
int rmgui_menubar_open(rmgui_menubar_t *s, size_t menu)
{
    rmgui_context_menu_t popup;
    if (!s || menu >= s->count || s->items[menu].disabled ||
        (s->states & RMGUI_STYLE_STATE_DISABLED) ||
        rmgui_context_menu_init(&popup, s->items[menu].items,
            s->items[menu].count) != 0) return -1;
    for (size_t i = 0; i < popup.count; ++i)
        if (!popup.items[i].disabled) { popup.focus = i; break; }
    s->popup = popup; s->open = s->focus = menu;
    return 0;
}
static size_t next(const rmgui_menubar_t *s, int forward, int edge)
{
    size_t start = edge || s->focus >= s->count ?
        (forward ? s->count - 1 : 0) : s->focus;
    for (size_t step = 1; step <= s->count; ++step) {
        size_t i = forward ? (start + step) % s->count :
            (start + s->count - step) % s->count;
        if (!s->items[i].disabled) return i;
    }
    return SIZE_MAX;
}
rmgui_input_result_t rmgui_menubar_input(rmgui_menubar_t *s,
    const rmgui_style_resolved_t *style, rmgui_rect_t popup,
    const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    if (!s || !in || !s->count) return r;
    if (s->states & RMGUI_STYLE_STATE_DISABLED) {
        r.repaint = s->open != SIZE_MAX;
        s->open = SIZE_MAX;
        return r;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY) {
        rmgui_input_key_t key = in->u.key.key;
        if (key == RMGUI_INPUT_KEY_CHAR && (in->u.key.mods & RMGUI_INPUT_MOD_ALT)) {
            for (size_t i = 0; i < s->count; ++i)
                if (s->items[i].mnemonic &&
                    folded(s->items[i].mnemonic) == folded(in->u.key.codepoint) &&
                    !s->items[i].disabled && rmgui_menubar_open(s, i) == 0)
                    return result(RMGUI_INPUT_RESULT_OPEN, (int)i);
        }
        if (key == RMGUI_INPUT_KEY_ESCAPE && s->open != SIZE_MAX) {
            s->open = SIZE_MAX; return result(RMGUI_INPUT_RESULT_CANCEL, 0);
        }
        if (key == RMGUI_INPUT_KEY_LEFT || key == RMGUI_INPUT_KEY_RIGHT ||
            (s->open == SIZE_MAX && (key == RMGUI_INPUT_KEY_HOME ||
                key == RMGUI_INPUT_KEY_END))) {
            size_t i = next(s, key == RMGUI_INPUT_KEY_RIGHT || key == RMGUI_INPUT_KEY_HOME,
                key == RMGUI_INPUT_KEY_HOME || key == RMGUI_INPUT_KEY_END);
            if (i == SIZE_MAX) return r;
            s->focus = i;
            if (s->open != SIZE_MAX && rmgui_menubar_open(s, i) == 0)
                return result(RMGUI_INPUT_RESULT_OPEN, (int)i);
            return result(RMGUI_INPUT_RESULT_NONE, 0);
        }
        if (s->open == SIZE_MAX && (key == RMGUI_INPUT_KEY_DOWN ||
                key == RMGUI_INPUT_KEY_ENTER || key == RMGUI_INPUT_KEY_SPACE)) {
            size_t i = s->focus == SIZE_MAX ? next(s, 1, 1) : s->focus;
            if (rmgui_menubar_open(s, i) == 0)
                return result(RMGUI_INPUT_RESULT_OPEN, (int)i);
        }
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        for (size_t i = 0; i < s->count; ++i) {
            if (!contains(s->rects[i], in->u.pointer.x, in->u.pointer.y)) continue;
            if (s->items[i].disabled)
                return in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ?
                    result(RMGUI_INPUT_RESULT_REFUSED, 0) : r;
            s->focus = i;
            if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && s->open == i) {
                s->open = SIZE_MAX; return result(RMGUI_INPUT_RESULT_CANCEL, 0);
            }
            if ((in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
                    (s->open != SIZE_MAX && s->open != i)) &&
                rmgui_menubar_open(s, i) == 0)
                return result(RMGUI_INPUT_RESULT_OPEN, (int)i);
            return r;
        }
    }
    if (s->open != SIZE_MAX && style) {
        r = rmgui_context_menu_input(&s->popup, style, popup, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION || r.kind == RMGUI_INPUT_RESULT_CANCEL)
            s->open = SIZE_MAX;
    }
    if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN) {
        s->states |= RMGUI_STYLE_STATE_FOCUSED;
        if (s->focus == SIZE_MAX) s->focus = next(s, 1, 1);
        r.repaint = 1;
    } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
        s->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
        s->open = SIZE_MAX; r.repaint = 1;
    }
    return r;
}
void rmgui_menubar_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_menubar_t *s, const rmgui_style_resolved_t *styles,
    rmgui_rect_t clip)
{
    if (!target || !s || !styles) return;
    for (size_t i = 0; i < s->count; ++i) {
        rmgui_rect_t r = s->rects[i];
        const rmgui_style_resolved_t *style = &styles[i];
        rmgui_paint_box_clipped_to(target, r, clip, style);
        rmgui_paint_text_to(target, font, r, clip, r.x + style->padding_x,
            r.y + (r.h - style->line_height) / 2, s->items[i].label,
            strlen(s->items[i].label), style->font_px, style->text);
    }
}
void rmgui_menubar_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_menubar_t *s, const rmgui_style_resolved_t *styles,
    rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_menubar_paint_to(&target, font, s, styles, clip);
}

static int menubar_presentation_valid(const rmgui_menubar_t *menubar,
    const rmgui_style_resolved_t *styles)
{
    return menubar && menubar->items && menubar->rects &&
        menubar->count && menubar->count <= menubar->capacity && styles;
}

int rmgui_menubar_prepare(const rmgui_ui_t *ui, const rmgui_menubar_t *menubar,
    const rmgui_style_resolved_t *styles)
{
    if (!ui || !ui->target || !menubar_presentation_valid(menubar, styles)) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    for (size_t i = 0; i < menubar->count; ++i) {
        const char *label = menubar->items[i].label;
        if (!label || rmgui__ui_prepare_text(ui, label, strlen(label), styles[i].font_px) != 0)
            return -1;
    }
    return 0;
}

int rmgui_menubar_draw(const rmgui_ui_t *ui, const rmgui_menubar_t *menubar,
    const rmgui_style_resolved_t *styles)
{
    if (!ui || !ui->target || !menubar_presentation_valid(menubar, styles)) return -1;
    rmgui_menubar_paint_to(ui->target, ui->font, menubar, styles, ui->clip);
    return 0;
}
