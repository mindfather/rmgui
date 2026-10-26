/* button.c — the button element. */
#include "button.h"

#include <limits.h>
#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin_internal.h"
#include "text.h"

/* Rows the painter keeps from its one flow pass; a label with more rows is
 * flowed a second time to paint. */
#define BUTTON_KEPT_ROWS 8

/* One flowed row: bytes [start, end) of the label, `width` pixels wide. */
typedef struct {
    uint16_t start, end;
    int width;
} button_row_t;

_Static_assert(RMGUI_TEXT_MEASURE_CAP - 1 <= UINT16_MAX,
               "row offsets must fit uint16_t");

/* The row of `label` starting at `offset`, broken at `wrap_w` (0: only at
 * newlines). Returns 0 and fills `row`, or -1 when the flow refuses or does
 * not advance. */
static int label_row(const rmgui_font_t *font, const char *label,
                     size_t length, size_t offset, int font_px, int wrap_w,
                     rmgui_text_line_t *row)
{
    if (rmgui_text_flow_line_prefix(label, length, offset, font_px, wrap_w,
                                    rmgui_font_measure_layout,
                                    rmgui_font_measure_prefix, font,
                                    row) != 0 ||
        row->next <= offset)
        return -1;
    return 0;
}

static int clamp_int(int64_t value)
{
    return value > INT_MAX ? INT_MAX : value < INT_MIN ? INT_MIN : (int)value;
}

rmgui_size_t rmgui_button_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  const char *label, int max_w)
{
    rmgui_size_t size = {0, 0};
    rmgui_paint_inset_t inset;
    rmgui_text_line_t row;
    size_t length = label != NULL ? strlen(label) : 0;
    size_t offset;
    int64_t wrap_w = 0;
    int64_t widest = 0;
    int64_t rows = 0;
    int64_t w;
    int64_t h;

    if (rs == NULL)
        return size;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_BUTTON, rs);
    if (max_w > 0) {
        wrap_w = (int64_t)max_w - 2 * (int64_t)inset.x;
        if (wrap_w < 1)
            wrap_w = 1;
    }
    if (length >= RMGUI_TEXT_MEASURE_CAP)
        length = 0;
    for (offset = 0; offset < length; offset = row.next) {
        if (label_row(font, label, length, offset, rs->font_px, (int)wrap_w,
                      &row) != 0) {
            widest = rows = 0;
            break;
        }
        if (row.width > widest)
            widest = row.width;
        ++rows;
    }
    w = widest + 2 * (int64_t)inset.x;
    h = rows * rs->line_height + 2 * (int64_t)inset.y;
    size.w = clamp_int(w > rs->min_width ? w : rs->min_width);
    size.h = clamp_int(h > rs->min_height ? h : rs->min_height);
    return size;
}

static void paint_row(rmgui_target_t *fb, rmgui_font_t *font,
                      const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                      rmgui_rect_t clip, rmgui_rect_t content,
                      const char *label, button_row_t row, int64_t y,
                      rmgui_color_t ink)
{
    if (row.end == row.start)
        return;
    rmgui_paint_text_to(fb, font, rect, clip,
                     clamp_int(content.x + ((int64_t)content.w - row.width) / 2),
                     clamp_int(y), label + row.start,
                     (size_t)row.end - row.start, rs->font_px, ink);
}

/* The label, flowed once: rows are kept while they fit BUTTON_KEPT_ROWS,
 * the rest only counted; a longer label is flowed again to paint, stopping
 * below the visible area. */
