/* tab.c — tab strip selection model, input, measure and painters. */
#include "tab.h"

#include <limits.h>

#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin_internal.h"
#include "ui_internal.h"

#define POINTER_STATES (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    rmgui_input_result_t r = {0};
    r.kind = kind;
    r.value = value;
    r.consumed = (unsigned char)consumed;
    r.captured = 0;
    r.repaint = 0;
    return r;
}

static int tab_is_enabled(const rmgui_tab_t *self, size_t tab)
{
    return tab < self->count && self->disabled[tab] == 0;
}

static int is_tab_id(const rmgui_tab_t *self, uint64_t id)
{
    size_t i;
    for (i = 0; i < self->count; ++i)
        if (self->items[i].tab_id == id)
            return 1;
    return 0;
}

static void show_selected(rmgui_tab_t *self, size_t index)
{
    self->selected = index;
    rmgui_tab_viewport(self, self->visible_count);
}

void rmgui_tab_viewport(rmgui_tab_t *self, size_t capacity)
{
    size_t visible;

    if (self == NULL || self->count == 0) return;
    if (capacity == 0)
        capacity = 1;
    visible = capacity < self->count ? capacity : self->count;
    self->visible_count = visible;
    if (self->selected < self->first_visible)
        self->first_visible = self->selected;
    if (self->selected >= self->first_visible + visible)
        self->first_visible = (self->selected - visible + 1u);
    if (self->first_visible > self->count - visible)
        self->first_visible = (self->count - visible);
}

int rmgui_tab_init(rmgui_tab_t *self, const rmgui_tab_item_t *items,
                   size_t count, uint64_t *saved_focus, uint8_t *disabled,
                   size_t capacity, size_t selected)
{
    size_t i;
    size_t j;

    if (self == NULL || items == NULL || saved_focus == NULL || disabled == NULL ||
        count == 0 || count > INT_MAX || count > capacity ||
        count > SIZE_MAX / sizeof *items ||
        count > SIZE_MAX / sizeof *saved_focus ||
        selected >= count || disabled[selected] != 0)
        return -1;
    for (i = 0; i < count; ++i) {
        if (items[i].tab_id == 0 || items[i].panel_id == 0 || disabled[i] > 1)
            return -1;
        for (j = 0; j < i; ++j)
            if (items[i].tab_id == items[j].tab_id ||
                items[i].panel_id == items[j].panel_id)
                return -1;
    }
    memset(self, 0, sizeof *self);
    self->items = items;
    self->saved_focus = saved_focus;
    self->disabled = disabled;
    memset(saved_focus, 0, count * sizeof *saved_focus);
    self->count = count;
    self->selected = selected;
    self->hover = self->pressed = RMGUI_TAB_NONE;
    rmgui_tab_viewport(self, count);
    return 0;
}

uint64_t rmgui_tab_panel(const rmgui_tab_t *self)
{
    return self && self->count ? self->items[self->selected].panel_id : 0;
}

uint64_t rmgui_tab_enter(const rmgui_tab_t *self)
{
    uint64_t saved;
    if (self == NULL || self->count == 0) return 0;
    saved = self->saved_focus[self->selected];
    return saved != 0 ? saved : self->items[self->selected].first_focus;
}

int rmgui_tab_select(rmgui_tab_t *self, size_t index, uint64_t leaving_focus,
                     rmgui_tab_focus_t focus, uint64_t *out_focus)
{
    if (self == NULL || index >= self->count || !tab_is_enabled(self, index))
        return -1;
    if (leaving_focus != 0 && !is_tab_id(self, leaving_focus))
        self->saved_focus[self->selected] = leaving_focus;
    show_selected(self, index);
    if (out_focus != NULL)
        *out_focus = focus == RMGUI_TAB_FOCUS_ENTER_PANEL
                         ? rmgui_tab_enter(self)
                         : self->items[index].tab_id;
    return 0;
}

/*
 * The tab `key` selects, RMGUI_TAB_NONE for a key that does not navigate.
 * LEFT/RIGHT step to the previous/next enabled tab with wrap-around (the
 * selected tab itself when no other is enabled); HOME/END take the first/last
 * enabled tab.
 */
