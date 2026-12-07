#include "combo.h"
#include "list_row.h"
#include "paint.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static int ready(const rmgui_combo_t *s)
{
    return s && s->field.text && s->committed && s->visible_rows &&
        s->committed_capacity > s->field.capacity &&
        s->match_capacity >= s->count && (!s->count || (s->entries && s->matches)) &&
        s->count <= INT_MAX && (unsigned)s->mode <= RMGUI_COMBO_SUBSTRING;
}
static int matches(const rmgui_combo_t *s, const char *label)
{
    size_t n = s->field.length;
    if (s->matcher) return s->matcher(label, s->field.text, n, s->matcher_user);
    if (s->mode == RMGUI_COMBO_SUBSTRING) return strstr(label, s->field.text) != NULL;
    return strlen(label) >= n && memcmp(label, s->field.text, n) == 0;
}
int rmgui_combo_filter(rmgui_combo_t *s)
{
    if (!ready(s)) return -1;
    s->match_count = 0;
    for (size_t i = 0; i < s->count; ++i)
        if (matches(s, s->entries[i])) s->matches[s->match_count++] = i;
    s->active = s->match_count ? 0 : RMGUI_COMBO_NONE;
    s->first = 0;
    return 0;
}
int rmgui_combo_bind(rmgui_combo_t *s, const rmgui_field_t *field,
    const char *const *entries, size_t count, size_t *indices, size_t capacity,
    char *saved, size_t saved_capacity, size_t visible)
{
    rmgui_combo_t next = {0};
    if (!s || !field || !field->text || field->multiline || field->mask.codepoint != 0 || !saved ||
        saved == field->text || saved_capacity <= field->capacity || !visible ||
        count > INT_MAX || capacity < count || (count && (!entries || !indices))) return -1;
    for (size_t i = 0; i < count; ++i)
        if (!entries[i] || strlen(entries[i]) > field->capacity) return -1;
    next.field = *field;
    next.entries = entries; next.count = count;
    next.matches = indices; next.match_capacity = capacity;
    next.committed = saved; next.committed_capacity = saved_capacity;
    next.committed_length = field->length; next.visible_rows = visible;
    next.selected = RMGUI_COMBO_NONE;
    memcpy(saved, field->text, field->length + 1);
    *s = next;
    return rmgui_combo_filter(s);
}
int rmgui_combo_open(rmgui_combo_t *s, int open)
{
    if (!ready(s)) return -1;
    s->open = !!open;
    return 0;
}
int rmgui_combo_commit(rmgui_combo_t *s, size_t entry)
{
    const char *text;
    size_t n;
    if (!ready(s) || (entry != RMGUI_COMBO_NONE && entry >= s->count)) return -1;
    text = entry == RMGUI_COMBO_NONE ? s->field.text : s->entries[entry];
    n = strlen(text);
    if (entry == RMGUI_COMBO_NONE) {
        for (entry = 0; entry < s->count; ++entry)
            if (strcmp(text, s->entries[entry]) == 0) break;
        if (entry == s->count) {
            if (!(s->flags & RMGUI_COMBO_FREE_TEXT)) return -1;
            entry = RMGUI_COMBO_NONE;
        }
    }
    if (rmgui_field_adopt(&s->field, text, n) != 0) return -1;
    memcpy(s->committed, s->field.text, n + 1);
    s->committed_length = n; s->selected = entry; s->open = 0;
    return rmgui_combo_filter(s);
}
int rmgui_combo_revert(rmgui_combo_t *s)
{
    if (!ready(s) || rmgui_field_adopt(&s->field, s->committed, s->committed_length) != 0)
        return -1;
    s->open = 0;
    return rmgui_combo_filter(s);
}
const char *rmgui_combo_suggestion(const rmgui_combo_t *s)
{
    const char *text;
    if (!ready(s) || !(s->flags & RMGUI_COMBO_AUTOCOMPLETE) ||
        !s->open || s->active >= s->match_count) return NULL;
    text = s->entries[s->matches[s->active]];
    if (strlen(text) <= s->field.length || memcmp(text, s->field.text, s->field.length)) return NULL;
    return text + s->field.length;
}
static int popup_valid(const rmgui_combo_t *s, rmgui_rect_t popup)
{
    return popup.w > 0 && popup.h > 0 && s->visible_rows <= (size_t)popup.h;
}
static size_t popup_rows(const rmgui_combo_t *s)
{
    if (s->first >= s->match_count) return 0;
    size_t remaining = s->match_count - s->first;
    return remaining < s->visible_rows ? remaining : s->visible_rows;
}
static int popup_edge(int height, size_t rows, size_t edge)
{
    return (int)((int64_t)edge * height / (int64_t)rows);
}
/* Keep exclusive rectangle ends representable without changing the row split. */
static rmgui_rect_t popup_extent(rmgui_rect_t popup)
{
    if (popup.x > INT_MAX - popup.w) popup.w = INT_MAX - popup.x;
    if (popup.y > INT_MAX - popup.h) popup.h = INT_MAX - popup.y;
    return popup;
}
static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
        (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}
