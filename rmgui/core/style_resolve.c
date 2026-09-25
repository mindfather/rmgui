/*
 * Resolution: one template, one state set -> one paint record.
 *
 * The merge rule, per painted role, reading the state set independently:
 *   face    DISABLED > PRESSED > SELECTED > HOVER > normal, with the
 *           per-class fall-throughs named at each class;
 *   border  FOCUSED -> focus, else border, independent of face, so
 *           SELECTED|FOCUSED is visibly both;
 *   text    DISABLED > SELECTED > text;
 *   fill    the button's DISABLED tint (painted last), the slider's filled
 *           track, the radio indicator (painted under SELECTED);
 *   thumb   slider PRESSED.
 * FOCUSED changes only the stroke: it is an attribute keyboard routing reads,
 * not a look.
 */
#include "style.h"

#include "font.h"

#include <limits.h>
#include <string.h>

static int clamp_int(int64_t value)
{
    return value > INT_MAX ? INT_MAX : (int)value;
}

/* A non-negative metric at `percent` scale, rounded half up. */
static int scale(int value, int percent)
{
    return clamp_int(((int64_t)value * percent + 50) / 100);
}

#define HAS(states, flag) (((states) & RMGUI_STYLE_STATE_##flag) != 0u)

static void resolve_button(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    const rmgui_button_style_t *t = &style->button;
    out->pad_x = scale(t->pad_x, percent);
    out->pad_y = scale(t->pad_y, percent);
    out->gap = scale(t->gap, percent);
    /* DISABLED declares no face: it is the normal face plus the tint. */
    out->face = HAS(states, DISABLED) ? t->normal
                : HAS(states, PRESSED) ? t->pressed
                : HAS(states, SELECTED) || HAS(states, HOVER) ? t->hover
                : t->normal;
    if (HAS(states, DISABLED))
        out->fill = t->disabled;
    out->text = t->text;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
}

static void resolve_dropdown(const rmgui_style_snapshot_t *style,
                             rmgui_style_states_t states, int percent,
                             rmgui_style_resolved_t *out)
{
    const rmgui_dropdown_style_t *t = &style->dropdown;
    out->pad_x = scale(t->pad_x, percent);
    out->pad_y = scale(t->pad_y, percent);
    out->gap = scale(t->gap, percent);
    out->chevron_w = scale(t->chevron_w, percent);
    out->face = HAS(states, DISABLED) ? t->disabled
                : HAS(states, PRESSED) || HAS(states, SELECTED) ||
                          HAS(states, HOVER)
                    ? t->hover
                    : t->normal;
    out->text = t->text;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
}

static void resolve_slider(const rmgui_style_snapshot_t *style,
                           rmgui_style_states_t states, int percent,
                           rmgui_style_resolved_t *out)
{
    const rmgui_slider_style_t *t = &style->slider;
    out->track_h = scale(t->track_h, percent);
    out->thumb_w = scale(t->thumb_w, percent);
    out->face = t->track;
    out->fill = t->fill;
    out->thumb = HAS(states, PRESSED) ? t->thumb_pressed : t->thumb;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
    out->notch = t->notch;
}

/* RADIO declares no DISABLED or SELECTED face: DISABLED dims the label, and
 * SELECTED is the indicator the painter fills with `fill`. */
static void resolve_radio(const rmgui_style_snapshot_t *style,
                          rmgui_style_states_t states, int percent,
                          rmgui_style_resolved_t *out)
{
    const rmgui_choice_style_t *t = &style->radio;
    out->indicator_size = scale(t->indicator_size, percent);
    out->face = HAS(states, PRESSED) ? t->pressed
                : HAS(states, HOVER) ? t->hover
                : t->normal;
    out->fill = t->selected;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
    if (HAS(states, DISABLED))
        out->text = style->colors.text_dim;
}

/* Selection is not focus: a selected row takes the selected face and keeps
 * its own border until it is the focused one. */
static void resolve_list_row(const rmgui_style_snapshot_t *style,
                             rmgui_style_states_t states, int percent,
                             rmgui_style_resolved_t *out)
{
    const rmgui_list_row_style_t *t = &style->list_row;
    out->pad_x = scale(t->pad_x, percent);
    out->pad_y = scale(t->pad_y, percent);
    out->gap = scale(t->gap, percent);
    out->face = HAS(states, PRESSED) ? t->hover
                : HAS(states, SELECTED) ? t->selected
                : HAS(states, HOVER) ? t->hover
                : t->normal;
    out->text = HAS(states, DISABLED) ? t->disabled
                : HAS(states, SELECTED) ? t->selected_text
                : t->text;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
}