static size_t key_target(const rmgui_tab_t *self, rmgui_input_key_t key)
{
    size_t n = self->count;
    size_t step;
    size_t tab;

    switch (key) {
    case RMGUI_INPUT_KEY_HOME:
        for (tab = 0; tab < n; ++tab)
            if (tab_is_enabled(self, tab))
                return tab;
        return self->selected;
    case RMGUI_INPUT_KEY_END:
        for (tab = n; tab-- > 0;)
            if (tab_is_enabled(self, tab))
                return tab;
        return self->selected;
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_RIGHT:
        for (step = 1; step < n; ++step) {
            tab = key == RMGUI_INPUT_KEY_RIGHT ? (self->selected + step) % n
                                               : (self->selected + n - step) % n;
            if (tab_is_enabled(self, tab))
                return tab;
        }
        return self->selected;
    default:
        return RMGUI_TAB_NONE;
    }
}

static rmgui_input_result_t choose(rmgui_tab_t *self, size_t tab)
{
    if (tab == self->selected)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    show_selected(self, tab);
    return result(RMGUI_INPUT_RESULT_CHANGE, (int)tab, 1);
}

/* Visible tab under (x, y), or RMGUI_TAB_NONE. */
static size_t tab_at(const rmgui_tab_t *self, const rmgui_rect_t *tabs,
                      int x, int y)
{
    size_t i;
    if (tabs == NULL)
        return RMGUI_TAB_NONE;
    for (i = 0; i < self->visible_count; ++i)
        if (contains(tabs[i], x, y))
            return (self->first_visible + i);
    return RMGUI_TAB_NONE;
}

static rmgui_input_result_t pointer(rmgui_tab_t *self, const rmgui_rect_t *tabs,
                                    const rmgui_input_t *in)
{
    size_t pressed = self->pressed;

    self->hover = tab_at(self, tabs, in->u.pointer.x, in->u.pointer.y);
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (self->hover == RMGUI_TAB_NONE)
            return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
        if (!tab_is_enabled(self, self->hover)) {
            self->pressed = RMGUI_TAB_NONE;
            return result(RMGUI_INPUT_RESULT_REFUSED, 0, 1);
        }
        self->pressed = self->hover;
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (pressed == RMGUI_TAB_NONE)
            return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
        self->pressed = RMGUI_TAB_NONE;
        if (self->hover != pressed || !tab_is_enabled(self, pressed))
            return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        return choose(self, pressed);
    default:
        return result(RMGUI_INPUT_RESULT_NONE, 0,
                      self->hover != RMGUI_TAB_NONE || pressed != RMGUI_TAB_NONE);
    }
}

static rmgui_input_result_t focus(rmgui_tab_t *self, int focused)
{
    if (focused)
        self->states |= RMGUI_STYLE_STATE_FOCUSED;
    else
        self->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
    return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
}

static rmgui_input_result_t disabled_input(rmgui_tab_t *self,
                                           const rmgui_rect_t *tabs,
                                           const rmgui_input_t *in)
{
    self->pressed = RMGUI_TAB_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        self->hover = tab_at(self, tabs, in->u.pointer.x, in->u.pointer.y);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->hover = RMGUI_TAB_NONE;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        return focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
    default:
        break;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS &&
        self->hover != RMGUI_TAB_NONE)
        return result(RMGUI_INPUT_RESULT_REFUSED, 0, 1);
    return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
}

rmgui_input_result_t rmgui_tab_input(rmgui_tab_t *self,
                                     const rmgui_rect_t *tabs,
                                     const rmgui_input_t *in)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    uint8_t before_states;
    size_t before_hover;
    size_t before_pressed;
    size_t before_selected;
    size_t target;

    if (self == NULL || in == NULL)
        return r;
    before_states = self->states;
    before_hover = self->hover;
    before_pressed = self->pressed;
    before_selected = self->selected;
    if (self->pressed != RMGUI_TAB_NONE &&
        !tab_is_enabled(self, self->pressed))
        self->pressed = RMGUI_TAB_NONE;
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        r = disabled_input(self, tabs, in);
    } else {
        switch (in->kind) {
        case RMGUI_INPUT_KIND_POINTER_MOVE:
        case RMGUI_INPUT_KIND_POINTER_PRESS:
        case RMGUI_INPUT_KIND_POINTER_RELEASE:
            r = pointer(self, tabs, in);
            break;
        case RMGUI_INPUT_KIND_POINTER_LEAVE:
            self->hover = self->pressed = RMGUI_TAB_NONE;
            break;
        case RMGUI_INPUT_KIND_KEY:
            target = key_target(self, in->u.key.key);
            if (target != RMGUI_TAB_NONE)
                r = choose(self, target);
            break;
        case RMGUI_INPUT_KIND_FOCUS_IN:
        case RMGUI_INPUT_KIND_FOCUS_OUT:
            r = focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
            break;
        case RMGUI_INPUT_KIND_WHEEL:
        case RMGUI_INPUT_KIND_TEXT:
            break;
        default:
            break;
        }
    }
    r.captured = self->pressed != RMGUI_TAB_NONE;
    r.repaint = self->states != before_states || self->hover != before_hover ||
                self->pressed != before_pressed ||
                self->selected != before_selected;
    return r;
}

