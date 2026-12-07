/* dropdown.c — dropdown state machine, measure and closed-row painter. */
#include "dropdown.h"

#include <limits.h>
#include <string.h>

#include "font.h"
#include "list_row.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin_internal.h"
#include "target_font.h"
#include "ui_internal.h"

enum { CAPTURE_NONE, CAPTURE_ROW, CAPTURE_OPTION };

#define POINTER_STATES (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)

static const char ELLIPSIS[] = "...";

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

/* Scrolls the popup the least distance that shows the highlighted option. */
static void reveal(rmgui_dropdown_t *self)
{
    if (self->highlighted < self->first_visible)
        self->first_visible = self->highlighted;
    else if (self->highlighted - self->first_visible >= self->visible_rows)
        self->first_visible =
            (size_t)(self->highlighted - self->visible_rows + 1u);
}

static void popup_open(rmgui_dropdown_t *self)
{
    self->open = 1;
    self->highlighted = self->selected;
    self->hover = self->pressed = RMGUI_DROPDOWN_NONE;
    reveal(self);
}

static void popup_close(rmgui_dropdown_t *self)
{
    self->open = 0;
    self->highlighted = self->selected;
    self->hover = self->pressed = RMGUI_DROPDOWN_NONE;
    if (self->capture == CAPTURE_OPTION)
        self->capture = CAPTURE_NONE;
}

static rmgui_input_result_t pick(rmgui_dropdown_t *self, size_t option)
{
    self->selected = option;
    popup_close(self);
    return result(RMGUI_INPUT_RESULT_CHANGE, option, 1);
}

/* Popup option under (x, y), or RMGUI_DROPDOWN_NONE. */
static size_t option_at(const rmgui_dropdown_t *self,
                          const rmgui_rect_t *options, int x, int y)
{
    size_t row;
    if (!self->open || options == NULL)
        return RMGUI_DROPDOWN_NONE;
    for (row = 0; row < self->visible_rows; ++row)
        if (contains(options[row], x, y))
            return (size_t)(self->first_visible + row);
    return RMGUI_DROPDOWN_NONE;
}

/* HOVER/PRESSED of the closed row and the hovered option for (x, y). */
static void track(rmgui_dropdown_t *self, rmgui_rect_t row,
                  const rmgui_rect_t *options, int x, int y)
{
    self->states &= (uint8_t)~POINTER_STATES;
    if (contains(row, x, y)) {
        self->states |= RMGUI_STYLE_STATE_HOVER;
        if (self->capture == CAPTURE_ROW)
            self->states |= RMGUI_STYLE_STATE_PRESSED;
    }
    self->hover = option_at(self, options, x, y);
}

static rmgui_input_result_t press(rmgui_dropdown_t *self, int on_row)
{
    if (on_row) {
        self->capture = CAPTURE_ROW;
        self->states |= RMGUI_STYLE_STATE_PRESSED;
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    }
    if (self->hover != RMGUI_DROPDOWN_NONE) {
        self->capture = CAPTURE_OPTION;
        self->pressed = self->hover;
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    }
    if (!self->open)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    popup_close(self);
    return result(RMGUI_INPUT_RESULT_CANCEL, 0, 0);
}

static rmgui_input_result_t release(rmgui_dropdown_t *self, int on_row)
{
    uint8_t capture = self->capture;
    size_t pressed = self->pressed;

    self->capture = CAPTURE_NONE;
    self->pressed = RMGUI_DROPDOWN_NONE;
    self->states &= (uint8_t)~RMGUI_STYLE_STATE_PRESSED;
    if (capture == CAPTURE_OPTION)
        return self->hover == pressed ? pick(self, pressed)
                                      : result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    if (capture != CAPTURE_ROW)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    if (!on_row)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    if (self->open) {
        popup_close(self);
        return result(RMGUI_INPUT_RESULT_CANCEL, 0, 1);
    }
    popup_open(self);
    return result(RMGUI_INPUT_RESULT_OPEN, 0, 1);
}

static rmgui_input_result_t pointer(rmgui_dropdown_t *self, rmgui_rect_t row,
                                    const rmgui_rect_t *options,
                                    const rmgui_input_t *in)
{
    int x = in->u.pointer.x;
    int y = in->u.pointer.y;
    int on_row = contains(row, x, y);

    track(self, row, options, x, y);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
        return press(self, on_row);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE)
        return release(self, on_row);
    return result(RMGUI_INPUT_RESULT_NONE, 0,
                  on_row || self->hover != RMGUI_DROPDOWN_NONE ||
                      self->capture != CAPTURE_NONE);
}