/* A DISABLED field dims its text and keeps its border. */
static void resolve_field(const rmgui_style_snapshot_t *style,
                          rmgui_style_states_t states, int percent,
                          rmgui_style_resolved_t *out)
{
    const rmgui_field_style_t *t = &style->field;
    out->pad_x = scale(t->pad, percent);
    out->pad_y = out->pad_x;
    out->border_w = scale(t->border_w, percent);
    out->face = t->surface;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    if (HAS(states, DISABLED))
        out->text = style->colors.text_dim;
}

static void resolve_tab(const rmgui_style_snapshot_t *style,
                        rmgui_style_states_t states, int percent,
                        rmgui_style_resolved_t *out)
{
    const rmgui_tab_style_t *t = &style->tab;
    out->pad_x = scale(t->pad_x, percent);
    out->pad_y = scale(t->pad_y, percent);
    out->gap = scale(t->gap, percent);
    out->border_w = scale(t->border_w, percent);
    out->face = HAS(states, DISABLED) ? t->disabled
                : HAS(states, PRESSED) ? t->pressed
                : HAS(states, SELECTED) ? t->selected
                : HAS(states, HOVER) ? t->hover
                : t->normal;
    out->text = t->text;
    out->border = HAS(states, FOCUSED) ? t->focus : t->border;
    out->focus = t->focus;
}

static void resolve_window_frame_metrics(const rmgui_window_frame_style_t *t,
                                         int percent,
                                         rmgui_style_resolved_t *out)
{
    out->title_pad_h = scale(t->title_pad_h, percent);
    out->border_w = scale(t->border_w, percent);
    out->control_size = scale(t->control_size, percent);
    out->control_gap = scale(t->control_gap, percent);
    out->frame_inner_inset = scale(t->frame_inner_inset, percent);
    out->control_right = scale(t->control_right, percent);
    out->control_face_inset = scale(t->control_face_inset, percent);
    out->card_margin = scale(t->card_margin, percent);
    out->card_close_hit = scale(t->card_close_hit, percent);
    out->card_close_face = scale(t->card_close_face, percent);
    out->tab_gap = scale(t->tab_gap, percent);
    out->tab_pad_x = scale(t->tab_pad_x, percent);
    out->tab_start_x = scale(t->tab_start_x, percent);
    out->orb_x = scale(t->orb_x, percent);
    out->orb_y = scale(t->orb_y, percent);
    out->orb_w = scale(t->orb_w, percent);
    out->orb_h = scale(t->orb_h, percent);
    out->clock_w = scale(t->clock_w, percent);
    out->clock_right_pad = scale(t->clock_right_pad, percent);
    out->mixer_w = scale(t->mixer_w, percent);
    out->mixer_h = scale(t->mixer_h, percent);
    out->mixer_margin = scale(t->mixer_margin, percent);
    out->resize_grip = scale(t->resize_grip, percent);
    out->resize_edge = scale(t->resize_edge, percent);
}

/* The title bar reads FOCUSED as the active window; the generic face,
 * border and fill roles alias the title gradient. */
static void resolve_window_frame(const rmgui_style_snapshot_t *style,
                                 rmgui_style_states_t states, int percent,
                                 rmgui_style_resolved_t *out)
{
    const rmgui_window_frame_style_t *t = &style->window_frame;
    int active = HAS(states, FOCUSED);
    resolve_window_frame_metrics(t, percent, out);
    out->taskbar_hi = t->taskbar_hi;
    out->taskbar_top = t->taskbar_top;
    out->taskbar_mid = t->taskbar_mid;
    out->taskbar_bot = t->taskbar_bot;
    out->title_edge = active ? t->title_edge : t->title_edge_inactive;
    out->title_top = active ? t->title_top : t->title_top_inactive;
    out->title_bot = active ? t->title_bot : t->title_bot_inactive;
    out->frame_inner = t->frame_inner;
    out->frame_outer = t->frame_outer;
    out->bevel_light = t->bevel_light;
    out->bevel_dark = t->bevel_dark;
    out->button_face = t->control_face;
    out->tab_face = HAS(states, SELECTED) ? t->tab_face_selected : t->tab_face;
    out->text = HAS(states, DISABLED) ? t->text_disabled : t->text;
    out->text_dim = t->text_disabled;
    out->text_edge = t->text_edge;
    out->desktop = t->desktop;
    out->border = out->title_edge;
    out->face = out->title_top;
    out->fill = out->title_bot;
    memcpy(out->cursor_pal, t->cursor_pal, sizeof out->cursor_pal);
    memcpy(out->orb_pal, t->orb_pal, sizeof out->orb_pal);
}

