/*
 * rmgui_showcase_exhibit.c — the exhibit record: which public identifiers the
 * page has shown and on which pages, plus the one spelling of every public
 * enum constant (the name tables) and of every value macro (the limits
 * table). Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* Open addressing over a power-of-two table; the public surface is a few
 * hundred identifiers, so the table never runs past a quarter full. */
#define EXHIBIT_SLOTS 1024u
/* Page p is bit p; the boot frame (before the first page frame) is this bit,
 * the page mask's last. */
#define EXHIBIT_BOOT_BIT 31u

typedef char rmgui_exhibit_pages_fit_bits[
    RMGUI_SHOWCASE_PAGE_COUNT <= (int)EXHIBIT_BOOT_BIT ? 1 : -1];

typedef struct {
    const char *name; /* NULL: free */
    uint32_t pages;
} exhibit_slot_t;

static exhibit_slot_t slots[EXHIBIT_SLOTS];
/* Slot indices in first-recorded order: the receipt's order. */
static uint16_t order[EXHIBIT_SLOTS];
static int recorded;
static int dropped;

static uint32_t fnv1a(const char *text)
{
    uint32_t hash = 2166136261u;
    for (; *text != '\0'; ++text) {
        hash ^= (uint8_t)*text;
        hash *= 16777619u;
    }
    return hash;
}

void exhibit_reset(void)
{
    memset(slots, 0, sizeof slots);
    recorded = 0;
    dropped = 0;
}

const char *exhibit(const char *identifier)
{
    uint32_t bit = g.ready && g.page >= 0 && g.page < RMGUI_SHOWCASE_PAGE_COUNT
                       ? 1u << (unsigned)g.page
                       : 1u << EXHIBIT_BOOT_BIT;
    uint32_t hash = fnv1a(identifier);
    unsigned probe;

    for (probe = 0; probe < EXHIBIT_SLOTS; ++probe) {
        unsigned index = (hash + probe) & (EXHIBIT_SLOTS - 1u);
        exhibit_slot_t *slot = &slots[index];
        if (slot->name == NULL) {
            slot->name = identifier;
            slot->pages = bit;
            order[recorded++] = (uint16_t)index;
            return identifier;
        }
        if (strcmp(slot->name, identifier) == 0) {
            slot->pages |= bit;
            return identifier;
        }
    }
    ++dropped;
    return identifier;
}

const char *name_of(const named_t *table, size_t count, int value)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        if (table[i].value == value)
            return table[i].name;
    }
    return "?";
}

const char *named(const named_t *table, size_t count, int value)
{
    const char *name = name_of(table, count, value);
    return name[0] == '?' ? name : exhibit(name);
}

const char *name_tail(const char *name, size_t prefix)
{
    return strlen(name) > prefix ? name + prefix : name;
}

int rmgui_showcase_exhibit_count(void)
{
    return recorded;
}

int rmgui_showcase_exhibit_dropped(void)
{
    return dropped;
}

const char *rmgui_showcase_exhibit_line(int index)
{
    const exhibit_slot_t *slot;
    int used;
    unsigned bit;

    if (index < 0 || index >= recorded) {
        g.line[0] = '\0';
        return g.line;
    }
    slot = &slots[order[index]];
    used = snprintf(g.line, sizeof g.line, "name=%s pages=", slot->name);
    for (bit = 0; bit <= EXHIBIT_BOOT_BIT && used > 0 &&
                  (size_t)used < sizeof g.line;
         ++bit) {
        const char *label;
        if ((slot->pages & (1u << bit)) == 0)
            continue;
        label = bit == EXHIBIT_BOOT_BIT ? "BOOT" : page_label_of((int)bit);
        used += snprintf(g.line + used, sizeof g.line - (size_t)used, "%s%s",
                         g.line[used - 1] == '=' ? "" : ",", label);
    }
    return g.line;
}

/* ------------------------------------------------------------ name tables */

const named_t CHOICE_KIND_NAMES[] = {
    NAMED(RMGUI_CHOICE_KIND_CHECK), NAMED(RMGUI_CHOICE_KIND_RADIO)};