static rmgui_input_result_t wheel(rmgui_dropdown_t *self, rmgui_rect_t row,
                                  const rmgui_rect_t *options,
                                  const rmgui_input_t *in)
{
    int x = in->u.wheel.x;
    int y = in->u.wheel.y;
    int64_t first;
    int64_t last_first;

    if (!self->open || (!contains(row, x, y) &&
                        option_at(self, options, x, y) == RMGUI_DROPDOWN_NONE))
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    last_first = (int64_t)self->count - self->visible_rows;
    first = (int64_t)self->first_visible + in->u.wheel.notches_y;
    if (first < 0)
        first = 0;
    if (first > last_first)
        first = last_first;
    if ((size_t)first != self->first_visible) {
        self->first_visible = (size_t)first;
        self->hover = RMGUI_DROPDOWN_NONE;
    }
    return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
}

/* The option `key` moves the highlight to, or -1 when `key` does not move it. */
static int highlight_target(const rmgui_dropdown_t *self, rmgui_input_key_t key)
{
    int at = self->highlighted;
    int last = self->count - 1;
    int page = self->visible_rows;

    switch (key) {
    case RMGUI_INPUT_KEY_UP:
        return at > 0 ? at - 1 : 0;
    case RMGUI_INPUT_KEY_DOWN:
        return at < last ? at + 1 : last;
    case RMGUI_INPUT_KEY_PAGE_UP:
        return at > page ? at - page : 0;
    case RMGUI_INPUT_KEY_PAGE_DOWN:
        return last - at > page ? at + page : last;
    case RMGUI_INPUT_KEY_HOME:
        return 0;
    case RMGUI_INPUT_KEY_END:
        return last;
    default:
        return -1;
    }
}

static rmgui_input_result_t key(rmgui_dropdown_t *self, rmgui_input_key_t key)
{
    int target;

    if (!self->open) {
        if (key != RMGUI_INPUT_KEY_SPACE && key != RMGUI_INPUT_KEY_ENTER)
            return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
        popup_open(self);
        return result(RMGUI_INPUT_RESULT_OPEN, 0, 1);
    }
    if (key == RMGUI_INPUT_KEY_ESCAPE) {
        popup_close(self);
        return result(RMGUI_INPUT_RESULT_CANCEL, 0, 1);
    }
    if (key == RMGUI_INPUT_KEY_ENTER)
        return pick(self, self->highlighted);
    target = highlight_target(self, key);
    if (target < 0)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    self->highlighted = (size_t)target;
    reveal(self);
    return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
}

static rmgui_input_result_t focus(rmgui_dropdown_t *self, int focused)
{
    if (focused)
        self->states |= RMGUI_STYLE_STATE_FOCUSED;
    else
        self->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
    return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
}

static rmgui_input_result_t disabled(rmgui_dropdown_t *self, rmgui_rect_t row,
                                     const rmgui_rect_t *options,
                                     const rmgui_input_t *in)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    int inside = 0;

    self->capture = CAPTURE_NONE;
    self->pressed = RMGUI_DROPDOWN_NONE;
    self->states &= (uint8_t)~RMGUI_STYLE_STATE_PRESSED;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        inside = contains(row, in->u.pointer.x, in->u.pointer.y) ||
                 option_at(self, options, in->u.pointer.x,
                           in->u.pointer.y) != RMGUI_DROPDOWN_NONE;
        track(self, row, NULL, in->u.pointer.x, in->u.pointer.y);
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside)
            r = result(RMGUI_INPUT_RESULT_REFUSED, 0, 1);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->states &= (uint8_t)~POINTER_STATES;
        self->hover = RMGUI_DROPDOWN_NONE;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        r = focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
        break;
    default:
        break;
    }
    if (self->open) {
        popup_close(self);
        r.kind = RMGUI_INPUT_RESULT_CANCEL;
        r.value = 0;
        r.consumed = 0;
    }
    return r;
}

/* 1 when the painted state (closed row set, popup contents) differs. */
static int painted_differs(const rmgui_dropdown_t *a, const rmgui_dropdown_t *b)
{
    return a->states != b->states || a->open != b->open ||
           a->selected != b->selected || a->highlighted != b->highlighted ||
           a->first_visible != b->first_visible || a->hover != b->hover ||
           a->pressed != b->pressed;
}

