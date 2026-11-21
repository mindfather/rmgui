#include "toast.h"
#include "paint.h"
#include "paint_internal.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static const char close_label[] = "x";

static int ready(const rmgui_toast_t *s)
{
    return s && s->items && s->capacity && s->max_visible &&
        s->max_visible <= s->capacity && s->count <= s->capacity &&
        s->width > 0 && s->height > 0 && s->gap >= 0 && (unsigned)s->corner <= RMGUI_TOAST_BOTTOM_RIGHT;
}
static size_t visible(const rmgui_toast_t *s)
{
    return s->count < s->max_visible ? s->count : s->max_visible;
}
int rmgui_toast_init(rmgui_toast_t *s, rmgui_toast_item_t *items, size_t cap, size_t max)
{
    if (!s || !items || !cap || !max || max > cap) return -1;
    *s = (rmgui_toast_t){.items=items, .capacity=cap, .max_visible=max,
        .corner=RMGUI_TOAST_TOP_RIGHT, .width=300, .height=64, .gap=8, .reflow_ms=180};
    return 0;
}
int rmgui_toast_enqueue(rmgui_toast_t *s, uint32_t id, const char *text,
    const char *action, rmgui_toast_severity_t severity, uint32_t timeout)
{
    if (!ready(s) || !id || id > INT_MAX || !text || (unsigned)severity > RMGUI_TOAST_ERROR ||
        s->count == s->capacity) return -1;
    for (size_t i = 0; i < s->count; ++i) if (s->items[i].id == id) return -1;
    s->items[s->count++] = (rmgui_toast_item_t){.id=id, .text=text, .action=action,
        .severity=severity, .timeout_ms=timeout, .remaining_ms=timeout};
    return 0;
}
int rmgui_toast_dismiss(rmgui_toast_t *s, uint32_t id)
{
    if (!ready(s) || !id) return -1;
    for (size_t i = 0; i < s->count; ++i) if (s->items[i].id == id) {
        memmove(s->items+i, s->items+i+1, (s->count-i-1)*sizeof *s->items);
        --s->count;
        if (s->pressed_id == id) s->pressed_id = 0;
        return 0;
    }
    return -1;
}
int rmgui_toast_arrange(rmgui_toast_t *s, rmgui_rect_t viewport)
{
    size_t n;
    int64_t stride, extent;
    if (!ready(s) || viewport.w < s->width || viewport.h < s->height) return -1;
    n = visible(s); stride = (int64_t)s->height + s->gap;
    if (n && n-1 > (size_t)(32767 / stride)) return -1;
    extent = n ? (int64_t)(n-1)*stride + s->height : 0;
    if (extent > 32767 || extent > viewport.h ||
        (int64_t)viewport.x + viewport.w > INT_MAX ||
        (int64_t)viewport.y + viewport.h > INT_MAX) return -1;
    s->viewport = viewport;
    for (size_t i = 0; i < n; ++i) {
        rmgui_toast_item_t *item = s->items+i;
        int32_t target = (int32_t)((int64_t)i * stride * 65536);
        if (!item->placed) {
            if (rmgui_motion_spring_init(&item->motion, 0, 220, 28) != 0) return -1;
            item->placed = 1; item->motion.target_q16 = target; item->motion_ms = 0;
        } else if (item->motion.target_q16 != target) {
            item->motion.target_q16 = target;
            item->motion_ms = 0;
        }
        if ((s->reduced_motion || !s->reflow_ms) &&
            rmgui_motion_spring_init(&item->motion, target, 220, 28) != 0) return -1;
    }
    return 0;
}
int rmgui_toast_step(rmgui_toast_t *s, uint32_t dt)
{
    size_t n;
    int changed = 0;
    if (!ready(s)) return -1;
    if (rmgui_toast_arrange(s, s->viewport) != 0) return -1;
    n = visible(s);
    /* Reverse iteration prevents newly promoted queue items from aging. */
    for (size_t i = n; i > 0; --i) {
        rmgui_toast_item_t *item = s->items+i-1;
        if (item->timeout_ms && !item->hovered && dt) {
            changed = 1;
            if (dt >= item->remaining_ms) {
                if (rmgui_toast_dismiss(s, item->id) != 0) return -1;
                continue;
            }
            item->remaining_ms -= dt;
        }
        if (item->motion.value_q16 != item->motion.target_q16) {
            uint32_t elapsed = item->motion_ms < s->reflow_ms ? s->reflow_ms - item->motion_ms : 0;
            if (dt >= elapsed) {
                if (rmgui_motion_spring_init(&item->motion, item->motion.target_q16, 220, 28) != 0) return -1;
                item->motion_ms = s->reflow_ms;
            } else {
                uint32_t remaining = dt;
                item->motion_ms += dt;
                while (remaining) {
                    uint16_t step = remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
                    changed |= rmgui_motion_spring_step(&item->motion, step);
                    remaining -= step;
                }
            }
            changed = 1;
        }
    }
    if (rmgui_toast_arrange(s, s->viewport) != 0) return -1;
    return changed;
}
int rmgui_toast_rect(const rmgui_toast_t *s, size_t i, rmgui_rect_t *out)
{
    rmgui_rect_t r;
    if (!ready(s) || !out || i >= visible(s) || !s->items[i].placed) return -1;
    r = s->viewport; r.w = s->width; r.h = s->height;
    if (s->corner == RMGUI_TOAST_TOP_RIGHT || s->corner == RMGUI_TOAST_BOTTOM_RIGHT)
        r.x += s->viewport.w-s->width;
    int offset = s->items[i].motion.value_q16 / 65536;
    if (s->corner == RMGUI_TOAST_BOTTOM_LEFT || s->corner == RMGUI_TOAST_BOTTOM_RIGHT)
        r.y += s->viewport.h-s->height-offset;
    else r.y += offset;
    *out = r; return 0;
}
static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x+r.w &&
        (int64_t)y < (int64_t)r.y+r.h;
}
static rmgui_input_result_t activate(rmgui_toast_t *s, size_t i, int action)
{
    rmgui_input_result_t r = {0};
    r.value = (int)s->items[i].id; r.consumed = r.repaint = 1;
    if (action && s->items[i].action) r.kind = RMGUI_INPUT_RESULT_ACTION;
    else r.kind = rmgui_toast_dismiss(s, s->items[i].id) ?
        RMGUI_INPUT_RESULT_REFUSED : RMGUI_INPUT_RESULT_CANCEL;
    return r;
}
rmgui_input_result_t rmgui_toast_input(rmgui_toast_t *s, size_t focus, const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    if (!ready(s) || !in) return r;
    if (in->kind == RMGUI_INPUT_KIND_KEY && focus < visible(s)) {
        if (in->u.key.key == RMGUI_INPUT_KEY_ENTER) return activate(s, focus, 1);
        if (in->u.key.key == RMGUI_INPUT_KEY_DELETE || in->u.key.key == RMGUI_INPUT_KEY_ESCAPE)
            return activate(s, focus, 0);
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        for (size_t i = 0; i < visible(s); ++i) s->items[i].hovered = 0;
        s->pressed_id = 0; return r;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_MOVE &&
        in->kind != RMGUI_INPUT_KIND_POINTER_PRESS && in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE) return r;
    for (size_t i = 0; i < visible(s); ++i) s->items[i].hovered = 0;
    uint32_t pressed = s->pressed_id;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) s->pressed_id = 0;
    for (size_t i = visible(s); i > 0; --i) {
        rmgui_rect_t rect;
        if (rmgui_toast_rect(s, i-1, &rect) != 0) continue;
        rmgui_toast_item_t *item = s->items+i-1;
        int hit = contains(rect, in->u.pointer.x, in->u.pointer.y);
        item->hovered = (uint8_t)hit;
        if (!hit) continue;
        int64_t from_right = (int64_t)rect.x+rect.w-in->u.pointer.x;
        int action = from_right > rect.h && from_right <= 3*(int64_t)rect.h && item->action;
        int control = from_right <= rect.h || action;
        r.cursor = control ? RMGUI_CURSOR_POINTER : RMGUI_CURSOR_ARROW;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && control) {
            s->pressed_id = item->id; s->pressed_action = (uint8_t)action;
            r.consumed = r.captured = r.repaint = 1;
        } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && pressed == item->id &&
                   control && action == s->pressed_action) return activate(s, i-1, action);
        break;
    }
    r.captured = s->pressed_id != 0;
    return r;
}
void rmgui_toast_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *s)
{
    if (!ready(s) || !target || !styles) return;
    for (size_t i = 0; i < visible(s); ++i) {
        rmgui_rect_t rect;
        if (rmgui_toast_rect(s, i, &rect) != 0) continue;
        const rmgui_toast_item_t *item = s->items+i;
        const rmgui_style_resolved_t *style = styles+item->severity;
        rmgui_paint_box_clipped_to(target, rect, clip, style);
        rmgui__paint_outline_to(target, rect, clip, style->border);
        rmgui_rect_t message = rect;
        int reserve = item->action ? 3*rect.h : rect.h;
        message.w = message.w > reserve ? message.w-reserve : 0;
        rmgui_paint_text_to(target, font, message, clip, rect.x+style->padding_x,
            rect.y+style->padding_y, item->text, strlen(item->text), style->font_px, style->text);
        rmgui_rect_t close = {rect.x+rect.w-rect.h, rect.y, rect.h, rect.h};
        rmgui_paint_text_to(target, font, close, clip, close.x+style->padding_x,
            close.y+style->padding_y, close_label, sizeof close_label - 1, style->font_px, style->text);
        if (item->action) {
            rmgui_rect_t action = {close.x-2*rect.h, rect.y, 2*rect.h, rect.h};
            rmgui_paint_text_to(target, font, action, clip, action.x+style->padding_x,
                action.y+style->padding_y, item->action, strlen(item->action), style->font_px, style->text);
        }
    }
}
void rmgui_toast_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *s)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_toast_paint_to(&target, font, styles, clip, s);
}