static void resolve_context_menu(const rmgui_style_snapshot_t *style,
                                 rmgui_style_states_t states, int percent,
                                 rmgui_style_resolved_t *out)
{
    const rmgui_context_menu_style_t *t = &style->context_menu;
    out->min_w = scale(t->min_w, percent);
    out->min_h = scale(t->min_h, percent);
    out->pad_x = scale(t->pad_x, percent);
    out->pad_y = scale(t->pad_y, percent);
    out->gap = scale(t->gap, percent);
    out->border_w = scale(t->border_w, percent);
    out->surface = t->surface;
    out->separator = t->separator;
    out->face = HAS(states, DISABLED) ? t->normal
                : HAS(states, PRESSED) ? t->pressed
                : HAS(states, SELECTED) ? t->selected
                : HAS(states, HOVER) ? t->hover
                : t->normal;
    out->text = HAS(states, DISABLED) ? t->disabled
                : HAS(states, SELECTED) ? t->selected_text
                : t->text;
    out->border = t->border;
    out->focus = t->focus;
}

/* Height of a padded one-line text row: the stroke is reserved outside the
 * padding, so an intrinsic node hugs text + pad + the one-pixel border. */
static int text_row_h(const rmgui_style_resolved_t *rs)
{
    return clamp_int((int64_t)rs->line_height + 2 * (int64_t)rs->pad_y + 2);
}

/*
 * The typography token of a text-bearing class. Returns 0 for the classes
 * whose text is sized by the caller's font size alone.
 */
static int class_text_style(const rmgui_style_snapshot_t *style,
                            rmgui_style_class_t class_id, int *text_style)
{
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        *text_style = style->button.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        *text_style = style->dropdown.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        *text_style = style->list_row.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_TAB:
        *text_style = style->tab.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        *text_style = style->window_frame.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        *text_style = style->context_menu.text_style;
        return 1;
    case RMGUI_STYLE_CLASS_SLIDER:
    case RMGUI_STYLE_CLASS_RADIO:
    case RMGUI_STYLE_CLASS_FIELD:
    case RMGUI_STYLE_CLASS_COUNT:
        break;
    }
    *text_style = RMGUI_STYLE_TEXT_BODY;
    return 0;
}

static int typography_delta(const rmgui_style_snapshot_t *style, int text_style)
{
    if (text_style == RMGUI_STYLE_TEXT_HEADING)
        return style->typography.heading;
    if (text_style == RMGUI_STYLE_TEXT_BUTTON)
        return style->typography.button;
    return style->typography.body;
}

