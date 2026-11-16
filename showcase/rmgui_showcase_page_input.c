/* The input laboratory owns all editing, clipboard and gesture storage. */
#include "rmgui_showcase_internal.h"
#include <rmgui/host.h>
#include <rmgui/gesture.h>
#include <rmgui/field.h>

#include <stdio.h>
#include <string.h>

#define INPUT_BYTES RMGUI_FIELD_CAPACITY_MAX
#define INPUT_HISTORY 16
#define INPUT_STRIDE 2048
enum {
    INPUT_EDITOR, INPUT_MONITOR, INPUT_PAD, INPUT_VIEWPORT,
    INPUT_COMMAND = 16, INPUT_WORD_LEFT = 22, INPUT_WORD_RIGHT,
    INPUT_PREEDIT, INPUT_COMMIT, INPUT_CANCEL, INPUT_SHORTCUT,
    INPUT_AUX, INPUT_CLICKS, INPUT_PINCH, INPUT_TOUCH_CANCEL, INPUT_RESET,
    INPUT_LARGE, INPUT_OVERFLOW,
    INPUT_MOD = 40, INPUT_CURSOR = 48, INPUT_CONTAINER = 80
};
static const named_t INPUT_KINDS[] = {
    NAMED(RMGUI_INPUT_KIND_POINTER_MOVE), NAMED(RMGUI_INPUT_KIND_POINTER_PRESS),
    NAMED(RMGUI_INPUT_KIND_POINTER_RELEASE), NAMED(RMGUI_INPUT_KIND_POINTER_LEAVE),
    NAMED(RMGUI_INPUT_KIND_WHEEL), NAMED(RMGUI_INPUT_KIND_KEY),
    NAMED(RMGUI_INPUT_KIND_TEXT), NAMED(RMGUI_INPUT_KIND_FOCUS_IN),
    NAMED(RMGUI_INPUT_KIND_FOCUS_OUT), NAMED(RMGUI_INPUT_KIND_AUX_PRESS),
    NAMED(RMGUI_INPUT_KIND_AUX_RELEASE), NAMED(RMGUI_INPUT_KIND_TOUCH_DOWN),
    NAMED(RMGUI_INPUT_KIND_TOUCH_MOVE), NAMED(RMGUI_INPUT_KIND_TOUCH_UP),
    NAMED(RMGUI_INPUT_KIND_TOUCH_CANCEL), NAMED(RMGUI_INPUT_KIND_COMPOSITION)
};
static const named_t INPUT_COMMANDS[] = {
    NAMED(RMGUI_FIELD_COMMAND_COPY), NAMED(RMGUI_FIELD_COMMAND_CUT),
    NAMED(RMGUI_FIELD_COMMAND_PASTE), NAMED(RMGUI_FIELD_COMMAND_SELECT_ALL),
    NAMED(RMGUI_FIELD_COMMAND_UNDO), NAMED(RMGUI_FIELD_COMMAND_REDO)
};
static const named_t INPUT_MODS[] = {
    NAMED(RMGUI_INPUT_MOD_SHIFT), NAMED(RMGUI_INPUT_MOD_CTRL),
    NAMED(RMGUI_INPUT_MOD_ALT), NAMED(RMGUI_INPUT_MOD_META)
};
static const named_t INPUT_CURSORS[] = {
    NAMED(RMGUI_CURSOR_NONE), NAMED(RMGUI_CURSOR_ARROW), NAMED(RMGUI_CURSOR_TEXT),
    NAMED(RMGUI_CURSOR_POINTER), NAMED(RMGUI_CURSOR_RESIZE_EW),
    NAMED(RMGUI_CURSOR_RESIZE_NS), NAMED(RMGUI_CURSOR_RESIZE_NWSE),
    NAMED(RMGUI_CURSOR_RESIZE_NESW)
};
static const char *const ACTION_LABELS[] = {
    "Copy", "Cut", "Paste", "Select all", "Undo", "Redo", "Word <", "Word >",
    "IME preedit", "IME commit", "IME cancel", "Shortcut A/C/X/V/Z/Y",
    "Aux #2", "Clicks 1/2/3", "Pan / Pinch", "Cancel contacts", "Reset pad",
    "Load 65,534 bytes", "Try full-field paste"
};
static const char *const CURSOR_LABELS[] = {
    "NONE", "ARROW", "TEXT", "POINTER", "EW", "NS", "NWSE", "NESW"
};
static struct {
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    rmgui_field_history_t history;
    rmgui_field_edit_t edits[INPUT_HISTORY];
    char history_bytes[INPUT_HISTORY * INPUT_STRIDE];
    char text[INPUT_BYTES + 1], preedit[128], scratch[INPUT_BYTES];
    char clipboard[INPUT_BYTES + 1];
    size_t clipboard_length;
    rmgui_host_t host;
    rmgui_button_t buttons[64];
    size_t nodes[64];
    uint32_t scroll;
    rmgui_rect_t ime_rect;
    rmgui_cursor_t cursor, requested;
    rmgui_input_kind_t last_kind;
    unsigned mods, clicks, last_mods, last_clicks, aux, shortcut;
    uint32_t touch_id, codepoint;
    int x, y, entered, rc, dragging, pinch;
    int origin_x, origin_y, finger_x[2], finger_y[2];
    int pan_x, pan_y, zoom;
    rmgui_gesture_contact_t contacts[4];
    size_t contact_count;
    uint64_t long_press_due;
    unsigned event_count, clipboard_gets, clipboard_sets, cursor_requests;
    const char *action;
} lab;