const named_t CONTEXT_MENU_ACTION_NAMES[] = {
    NAMED(RMGUI_CONTEXT_MENU_ACTION_CUT), NAMED(RMGUI_CONTEXT_MENU_ACTION_COPY),
    NAMED(RMGUI_CONTEXT_MENU_ACTION_PASTE),
    NAMED(RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL)};

const named_t FIELD_CARET_NAMES[] = {
    NAMED(RMGUI_FIELD_CARET_HIDDEN), NAMED(RMGUI_FIELD_CARET_SHOWN)};

const named_t FOCUS_DIRECTION_NAMES[] = {
    NAMED(RMGUI_FOCUS_DIRECTION_NEXT), NAMED(RMGUI_FOCUS_DIRECTION_PREVIOUS)};

const named_t INPUT_KIND_NAMES[] = {
    NAMED(RMGUI_INPUT_KIND_POINTER_MOVE), NAMED(RMGUI_INPUT_KIND_POINTER_PRESS),
    NAMED(RMGUI_INPUT_KIND_POINTER_RELEASE),
    NAMED(RMGUI_INPUT_KIND_POINTER_LEAVE), NAMED(RMGUI_INPUT_KIND_WHEEL),
    NAMED(RMGUI_INPUT_KIND_KEY), NAMED(RMGUI_INPUT_KIND_TEXT),
    NAMED(RMGUI_INPUT_KIND_FOCUS_IN), NAMED(RMGUI_INPUT_KIND_FOCUS_OUT)};

const named_t INPUT_KEY_NAMES[] = {
    NAMED(RMGUI_INPUT_KEY_TAB),       NAMED(RMGUI_INPUT_KEY_LEFT),
    NAMED(RMGUI_INPUT_KEY_RIGHT),     NAMED(RMGUI_INPUT_KEY_UP),
    NAMED(RMGUI_INPUT_KEY_DOWN),      NAMED(RMGUI_INPUT_KEY_HOME),
    NAMED(RMGUI_INPUT_KEY_END),       NAMED(RMGUI_INPUT_KEY_PAGE_UP),
    NAMED(RMGUI_INPUT_KEY_PAGE_DOWN), NAMED(RMGUI_INPUT_KEY_SPACE),
    NAMED(RMGUI_INPUT_KEY_ENTER),     NAMED(RMGUI_INPUT_KEY_BACKSPACE),
    NAMED(RMGUI_INPUT_KEY_DELETE),    NAMED(RMGUI_INPUT_KEY_ESCAPE)};

const named_t INPUT_MOD_NAMES[] = {
    NAMED(RMGUI_INPUT_MOD_SHIFT), NAMED(RMGUI_INPUT_MOD_CTRL)};

const named_t INPUT_RESULT_NAMES[] = {
    NAMED(RMGUI_INPUT_RESULT_NONE),   NAMED(RMGUI_INPUT_RESULT_ACTIVATE),
    NAMED(RMGUI_INPUT_RESULT_CHANGE), NAMED(RMGUI_INPUT_RESULT_SUBMIT),
    NAMED(RMGUI_INPUT_RESULT_ACTION), NAMED(RMGUI_INPUT_RESULT_OPEN),
    NAMED(RMGUI_INPUT_RESULT_CANCEL)};

const named_t LAYOUT_ALIGN_NAMES[] = {
    NAMED(RMGUI_LAYOUT_ALIGN_START), NAMED(RMGUI_LAYOUT_ALIGN_CENTER),
    NAMED(RMGUI_LAYOUT_ALIGN_END), NAMED(RMGUI_LAYOUT_ALIGN_STRETCH)};

const named_t GRID_COLUMN_KIND_NAMES[] = {
    NAMED(RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED),
    NAMED(RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC),
    NAMED(RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE)};