static void reveal(rmgui_combo_t *s)
{
    if (s->active < s->first) s->first = s->active;
    if (s->active >= s->first + s->visible_rows)
        s->first = s->active - s->visible_rows + 1;
}
static rmgui_input_result_t commit_result(rmgui_combo_t *s, size_t entry)
{
    rmgui_input_result_t r = {0};
    r.consumed = r.repaint = 1;
    r.kind = rmgui_combo_commit(s, entry) ? RMGUI_INPUT_RESULT_REFUSED : RMGUI_INPUT_RESULT_SUBMIT;
    r.value = s->selected == RMGUI_COMBO_NONE ? -1 : (int)s->selected;
    return r;
}
rmgui_input_result_t rmgui_combo_input(rmgui_combo_t *s, rmgui_field_layout_t *layout,
    rmgui_rect_t row, rmgui_rect_t popup, const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    if (!ready(s) || !layout || !in || row.w <= 0 || row.h <= 0 ||
        !popup_valid(s, popup)) return r;
    if (!(s->field.states & RMGUI_STYLE_STATE_DISABLED)) {
        if (in->kind == RMGUI_INPUT_KIND_KEY &&
            (s->field.states & RMGUI_STYLE_STATE_FOCUSED)) {
            rmgui_input_key_t key = in->u.key.key;
            if (key == RMGUI_INPUT_KEY_UP || key == RMGUI_INPUT_KEY_DOWN) {
                if (!s->open) { s->open = 1; r.kind = RMGUI_INPUT_RESULT_OPEN; }
                else if (s->match_count) {
                    if (key == RMGUI_INPUT_KEY_DOWN && s->active + 1 < s->match_count) ++s->active;
                    if (key == RMGUI_INPUT_KEY_UP && s->active > 0) --s->active;
                }
                if (s->active < s->match_count) reveal(s);
                r.consumed = r.repaint = 1; return r;
            }
            if (key == RMGUI_INPUT_KEY_ENTER) return commit_result(s,
                s->open && s->active < s->match_count ? s->matches[s->active] : RMGUI_COMBO_NONE);
            if (key == RMGUI_INPUT_KEY_ESCAPE) {
                if (rmgui_combo_revert(s) == 0) r.kind = RMGUI_INPUT_RESULT_CANCEL;
                r.consumed = r.repaint = 1; return r;
            }
            if (key == RMGUI_INPUT_KEY_RIGHT && s->field.caret == s->field.length &&
                rmgui_combo_suggestion(s)) return commit_result(s, s->matches[s->active]);
        }
        if (s->open && (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
                         in->kind == RMGUI_INPUT_KIND_POINTER_MOVE) &&
            contains(popup_extent(popup), in->u.pointer.x, in->u.pointer.y)) {
            int y = in->u.pointer.y - popup.y;
            size_t n = (size_t)((int64_t)y * (int64_t)s->visible_rows / popup.h);
            /* The estimate can be one row early at a floor-rounded edge. */
            n += y >= popup_edge(popup.h, s->visible_rows, n + 1);
            if (n < popup_rows(s)) {
                size_t index = s->first + n;
                s->active = index;
                if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
                    return commit_result(s, s->matches[index]);
            }
            r.consumed = r.repaint = 1; r.cursor = RMGUI_CURSOR_POINTER; return r;
        }
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
            if (s->flags & RMGUI_COMBO_FREE_TEXT) r = commit_result(s, RMGUI_COMBO_NONE);
            else if (rmgui_combo_revert(s) == 0) r.repaint = 1;
        }
    }
    r = rmgui_field_input(&s->field, layout, row, in);
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE) {
        if (rmgui_combo_filter(s) != 0) r.kind = RMGUI_INPUT_RESULT_REFUSED;
        s->open = 1;
    }
    return r;
}
void rmgui_combo_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *field, const rmgui_style_resolved_t *normal,
    const rmgui_style_resolved_t *active, rmgui_rect_t row, rmgui_rect_t popup,
    rmgui_rect_t clip, const rmgui_combo_t *s, const rmgui_field_layout_t *layout,
    rmgui_field_caret_t caret)
{
    if (!ready(s) || !target || !field || !normal || !active || !layout) return;
    rmgui_field_paint_to(target, font, field, row, clip, &s->field, layout, caret);
    const char *suffix = rmgui_combo_suggestion(s);
    if (suffix) {
        int x = row.x + field->padding_x + 1 +
            rmgui_font_measure(font, s->field.text, s->field.length, field->font_px);
        rmgui_color_t color = field->text; color.a /= 2;
        rmgui_paint_text_to(target, font, row, clip, x, row.y + field->padding_y + 1,
            suffix, strlen(suffix), field->font_px, color);
    }
    if (!s->open || !popup_valid(s, popup)) return;
    rmgui_rect_t extent = popup_extent(popup);
    if (extent.w == 0) return;
    size_t count = popup_rows(s);
    int y0 = 0;
    for (size_t n = 0; n < count && y0 < extent.h; ++n) {
        size_t i = s->first + n;
        int y1 = popup_edge(popup.h, s->visible_rows, n + 1);
        if (y1 > extent.h) y1 = extent.h;
        rmgui_rect_t r = {popup.x, popup.y + y0, extent.w, y1 - y0};
        rmgui_list_row_paint_menu_to(target, font, i == s->active ? active : normal,
            r, clip, s->entries[s->matches[i]]);
        y0 = y1;
    }
}
void rmgui_combo_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t *field, const rmgui_style_resolved_t *normal,
    const rmgui_style_resolved_t *active, rmgui_rect_t row, rmgui_rect_t popup,
    rmgui_rect_t clip, const rmgui_combo_t *s, const rmgui_field_layout_t *layout,
    rmgui_field_caret_t caret)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_combo_paint_to(&target, font, field, normal, active, row, popup, clip, s, layout, caret);
}