static rmgui_gesture_t input_gesture;
static rmgui_gesture_contact_t input_contacts[4];
static rmgui_gesture_result_t input_gesture_result;
static int input_pan_start_x, input_pan_start_y, input_zoom_start;
static const named_t INPUT_GESTURES[] = {
    NAMED(RMGUI_GESTURE_TAP), NAMED(RMGUI_GESTURE_DOUBLE_TAP),
    NAMED(RMGUI_GESTURE_LONG_PRESS), NAMED(RMGUI_GESTURE_PAN_BEGIN),
    NAMED(RMGUI_GESTURE_PAN_UPDATE), NAMED(RMGUI_GESTURE_PAN_END),
    NAMED(RMGUI_GESTURE_PINCH_BEGIN), NAMED(RMGUI_GESTURE_PINCH_UPDATE),
    NAMED(RMGUI_GESTURE_PINCH_END), NAMED(RMGUI_GESTURE_CANCEL)
};

static int input_gesture_reset(void)
{
    rmgui_gesture_config_t config = {
        (uint32_t)dpx(6), (uint32_t)dpx(8), (uint32_t)dpx(14), 250, 350, 550
    };
    lab.dragging = 0;
    lab.contact_count = 0;
    lab.long_press_due = 0;
    lab.pan_x = lab.pan_y = 0;
    lab.zoom = 100;
    memset(&input_gesture_result, 0, sizeof input_gesture_result);
    return SHOW(rmgui_gesture_init)(&input_gesture, input_contacts,
                                   NAMES_COUNT(input_contacts), &config);
}
static int input_clipboard_get(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    if (lab.clipboard_length > capacity)
        return -1;
    memcpy(bytes, lab.clipboard, lab.clipboard_length);
    *length = lab.clipboard_length;
    ++lab.clipboard_gets;
    return 0;
}

static int input_clipboard_set(void *context, const char *bytes, size_t length)
{
    (void)context;
    if (length > INPUT_BYTES)
        return -1;
    memcpy(lab.clipboard, bytes, length);
    lab.clipboard[length] = '\0';
    lab.clipboard_length = length;
    ++lab.clipboard_sets;
    return 0;
}

static void input_ime_rect(void *context, rmgui_rect_t rect)
{
    (void)context;
    lab.ime_rect = rect;
}

static void input_cursor_request(void *context, rmgui_cursor_t cursor)
{
    (void)context;
    lab.requested = cursor;
    if (cursor != RMGUI_CURSOR_NONE)
        lab.cursor = cursor;
    ++lab.cursor_requests;
}

static void input_monitor(const rmgui_input_t *in)
{
    lab.last_kind = in->kind;
    (void)named(INPUT_KINDS, NAMES_COUNT(INPUT_KINDS), in->kind);
    ++lab.event_count;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        lab.x = in->u.pointer.x; lab.y = in->u.pointer.y;
        lab.last_mods = in->u.pointer.mods;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
            lab.last_clicks = in->u.pointer.clicks == 0 ? 1 : in->u.pointer.clicks;
        break;
    case RMGUI_INPUT_KIND_KEY:
        lab.last_mods = in->u.key.mods;
        lab.codepoint = in->u.key.codepoint;
        break;
    case RMGUI_INPUT_KIND_AUX_PRESS:
    case RMGUI_INPUT_KIND_AUX_RELEASE:
        lab.x = in->u.aux.x; lab.y = in->u.aux.y;
        lab.aux = in->u.aux.button; lab.last_mods = in->u.aux.mods;
        break;
    case RMGUI_INPUT_KIND_TOUCH_DOWN:
    case RMGUI_INPUT_KIND_TOUCH_MOVE:
    case RMGUI_INPUT_KIND_TOUCH_UP:
    case RMGUI_INPUT_KIND_TOUCH_CANCEL:
        lab.touch_id = in->u.touch.id;
        lab.x = in->u.touch.x; lab.y = in->u.touch.y;
        break;
    default:
        break;
    }
}

static int input_enter(void)
{
    static const char initial[] =
        "A small editing laboratory.\n"
        "Undo and redo remember UTF-8 edits, not frames.\n"
        "Try Ctrl+Left/Right, Shift selection, double-click a word, or triple-click a line.\n"
        "Compose UTF-8 below; commit and cancel are separate operations.";
    if (lab.entered)
        return 0;
    lab.clicks = 1;
    lab.zoom = 100;
    lab.action = "Ready: click the editor and type";
    lab.host = (rmgui_host_t){&lab, input_clipboard_get, input_clipboard_set,
                              input_ime_rect, input_cursor_request};
    lab.field.multiline = 1;
    lab.field.hint = "Type several lines here";
    if (SHOW(rmgui_field_bind)(&lab.field, lab.text, INPUT_BYTES) != 0 ||
        SHOW(rmgui_field_adopt)(&lab.field, initial, sizeof initial - 1) != 0)
        return -1;
    lab.history.records = lab.edits;
    lab.history.bytes = lab.history_bytes;
    lab.history.capacity = INPUT_HISTORY;
    lab.history.stride = INPUT_STRIDE;
    lab.field.host = &lab.host;
    lab.field.history = &lab.history;
    lab.field.preedit = lab.preedit;
    lab.field.preedit_capacity = sizeof lab.preedit;
    lab.field.clipboard = lab.scratch;
    lab.field.clipboard_capacity = sizeof lab.scratch;
    static const char clipboard_seed[] = "Clipboard shim: paste me!\n";
    (void)input_clipboard_set(&lab, clipboard_seed, sizeof clipboard_seed - 1);
    if (input_gesture_reset() != 0)
        return -1;
    lab.entered = 1;
    return 0;
}