const named_t IMAGE_FIT_NAMES[] = {
    NAMED(RMGUI_LAYOUT_IMAGE_FIT_CONTAIN), NAMED(RMGUI_LAYOUT_IMAGE_FIT_STRETCH),
    NAMED(RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE),
    NAMED(RMGUI_LAYOUT_IMAGE_FIT_COVER)};

const named_t MAIN_ALIGN_NAMES[] = {
    NAMED(RMGUI_LAYOUT_MAIN_ALIGN_START), NAMED(RMGUI_LAYOUT_MAIN_ALIGN_CENTER),
    NAMED(RMGUI_LAYOUT_MAIN_ALIGN_END),
    NAMED(RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN)};

const named_t NODE_KIND_NAMES[] = {
    NAMED(RMGUI_LAYOUT_NODE_KIND_FIXED),  NAMED(RMGUI_LAYOUT_NODE_KIND_VBOX),
    NAMED(RMGUI_LAYOUT_NODE_KIND_HBOX),   NAMED(RMGUI_LAYOUT_NODE_KIND_GRID),
    NAMED(RMGUI_LAYOUT_NODE_KIND_SCROLL), NAMED(RMGUI_LAYOUT_NODE_KIND_LAYER),
    NAMED(RMGUI_LAYOUT_NODE_KIND_TEXT),   NAMED(RMGUI_LAYOUT_NODE_KIND_IMAGE),
    NAMED(RMGUI_LAYOUT_NODE_KIND_BUTTON),
    NAMED(RMGUI_LAYOUT_NODE_KIND_SELECTABLE),
    NAMED(RMGUI_LAYOUT_NODE_KIND_SPACER), NAMED(RMGUI_LAYOUT_NODE_KIND_GRAPHIC)};

const named_t OVERFLOW_NAMES[] = {
    NAMED(RMGUI_LAYOUT_OVERFLOW_CLIP),
    NAMED(RMGUI_LAYOUT_OVERFLOW_SCROLL_X),
    NAMED(RMGUI_LAYOUT_OVERFLOW_SCROLL_Y),
    NAMED(RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH),
    NAMED(RMGUI_LAYOUT_OVERFLOW_WRAP),
    NAMED(RMGUI_LAYOUT_OVERFLOW_ELLIPSIS),
    NAMED(RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS)};

const named_t OVERLAY_MODE_NAMES[] = {
    NAMED(RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP),
    NAMED(RMGUI_LAYOUT_OVERLAY_MODE_POPUP),
    NAMED(RMGUI_LAYOUT_OVERLAY_MODE_MODAL),
    NAMED(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS)};

const named_t PLACE_NAMES[] = {
    NAMED(RMGUI_LAYOUT_PLACE_BELOW), NAMED(RMGUI_LAYOUT_PLACE_ABOVE),
    NAMED(RMGUI_LAYOUT_PLACE_AFTER), NAMED(RMGUI_LAYOUT_PLACE_BEFORE),
    NAMED(RMGUI_LAYOUT_PLACE_AT_POINTER)};

const named_t SCROLL_AXES_NAMES[] = {
    NAMED(RMGUI_SCROLL_AXES_X), NAMED(RMGUI_SCROLL_AXES_Y),
    NAMED(RMGUI_SCROLL_AXES_BOTH)};

const named_t SCROLL_VISIBILITY_NAMES[] = {
    NAMED(RMGUI_SCROLL_VISIBILITY_AUTOMATIC),
    NAMED(RMGUI_SCROLL_VISIBILITY_ALWAYS),
    NAMED(RMGUI_SCROLL_VISIBILITY_HIDDEN)};

const named_t STYLE_CLASS_NAMES[] = {
    NAMED(RMGUI_STYLE_CLASS_BUTTON),       NAMED(RMGUI_STYLE_CLASS_DROPDOWN),
    NAMED(RMGUI_STYLE_CLASS_SLIDER),       NAMED(RMGUI_STYLE_CLASS_RADIO),
    NAMED(RMGUI_STYLE_CLASS_LIST_ROW),     NAMED(RMGUI_STYLE_CLASS_FIELD),
    NAMED(RMGUI_STYLE_CLASS_TAB),          NAMED(RMGUI_STYLE_CLASS_WINDOW_FRAME),
    NAMED(RMGUI_STYLE_CLASS_CONTEXT_MENU)};