rmgui_style_states_t rmgui_tab_states(const rmgui_tab_t *self, size_t tab)
{
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;
    int disabled;

    if (self == NULL || tab >= self->count)
        return states;
    disabled = !tab_is_enabled(self, tab) ||
               (self->states & RMGUI_STYLE_STATE_DISABLED) != 0;
    if (tab == self->hover) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (tab == self->pressed && !disabled)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if (tab == self->selected) {
        states |= RMGUI_STYLE_STATE_SELECTED;
        if (self->states & RMGUI_STYLE_STATE_FOCUSED)
            states |= RMGUI_STYLE_STATE_FOCUSED;
    }
    if (disabled)
        states |= RMGUI_STYLE_STATE_DISABLED;
    return states;
}

rmgui_size_t rmgui_tab_measure(const rmgui_font_t *font,
                               const rmgui_style_resolved_t *rs,
                               const char *label)
{
    rmgui_size_t size = {0, 0};
    rmgui_paint_inset_t inset;

    if (rs == NULL)
        return size;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TAB, rs);
    size.w = (label != NULL ? rmgui_font_measure(font, label, strlen(label),
                                                 rs->font_px)
                            : 0) +
             2 * inset.x;
    size.h = rs->line_height + 2 * inset.y;
    if (size.h < rs->min_height)
        size.h = rs->min_height;
    return size;
}

static void tab_paint_part_to(rmgui_target_t *fb, rmgui_font_t *font,
                     const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     rmgui_rect_t clip, const char *label,
                     rmgui_skin_part_t part, rmgui_style_states_t states)
{
    rmgui_rect_t bound;
    int border;

    if (fb == NULL || rs == NULL)
        return;
    bound = rmgui_rect_intersect(rect, clip);
    if (bound.w <= 0 || bound.h <= 0)
        return;
    border = rs->border_width;
    if (border > rect.w)
        border = rect.w;
    if (border > rect.h)
        border = rect.h;
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_TAB,
                          part, states, rect, bound,
                          rs->skin_origin_x, rs->skin_origin_y)) {
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, bound, rs->background);
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, border, bound, rs->border);
        rmgui__paint_rule_to(fb, rect.x, rect.y, border, rect.h, bound, rs->border);
        rmgui__paint_rule_to(fb, rect.x + rect.w - border, rect.y, border, rect.h,
                             bound, rs->border);
        if ((rs->states & RMGUI_STYLE_STATE_SELECTED) == 0)
            rmgui__paint_rule_to(fb, rect.x, rect.y + rect.h - border, rect.w, border,
                                 bound, rs->border);
    }
    if (label != NULL)
        rmgui_paint_text_to(fb, font, rect, clip, rect.x + rs->padding_x,
                            rect.y + (part == RMGUI_SKIN_PART_FACE ? rs->padding_y :
                                (rect.h - rmgui_font_line_height(rs->font_px)) / 2),
                            label, strlen(label), rs->font_px,
                            rmgui__skin_label_ink(rs, RMGUI_SKIN_TARGET_TAB,
                                                  part, states));
}

void rmgui_tab_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                     const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     rmgui_rect_t clip, const char *label)
{
    if (rs == NULL)
        return;
    tab_paint_part_to(fb, font, rs, rect, clip, label,
                     RMGUI_SKIN_PART_FACE, rs->states);
}

static int view_tab_valid(const rmgui_tab_view_t *tabs, size_t index)
{
    return tabs != NULL && tabs->state != NULL && tabs->state->disabled != NULL &&
           index < tabs->state->count;
}

static const char *view_label(const rmgui_tab_view_t *tabs, size_t index)
{
    return tabs->labels != NULL ? tabs->labels[index] : NULL;
}

int rmgui_tab_prepare(const rmgui_ui_t *ui, const rmgui_tab_view_t *tabs, size_t index)
{
    if (!view_tab_valid(tabs, index))
        return -1;
    return rmgui__ui_prepare_label(ui, RMGUI_STYLE_CLASS_TAB,
        RMGUI_STYLE_STATE_NORMAL, view_label(tabs, index));
}