int rmgui_dropdown_init(rmgui_dropdown_t *self, size_t count,
                        size_t visible_rows, size_t selected)
{
    if (self == NULL || count == 0 || count > INT_MAX ||
        visible_rows == 0 || visible_rows > count || selected >= count)
        return -1;
    memset(self, 0, sizeof *self);
    self->count = (size_t)count;
    self->visible_rows = (size_t)visible_rows;
    self->selected = self->highlighted = (size_t)selected;
    self->hover = self->pressed = RMGUI_DROPDOWN_NONE;
    reveal(self);
    return 0;
}

rmgui_input_result_t rmgui_dropdown_input(rmgui_dropdown_t *self,
                                          rmgui_rect_t row,
                                          const rmgui_rect_t *options,
                                          const rmgui_input_t *in)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    rmgui_dropdown_t before;

    if (self == NULL || in == NULL)
        return r;
    before = *self;
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        r = disabled(self, row, options, in);
    } else {
        switch (in->kind) {
        case RMGUI_INPUT_KIND_POINTER_MOVE:
        case RMGUI_INPUT_KIND_POINTER_PRESS:
        case RMGUI_INPUT_KIND_POINTER_RELEASE:
            r = pointer(self, row, options, in);
            break;
        case RMGUI_INPUT_KIND_POINTER_LEAVE:
            self->states &= (uint8_t)~POINTER_STATES;
            self->hover = self->pressed = RMGUI_DROPDOWN_NONE;
            self->capture = CAPTURE_NONE;
            break;
        case RMGUI_INPUT_KIND_WHEEL:
            r = wheel(self, row, options, in);
            break;
        case RMGUI_INPUT_KIND_KEY:
            r = key(self, in->u.key.key);
            break;
        case RMGUI_INPUT_KIND_FOCUS_IN:
        case RMGUI_INPUT_KIND_FOCUS_OUT:
            r = focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
            break;
        case RMGUI_INPUT_KIND_TEXT:
            break;
        default:
            break;
        }
    }
    r.captured = self->capture != CAPTURE_NONE;
    r.repaint = (unsigned char)painted_differs(&before, self);
    return r;
}

rmgui_style_states_t rmgui_dropdown_option_states(const rmgui_dropdown_t *self,
                                                  size_t option)
{
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;

    if (self == NULL || option >= self->count)
        return states;
    if (option == self->hover) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (option == self->pressed)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if (option == self->selected)
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (self->open && option == self->highlighted)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    if (self->states & RMGUI_STYLE_STATE_DISABLED)
        states |= RMGUI_STYLE_STATE_DISABLED;
    return states;
}

rmgui_size_t rmgui_dropdown_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *const *labels, size_t count)
{
    rmgui_size_t size = {0, 0};
    rmgui_paint_inset_t inset;
    int widest = 0;
    size_t i;

    if (rs == NULL || (labels == NULL && count > 0))
        return size;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_DROPDOWN, rs);
    for (i = 0; i < count; ++i) {
        int w = labels[i] != NULL
                    ? rmgui_font_measure(font, labels[i], strlen(labels[i]),
                                         rs->font_px)
                    : 0;
        if (w > widest)
            widest = w;
    }
    int trailing = rs->chevron_width + inset.x;
    int well = rmgui__skin_dropdown_well(rs);
    size.w = widest + inset.x + (well > trailing ? well : trailing);
    size.h = rs->line_height + 2 * inset.y;
    if (size.h < rs->min_height)
        size.h = rs->min_height;
    return size;
}

/*
 * Draws `text` from (x, y) in `font` cut to `width` pixels: whole when it
 * fits, otherwise the longest prefix that leaves room for "..." followed by
 * "..." (the dots are dropped when they alone are wider than `width`). The
 * cut clips the whole text, so a glyph past the prefix that overhangs into
 * it still paints there. Nothing is written outside `ink`.
 */