static int input_row(int parent, unsigned id, size_t *index)
{
    rmgui_layout_node_t row;
    node_init(&row, node_id(TAG_EXHIBIT, INPUT_CONTAINER + id), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(4);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(&row, parent, index);
}

static int input_button(int parent, int cell, const char *label)
{
    rmgui_layout_node_t node;
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node.preferred_w = rmgui_button_measure(&g.font, &rs, label, 0).w;
    node.preferred_h = dpx(30);
    node.focusable = 1;
    return exhibit_node(&node, parent, cell, &lab.nodes[cell]);
}

static int input_canvas(int parent, int cell, int height, int focusable)
{
    rmgui_layout_node_t node;
    node_init(&node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(height);
    node.focusable = focusable ? 1u : 0u;
    return exhibit_node(&node, parent, cell, &lab.nodes[cell]);
}

static int input_build(int parent)
{
    rmgui_layout_node_t viewport, column;
    rmgui_scroll_t scroll = {0};
    size_t body, row;
    (void)exhibit("RMGUI_FIELD_CAPACITY_MAX");
    if (input_enter() != 0)
        return -1;
    if (add_paragraph(parent,
        "Edit, compose, undo and paste; scroll down to pan / pinch the gesture pad.",
        -1, 1, 0, 0) != 0)
        return -1;
    node_init(&viewport, node_id(TAG_EXHIBIT, INPUT_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &lab.scroll) != 0)
        return -1;
    viewport.scroll = lab.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, INPUT_VIEWPORT, &lab.nodes[INPUT_VIEWPORT]) != 0)
        return -1;
    node_init(&column, node_id(TAG_EXHIBIT, INPUT_CONTAINER), RMGUI_LAYOUT_NODE_KIND_VBOX);
    column.gap = dpx(6);
    column.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&column, (int)lab.nodes[INPUT_VIEWPORT], &body) != 0 ||
        input_canvas((int)body, INPUT_EDITOR, 152, 1) != 0)
        return -1;
    for (int group = 0; group < 4; ++group) {
        int first = group * 6, end = first + 6;
        if (end > (int)NAMES_COUNT(ACTION_LABELS)) end = (int)NAMES_COUNT(ACTION_LABELS);
        if (input_row((int)body, 1u + (unsigned)group, &row) != 0)
            return -1;
        for (int i = first; i < end; ++i)
            if (input_button((int)row, INPUT_COMMAND + i, ACTION_LABELS[i]) != 0)
                return -1;
    }
    if (add_paragraph((int)body,
        "Load 65,534 bytes fills the real editable field to RMGUI_FIELD_CAPACITY_MAX. "
        "Delete then type, or try a whole-field paste: full buffers refuse without losing bytes.",
        -1, 0, 0, 0) != 0 || input_row((int)body, 5, &row) != 0)
        return -1;
    for (int i = 0; i < 4; ++i)
        if (input_button((int)row, INPUT_MOD + i, name_tail(INPUT_MODS[i].name, 16)) != 0)
            return -1;
    if (add_paragraph((int)body,
        "Modifier toggles affect simulated keys and editor clicks. Clicks cycles 1/2/3. "
        "Shortcut cycles A/C/X/V/Z/Y with Ctrl (or selected Meta). Hover cursor chips to request each cursor.",
        -1, 0, 0, 0) != 0 || input_row((int)body, 6, &row) != 0)
        return -1;
    for (int i = 0; i < 8; ++i)
        if (input_button((int)row, INPUT_CURSOR + i, CURSOR_LABELS[i]) != 0)
            return -1;
    if (input_canvas((int)body, INPUT_MONITOR, 260, 0) != 0 ||
        add_paragraph((int)body,
        "GESTURE PAD: drag to pan; Pinch (or Shift) changes distance. "
        "Toggle ALT / hold Alt and drag vertically to rotate. Escape cancels.",
        -1, 0, 0, 0) != 0 || input_canvas((int)body, INPUT_PAD, 260, 1) != 0)
        return -1;
    return 0;
}

static void input_emit_state(void)
{
    emit_value("input-state", "length=%u caret=%u anchor=%u preedit=%zu undo=%zu redo=%zu clip=%zu rc=%d",
        lab.field.length, lab.field.caret, lab.field.anchor, lab.field.preedit_length,
        lab.history.applied, lab.history.count - lab.history.applied, lab.clipboard_length, lab.rc);
}

static rmgui_input_result_t input_field_event(const rmgui_input_t *in)
{
    const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, lab.nodes[INPUT_EDITOR]);
    rmgui_style_resolved_t rs;
    rmgui_input_result_t result = {0};
    if (node == NULL || resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, lab.field.states, &rs) != 0 ||
        entry_layout(node, &rs, &lab.field, &lab.layout) != 0)
        return result;
    input_monitor(in);
    result = SHOW(rmgui_field_input)(&lab.field, &lab.layout, node->rect, in);
    if (in->kind == RMGUI_INPUT_KIND_TEXT || in->kind == RMGUI_INPUT_KIND_KEY ||
        in->kind == RMGUI_INPUT_KIND_COMPOSITION || in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
        input_emit_state();
    note_result("input-editor", result);
    return result;
}