int rmgui_tab_draw(const rmgui_ui_t *ui, const rmgui_tab_view_t *tabs,
                   size_t index, rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !view_tab_valid(tabs, index) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_TAB, rmgui_tab_states(tabs->state, index),
                         &style) != 0)
        return -1;
    rmgui_tab_paint_to(ui->target, ui->font, &style, box, ui->clip,
        ui->font != NULL ? view_label(tabs, index) : NULL);
    return 0;
}

static int tab_segmented(const rmgui_style_resolved_t *rs)
{
    const rmgui_skin_binding_t *binding;
    const rmgui_skin_t *entry;
    size_t lo = 0, hi;
    if (rs == NULL || rs->skin == NULL || rs->skin->entries == NULL)
        return 0;
    binding = rs->skin;
    hi = binding->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        entry = binding->entries[mid].declaration;
        if (entry->target < RMGUI_SKIN_TARGET_TAB ||
            (entry->target == RMGUI_SKIN_TARGET_TAB &&
             entry->part < RMGUI_SKIN_PART_FILL))
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == binding->count)
        return 0;
    entry = binding->entries[lo].declaration;
    return entry->target == RMGUI_SKIN_TARGET_TAB &&
        (entry->part == RMGUI_SKIN_PART_FILL ||
         entry->part == RMGUI_SKIN_PART_TAB_SEGMENT_FIRST ||
         entry->part == RMGUI_SKIN_PART_TAB_SEGMENT_LAST);
}

void rmgui_tab_paint_segment_to(rmgui_target_t *fb, rmgui_font_t *font,
                     const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     rmgui_rect_t clip, const char *label,
                     rmgui_tab_segment_t position)
{
    static const rmgui_skin_part_t parts[] = {
        RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_TAB_SEGMENT_FIRST,
        RMGUI_SKIN_PART_FILL, RMGUI_SKIN_PART_TAB_SEGMENT_LAST
    };
    rmgui_style_states_t states;
    if (rs == NULL || (unsigned)position > RMGUI_TAB_SEGMENT_LAST)
        return;
    if (!tab_segmented(rs)) {
        rmgui_tab_paint_to(fb, font, rs, rect, clip, label);
        return;
    }
    states = rs->states;
    /* A selected segment owns its complete face, including the perimeter. */
    if ((states & RMGUI_STYLE_STATE_SELECTED) != 0 &&
        (states & RMGUI_STYLE_STATE_DISABLED) == 0)
        states = (states & RMGUI_STYLE_STATE_INACTIVE) |
                 RMGUI_STYLE_STATE_SELECTED;
    tab_paint_part_to(fb, font, rs, rect, clip, label, parts[position], states);
}

void rmgui_tab_paint_shelf_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                           rmgui_rect_t strip, rmgui_rect_t clip,
                           rmgui_rect_t selected)
{
    int border;
    int y;
    int right = strip.x + strip.w;
    int gap_left;
    int gap_right;

    if (fb == NULL || rs == NULL || strip.w <= 0 || strip.h <= 0)
        return;
    if (tab_segmented(rs)) {
        (void)rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_TAB,
            RMGUI_SKIN_PART_TRACK, rs->states, strip,
            rmgui_rect_intersect(strip, clip),
            rs->skin_origin_x, rs->skin_origin_y);
        return;
    }
    border = rs->border_width > 0 ? rs->border_width : 1;
    if (border > strip.h)
        border = strip.h;
    y = strip.y + strip.h - border;
    gap_left = selected.w > 0 ? selected.x : right;
    gap_right = selected.w > 0 ? selected.x + selected.w : right;
    if (gap_left > right)
        gap_left = right;
    if (gap_right < strip.x)
        gap_right = strip.x;
    if (gap_left > strip.x &&
        !rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
            rs->states, (rmgui_rect_t){strip.x, y, gap_left - strip.x, border},
            clip, rs->skin_origin_x, rs->skin_origin_y))
        rmgui__paint_rule_to(fb, strip.x, y, gap_left - strip.x, border, clip,
                             rs->border);
    if (gap_right < right &&
        !rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
            rs->states, (rmgui_rect_t){gap_right, y, right - gap_right, border},
            clip, rs->skin_origin_x, rs->skin_origin_y))
        rmgui__paint_rule_to(fb, gap_right, y, right - gap_right, border, clip,
                             rs->border);
}