const named_t STYLE_FIELD_KIND_NAMES[] = {
    NAMED(RMGUI_STYLE_FIELD_KIND_INT), NAMED(RMGUI_STYLE_FIELD_KIND_COLOR),
    NAMED(RMGUI_STYLE_FIELD_KIND_TEXT_STYLE)};

const named_t STYLE_SCHEME_NAMES[] = {
    NAMED(RMGUI_STYLE_SCHEME_DEFAULT),
    NAMED(RMGUI_STYLE_SCHEME_GRUVBOX_DARK),
    NAMED(RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT),
    NAMED(RMGUI_STYLE_SCHEME_SOLARIZED_DARK),
    NAMED(RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT),
    NAMED(RMGUI_STYLE_SCHEME_TOKYO_NIGHT),
    NAMED(RMGUI_STYLE_SCHEME_NORD),
    NAMED(RMGUI_STYLE_SCHEME_DRACULA),
    NAMED(RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA),
    NAMED(RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE)};

const named_t STYLE_SECTION_NAMES[] = {
    NAMED(RMGUI_STYLE_SECTION_TOKENS_SPACING),
    NAMED(RMGUI_STYLE_SECTION_TOKENS_COLORS),
    NAMED(RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY),
    NAMED(RMGUI_STYLE_SECTION_BUTTON),
    NAMED(RMGUI_STYLE_SECTION_DROPDOWN),
    NAMED(RMGUI_STYLE_SECTION_SLIDER),
    NAMED(RMGUI_STYLE_SECTION_RADIO),
    NAMED(RMGUI_STYLE_SECTION_LIST_ROW),
    NAMED(RMGUI_STYLE_SECTION_FIELD),
    NAMED(RMGUI_STYLE_SECTION_TAB),
    NAMED(RMGUI_STYLE_SECTION_WINDOW_FRAME),
    NAMED(RMGUI_STYLE_SECTION_CONTEXT_MENU)};

const named_t STYLE_SYNTAX_NAMES[] = {
    NAMED(RMGUI_STYLE_SYNTAX_PLAIN),
    NAMED(RMGUI_STYLE_SYNTAX_KEYWORD),
    NAMED(RMGUI_STYLE_SYNTAX_TYPE),
    NAMED(RMGUI_STYLE_SYNTAX_FUNCTION),
    NAMED(RMGUI_STYLE_SYNTAX_STRING),
    NAMED(RMGUI_STYLE_SYNTAX_NUMBER),
    NAMED(RMGUI_STYLE_SYNTAX_COMMENT),
    NAMED(RMGUI_STYLE_SYNTAX_PREPROCESSOR),
    NAMED(RMGUI_STYLE_SYNTAX_PUNCTUATION)};

const named_t STYLE_STATE_NAMES[] = {
    NAMED(RMGUI_STYLE_STATE_HOVER),    NAMED(RMGUI_STYLE_STATE_PRESSED),
    NAMED(RMGUI_STYLE_STATE_FOCUSED),  NAMED(RMGUI_STYLE_STATE_DISABLED),
    NAMED(RMGUI_STYLE_STATE_SELECTED)};

const named_t STYLE_TEXT_NAMES[] = {
    NAMED(RMGUI_STYLE_TEXT_BODY), NAMED(RMGUI_STYLE_TEXT_HEADING),
    NAMED(RMGUI_STYLE_TEXT_BUTTON)};

const named_t TAB_FOCUS_NAMES[] = {
    NAMED(RMGUI_TAB_FOCUS_KEEP), NAMED(RMGUI_TAB_FOCUS_ENTER_PANEL)};

const named_t WINDOW_FRAME_CONTROL_NAMES[] = {
    NAMED(RMGUI_WINDOW_FRAME_CONTROL_NONE),
    NAMED(RMGUI_WINDOW_FRAME_CONTROL_CLOSE),
    NAMED(RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE)};