static void input_focus_editor(void)
{
    rmgui_input_t in = {0};
    in.kind = RMGUI_INPUT_KIND_FOCUS_IN;
    (void)input_field_event(&in);
}

static void input_action(int cell)
{
    rmgui_input_t in = {0};
    lab.rc = 0;
    if (cell == INPUT_LARGE) {
        static const char sample[] = "Large editable field: UTF-8, wrapping and bounded visible rows.\n";
        size_t length = 0;
        while (length < INPUT_BYTES) {
            size_t count = sizeof sample - 1;
            if (count > INPUT_BYTES - length) count = INPUT_BYTES - length;
            memcpy(lab.text + length, sample, count);
            length += count;
        }
        lab.text[length] = '\0';
        lab.rc = SHOW(rmgui_field_adopt)(&lab.field, lab.text, length);
        lab.field.caret = lab.field.anchor = lab.field.length;
        lab.action = "65,534 editable bytes loaded; Delete makes room";
    } else if (cell == INPUT_OVERFLOW) {
        static const char paste[] = "PASTE";
        (void)input_clipboard_set(&lab, paste, sizeof paste - 1);
        lab.field.anchor = lab.field.caret;
        lab.rc = SHOW(rmgui_field_command)(&lab.field, RMGUI_FIELD_COMMAND_PASTE);
        lab.action = lab.rc ? "Paste refused: committed bytes preserved" : "Paste inserted";
    } else if (cell >= INPUT_COMMAND && cell < INPUT_COMMAND + 6) {
        rmgui_field_command_t command = (rmgui_field_command_t)INPUT_COMMANDS[cell - INPUT_COMMAND].value;
        lab.action = named(INPUT_COMMANDS, NAMES_COUNT(INPUT_COMMANDS), command);
        lab.rc = SHOW(rmgui_field_command)(&lab.field, command);
    } else if (cell == INPUT_WORD_LEFT || cell == INPUT_WORD_RIGHT) {
        input_focus_editor();
        in.kind = RMGUI_INPUT_KIND_KEY;
        in.u.key.key = cell == INPUT_WORD_LEFT ? RMGUI_INPUT_KEY_LEFT : RMGUI_INPUT_KEY_RIGHT;
        in.u.key.mods = lab.mods | RMGUI_INPUT_MOD_CTRL;
        (void)input_field_event(&in);
        lab.action = "Word motion (Shift extends selection)";
    } else if (cell >= INPUT_PREEDIT && cell <= INPUT_CANCEL) {
        input_focus_editor();
        if (cell == INPUT_COMMIT) {
            in.kind = RMGUI_INPUT_KIND_TEXT;
            in.u.text.utf8 = "caf\xc3\xa9!";
            in.u.text.length = strlen(in.u.text.utf8);
            lab.action = "IME TEXT committed: one undoable edit";
        } else {
            in.kind = RMGUI_INPUT_KIND_COMPOSITION;
            in.u.composition.utf8 = cell == INPUT_PREEDIT ? "caf\xc3\xa9-ime" : "";
            in.u.composition.length = strlen(in.u.composition.utf8);
            in.u.composition.cursor = cell == INPUT_PREEDIT ? 6 : 0;
            in.u.composition.selection_start = cell == INPUT_PREEDIT ? 3 : 0;
            in.u.composition.selection_end = in.u.composition.length;
            lab.action = cell == INPUT_PREEDIT ? "IME preedit: caret=6 selection=[3,9)" : "IME preedit cancelled; committed bytes unchanged";
        }
        (void)input_field_event(&in);
    } else if (cell == INPUT_SHORTCUT) {
        static const char letters[] = "acxvzy";
        input_focus_editor();
        in.kind = RMGUI_INPUT_KIND_KEY;
        in.u.key.key = SHOW(RMGUI_INPUT_KEY_CHAR);
        in.u.key.codepoint = (uint32_t)(unsigned char)letters[lab.shortcut++ % 6];
        in.u.key.mods = lab.mods;
        if ((in.u.key.mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_META)) == 0)
            in.u.key.mods |= RMGUI_INPUT_MOD_CTRL;
        (void)input_field_event(&in);
        lab.action = "CHAR shortcut sent (never inserts a character)";
    } else if (cell == INPUT_AUX) {
        in.kind = RMGUI_INPUT_KIND_AUX_PRESS;
        in.u.aux.button = 2;
        in.u.aux.x = lab.x; in.u.aux.y = lab.y; in.u.aux.mods = lab.mods;
        input_monitor(&in);
        in.kind = RMGUI_INPUT_KIND_AUX_RELEASE;
        input_monitor(&in);
        lab.action = "AUX_PRESS + AUX_RELEASE button=2; primary selection unchanged";
    } else if (cell == INPUT_CLICKS) {
        lab.clicks = lab.clicks % 3 + 1;
        lab.action = "Next editor press uses selected click count";
    } else if (cell == INPUT_PINCH) {
        lab.pinch = !lab.pinch;
        lab.action = lab.pinch ? "Mouse simulates two contacts" : "Mouse simulates one contact";
    } else if (cell >= INPUT_MOD && cell < INPUT_MOD + 4) {
        lab.mods ^= (unsigned)INPUT_MODS[cell - INPUT_MOD].value;
        lab.action = "Simulator modifiers toggled";
    }
    input_emit_state();
    damage_full();
}

