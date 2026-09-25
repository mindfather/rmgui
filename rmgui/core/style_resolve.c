/* ui_style_resolve.c — schema-v1 style resolution and the bounded measure
 * cache (#783).
 *
 * Responsibility: merging a declaration into one resolved record per class
 * and state SET (rmgui_style_resolve — the merge rule stated once), text
 * measurement against the uifont layer, the 128-entry measure cache keyed by
 * declaration generation, and the name/hash/inspect helpers every receipt is
 * spelled from. The cache and the resolution counter are this unit's only
 * mutable state; install resets them through the family-private
 * rmgui__style_cache_reset seam declared in ui_style.c, and the slider/radio
 * arithmetic shares the kernel's rmgui__style_metric_valid bound. Class-arm order,
 * resolution precedence and cache keying are observable contract, unchanged
 * from the pre-split unit.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style.c (#783);
 * only module headers, import lines and the rmgui__style_metric_valid declaration
 * differ.
 */
#include "style.h"

#include "font.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Metric sanity bound shared with the kernel's validation, defined in
 * ui_style.c (#783 family seam; no private header in this four-file split). */
int rmgui__style_metric_valid(int value);

/*
 * Longest text a resolution may carry in the cache. Matched to the font
 * layer's own measure-cache text bound: a resolution that the font cache
 * cannot serve is not worth retaining here either.
 */
#define STYLE_MEASURE_TEXT_CAP 256

typedef struct {
    int valid;
    uint64_t generation;
    size_t text_length;
    rmgui_style_query_t query;
    rmgui_style_resolved_t value;
    unsigned char text[STYLE_MEASURE_TEXT_CAP];
} style_cache_entry_t;

static uint64_t g_style_resolutions;
static style_cache_entry_t g_style_cache[RMGUI_STYLE_CACHE_CAP];
static size_t g_style_cache_next;


static int style_scale(int value, int percent)
{
    long long scaled = (long long)value * (long long)percent;
    long long result = (scaled + 50) / 100;
    return result > INT_MAX ? INT_MAX : (int)result;
}

static int style_font_delta(const rmgui_style_snapshot_t *style,
                            rmgui_style_text_t text_style)
{
    if (text_style == RMGUI_STYLE_TEXT_HEADING)
        return style->typography.heading;
    if (text_style == RMGUI_STYLE_TEXT_BUTTON)
        return style->typography.button;
    return style->typography.body;
}

static void style_resolve_window_frame(
    const rmgui_window_frame_style_t *frame, rmgui_style_states_t states,
    int scale_percent, rmgui_style_resolved_t *out)
{
#define STYLE_FRAME_METRIC(name) \
    out->name = style_scale(frame->name, scale_percent)
    STYLE_FRAME_METRIC(title_pad_h);
    out->border_w = style_scale(frame->border_w, scale_percent);
    STYLE_FRAME_METRIC(control_size);
    STYLE_FRAME_METRIC(control_gap);
    STYLE_FRAME_METRIC(frame_inner_inset);
    STYLE_FRAME_METRIC(control_right);
    STYLE_FRAME_METRIC(control_face_inset);
    STYLE_FRAME_METRIC(card_margin);
    STYLE_FRAME_METRIC(card_close_hit);
    STYLE_FRAME_METRIC(card_close_face);
    STYLE_FRAME_METRIC(tab_gap);
    STYLE_FRAME_METRIC(tab_pad_x);
    STYLE_FRAME_METRIC(tab_start_x);
    STYLE_FRAME_METRIC(orb_x);
    STYLE_FRAME_METRIC(orb_y);
    STYLE_FRAME_METRIC(orb_w);
    STYLE_FRAME_METRIC(orb_h);
    STYLE_FRAME_METRIC(clock_w);
    STYLE_FRAME_METRIC(clock_right_pad);
    STYLE_FRAME_METRIC(mixer_w);
    STYLE_FRAME_METRIC(mixer_h);
    STYLE_FRAME_METRIC(mixer_margin);
    STYLE_FRAME_METRIC(resize_grip);
    STYLE_FRAME_METRIC(resize_edge);
#undef STYLE_FRAME_METRIC
    out->text_style = frame->text_style;
    out->taskbar_hi = frame->taskbar_hi;
    out->taskbar_top = frame->taskbar_top;
    out->taskbar_mid = frame->taskbar_mid;
    out->taskbar_bot = frame->taskbar_bot;
    out->title_edge = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                              ? frame->title_edge
                              : frame->title_edge_inactive;
    out->title_top = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                             ? frame->title_top
                             : frame->title_top_inactive;
    out->title_bot = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                             ? frame->title_bot
                             : frame->title_bot_inactive;
    out->frame_inner = frame->frame_inner;
    out->frame_outer = frame->frame_outer;
    out->bevel_light = frame->bevel_light;
    out->bevel_dark = frame->bevel_dark;
    out->button_face = frame->control_face;
    out->tab_face = (states & RMGUI_STYLE_STATE_SELECTED) != 0
                        ? frame->tab_face_selected : frame->tab_face;
    out->text = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                    ? frame->text_disabled : frame->text;
    out->text_dim = frame->text_disabled;
    out->text_edge = frame->text_edge;
    out->desktop = frame->desktop;
    out->border = out->title_edge;
    out->face = out->title_top;
    out->fill = out->title_bot;
    memcpy(out->cursor_pal, frame->cursor_pal, sizeof out->cursor_pal);
    memcpy(out->orb_pal, frame->orb_pal, sizeof out->orb_pal);
}

/*
 * The merge rule (docs/rmgui-tester-round2-design.md §1.3), stated once.
 * Each painted role reads the set independently:
 *
 *   face    DISABLED > PRESSED > SELECTED > HOVER > normal, with the
 *           per-class fall-throughs named below;
 *   border  FOCUSED -> focus, else border -- independent of face, so
 *           SELECTED|FOCUSED is visibly both;
 *   text    DISABLED > SELECTED > text;
 *   fill    the button's DISABLED tint (the painter composites it last);
 *   thumb   slider PRESSED;
 *   fill    radio's indicator colour (the painter fills it under SELECTED).
 */
int rmgui_style_resolve(const rmgui_style_snapshot_t *style,
                     rmgui_style_class_t class_id, rmgui_style_states_t states,
                     int font_px, int scale_percent,
                     rmgui_style_resolved_t *out)
{
    int delta;
    if (style == NULL)
        style = rmgui_style_current();
    if (out == NULL || class_id < RMGUI_STYLE_CLASS_BUTTON ||
        class_id >= RMGUI_STYLE_CLASS_COUNT ||
        (states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u ||
        font_px <= 0 || scale_percent <= 0)
        return -1;
    /*
     * Callers may probe a candidate snapshot before installation. Keep an
     * invalid slider template out of arithmetic that assumes a positive
     * track and thumb: validation failure must remain a bounded error, not a
     * divide-by-zero or negative drawing extent in the consumer.
     */
    if (class_id == RMGUI_STYLE_CLASS_SLIDER &&
        (style->slider.track_h <= 0 ||
         !rmgui__style_metric_valid(style->slider.track_h) ||
         style->slider.thumb_w <= 0 ||
         !rmgui__style_metric_valid(style->slider.thumb_w)))
        return -1;
    memset(out, 0, sizeof *out);
    out->states = states;
    out->text = style->colors.text;
    out->border = style->colors.border;
    out->focus = style->colors.focus;
    if (class_id == RMGUI_STYLE_CLASS_BUTTON) {
        out->pad_x = style_scale(style->button.pad_x, scale_percent);
        out->pad_y = style_scale(style->button.pad_y, scale_percent);
        out->gap = style_scale(style->button.gap, scale_percent);
        out->text_style = style->button.text_style;
        /*
         * FOCUSED touches nothing but the stroke, and the stroke it names is
         * whatever the declaration assigned to `focus` -- which the builtin
         * sets to `border`, so the default focus is unnotable while an
         * explicit focus treatment is still honoured (operator ruling,
         * 2026-09-16; docs/rmgui-tester-round2-design.md §2.2a). FOCUSED is
         * deliberately NOT folded into the selected treatment: it is an
         * attribute keyboard control routes on, not a look.
         *
         * DISABLED declares no face: it is the normal face plus the tint.
         */
        out->face = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? style->button.normal
                        : (states & RMGUI_STYLE_STATE_PRESSED) != 0
                              ? style->button.pressed
                              : (states & (RMGUI_STYLE_STATE_SELECTED |
                                           RMGUI_STYLE_STATE_HOVER)) != 0
                                    ? style->button.hover
                                    : style->button.normal;
        if ((states & RMGUI_STYLE_STATE_DISABLED) != 0)
            out->fill = style->button.disabled;
        out->text = style->button.text;
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->button.focus : style->button.border;
        out->focus = style->button.focus;
    } else if (class_id == RMGUI_STYLE_CLASS_DROPDOWN) {
        out->pad_x = style_scale(style->dropdown.pad_x, scale_percent);
        out->pad_y = style_scale(style->dropdown.pad_y, scale_percent);
        out->gap = style_scale(style->dropdown.gap, scale_percent);
        out->chevron_w = style_scale(style->dropdown.chevron_w, scale_percent);
        out->text_style = style->dropdown.text_style;
        out->face = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? style->dropdown.disabled
                        : (states & (RMGUI_STYLE_STATE_PRESSED |
                                     RMGUI_STYLE_STATE_SELECTED |
                                     RMGUI_STYLE_STATE_HOVER)) != 0
                              ? style->dropdown.hover
                              : style->dropdown.normal;
        out->text = style->dropdown.text;
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->dropdown.focus : style->dropdown.border;
        out->focus = style->dropdown.focus;
    } else if (class_id == RMGUI_STYLE_CLASS_SLIDER) {
        out->track_h = style_scale(style->slider.track_h, scale_percent);
        out->thumb_w = style_scale(style->slider.thumb_w, scale_percent);
        out->face = style->slider.track;
        out->fill = style->slider.fill;
        out->thumb = (states & RMGUI_STYLE_STATE_PRESSED) != 0
                         ? style->slider.thumb_pressed : style->slider.thumb;
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->slider.focus : style->slider.border;
        out->focus = style->slider.focus;
        out->notch = style->slider.notch;
        out->font_px = style_scale(font_px, scale_percent);
        return 0;
    } else if (class_id == RMGUI_STYLE_CLASS_RADIO) {
        if (style->radio.indicator_size <= 0 ||
            !rmgui__style_metric_valid(style->radio.indicator_size))
            return -1;
        out->indicator_size = style_scale(style->radio.indicator_size,
                                          scale_percent);
        /* RADIO declares no DISABLED or SELECTED face: DISABLED falls
         * through to the next entry the class does declare, and SELECTED is
         * the indicator the painter fills with `fill`. */
        out->face = (states & RMGUI_STYLE_STATE_PRESSED) != 0
                        ? style->radio.pressed
                        : (states & RMGUI_STYLE_STATE_HOVER) != 0
                              ? style->radio.hover : style->radio.normal;
        out->fill = style->radio.selected;
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->radio.focus : style->radio.border;
        out->focus = style->radio.focus;
        if ((states & RMGUI_STYLE_STATE_DISABLED) != 0)
            out->text = style->colors.text_dim;
        out->font_px = style_scale(font_px, scale_percent);
        out->line_height = rmgui_font_line_height(out->font_px);
        /* An intrinsic cell can never clamp the indicator (#652 item 19):
         * the painter's own clamp is row height - 4, so publish it. */
        out->min_h = out->line_height > out->indicator_size + 4
                         ? out->line_height : out->indicator_size + 4;
        return 0;
    } else if (class_id == RMGUI_STYLE_CLASS_LIST_ROW) {
        out->pad_x = style_scale(style->list_row.pad_x, scale_percent);
        out->pad_y = style_scale(style->list_row.pad_y, scale_percent);
        out->gap = style_scale(style->list_row.gap, scale_percent);
        out->text_style = style->list_row.text_style;
        out->face = (states & RMGUI_STYLE_STATE_PRESSED) != 0
                        ? style->list_row.hover
                        : (states & RMGUI_STYLE_STATE_SELECTED) != 0
                              ? style->list_row.selected
                              : (states & RMGUI_STYLE_STATE_HOVER) != 0
                                    ? style->list_row.hover
                                    : style->list_row.normal;
        out->text = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? style->list_row.disabled
                        : (states & RMGUI_STYLE_STATE_SELECTED) != 0
                              ? style->list_row.selected_text
                              : style->list_row.text;
        /* Selection is not focus: a selected row takes the selected face
         * and keeps its own border until it is the focused one. */
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->list_row.focus : style->list_row.border;
        out->focus = style->list_row.focus;
    } else if (class_id == RMGUI_STYLE_CLASS_TAB) {
        out->pad_x = style_scale(style->tab.pad_x, scale_percent);
        out->pad_y = style_scale(style->tab.pad_y, scale_percent);
        out->gap = style_scale(style->tab.gap, scale_percent);
        out->border_w = style_scale(style->tab.border_w, scale_percent);
        out->text_style = style->tab.text_style;
        out->face = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? style->tab.disabled
                        : (states & RMGUI_STYLE_STATE_PRESSED) != 0
                              ? style->tab.pressed
                              : (states & RMGUI_STYLE_STATE_SELECTED) != 0
                                    ? style->tab.selected
                                    : (states & RMGUI_STYLE_STATE_HOVER) != 0
                                          ? style->tab.hover
                                          : style->tab.normal;
        out->text = style->tab.text;
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->tab.focus : style->tab.border;
        out->focus = style->tab.focus;
    } else if (class_id == RMGUI_STYLE_CLASS_FIELD) {
        out->pad_x = style_scale(style->field.pad, scale_percent);
        out->pad_y = out->pad_x;
        out->border_w = style_scale(style->field.border_w, scale_percent);
        out->face = style->field.surface;
        /* A resting field is NORMAL and takes `border`; DISABLED is a
         * disabled field, which dims its text and keeps that border. */
        out->border = (states & RMGUI_STYLE_STATE_FOCUSED) != 0
                          ? style->field.focus : style->field.border;
        if ((states & RMGUI_STYLE_STATE_DISABLED) != 0)
            out->text = style->colors.text_dim;
        out->font_px = style_scale(font_px, scale_percent);
        out->line_height = rmgui_font_line_height(out->font_px);
        return 0;
    } else if (class_id == RMGUI_STYLE_CLASS_WINDOW_FRAME) {
        style_resolve_window_frame(&style->window_frame, states,
                                   scale_percent, out);
        delta = style_font_delta(style, out->text_style);
        if (font_px > INT_MAX - delta || font_px + delta <= 0)
            return -1;
        out->font_px = style_scale(font_px + delta, scale_percent);
        out->line_height = rmgui_font_line_height(out->font_px);
        out->min_h = out->line_height + out->title_pad_h;
        return 0;
    } else {
        const rmgui_context_menu_style_t *menu = &style->context_menu;
        out->min_w = style_scale(menu->min_w, scale_percent);
        out->min_h = style_scale(menu->min_h, scale_percent);
        out->pad_x = style_scale(menu->pad_x, scale_percent);
        out->pad_y = style_scale(menu->pad_y, scale_percent);
        out->gap = style_scale(menu->gap, scale_percent);
        out->border_w = style_scale(menu->border_w, scale_percent);
        out->text_style = menu->text_style;
        out->surface = menu->surface;
        out->separator = menu->separator;
        out->face = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? menu->normal
                        : (states & RMGUI_STYLE_STATE_PRESSED) != 0
                              ? menu->pressed
                              : (states & RMGUI_STYLE_STATE_SELECTED) != 0
                                    ? menu->selected
                                    : (states & RMGUI_STYLE_STATE_HOVER) != 0
                                          ? menu->hover : menu->normal;
        out->text = (states & RMGUI_STYLE_STATE_DISABLED) != 0
                        ? menu->disabled
                        : (states & RMGUI_STYLE_STATE_SELECTED) != 0
                              ? menu->selected_text : menu->text;
        out->border = menu->border;
        out->focus = menu->focus;
        delta = style_font_delta(style, out->text_style);
        if (font_px > INT_MAX - delta || font_px + delta <= 0)
            return -1;
        out->font_px = style_scale(font_px + delta, scale_percent);
        out->line_height = rmgui_font_line_height(out->font_px);
        return 0;
    }
    delta = style_font_delta(style, out->text_style);
    if (font_px > INT_MAX - delta || font_px + delta <= 0)
        return -1;
    out->font_px = style_scale(font_px + delta, scale_percent);
    out->line_height = rmgui_font_line_height(out->font_px);
    /* The stroke is reserved OUTSIDE the padding (the HTML box model), so
     * an intrinsic node hugs text + pad + the one-pixel border. */
    out->min_h = out->line_height + 2 * out->pad_y + 2;
    if (class_id == RMGUI_STYLE_CLASS_DROPDOWN &&
        out->min_h < style_scale(style->dropdown.min_h, scale_percent))
        out->min_h = style_scale(style->dropdown.min_h, scale_percent);
    if (class_id == RMGUI_STYLE_CLASS_LIST_ROW &&
        out->min_h < style_scale(style->list_row.min_h, scale_percent))
        out->min_h = style_scale(style->list_row.min_h, scale_percent);
    return 0;
}

/* snprintf-shaped append: writes what fits, returns what the text needs. */
static size_t style_name_append(char *out, size_t cap, size_t length,
                                const char *text)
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
        return style_name_append(out, cap, 0, "NORMAL");
    for (flag = 0; flag < RMGUI_STYLE_STATE_FLAG_COUNT; ++flag) {
        if ((states & (1u << flag)) == 0u)
            continue;
        if (length != 0)
            length = style_name_append(out, cap, length, "+");
        length = style_name_append(out, cap, length, FLAGS[flag]);
    }
    return length;
}

int rmgui_style_inspect(rmgui_style_class_t class_id, rmgui_style_states_t states,
                     int font_px, int scale_percent,
                     char *out, size_t out_cap)
{
    static const char *const classes[] = {
        "button", "dropdown", "slider", "radio", "list_row",
        "field", "tab", "window_frame", "context_menu"
    };
    char name[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    const rmgui_style_snapshot_t *style;
    rmgui_style_resolved_t value;
    size_t i;
    int written;
    if (out == NULL || out_cap == 0 ||
        class_id < RMGUI_STYLE_CLASS_BUTTON || class_id >= RMGUI_STYLE_CLASS_COUNT ||
        (states & ~(rmgui_style_states_t)RMGUI_STYLE_STATE_ALL) != 0u)
        return -1;
    style = rmgui_style_current();
    if (rmgui_style_resolve(style, class_id, states, font_px,
                         scale_percent, &value) != 0)
        return -1;
    if (rmgui_style_states_name(states, name, sizeof name) >= sizeof name)
        return -1;
    for (i = 0; name[i] != '\0'; ++i)
        if (name[i] >= 'A' && name[i] <= 'Z')
            name[i] = (char)(name[i] - 'A' + 'a');
    written = snprintf(
        out, out_cap,
        "class=%s state=%s min_w=%d min_h=%d pad_x=%d pad_y=%d gap=%d "
        "font_px=%d line_height=%d track_h=%d thumb_w=%d border_w=%d "
        "generation=%llu",
        classes[class_id], name, value.min_w, value.min_h,
        value.pad_x, value.pad_y, value.gap, value.font_px, value.line_height,
        value.track_h, value.thumb_w, value.border_w,
        (unsigned long long)style->generation);
    if (written < 0 || (size_t)written >= out_cap) {
        out[out_cap - 1] = '\0';
        return -1;
    }
    return 0;
}

uint64_t rmgui_style_hash_text(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)(text != NULL
                                                              ? text : "");
    uint64_t hash = UINT64_C(1469598103934665603);
    while (*cursor != '\0') {
        hash ^= *cursor++;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int style_query_equal(const rmgui_style_query_t *a,
                             const rmgui_style_query_t *b)
{
    return a->widget_id == b->widget_id && a->class_id == b->class_id &&
           a->states == b->states && a->text_hash == b->text_hash &&
           a->font_px == b->font_px &&
           a->scale_percent == b->scale_percent &&
           a->available_x == b->available_x &&
           a->available_y == b->available_y &&
           a->available_w == b->available_w &&
           a->available_h == b->available_h;
}

int rmgui_style_measure_control(const rmgui_style_snapshot_t *style,
                             const rmgui_style_query_t *query, const char *text,
                             rmgui_style_resolved_t *out)
{
    size_t i;
    int available;
    style_cache_entry_t *entry;
    const char *exact_text = text != NULL ? text : "";
    size_t text_length = strlen(exact_text);
    int cacheable = text_length <= STYLE_MEASURE_TEXT_CAP;
    int measurement_succeeded = 1;
    if (style == NULL)
        style = rmgui_style_current();
    if (query == NULL || out == NULL || query->text_hash !=
        rmgui_style_hash_text(text))
        return -1;
    if (cacheable) {
        for (i = 0; i < RMGUI_STYLE_CACHE_CAP; ++i) {
            entry = &g_style_cache[i];
            if (entry->valid && entry->generation == style->generation &&
                entry->text_length == text_length &&
                style_query_equal(&entry->query, query) &&
                (text_length == 0 ||
                 memcmp(entry->text, exact_text, text_length) == 0)) {
                *out = entry->value;
                return 0;
            }
        }
    }
    if (rmgui_style_resolve(style, query->class_id, query->states,
                         query->font_px, query->scale_percent, out) != 0)
        return -1;
    ++g_style_resolutions;
    if (query->class_id != RMGUI_STYLE_CLASS_SLIDER &&
        query->class_id != RMGUI_STYLE_CLASS_RADIO &&
        query->class_id != RMGUI_STYLE_CLASS_FIELD) {
        measurement_succeeded = rmgui_font_is_ready();
        out->text_width = rmgui_font_measure(exact_text, out->font_px);
        available = query->available_w - 2 * out->pad_x;
        if (query->class_id == RMGUI_STYLE_CLASS_DROPDOWN)
            available -= style_scale(style->dropdown.chevron_w,
                                     query->scale_percent);
        if (available < 0)
            available = 0;
        out->text_bytes = rmgui_font_fit(exact_text, text_length, out->font_px,
                                     available);
        out->truncated = out->text_bytes < text_length;
        /* Stroke reserved outside the padding, as in min_h above. */
        out->min_w = out->text_width + 2 * out->pad_x + 2;
    }
    if (cacheable && measurement_succeeded) {
        entry = &g_style_cache[g_style_cache_next++ % RMGUI_STYLE_CACHE_CAP];
        entry->valid = 0;
        entry->generation = style->generation;
        entry->text_length = text_length;
        entry->query = *query;
        entry->value = *out;
        if (text_length != 0)
            memcpy(entry->text, exact_text, text_length);
        entry->valid = 1;
    }
    return 0;
}

uint64_t rmgui_style_resolution_count(void)
{
    return g_style_resolutions;
}

size_t rmgui_style_ellipsize(const char *text, int font_px, int max_width,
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
    take = rmgui_font_fit(text, length, font_px, max_width);
    if (take == length) {
        if (take >= out_cap)
            take = out_cap - 1u;
        memcpy(out, text, take);
        out[take] = '\0';
        return take;
    }
    suffix_w = rmgui_font_measure(suffix, font_px);
    take = rmgui_font_fit(text, length, font_px,
                      max_width > suffix_w ? max_width - suffix_w : 0);
    if (take > out_cap - 1u)
        take = out_cap - 1u;
    memcpy(out, text, take);
    if (suffix_w <= max_width && out_cap - take > sizeof suffix - 1u) {
        memcpy(out + take, suffix, sizeof suffix);
        take += sizeof suffix - 1u;
    } else {
        out[take] = '\0';
    }
    return take;
}

void rmgui__style_cache_reset(void)
{
    memset(g_style_cache, 0, sizeof g_style_cache);
    g_style_cache_next = 0;
}