int rmgui_style_resolve(const rmgui_style_snapshot_t *style,
                        rmgui_style_class_t class_id, rmgui_style_states_t states,
                        int font_px, int scale_percent,
                        rmgui_style_resolved_t *out)
{
    int text_style;
    int64_t text_px = font_px;
    if (style == NULL || out == NULL ||
        (unsigned)class_id >= (unsigned)RMGUI_STYLE_CLASS_COUNT ||
        (states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u ||
        font_px <= 0 || scale_percent <= 0)
        return -1;
    if (class_text_style(style, class_id, &text_style))
        text_px += typography_delta(style, text_style);
    if (text_px <= 0 || text_px > INT_MAX)
        return -1;

    memset(out, 0, sizeof *out);
    out->states = states;
    out->text_style = (rmgui_style_text_t)text_style;
    out->text = style->colors.text;
    out->border = style->colors.border;
    out->focus = style->colors.focus;
    out->font_px = scale((int)text_px, scale_percent);
    if (class_id != RMGUI_STYLE_CLASS_SLIDER)
        out->line_height = rmgui_font_line_height(out->font_px);
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        resolve_button(style, states, scale_percent, out);
        out->min_h = text_row_h(out);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        resolve_dropdown(style, states, scale_percent, out);
        out->min_h = text_row_h(out);
        if (out->min_h < scale(style->dropdown.min_h, scale_percent))
            out->min_h = scale(style->dropdown.min_h, scale_percent);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        resolve_slider(style, states, scale_percent, out);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        resolve_radio(style, states, scale_percent, out);
        /* The painter clamps the indicator to row height - 4, so the
         * intrinsic cell never clamps it. */
        out->min_h = clamp_int((int64_t)out->indicator_size + 4);
        if (out->line_height > out->min_h)
            out->min_h = out->line_height;
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        resolve_list_row(style, states, scale_percent, out);
        out->min_h = text_row_h(out);
        if (out->min_h < scale(style->list_row.min_h, scale_percent))
            out->min_h = scale(style->list_row.min_h, scale_percent);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        resolve_field(style, states, scale_percent, out);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        resolve_tab(style, states, scale_percent, out);
        out->min_h = text_row_h(out);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        resolve_window_frame(style, states, scale_percent, out);
        out->min_h = clamp_int((int64_t)out->line_height + out->title_pad_h);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        resolve_context_menu(style, states, scale_percent, out);
        break;
    case RMGUI_STYLE_CLASS_COUNT:
        break;
    }
    return 0;
}

/* snprintf-shaped append: writes what fits, returns what the text needs. */
static size_t name_append(char *out, size_t cap, size_t length, const char *text)
{
    size_t needed = strlen(text);
    if (out != NULL && cap != 0 && length + 1u < cap) {
        size_t room = cap - length - 1u;
        size_t take = needed < room ? needed : room;
        memcpy(out + length, text, take);
        out[length + take] = '\0';
    }
    return length + needed;
}

size_t rmgui_style_states_name(rmgui_style_states_t states, char *out, size_t cap)
{
    static const char *const FLAGS[RMGUI_STYLE_STATE_FLAG_COUNT] = {
        "HOVER", "PRESSED", "FOCUSED", "DISABLED", "SELECTED"
    };
    size_t length = 0;
    unsigned flag;
    if (out != NULL && cap != 0)
        out[0] = '\0';
    states &= (rmgui_style_states_t)RMGUI_STYLE_STATE_ALL;
    if (states == RMGUI_STYLE_STATE_NORMAL)
        return name_append(out, cap, 0, "NORMAL");
    for (flag = 0; flag < RMGUI_STYLE_STATE_FLAG_COUNT; ++flag) {
        if ((states & (1u << flag)) == 0u)
            continue;
        if (length != 0)
            length = name_append(out, cap, length, "+");
        length = name_append(out, cap, length, FLAGS[flag]);
    }
    return length;
}

/* Backs `take` off a UTF-8 continuation byte so the prefix ends on a
 * codepoint boundary. */
static size_t utf8_boundary(const char *text, size_t take)
{
    while (take > 0 && ((unsigned char)text[take] & 0xC0u) == 0x80u)
        --take;
    return take;
}

size_t rmgui_style_ellipsize(const char *text, int font_px, int max_w,
                             char *out, size_t out_cap)
{
    static const char suffix[] = "...";
    size_t length;
    size_t take;
    int suffix_w;
    if (out == NULL || out_cap == 0)
        return 0;
    if (text == NULL)
        text = "";
    length = strlen(text);
    take = rmgui_font_fit(text, length, font_px, max_w);
    if (take == length && length < out_cap) {
        memcpy(out, text, length + 1u);
        return length;
    }
    suffix_w = rmgui_font_measure(suffix, font_px);
    if (suffix_w > max_w || out_cap < sizeof suffix) {
        take = utf8_boundary(text, take < out_cap - 1u ? take : out_cap - 1u);
        memcpy(out, text, take);
        out[take] = '\0';
        return take;
    }
    take = rmgui_font_fit(text, length, font_px, max_w - suffix_w);
    if (take > out_cap - sizeof suffix)
        take = out_cap - sizeof suffix;
    take = utf8_boundary(text, take);
    memcpy(out, text, take);
    memcpy(out + take, suffix, sizeof suffix);
    return take + sizeof suffix - 1u;
}