static void input_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                       int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        node->rect.x + dpx(6), node->rect.y + dpx(4) + row * rmgui_font_line_height(body_px()),
        text, strlen(text), body_px(), g.style.colors.text);
}

static void input_paint_monitor(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[512];
    const char *kind = named(INPUT_KINDS, NAMES_COUNT(INPUT_KINDS), lab.last_kind);
    const char *cursor = named(INPUT_CURSORS, NAMES_COUNT(INPUT_CURSORS), lab.cursor);
    const char *request = named(INPUT_CURSORS, NAMES_COUNT(INPUT_CURSORS), lab.requested);
    (void)snprintf(line, sizeof line, "#%u %s xy=%d,%d",
        lab.event_count, name_tail(kind, 17), lab.x, lab.y);
    input_line(target, prepare, node, 0, line);
    (void)snprintf(line, sizeof line, "mods=%u clicks=%u aux=%u touch=%u",
        lab.last_mods, lab.last_clicks, lab.aux, lab.touch_id);
    input_line(target, prepare, node, 1, line);
    (void)snprintf(line, sizeof line, "cursor=%s request=%s (%u calls)",
        name_tail(cursor, 13), name_tail(request, 13), lab.cursor_requests);
    input_line(target, prepare, node, 2, line);
    (void)snprintf(line, sizeof line, "IME rect=%d,%d %dx%d; preedit=%zu bytes",
        lab.ime_rect.x, lab.ime_rect.y, lab.ime_rect.w, lab.ime_rect.h, lab.field.preedit_length);
    input_line(target, prepare, node, 3, line);
    (void)snprintf(line, sizeof line, "history undo=%zu redo=%zu / %zu; stride=%zu",
        lab.history.applied, lab.history.count - lab.history.applied, lab.history.capacity, lab.history.stride);
    input_line(target, prepare, node, 4, line);
    (void)snprintf(line, sizeof line, "preedit caret=%zu selection=[%zu,%zu)",
        lab.field.preedit_cursor, lab.field.preedit_start, lab.field.preedit_end);
    input_line(target, prepare, node, 5, line);
    (void)snprintf(line, sizeof line, "Editable bytes %u / %u; caret=%u anchor=%u",
        lab.field.length, (unsigned)INPUT_BYTES, lab.field.caret, lab.field.anchor);
    input_line(target, prepare, node, 6, line);
    (void)snprintf(line, sizeof line, "clipboard %zu bytes get=%u set=%u: %.24s",
        lab.clipboard_length, lab.clipboard_gets, lab.clipboard_sets, lab.clipboard);
    input_line(target, prepare, node, 7, line);
    (void)snprintf(line, sizeof line, "simulator mods=%u clicks=%u mode=%s rc=%d",
        lab.mods, lab.clicks, lab.pinch ? "pinch" : "pan", lab.rc);
    input_line(target, prepare, node, 8, line);
    input_line(target, prepare, node, 9, lab.action);
    (void)snprintf(line, sizeof line, "KEY_CHAR=U+%04X; history %d x %d bytes",
        lab.codepoint, INPUT_HISTORY, INPUT_STRIDE);
    input_line(target, prepare, node, 10, line);
    if (lab.history.count != 0) {
        size_t slot = (lab.history.first + (lab.history.applied ? lab.history.applied - 1 : 0)) % lab.history.capacity;
        const rmgui_field_edit_t *edit = &lab.edits[slot];
        (void)snprintf(line, sizeof line, "Last edit at=%u removed=%u inserted=%u",
            edit->at, edit->removed, edit->inserted);
        input_line(target, prepare, node, 11, line);
    }
}

static int input_gesture_feed(const rmgui_input_t *in)
{
    rmgui_gesture_result_t result;
    int rc;
    if (in != NULL) {
        if (in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN && lab.contact_count == 0) {
            input_pan_start_x = lab.pan_x;
            input_pan_start_y = lab.pan_y;
            input_zoom_start = lab.zoom;
        }
        input_monitor(in);
    }
    rc = SHOW(rmgui_gesture_input)(&input_gesture, in, g.clock_ms, &result);
    if (rc != 0) {
        lab.rc = rc;
        return 0;
    }
    if (in != NULL && in->kind >= RMGUI_INPUT_KIND_TOUCH_DOWN && in->kind <= RMGUI_INPUT_KIND_TOUCH_CANCEL) {
        size_t index = 0;
        while (index < lab.contact_count && lab.contacts[index].id != in->u.touch.id) ++index;
        if (in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN) {
            if (lab.contact_count == 0) lab.long_press_due = (uint64_t)g.clock_ms + 550;
            index = lab.contact_count++;
            if (lab.contact_count > 1) lab.long_press_due = 0;
        }
        if (index < lab.contact_count) {
            lab.contacts[index] = (rmgui_gesture_contact_t){in->u.touch.id, in->u.touch.x, in->u.touch.y};
            if (in->kind == RMGUI_INPUT_KIND_TOUCH_UP || in->kind == RMGUI_INPUT_KIND_TOUCH_CANCEL) {
                lab.contacts[index] = lab.contacts[--lab.contact_count];
                lab.long_press_due = 0;
            }
        }
    }
    if (in == NULL && lab.long_press_due != 0 && lab.long_press_due <= g.clock_ms)
        lab.long_press_due = 0;
    if (result.flags == 0)
        return 0;
    input_gesture_result = result;
    if ((result.flags & (RMGUI_GESTURE_LONG_PRESS | RMGUI_GESTURE_PAN_BEGIN |
                         RMGUI_GESTURE_PINCH_BEGIN | RMGUI_GESTURE_CANCEL)) != 0)
        lab.long_press_due = 0;
    if ((result.flags & (RMGUI_GESTURE_PAN_BEGIN | RMGUI_GESTURE_PAN_UPDATE |
                         RMGUI_GESTURE_PAN_END | RMGUI_GESTURE_PINCH_BEGIN |
                         RMGUI_GESTURE_PINCH_UPDATE | RMGUI_GESTURE_PINCH_END)) != 0) {
        lab.pan_x = input_pan_start_x + (int)(result.dx_q16 / 65536);
        lab.pan_y = input_pan_start_y + (int)(result.dy_q16 / 65536);
        if ((result.flags & (RMGUI_GESTURE_PINCH_BEGIN | RMGUI_GESTURE_PINCH_UPDATE |
                             RMGUI_GESTURE_PINCH_END)) != 0) {
            int64_t scale = result.scale_q16;
            if (scale > 20 * 65536) scale = 20 * 65536;
            int64_t zoom = input_zoom_start * scale / 65536;
            lab.zoom = (int)(zoom < 20 ? 20 : zoom > 400 ? 400 : zoom);
        }
    }
    emit_value("input-gesture", "flags=%u contacts=%zu pan=%d,%d zoom=%d rotation=%lld",
        result.flags, lab.contact_count, lab.pan_x, lab.pan_y, lab.zoom,
        (long long)result.rotation_q16);
    damage_full();
    return 1;
}