static void draw_fitted(rmgui_target_t *fb, rmgui_font_t *font, int x, int y,
                        const char *text, int font_px, int width,
                        rmgui_rect_t ink, rmgui_color_t color)
{
    size_t length = strlen(text);
    size_t take;
    int dots_w;
    int prefix_w;
    rmgui_rect_t cut = ink;

    if (ink.w <= 0 || ink.h <= 0)
        return;
    if (width < 0)
        width = 0;
    if (rmgui_font_fit(font, text, length, font_px, width) == length) {
        rmgui_font_draw_to(font, fb, ink, x, y, text, length, font_px, color);
        return;
    }
    dots_w = rmgui_font_measure(font, ELLIPSIS, sizeof ELLIPSIS - 1u, font_px);
    take = rmgui_font_fit(font, text, length, font_px,
                          width > dots_w ? width - dots_w : 0);
    prefix_w = rmgui_font_measure(font, text, take, font_px);
    if ((int64_t)x + prefix_w < (int64_t)cut.x + cut.w)
        cut.w = (int)((int64_t)x + prefix_w - cut.x);
    if (cut.w > 0)
        rmgui_font_draw_to(font, fb, cut, x, y, text, length, font_px, color);
    if (dots_w <= width)
        rmgui_font_draw_to(font, fb, ink, x + prefix_w, y, ELLIPSIS,
                        sizeof ELLIPSIS - 1u, font_px, color);
}

/* The one-pixel outline of `r` with rmgui_draw_rect's edge ownership. */
static void stroke_rect(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        rmgui_color_t color)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    rmgui__paint_rule_to(fb, r.x, r.y, r.w, 1, clip, color);
    if (r.h > 1)
        rmgui__paint_rule_to(fb, r.x, r.y + r.h - 1, r.w, 1, clip, color);
    if (r.h > 2) {
        rmgui__paint_rule_to(fb, r.x, r.y + 1, 1, r.h - 2, clip, color);
        if (r.w > 1)
            rmgui__paint_rule_to(fb, r.x + r.w - 1, r.y + 1, 1, r.h - 2, clip,
                              color);
    }
}

static void paint_chevron(rmgui_target_t *fb, rmgui_rect_t slot, int width,
                          rmgui_rect_t clip, rmgui_color_t color)
{
    enum { Q16 = 65536 };
    clip = rmgui_rect_intersect(slot, clip);
    if (clip.w <= 0 || clip.h <= 0 || width <= 0 || color.a == 0)
        return;

    int64_t half_span = (int64_t)width * (Q16 / 4);
    int64_t half_height = (int64_t)slot.h * (Q16 / 2);
    if (half_span > half_height)
        half_span = half_height;
    int64_t center = (int64_t)slot.x * Q16 + (int64_t)slot.w * (Q16 / 2);
    int64_t top = (int64_t)slot.y * Q16 + half_height - half_span / 2;
    int64_t reach = half_span > Q16 ? half_span : Q16;
    if (center - reach < INT32_MIN || center + reach > INT32_MAX ||
        top < INT32_MIN || top + half_span + Q16 > INT32_MAX)
        return;

    int32_t x = (int32_t)center, y = (int32_t)top;
    int32_t span = (int32_t)half_span, depth = span / 2;
    int32_t tip = y + span;
    int middle = slot.w % 2;
    rmgui_rect_t arm = {slot.x, slot.y, slot.w / 2, slot.h};

    /* The arms extend past their clips so their cut edges do not affect
     * coverage. Each pixel belongs to only one piece, including the joint. */
    for (int side = -1; side <= 1; side += 2) {
        rmgui_rect_t cut = rmgui_rect_intersect(clip, arm);
        if (cut.w > 0) {
            const rmgui_draw_point_t points[] = {
                {x + side * span, y}, {x + side * (span - depth), y},
                {x - side * Q16, tip - depth + Q16},
                {x - side * Q16, tip + Q16}
            };
            rmgui_draw_aa_polygon_to(fb, cut, points, 4, color, RMGUI_DRAW_MODE_OVER);
        }
        arm.x += arm.w + middle;
    }
    if (middle) {
        rmgui_rect_t cut = rmgui_rect_intersect(clip,
            (rmgui_rect_t){slot.x + arm.w, slot.y, 1, slot.h});
        if (cut.w > 0) {
            /* A half-pixel center needs its own column and a flat inner join. */
            int32_t base = depth + Q16 / 2;
            if (base > span)
                base = span;
            const rmgui_draw_point_t points[] = {
                {x - base, tip - base}, {x + base, tip - base}, {x, tip}
            };
            rmgui_draw_aa_polygon_to(fb, cut, points, 3, color, RMGUI_DRAW_MODE_OVER);
        }
    }
}