void rmgui_tab_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                     const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     rmgui_rect_t clip, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_tab_paint_to(&target, font, rs, rect, clip, label);
}

void rmgui_tab_paint_shelf(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                           rmgui_rect_t strip, rmgui_rect_t clip,
                           rmgui_rect_t selected)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_tab_paint_shelf_to(&target, rs, strip, clip, selected);
}

int rmgui_tab_strip_init(rmgui_tab_strip_t *s, rmgui_tab_t *tabs,
    const char *const *labels, const uint8_t *closable, rmgui_rect_t *rects,
    rmgui_rect_t *closes, rmgui_context_menu_item_t *menu_items,
    size_t capacity, int tab_width, int button_width)
{
    rmgui_tab_strip_t value = {0};
    if (!s || !tabs || !tabs->count || !labels || !closable || !rects ||
        !closes || !menu_items || tabs->count > capacity ||
        capacity > SIZE_MAX / sizeof *menu_items ||
        capacity > SIZE_MAX / sizeof *rects || tab_width <= 0 || button_width <= 0)
        return -1;
    for (size_t i = 0; i < tabs->count; ++i)
        if (!labels[i] || closable[i] > 1) return -1;
    value.tabs = tabs; value.labels = labels; value.closable = closable;
    value.rects = rects; value.closes = closes; value.menu_items = menu_items;
    value.capacity = capacity; value.tab_width = tab_width;
    value.button_width = button_width;
    value.close_pressed = value.drag_from = value.insertion = SIZE_MAX;
    *s = value;
    return 0;
}

static void strip_geometry(rmgui_tab_strip_t *s)
{
    rmgui_tab_t *tabs = s->tabs;
    int overflow = tabs->count > tabs->visible_count;
    int x = s->bounds.x + (overflow ? s->button_width : 0);
    int close_width = s->button_width < s->tab_width / 2 ?
        s->button_width : s->tab_width / 2;
    for (size_t i = 0; i < tabs->visible_count; ++i) {
        size_t index = tabs->first_visible + i;
        s->rects[i] = (rmgui_rect_t){x, s->bounds.y, s->tab_width, s->bounds.h};
        s->closes[i] = (rmgui_rect_t){x + s->tab_width - close_width,
            s->bounds.y, s->closable[index] ? close_width : 0, s->bounds.h};
        x += s->tab_width;
    }
}

int rmgui_tab_strip_layout(rmgui_tab_strip_t *s, rmgui_rect_t rect)
{
    size_t visible;
    int64_t available;
    if (!s || !s->tabs || s->tabs->count > s->capacity ||
        rect.w <= 0 || rect.h <= 0 || s->tab_width <= 0 || s->button_width <= 0 ||
        (int64_t)rect.x + rect.w > INT_MAX ||
        (int64_t)rect.y + rect.h > INT_MAX) return -1;
    available = rect.w;
    if ((int64_t)s->tabs->count * s->tab_width > available)
        available -= 3 * (int64_t)s->button_width;
    if (available < s->tab_width) return -1;
    visible = (size_t)(available / s->tab_width);
    s->bounds = rect;
    rmgui_tab_viewport(s->tabs, visible);
    s->previous = s->next = s->list = (rmgui_rect_t){0, 0, 0, 0};
    if (s->tabs->visible_count < s->tabs->count) {
        int w = s->button_width;
        s->previous = (rmgui_rect_t){rect.x, rect.y, w, rect.h};
        s->next = (rmgui_rect_t){rect.x + rect.w - 2 * w, rect.y, w, rect.h};
        s->list = (rmgui_rect_t){rect.x + rect.w - w, rect.y, w, rect.h};
    } else s->menu_open = 0;
    for (size_t i = 0; i < s->tabs->count; ++i)
        s->menu_items[i] = (rmgui_context_menu_item_t){s->labels[i], (int)i,
            s->tabs->disabled[i], 0};
    if (!s->menu_open &&
        rmgui_context_menu_init(&s->menu, s->menu_items, s->tabs->count) != 0)
        return -1;
    strip_geometry(s);
    return 0;
}

int rmgui_tab_strip_scroll(rmgui_tab_strip_t *s, int delta)
{
    int64_t first;
    size_t last;
    if (!s || !s->tabs || s->bounds.w <= 0) return -1;
    last = s->tabs->count - s->tabs->visible_count;
    first = (int64_t)s->tabs->first_visible + delta;
    if (first < 0) first = 0;
    if ((uint64_t)first > last) first = (int64_t)last;
    s->tabs->first_visible = (size_t)first;
    strip_geometry(s);
    return 0;
}