static void input_touch(rmgui_input_kind_t kind, unsigned finger, int x, int y)
{
    rmgui_input_t in = {0};
    in.kind = kind;
    in.u.touch.id = 101u + finger;
    in.u.touch.x = x;
    in.u.touch.y = y;
    (void)input_gesture_feed(&in);
}

static void input_cancel_contacts(void)
{
    while (lab.contact_count != 0) {
        rmgui_input_t in = {0};
        in.kind = RMGUI_INPUT_KIND_TOUCH_CANCEL;
        in.u.touch.id = lab.contacts[0].id;
        in.u.touch.x = lab.contacts[0].x;
        in.u.touch.y = lab.contacts[0].y;
        (void)input_gesture_feed(&in);
    }
    lab.dragging = 0;
    lab.action = "TOUCH_CANCEL: no normal end or tap";
}

static int input_pad_event(const rmgui_input_t *in)
{
    if (in->kind >= RMGUI_INPUT_KIND_TOUCH_DOWN && in->kind <= RMGUI_INPUT_KIND_TOUCH_CANCEL) {
        (void)input_gesture_feed(in);
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        lab.origin_x = in->u.pointer.x;
        lab.origin_y = in->u.pointer.y;
        lab.dragging = lab.pinch || (in->u.pointer.mods & RMGUI_INPUT_MOD_SHIFT) != 0 ? 2 : 1;
        for (int i = 0; i < lab.dragging; ++i) {
            lab.finger_x[i] = lab.origin_x + (lab.dragging == 2 ? dpx(i == 0 ? -40 : 40) : 0);
            lab.finger_y[i] = lab.origin_y;
            input_touch(RMGUI_INPUT_KIND_TOUCH_DOWN, (unsigned)i, lab.finger_x[i], lab.finger_y[i]);
        }
        lab.action = lab.dragging == 2 ? "Two mouse-simulated contacts" : "One mouse-simulated contact";
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE && lab.dragging != 0) {
        int dx = in->u.pointer.x - lab.origin_x;
        int dy = in->u.pointer.y - lab.origin_y;
        int radius = dpx(40) + dx;
        if (radius < dpx(8)) radius = dpx(8);
        for (int i = 0; i < lab.dragging; ++i) {
            lab.finger_x[i] = lab.dragging == 2 ? lab.origin_x + (i == 0 ? -radius : radius) : in->u.pointer.x;
            lab.finger_y[i] = lab.origin_y + dy +
                (lab.dragging == 2 && ((lab.mods | in->u.pointer.mods) & RMGUI_INPUT_MOD_ALT) ?
                    (i == 0 ? -dy : dy) : 0);
            input_touch(RMGUI_INPUT_KIND_TOUCH_MOVE, (unsigned)i, lab.finger_x[i], lab.finger_y[i]);
        }
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && lab.dragging != 0) {
        for (int i = 0; i < lab.dragging; ++i)
            input_touch(RMGUI_INPUT_KIND_TOUCH_UP, (unsigned)i, lab.finger_x[i], lab.finger_y[i]);
        lab.dragging = 0;
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE || in->kind == RMGUI_INPUT_KIND_FOCUS_OUT ||
        (in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_ESCAPE)) {
        if (lab.contact_count != 0) {
            input_cancel_contacts();
            return 1;
        }
    }
    return 0;
}