static int view_ready(const rmgui_combo_view_t *view)
{
    return view && view->field_style && view->row_style && view->active_style &&
        ready(&view->state);
}

int rmgui_combo_prepare(const rmgui_ui_t *ui, const rmgui_combo_view_t *view,
    const rmgui_field_layout_t *layout)
{
    if (!ui || !ui->target || !view_ready(view) || !layout) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    const rmgui_combo_t *s = &view->state;
    if (rmgui_field_prepare(ui, &s->field, layout)) return -1;
    if (!s->open) return 0;
    const char *suffix = rmgui_combo_suggestion(s);
    if (suffix && rmgui__ui_prepare_text(ui, suffix, strlen(suffix), view->field_style->font_px))
        return -1;
    size_t count = popup_rows(s);
    for (size_t n = 0; n < count; ++n) {
        size_t i = s->first + n;
        const rmgui_style_resolved_t *style = i == s->active ? view->active_style : view->row_style;
        const char *label = s->entries[s->matches[i]];
        if (rmgui__ui_prepare_text(ui, label, strlen(label), style->font_px)) return -1;
    }
    return 0;
}

int rmgui_combo_draw(const rmgui_ui_t *ui, const rmgui_combo_view_t *view,
    rmgui_rect_t row, rmgui_rect_t popup, const rmgui_field_layout_t *layout,
    rmgui_field_caret_t caret)
{
    if (!ui || !ui->target || !view_ready(view) || !layout) return -1;
    rmgui_combo_paint_to(ui->target, ui->font, view->field_style, view->row_style,
        view->active_style, row, popup, ui->clip, &view->state, layout, caret);
    return 0;
}

int rmgui_a11y_from_combo(const rmgui_combo_t *s, const char *name,
    uint64_t active_id, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t r = {0};
    if (!ready(s) || !out) return -1;
    r.role = RMGUI_A11Y_ROLE_COMBOBOX; r.name = name; r.value_text = s->field.text;
    r.states = RMGUI_A11Y_STATE_FOCUSABLE |
        (s->open ? RMGUI_A11Y_STATE_EXPANDED : RMGUI_A11Y_STATE_COLLAPSED);
    if (s->field.states & RMGUI_STYLE_STATE_FOCUSED) r.states |= RMGUI_A11Y_STATE_FOCUSED;
    if (s->field.states & RMGUI_STYLE_STATE_DISABLED) r.states |= RMGUI_A11Y_STATE_DISABLED;
    if (s->open && s->active < s->match_count) r.active_descendant = active_id;
    *out = r; return 0;
}

int rmgui_combo_style_register(rmgui_style_ext_t *ext, size_t *id)
{
    static const rmgui_style_ext_property_t properties[] = {
        {.name="background", .kind=RMGUI_STYLE_EXT_COLOR},
        {.name="text", .kind=RMGUI_STYLE_EXT_COLOR},
        {.name="border", .kind=RMGUI_STYLE_EXT_COLOR}
    };
    static const rmgui_style_ext_value_t values[] = {
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={26,32,44,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={235,240,250,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR, .color={80,145,215,255}}
    };
    return rmgui_style_ext_register(ext, "combo", properties, values, 3, id);
}