static size_t strip_hit(const rmgui_tab_strip_t *s, const rmgui_rect_t *rects,
    int x, int y)
{
    for (size_t i = 0; i < s->tabs->visible_count; ++i)
        if (contains(rects[i], x, y)) return s->tabs->first_visible + i;
    return SIZE_MAX;
}

static void strip_marker(rmgui_tab_strip_t *s, int x)
{
    rmgui_tab_t *tabs = s->tabs;
    size_t insertion = tabs->first_visible;
    int marker_x = s->rects[0].x;
    for (size_t i = 0; i < tabs->visible_count; ++i) {
        rmgui_rect_t r = s->rects[i];
        if ((int64_t)x < (int64_t)r.x + r.w / 2) break;
        insertion = tabs->first_visible + i + 1;
        marker_x = r.x + r.w;
    }
    s->insertion = insertion;
    s->marker = (rmgui_rect_t){marker_x - 1, s->bounds.y, 2, s->bounds.h};
}

int rmgui_tab_strip_input(rmgui_tab_strip_t *s, rmgui_rect_t popup,
    const rmgui_style_resolved_t *style, const rmgui_input_t *in,
    rmgui_input_result_t *out, rmgui_tab_event_t *event)
{
    rmgui_input_result_t r = {0};
    rmgui_tab_event_t e = {RMGUI_TAB_EVENT_NONE, 0, 0};
    rmgui_tab_t *tabs;
    if (!s || !s->tabs || !in || !out || !event || s->bounds.w <= 0) return -1;
    tabs = s->tabs;
    if (tabs->states & RMGUI_STYLE_STATE_DISABLED) {
        s->drag_from = s->close_pressed = SIZE_MAX;
        s->dragging = s->menu_open = 0;
        s->marker.w = 0;
        r = rmgui_tab_input(tabs, s->rects, in);
        *out = r; *event = e; return 0;
    }
    if (s->menu_open && style) {
        r = rmgui_context_menu_input(&s->menu, style, popup, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION) {
            s->menu_open = 0;
            if (rmgui_tab_select(tabs, (size_t)r.value, 0, RMGUI_TAB_FOCUS_KEEP, NULL) != 0)
                return -1;
            strip_geometry(s);
            r.kind = RMGUI_INPUT_RESULT_CHANGE;
        } else if (r.kind == RMGUI_INPUT_RESULT_CANCEL) s->menu_open = 0;
        if (r.consumed) { *out = r; *event = e; return 0; }
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        int x = in->u.pointer.x, y = in->u.pointer.y;
        if (contains(s->previous, x, y) || contains(s->next, x, y)) {
            if (rmgui_tab_strip_scroll(s, contains(s->next, x, y) ? 1 : -1) != 0)
                return -1;
            r = result(RMGUI_INPUT_RESULT_NONE, 0, 1); r.repaint = 1;
        } else if (contains(s->list, x, y)) {
            s->menu_open ^= 1;
            r = result(s->menu_open ? RMGUI_INPUT_RESULT_OPEN :
                RMGUI_INPUT_RESULT_CANCEL, 0, 1); r.repaint = 1;
        } else {
            size_t hit = strip_hit(s, s->rects, x, y);
            if (hit != SIZE_MAX && !tabs->disabled[hit]) {
                s->close_pressed = strip_hit(s, s->closes, x, y);
                s->drag_from = s->close_pressed == SIZE_MAX ? hit : SIZE_MAX;
                s->drag_x = x;
                r = s->close_pressed != SIZE_MAX ?
                    result(RMGUI_INPUT_RESULT_NONE, 0, 1) :
                    rmgui_tab_input(tabs, s->rects, in);
                r.captured = 1;
            } else r = rmgui_tab_input(tabs, s->rects, in);
        }
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE && s->drag_from != SIZE_MAX) {
        int64_t distance = (int64_t)in->u.pointer.x - s->drag_x;
        if (distance >= 4 || distance <= -4) s->dragging = 1;
        if (s->dragging) strip_marker(s, in->u.pointer.x);
        r = result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        r.captured = r.repaint = 1;
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        if (s->dragging) {
            if (s->insertion != s->drag_from && s->insertion != s->drag_from + 1)
                e = (rmgui_tab_event_t){RMGUI_TAB_EVENT_REORDER,
                    s->drag_from, s->insertion};
            tabs->pressed = RMGUI_TAB_NONE;
            r = result(RMGUI_INPUT_RESULT_NONE, 0, 1); r.repaint = 1;
        } else if (s->close_pressed != SIZE_MAX) {
            size_t hit = strip_hit(s, s->closes, in->u.pointer.x, in->u.pointer.y);
            if (hit == s->close_pressed && !tabs->disabled[hit])
                e = (rmgui_tab_event_t){RMGUI_TAB_EVENT_CLOSE, hit, hit};
            r = result(RMGUI_INPUT_RESULT_NONE, 0, 1); r.repaint = 1;
        } else r = rmgui_tab_input(tabs, s->rects, in);
        s->drag_from = s->close_pressed = SIZE_MAX;
        s->dragging = 0; s->marker.w = 0;
    } else if (in->kind == RMGUI_INPUT_KIND_AUX_PRESS && in->u.aux.button == 2) {
        size_t hit = strip_hit(s, s->rects, in->u.aux.x, in->u.aux.y);
        if (hit != SIZE_MAX && s->closable[hit] && !tabs->disabled[hit]) {
            e = (rmgui_tab_event_t){RMGUI_TAB_EVENT_CLOSE, hit, hit};
            r = result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        }
    } else if (in->kind == RMGUI_INPUT_KIND_WHEEL &&
        contains(s->bounds, in->u.wheel.x, in->u.wheel.y)) {
        int delta = in->u.wheel.notches_x ? in->u.wheel.notches_x : in->u.wheel.notches_y;
        if (rmgui_tab_strip_scroll(s, delta) != 0) return -1;
        r = result(RMGUI_INPUT_RESULT_NONE, 0, 1); r.repaint = 1;
    } else {
        r = rmgui_tab_input(tabs, s->rects, in);
        if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE ||
            in->kind == RMGUI_INPUT_KIND_FOCUS_OUT ||
            (in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_ESCAPE)) {
            s->drag_from = s->close_pressed = SIZE_MAX;
            s->dragging = s->menu_open = 0; s->marker.w = 0;
        }
    }
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE) strip_geometry(s);
    *out = r; *event = e;
    return 0;
}

