/* tab.c — tab strip selection model, input, measure and painters. */
#include "tab.h"

#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin_internal.h"

#define POINTER_STATES (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    rmgui_input_result_t r;
    r.kind = kind;
    r.value = value;
    r.consumed = (unsigned char)consumed;
    r.captured = 0;
    r.repaint = 0;
    return r;
}

static int tab_is_enabled(const rmgui_tab_t *self, size_t tab)
{
    return tab < RMGUI_TAB_MAX &&
           (self->disabled & (UINT32_C(1) << tab)) == 0;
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
    self->selected = (uint8_t)index;
    rmgui_tab_viewport(self, self->visible_count);
}

void rmgui_tab_viewport(rmgui_tab_t *self, size_t capacity)
{
    size_t visible;

    if (capacity == 0)
        capacity = 1;
    visible = capacity < self->count ? capacity : self->count;
    self->visible_count = (uint8_t)visible;
    if (self->selected < self->first_visible)
        self->first_visible = self->selected;
    if (self->selected >= self->first_visible + visible)
        self->first_visible = (uint8_t)(self->selected - visible + 1u);
    if (self->first_visible > self->count - visible)
        self->first_visible = (uint8_t)(self->count - visible);
}

int rmgui_tab_init(rmgui_tab_t *self, const rmgui_tab_item_t *items,
                   size_t count, uint32_t disabled_mask, size_t selected)
{
    size_t i;
    size_t j;

    if (self == NULL || items == NULL || count == 0 || count > RMGUI_TAB_MAX ||
        (count < 32 && (disabled_mask >> count) != 0) ||
        selected >= count ||
        (disabled_mask & (UINT32_C(1) << selected)) != 0)
        return -1;
    for (i = 0; i < count; ++i) {
        if (items[i].tab_id == 0 || items[i].panel_id == 0)
            return -1;
        for (j = 0; j < i; ++j)
            if (items[i].tab_id == items[j].tab_id ||
                items[i].panel_id == items[j].panel_id)
                return -1;
    }
    memset(self, 0, sizeof *self);
    memcpy(self->items, items, count * sizeof *items);
    self->disabled = disabled_mask;
    self->count = (uint8_t)count;
    self->selected = (uint8_t)selected;
    self->hover = self->pressed = RMGUI_TAB_NONE;
    rmgui_tab_viewport(self, count);
    return 0;
}

uint64_t rmgui_tab_panel(const rmgui_tab_t *self)
{
    return self->items[self->selected].panel_id;
}

uint64_t rmgui_tab_enter(const rmgui_tab_t *self)
{
    uint64_t saved = self->saved_focus[self->selected];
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
static uint8_t tab_at(const rmgui_tab_t *self, const rmgui_rect_t *tabs,
                      int x, int y)
{
    uint8_t i;
    if (tabs == NULL)
        return RMGUI_TAB_NONE;
    for (i = 0; i < self->visible_count; ++i)
        if (contains(tabs[i], x, y))
            return (uint8_t)(self->first_visible + i);
    return RMGUI_TAB_NONE;
}

static rmgui_input_result_t pointer(rmgui_tab_t *self, const rmgui_rect_t *tabs,
                                    const rmgui_input_t *in)
{
    uint8_t pressed = self->pressed;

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
    uint8_t before_hover;
    uint8_t before_pressed;
    uint8_t before_selected;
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
                     rmgui_skin_part_t part, rmgui_style_states_t states,
                     int divider)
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
    } else if (divider) {
        int width = border > 0 ? border : 1;
        if (width > rect.w)
            width = rect.w;
        rmgui__paint_rule_to(fb, rect.x + rect.w - width, rect.y, width,
                            rect.h, bound, rs->border);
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
                     RMGUI_SKIN_PART_FACE, rs->states, 0);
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
    tab_paint_part_to(fb, font, rs, rect, clip, label, parts[position], states,
        position == RMGUI_TAB_SEGMENT_FIRST ||
        position == RMGUI_TAB_SEGMENT_MIDDLE);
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