const named_t WINDOW_FRAME_KIND_NAMES[] = {
    NAMED(RMGUI_WINDOW_FRAME_KIND_STANDARD), NAMED(RMGUI_WINDOW_FRAME_KIND_CARD)};

const named_t WINDOW_FRAME_PART_NAMES[] = {
    NAMED(RMGUI_WINDOW_FRAME_PART_NONE),      NAMED(RMGUI_WINDOW_FRAME_PART_MOVE),
    NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_L),  NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_T),
    NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_R),  NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_B),
    NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_LT), NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_RT),
    NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_LB), NAMED(RMGUI_WINDOW_FRAME_PART_RESIZE_RB)};

/* ----------------------------------------------------------- the limits */

const limit_t LIMITS[] = {
    LIMIT(RMGUI_ABI_VERSION),
    LIMIT(RMGUI_CHOICE_MAX_OPTIONS),
    LIMIT(RMGUI_CHOICE_NONE),
    LIMIT(RMGUI_CONTEXT_MENU_NONE),
    LIMIT(RMGUI_DROPDOWN_MAX_OPTIONS),
    LIMIT(RMGUI_DROPDOWN_NONE),
    LIMIT(RMGUI_FB_BYTES_PER_PIXEL),
    LIMIT(RMGUI_FIELD_CAPACITY_MAX),
    LIMIT(RMGUI_FIELD_ROWS_CAP),
    LIMIT(RMGUI_FIELD_VISIBLE_MAX),
    LIMIT(RMGUI_FONT_BYTES),
    LIMIT(RMGUI_INPUT_MOD_CTRL),
    LIMIT(RMGUI_INPUT_MOD_SHIFT),
    LIMIT(RMGUI_LAYOUT_BOUND_H),
    LIMIT(RMGUI_LAYOUT_BOUND_W),
    LIMIT(RMGUI_LAYOUT_GRID_MAX_COLUMNS),
    LIMIT(RMGUI_LAYOUT_MAX_CHILDREN),
    LIMIT(RMGUI_LAYOUT_MAX_DEPTH),
    LIMIT(RMGUI_LAYOUT_MAX_FLEX),
    LIMIT(RMGUI_LAYOUT_MAX_GRIDS),
    LIMIT(RMGUI_LAYOUT_MAX_NODES),
    LIMIT(RMGUI_LAYOUT_MAX_OVERLAYS),
    LIMIT(RMGUI_LAYOUT_MAX_SCROLLS),
    LIMIT(RMGUI_LAYOUT_OVERLAY_GAP),
    LIMIT(RMGUI_LIST_ROW_NONE),
    LIMIT(RMGUI_PAINT_STROKE_PX),
    LIMIT(RMGUI_STYLE_ERROR_CAP),
    LIMIT(RMGUI_STYLE_FIELD_LITERAL),
    LIMIT(RMGUI_STYLE_FIELD_PALETTE),
    LIMIT(RMGUI_STYLE_MAX_BYTES),
    LIMIT(RMGUI_STYLE_SCHEMA_VERSION),
    LIMIT(RMGUI_STYLE_STATE_ALL),
    LIMIT(RMGUI_STYLE_STATE_FLAG_COUNT),
    LIMIT(RMGUI_STYLE_STATE_NORMAL),
    LIMIT(RMGUI_TAB_MAX),
    LIMIT(RMGUI_TAB_NONE),
    LIMIT(RMGUI_TEXT_MEASURE_CAP),
    LIMIT(RMGUI_TEXT_PREFIX_CURSOR_BYTES),
    LIMIT(RMGUI_VERSION_MAJOR),
    LIMIT(RMGUI_VERSION_MINOR),
    LIMIT(RMGUI_VERSION_PATCH),
    LIMIT_TEXT(RMGUI_VERSION_STRING),
    LIMIT(RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS),
    LIMIT(RMGUI_WINDOW_FRAME_MAX_WINDOWS)};