int rmgui_toast_prepare(const rmgui_ui_t *ui, const rmgui_toast_t *s,
    const rmgui_style_resolved_t styles[4])
{
    if (!ui || !ui->target || !ready(s) || !styles) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    size_t count = visible(s);
    for (size_t i = 0; i < count; ++i) {
        const rmgui_toast_item_t *item = &s->items[i];
        if (!item->placed) continue;
        int px = styles[item->severity].font_px;
        if (rmgui__ui_prepare_text(ui, item->text, strlen(item->text), px) ||
            rmgui__ui_prepare_text(ui, close_label, sizeof close_label - 1, px) ||
            (item->action && rmgui__ui_prepare_text(ui, item->action, strlen(item->action), px)))
            return -1;
    }
    return 0;
}

int rmgui_toast_draw(const rmgui_ui_t *ui, const rmgui_toast_t *s,
    const rmgui_style_resolved_t styles[4])
{
    if (!ui || !ui->target || !ready(s) || !styles) return -1;
    rmgui_toast_paint_to(ui->target, ui->font, styles, ui->clip, s);
    return 0;
}

int rmgui_a11y_from_toast(const rmgui_toast_t *s, size_t i, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t r = {0};
    if (!ready(s) || !out || i >= s->count) return -1;
    int urgent = s->items[i].severity >= RMGUI_TOAST_WARNING;
    r.role = urgent ? RMGUI_A11Y_ROLE_ALERT : RMGUI_A11Y_ROLE_STATUS;
    r.live = urgent ? RMGUI_A11Y_LIVE_ASSERTIVE : RMGUI_A11Y_LIVE_POLITE;
    r.name = s->items[i].text;
    r.states = RMGUI_A11Y_STATE_FOCUSABLE;
    if (i >= visible(s)) r.states |= RMGUI_A11Y_STATE_HIDDEN;
    *out = r; return 0;
}

int rmgui_toast_style_register(rmgui_style_ext_t *ext, size_t *id)
{
    static const rmgui_style_ext_property_t properties[] = {
        {.name="background", .kind=RMGUI_STYLE_EXT_COLOR},
        {.name="text", .kind=RMGUI_STYLE_EXT_COLOR},
        {.name="border", .kind=RMGUI_STYLE_EXT_COLOR}
    };
    static const rmgui_style_ext_value_t values[] = {
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={35,46,63,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={245,247,250,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={90,155,220,255}}
    };
    return rmgui_style_ext_register(ext, "toast", properties, values, 3, id);
}