static void paint_label(rmgui_target_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, const char *label)
{
    button_row_t kept[BUTTON_KEPT_ROWS];
    rmgui_color_t ink;
    rmgui_rect_t content = rmgui_paint_content_box(
        rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_BUTTON, rs));
    rmgui_text_line_t row;
    size_t length = strlen(label);
    size_t offset;
    size_t count = 0;
    size_t i;
    int64_t line_h = rs->line_height;
    int64_t bottom = (int64_t)clip.y + clip.h;
    int64_t y;

    if (length == 0 || length >= RMGUI_TEXT_MEASURE_CAP || content.w <= 0 ||
        line_h <= 0)
        return;
    ink = rmgui__skin_label_ink(rs, RMGUI_SKIN_TARGET_BUTTON,
                               RMGUI_SKIN_PART_FACE, rs->states);
    for (offset = 0; offset < length; offset = row.next, ++count) {
        if (label_row(font, label, length, offset, rs->font_px, content.w,
                      &row) != 0)
            break;
        if (count < BUTTON_KEPT_ROWS)
            kept[count] = (button_row_t){(uint16_t)offset, (uint16_t)row.end,
                                         row.width};
    }
    y = content.y + ((int64_t)content.h - (int64_t)count * line_h) / 2 +
        ((rs->states & RMGUI_STYLE_STATE_PRESSED) != 0);
    if (count <= BUTTON_KEPT_ROWS) {
        for (i = 0; i < count; ++i, y += line_h)
            paint_row(fb, font, rs, rect, clip, content, label, kept[i], y, ink);
        return;
    }
    if ((int64_t)rect.y + rect.h < bottom)
        bottom = (int64_t)rect.y + rect.h;
    for (offset = 0, i = 0; i < count && y < bottom;
         offset = row.next, ++i, y += line_h) {
        if (label_row(font, label, length, offset, rs->font_px, content.w,
                      &row) != 0)
            return;
        if (y + line_h > rect.y && y + line_h > clip.y)
            paint_row(fb, font, rs, rect, clip, content, label,
                      (button_row_t){(uint16_t)offset, (uint16_t)row.end,
                                     row.width},
                      y, ink);
    }
}

void rmgui_button_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, const char *label)
{
    if (fb == NULL || rs == NULL)
        return;
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_BUTTON,
                          RMGUI_SKIN_PART_FACE, rs->states, rect, clip,
                          rs->skin_origin_x, rs->skin_origin_y)) {
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip, rs->background);
        if ((rs->states & RMGUI_STYLE_STATE_DISABLED) != 0)
            rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip, rs->overlay_disabled);
        rmgui__paint_outline_to(fb, rect, clip, rs->border);
    }
    if (label != NULL)
        paint_label(fb, font, rs, rect, clip, label);
}

void rmgui_button_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_button_paint_to(&target, font, rs, rect, clip, label);
}

static void set_state(rmgui_button_t *self, unsigned state, int on)
{
    if (on)
        self->states = (uint8_t)(self->states | state);
    else
        self->states = (uint8_t)(self->states & ~state);
}

rmgui_input_result_t rmgui_button_input(rmgui_button_t *self, rmgui_rect_t rect,
                                        const rmgui_input_t *in)
{
    rmgui_input_result_t res = {RMGUI_INPUT_RESULT_NONE, 0, 0, 0, 0};
    uint8_t before;
    int enabled;
    int inside;

    if (self == NULL || in == NULL)
        return res;
    before = self->states;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled)
        self->capture = 0;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        inside = rmgui__paint_contains(rect, in->u.pointer.x, in->u.pointer.y);
        set_state(self, RMGUI_STYLE_STATE_HOVER, inside);
        res.consumed = (uint8_t)(inside || self->capture);
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside && !enabled)
            res.kind = RMGUI_INPUT_RESULT_REFUSED;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside && enabled)
            self->capture = 1;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && self->capture) {
            self->capture = 0;
            if (inside)
                res.kind = RMGUI_INPUT_RESULT_ACTIVATE;
        }
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        set_state(self, RMGUI_STYLE_STATE_HOVER, 0);
        self->capture = 0;
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (enabled && (in->u.key.key == RMGUI_INPUT_KEY_SPACE ||
                        in->u.key.key == RMGUI_INPUT_KEY_ENTER)) {
            res.kind = RMGUI_INPUT_RESULT_ACTIVATE;
            res.consumed = 1;
        }
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        set_state(self, RMGUI_STYLE_STATE_FOCUSED,
                  in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
        res.consumed = 1;
        break;
    default:
        break;
    }
    set_state(self, RMGUI_STYLE_STATE_PRESSED,
              self->capture && (self->states & RMGUI_STYLE_STATE_HOVER) != 0);
    res.captured = self->capture;
    res.repaint = self->states != before;
    return res;
}