enum { STRIP_CLOSE = 'x', STRIP_PREVIOUS = '<', STRIP_NEXT = '>', STRIP_LIST = 'v' };

static void strip_control(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, char glyph)
{
    if (rect.w <= 0) return;
    rmgui_paint_box_clipped_to(target, rect, clip, style);
    rmgui_paint_text_to(target, font, rect, clip, rect.x + style->padding_x,
        rect.y + (rect.h - style->line_height) / 2, &glyph, 1,
        style->font_px, style->text);
}

static void strip_tab(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_tab_strip_t *s, size_t row, const rmgui_style_resolved_t *style,
    const rmgui_style_resolved_t *controls, rmgui_rect_t clip)
{
    const char *label = s->labels[s->tabs->first_visible + row];
    rmgui_rect_t text_rect = s->rects[row];
    rmgui_paint_box_clipped_to(target, text_rect, clip, style);
    text_rect.w -= s->closes[row].w;
    if (font != NULL && label != NULL)
        rmgui_paint_text_to(target, font, text_rect, clip, text_rect.x + style->padding_x,
            text_rect.y + (text_rect.h - style->line_height) / 2, label, strlen(label),
            style->font_px, style->text);
    strip_control(target, font, controls, s->closes[row], clip, STRIP_CLOSE);
}

static void strip_finish(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_tab_strip_t *s, const rmgui_style_resolved_t *controls, rmgui_rect_t clip)
{
    strip_control(target, font, controls, s->previous, clip, STRIP_PREVIOUS);
    strip_control(target, font, controls, s->next, clip, STRIP_NEXT);
    strip_control(target, font, controls, s->list, clip, STRIP_LIST);
    if (s->dragging)
        rmgui__paint_rule_to(target, s->marker.x, s->marker.y, s->marker.w,
            s->marker.h, clip, controls->text);
}

void rmgui_tab_strip_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_tab_strip_t *s, const rmgui_style_resolved_t *styles,
    const rmgui_style_resolved_t *controls, rmgui_rect_t clip)
{
    if (!target || !s || !styles || !controls) return;
    clip = rmgui_rect_intersect(clip, s->bounds);
    for (size_t i = 0; i < s->tabs->visible_count; ++i)
        strip_tab(target, font, s, i, &styles[s->tabs->first_visible + i], controls, clip);
    strip_finish(target, font, s, controls, clip);
}