static void input_paint_pad(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[384];
    size_t used = 0;
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    int header = 3 * rmgui_font_line_height(body_px()) + dpx(8);
    rmgui_rect_t art = {node->rect.x, node->rect.y + header, node->rect.w, node->rect.h - header};
    rmgui_rect_t art_clip = rmgui_rect_intersect(art, clip);
    showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.panel);
    (void)snprintf(line, sizeof line, "rmgui_gesture_t: contacts=%zu/4 pan=%d,%d zoom=%d%% id=%u",
        lab.contact_count, lab.pan_x, lab.pan_y, lab.zoom, input_gesture_result.id);
    input_line(target, prepare, node, 0, line);
    line[0] = '\0';
    for (size_t i = 0; i < NAMES_COUNT(INPUT_GESTURES); ++i) {
        if ((input_gesture_result.flags & (unsigned)INPUT_GESTURES[i].value) != 0) {
            const char *name = named(INPUT_GESTURES, NAMES_COUNT(INPUT_GESTURES), INPUT_GESTURES[i].value);
            int n = snprintf(line + used, sizeof line - used, "%s%s", used ? " | " : "", name_tail(name, 14));
            if (n < 0 || (size_t)n >= sizeof line - used) break;
            used += (size_t)n;
        }
    }
    if (used == 0) (void)snprintf(line, sizeof line, "Tap / double tap / hold 550ms / pan / pinch / cancel");
    input_line(target, prepare, node, 1, line);
    (void)snprintf(line, sizeof line, "delta=%lld,%lld scale=%lld rotation=%lld Q16",
        (long long)input_gesture_result.dx_q16, (long long)input_gesture_result.dy_q16,
        (long long)input_gesture_result.scale_q16, (long long)input_gesture_result.rotation_q16);
    input_line(target, prepare, node, 2, line);
    int step = dpx(32) * lab.zoom / 100;
    if (step < 1) step = 1;
    int phase_x = lab.pan_x % step, phase_y = lab.pan_y % step;
    if (phase_x < 0) phase_x += step;
    if (phase_y < 0) phase_y += step;
    for (int x = art.x + phase_x; x < art.x + art.w; x += step)
        showcase_rmgui_draw_fill_rect(target, prepare,
            rmgui_rect_intersect((rmgui_rect_t){x, art.y, 1, art.h}, art_clip), g.style.colors.border);
    for (int y = art.y + phase_y; y < art.y + art.h; y += step)
        showcase_rmgui_draw_fill_rect(target, prepare,
            rmgui_rect_intersect((rmgui_rect_t){art.x, y, art.w, 1}, art_clip), g.style.colors.border);
    int tile = dpx(40) * lab.zoom / 100;
    for (int i = -1; i <= 1; ++i) {
        rmgui_rect_t box = {art.x + art.w / 2 + lab.pan_x + i * (tile + dpx(8)) - tile / 2,
                            art.y + art.h / 2 + lab.pan_y - tile / 2, tile, tile};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(box, art_clip),
            i == 0 ? g.style.colors.accent : g.style.colors.hover);
    }
    for (size_t i = 0; i < lab.contact_count; ++i) {
        const rmgui_gesture_contact_t *contact = &lab.contacts[i];
        rmgui_rect_t marker = {contact->x - dpx(6), contact->y - dpx(6), dpx(12), dpx(12)};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(marker, clip), g.style.colors.text);
    }
}

static void input_paint(rmgui_target_t *target, int prepare, size_t index,
                        const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    (void)index;
    if (cell == INPUT_VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, lab.scroll), node->clip, &g.style);
    } else if (cell == INPUT_EDITOR) {
        if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, lab.field.states, &rs) == 0)
            paint_entry(target, prepare, node, &rs, &lab.field, &lab.layout,
                (lab.field.states & RMGUI_STYLE_STATE_FOCUSED) != 0);
    } else if (cell == INPUT_MONITOR) {
        input_paint_monitor(target, prepare, node);
    } else if (cell == INPUT_PAD) {
        input_paint_pad(target, prepare, node);
    } else if (cell >= INPUT_COMMAND && cell < 64) {
        const char *label = "";
        rmgui_style_states_t states = lab.buttons[cell].states;
        if (cell >= INPUT_COMMAND && cell <= INPUT_OVERFLOW) {
            label = ACTION_LABELS[cell - INPUT_COMMAND];
            if (cell == INPUT_PINCH && lab.pinch) states |= RMGUI_STYLE_STATE_PRESSED;
        } else if (cell >= INPUT_MOD && cell < INPUT_MOD + 4) {
            unsigned bit = (unsigned)INPUT_MODS[cell - INPUT_MOD].value;
            label = name_tail(named(INPUT_MODS, NAMES_COUNT(INPUT_MODS), (int)bit), 16);
            if ((lab.mods & bit) != 0) states |= RMGUI_STYLE_STATE_PRESSED;
        } else if (cell >= INPUT_CURSOR && cell < INPUT_CURSOR + 8) {
            (void)named(INPUT_CURSORS, NAMES_COUNT(INPUT_CURSORS), INPUT_CURSORS[cell - INPUT_CURSOR].value);
            label = CURSOR_LABELS[cell - INPUT_CURSOR];
        }
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, label);
    }
}