void rmgui_dropdown_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label)
{
    rmgui_rect_t bound;
    rmgui_rect_t content;

    if (fb == NULL || rs == NULL)
        return;
    bound = rmgui_rect_intersect(rect, clip);
    if (bound.w <= 0 || bound.h <= 0)
        return;
    content = rmgui_paint_content_box(
        rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_DROPDOWN, rs));
    int well;
    if (!rmgui__skin_dropdown_face_to(fb, rs, rect, bound, &well)) {
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, bound, rs->background);
        stroke_rect(fb, rect, bound, rs->border);
    }
    rmgui_rect_t slot = content;
    int width = rs->chevron_width > 0 ? rs->chevron_width : 0;
    int trailing = width < content.w ? width : content.w;
    content.w -= trailing;
    if (well > 0) {
        int text_w = rect.w - well - (content.x - rect.x);
        if (content.w > text_w) content.w = text_w > 0 ? text_w : 0;
        int64_t x = (int64_t)rect.x + rect.w - well;
        slot.w = x <= INT_MAX ? well : 0;
        if (slot.w > 0) slot.x = (int)x;
    } else {
        slot.x += content.w;
        slot.w = trailing;
    }
    if (width > slot.w) width = slot.w;
    draw_fitted(fb, font, content.x, rect.y + (rect.h - rs->line_height) / 2,
                label != NULL ? label : "", rs->font_px,
                content.w, rmgui_rect_intersect(bound, content),
                rmgui__skin_label_ink(rs, RMGUI_SKIN_TARGET_DROPDOWN,
                                      RMGUI_SKIN_PART_FACE, rs->states));
    paint_chevron(fb, slot, width, bound,
                  well > 0 ? rmgui__skin_dropdown_well_ink(rs) : rs->chevron);
}

void rmgui_dropdown_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_dropdown_paint_to(&target, font, rs, rect, clip, label);
}

static int view_option_valid(const rmgui_dropdown_view_t *dropdown, size_t option)
{
    return dropdown != NULL && dropdown->state != NULL && option < dropdown->state->count;
}

static int view_selection_valid(const rmgui_dropdown_view_t *dropdown)
{
    return dropdown != NULL && dropdown->state != NULL &&
           dropdown->state->selected < dropdown->state->count;
}

static const char *view_label(const rmgui_dropdown_view_t *dropdown, size_t option)
{
    return dropdown->labels != NULL ? dropdown->labels[option] : NULL;
}

int rmgui_dropdown_prepare(const rmgui_ui_t *ui, const rmgui_dropdown_view_t *dropdown)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !view_selection_valid(dropdown))
        return -1;
    if (!rmgui__ui_has_record_font(ui))
        return 0;
    const char *text = view_label(dropdown, dropdown->state->selected);
    if (text == NULL || text[0] == '\0')
        return 0;
    if (rmgui_style_resolve(rmgui__ui_theme(ui), RMGUI_STYLE_CLASS_DROPDOWN,
        RMGUI_STYLE_STATE_NORMAL, rmgui__ui_font_px(ui), rmgui__ui_scale(ui), &style) != 0 ||
        rmgui__ui_prepare_text(ui, text, strlen(text), style.font_px) != 0)
        return -1;
    return rmgui__ui_prepare_text(ui, ELLIPSIS, sizeof ELLIPSIS - 1, style.font_px);
}

int rmgui_dropdown_draw(const rmgui_ui_t *ui, const rmgui_dropdown_view_t *dropdown,
                         rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !view_selection_valid(dropdown) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_DROPDOWN, dropdown->state->states, &style) != 0)
        return -1;
    rmgui_dropdown_paint_to(ui->target, ui->font, &style, box, ui->clip,
        ui->font != NULL ? view_label(dropdown, dropdown->state->selected) : NULL);
    return 0;
}

int rmgui_dropdown_option_prepare(const rmgui_ui_t *ui,
    const rmgui_dropdown_view_t *dropdown, size_t option)
{
    if (!view_option_valid(dropdown, option))
        return -1;
    return rmgui__ui_prepare_label(ui, RMGUI_STYLE_CLASS_LIST_ROW,
        RMGUI_STYLE_STATE_NORMAL, view_label(dropdown, option));
}

int rmgui_dropdown_option_draw(const rmgui_ui_t *ui,
    const rmgui_dropdown_view_t *dropdown, size_t option, rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !view_option_valid(dropdown, option) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_LIST_ROW,
            rmgui_dropdown_option_states(dropdown->state, option), &style) != 0)
        return -1;
    rmgui_list_row_paint_menu_to(ui->target, ui->font, &style, box, ui->clip,
        ui->font != NULL ? view_label(dropdown, option) : NULL);
    return 0;
}