void rmgui_tab_strip_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_tab_strip_t *s, const rmgui_style_resolved_t *styles,
    const rmgui_style_resolved_t *controls, rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_tab_strip_paint_to(&target, font, s, styles, controls, clip);
}

static int strip_valid(const rmgui_tab_strip_t *s)
{
    return s != NULL && s->tabs != NULL && s->tabs->disabled != NULL &&
        s->labels != NULL && s->rects != NULL && s->closes != NULL &&
        s->bounds.w > 0 && s->bounds.h > 0 &&
        s->tabs->count <= s->capacity && s->tabs->first_visible < s->tabs->count &&
        s->tabs->visible_count > 0 &&
        s->tabs->visible_count <= s->tabs->count - s->tabs->first_visible;
}

static int strip_resolve(const rmgui_ui_t *ui, rmgui_tab_strip_style_fn resolve,
    void *context, rmgui_style_class_t class_id, rmgui_style_states_t states,
    rmgui_style_resolved_t *style)
{
    return resolve != NULL ? resolve(context, class_id, states, style) :
        rmgui__ui_resolve(ui, class_id, states, style);
}

static int strip_prepare_control(const rmgui_ui_t *ui, const rmgui_style_resolved_t *style,
    int width, char glyph)
{
    return width > 0 ? rmgui__ui_prepare_text(ui, &glyph, 1, style->font_px) : 0;
}

int rmgui_tab_strip_prepare(const rmgui_ui_t *ui, const rmgui_tab_strip_t *s,
                            rmgui_tab_strip_style_fn resolve, void *context)
{
    rmgui_style_resolved_t style;
    int close_width = 0;
    if (ui == NULL || ui->target == NULL || !strip_valid(s))
        return -1;
    if (!rmgui__ui_has_record_font(ui))
        return 0;
    if (resolve == NULL &&
        rmgui_style_resolve(rmgui__ui_theme(ui), RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL,
            rmgui__ui_font_px(ui), rmgui__ui_scale(ui), &style) != 0)
        return -1;
    for (size_t i = 0; i < s->tabs->visible_count; ++i) {
        size_t index = s->tabs->first_visible + i;
        const char *label = s->labels[index];
        if (resolve != NULL &&
            resolve(context, RMGUI_STYLE_CLASS_TAB, rmgui_tab_states(s->tabs, index), &style) != 0)
            return -1;
        if (label != NULL && rmgui__ui_prepare_text(ui, label, strlen(label), style.font_px) != 0)
            return -1;
        if (s->closes[i].w > close_width)
            close_width = s->closes[i].w;
    }
    if (close_width == 0 && s->previous.w <= 0 && s->next.w <= 0 && s->list.w <= 0)
        return 0;
    if (strip_resolve(ui, resolve, context, RMGUI_STYLE_CLASS_BUTTON,
                     RMGUI_STYLE_STATE_NORMAL, &style) != 0 ||
        strip_prepare_control(ui, &style, close_width, STRIP_CLOSE) != 0 ||
        strip_prepare_control(ui, &style, s->previous.w, STRIP_PREVIOUS) != 0 ||
        strip_prepare_control(ui, &style, s->next.w, STRIP_NEXT) != 0)
        return -1;
    return strip_prepare_control(ui, &style, s->list.w, STRIP_LIST);
}

int rmgui_tab_strip_draw(const rmgui_ui_t *ui, const rmgui_tab_strip_t *s,
                         rmgui_tab_strip_style_fn resolve, void *context)
{
    rmgui_style_resolved_t style, controls;
    if (ui == NULL || ui->target == NULL || !strip_valid(s) ||
        strip_resolve(ui, resolve, context, RMGUI_STYLE_CLASS_BUTTON,
                      RMGUI_STYLE_STATE_NORMAL, &controls) != 0)
        return -1;
    rmgui_rect_t clip = rmgui_rect_intersect(ui->clip, s->bounds);
    for (size_t i = 0; i < s->tabs->visible_count; ++i) {
        size_t index = s->tabs->first_visible + i;
        if (strip_resolve(ui, resolve, context, RMGUI_STYLE_CLASS_TAB,
                          rmgui_tab_states(s->tabs, index), &style) != 0)
            return -1;
        strip_tab(ui->target, ui->font, s, i, &style, &controls, clip);
    }
    strip_finish(ui->target, ui->font, s, &controls, clip);
    return 0;
}