static int input_event(size_t index, int cell, const rmgui_input_t *event)
{
    rmgui_input_t in;
    rmgui_input_result_t result = {0};
    if (event == NULL)
        return 0;
    in = *event;
    if (cell != INPUT_EDITOR) input_monitor(&in);
    if (cell == INPUT_VIEWPORT) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, lab.scroll), &in);
    } else if (cell == INPUT_EDITOR) {
        if (in.kind == RMGUI_INPUT_KIND_POINTER_PRESS || in.kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
            in.kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            in.u.pointer.mods |= lab.mods;
            if (in.kind == RMGUI_INPUT_KIND_POINTER_PRESS && lab.clicks > 1)
                in.u.pointer.clicks = lab.clicks;
        }
        result = input_field_event(&in);
    } else if (cell == INPUT_PAD) {
        result.consumed = (unsigned char)input_pad_event(&in);
        result.captured = lab.dragging != 0;
        result.repaint = result.consumed;
        result.cursor = RMGUI_CURSOR_POINTER;
        input_cursor_request(&lab, result.cursor);
    } else if (cell >= INPUT_COMMAND && cell < 64) {
        if (cell >= INPUT_CURSOR && cell < INPUT_CURSOR + 8 &&
            (in.kind == RMGUI_INPUT_KIND_POINTER_MOVE || in.kind == RMGUI_INPUT_KIND_POINTER_PRESS)) {
            result.cursor = (rmgui_cursor_t)INPUT_CURSORS[cell - INPUT_CURSOR].value;
            input_cursor_request(&lab, result.cursor);
        }
        rmgui_cursor_t cursor = result.cursor;
        result = rmgui_button_input(&lab.buttons[cell], node_rect(index), &in);
        result.cursor = cursor;
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            if (cell == INPUT_TOUCH_CANCEL) input_cancel_contacts();
            else if (cell == INPUT_RESET) {
                lab.rc = input_gesture_reset();
                lab.action = "Recognizer reinitialized with four caller-owned contacts";
            } else input_action(cell);
        }
    }
    note_result("input-laboratory", result);
    if (result.repaint || result.consumed) damage_full();
    return result.consumed;
}

static int input_hotspots(void)
{
    static const char *const canvas_labels[] = {"Multiline editor", "Input monitor", "Gesture pad"};
    for (int cell = 0; cell < 64; ++cell) {
        const char *label = NULL;
        if (cell <= INPUT_PAD) label = canvas_labels[cell];
        else if (cell >= INPUT_COMMAND && cell <= INPUT_OVERFLOW) label = ACTION_LABELS[cell - INPUT_COMMAND];
        else if (cell >= INPUT_MOD && cell < INPUT_MOD + 4) label = INPUT_MODS[cell - INPUT_MOD].name;
        else if (cell >= INPUT_CURSOR && cell < INPUT_CURSOR + 8) label = INPUT_CURSORS[cell - INPUT_CURSOR].name;
        if (label != NULL) {
            const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, lab.nodes[cell]);
            if (node != NULL && node->visible &&
                push_hotspot("input", label, g.page, rmgui_rect_intersect(node->rect, node->clip)) != 0)
                return -1;
        }
    }
    static const struct { int cell; const char *name; } aliases[] = {
        {INPUT_EDITOR, "input-editor"}, {INPUT_MONITOR, "input-monitor"}, {INPUT_PAD, "input-pad"},
        {INPUT_VIEWPORT, "input-scroll"}, {INPUT_LARGE, "input-load-large"},
        {INPUT_OVERFLOW, "input-full-paste"}, {INPUT_PINCH, "input-pinch"},
        {INPUT_TOUCH_CANCEL, "input-cancel-contacts"},
        {INPUT_MOD + 2, "input-alt"},
        {INPUT_PREEDIT, "input-preedit"}, {INPUT_COMMIT, "input-commit"}, {INPUT_CANCEL, "input-cancel"},
        {INPUT_COMMAND, "input-copy"}, {INPUT_COMMAND + 1, "input-cut"},
        {INPUT_COMMAND + 2, "input-paste"}, {INPUT_COMMAND + 3, "input-select-all"},
        {INPUT_COMMAND + 4, "input-undo"}, {INPUT_COMMAND + 5, "input-redo"},
        {INPUT_WORD_LEFT, "input-word-left"}, {INPUT_WORD_RIGHT, "input-word-right"}
    };
    for (size_t i = 0; i < NAMES_COUNT(aliases); ++i)
        if (push_hotspot(aliases[i].name, aliases[i].name, g.page, node_rect(lab.nodes[aliases[i].cell])) != 0)
            return -1;
    return 0;
}

static unsigned input_advance(uint16_t dt_ms)
{
    if (dt_ms != 0) {
        (void)input_gesture_feed(NULL);
        if (rmgui_field_step(&lab.field, &lab.layout, dt_ms)) damage_full();
    }
    unsigned wake = (lab.field.states & RMGUI_STYLE_STATE_FOCUSED) != 0 ?
        CARET_HALF_PERIOD_MS - (g.clock_ms - g.caret_epoch_ms) % CARET_HALF_PERIOD_MS : 0;
    if (lab.contact_count == 1 && lab.long_press_due != 0) {
        unsigned timer = lab.long_press_due > g.clock_ms ? (unsigned)(lab.long_press_due - g.clock_ms) : 1;
        if (wake == 0 || timer < wake) wake = timer;
    }
    return wake;
}

static int input_command(int command)
{
    if (command == RMGUI_SHOWCASE_COMMAND_SELECT_ALL)
        input_action(INPUT_COMMAND + 3);
    else if (command == RMGUI_SHOWCASE_COMMAND_COPY)
        input_action(INPUT_COMMAND);
    else return 0;
    return lab.rc == 0;
}

static void input_leave(void)
{
    memset(&lab, 0, sizeof lab);
    memset(&input_gesture, 0, sizeof input_gesture);
}

const page_hooks_t INPUT_PAGE = {
    input_build, input_paint, input_event, input_hotspots, input_leave, input_advance, NULL, input_command
};
