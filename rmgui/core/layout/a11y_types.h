/**
 * @file
 * @brief Plain accessibility metadata, without platform bridging or allocation.
 */

#ifndef RMGUI_A11Y_TYPES_H
#define RMGUI_A11Y_TYPES_H

#include <stddef.h>
#include <stdint.h>

/** @brief Semantic role. `RMGUI_A11Y_ROLE_GENERIC` is an unnamed structural container by default. */
typedef enum {
    RMGUI_A11Y_ROLE_GENERIC, RMGUI_A11Y_ROLE_BUTTON, RMGUI_A11Y_ROLE_CHECKBOX,
    RMGUI_A11Y_ROLE_RADIO, RMGUI_A11Y_ROLE_SWITCH, RMGUI_A11Y_ROLE_SLIDER,
    RMGUI_A11Y_ROLE_SPINBUTTON, RMGUI_A11Y_ROLE_TEXTBOX, RMGUI_A11Y_ROLE_TEXT,
    RMGUI_A11Y_ROLE_LABEL, RMGUI_A11Y_ROLE_HEADING, RMGUI_A11Y_ROLE_IMAGE,
    RMGUI_A11Y_ROLE_LIST, RMGUI_A11Y_ROLE_LISTITEM, RMGUI_A11Y_ROLE_TABLE,
    RMGUI_A11Y_ROLE_ROW, RMGUI_A11Y_ROLE_CELL, RMGUI_A11Y_ROLE_COLUMNHEADER,
    RMGUI_A11Y_ROLE_TREE, RMGUI_A11Y_ROLE_TREEITEM, RMGUI_A11Y_ROLE_TAB,
    RMGUI_A11Y_ROLE_TABLIST, RMGUI_A11Y_ROLE_TABPANEL, RMGUI_A11Y_ROLE_MENU,
    RMGUI_A11Y_ROLE_MENUBAR, RMGUI_A11Y_ROLE_MENUITEM, RMGUI_A11Y_ROLE_TOOLBAR,
    RMGUI_A11Y_ROLE_TOOLTIP, RMGUI_A11Y_ROLE_PROGRESSBAR, RMGUI_A11Y_ROLE_SCROLLBAR,
    RMGUI_A11Y_ROLE_SEPARATOR, RMGUI_A11Y_ROLE_GROUP, RMGUI_A11Y_ROLE_DIALOG,
    RMGUI_A11Y_ROLE_ALERT, RMGUI_A11Y_ROLE_STATUS, RMGUI_A11Y_ROLE_WINDOW,
    RMGUI_A11Y_ROLE_LINK, RMGUI_A11Y_ROLE_COMBOBOX, RMGUI_A11Y_ROLE_OPTION,
    RMGUI_A11Y_ROLE_GRID,
    RMGUI_A11Y_ROLE_COUNT
} rmgui_a11y_role_t;

/**
 * @brief Independent semantic state flags.
 *
 * Layout attachment rejects the expanded/collapsed and checked/mixed pairs.
 */
typedef enum {
    RMGUI_A11Y_STATE_FOCUSABLE = 1u << 0, RMGUI_A11Y_STATE_FOCUSED = 1u << 1,
    RMGUI_A11Y_STATE_DISABLED = 1u << 2, RMGUI_A11Y_STATE_SELECTED = 1u << 3,
    RMGUI_A11Y_STATE_CHECKED = 1u << 4, RMGUI_A11Y_STATE_MIXED = 1u << 5,
    RMGUI_A11Y_STATE_EXPANDED = 1u << 6, RMGUI_A11Y_STATE_COLLAPSED = 1u << 7,
    RMGUI_A11Y_STATE_PRESSED = 1u << 8, RMGUI_A11Y_STATE_READONLY = 1u << 9,
    RMGUI_A11Y_STATE_REQUIRED = 1u << 10, RMGUI_A11Y_STATE_INVALID = 1u << 11,
    RMGUI_A11Y_STATE_BUSY = 1u << 12, RMGUI_A11Y_STATE_HIDDEN = 1u << 13,
    RMGUI_A11Y_STATE_MODAL = 1u << 14, RMGUI_A11Y_STATE_MULTILINE = 1u << 15
} rmgui_a11y_state_t;

/** @brief Semantic orientation; `RMGUI_A11Y_ORIENTATION_NONE` means none applies. */
typedef enum { RMGUI_A11Y_ORIENTATION_NONE, RMGUI_A11Y_ORIENTATION_HORIZONTAL,
               RMGUI_A11Y_ORIENTATION_VERTICAL } rmgui_a11y_orientation_t;
/** @brief Live-region politeness; the host decides when and how to announce changes. */
typedef enum { RMGUI_A11Y_LIVE_OFF, RMGUI_A11Y_LIVE_POLITE,
               RMGUI_A11Y_LIVE_ASSERTIVE } rmgui_a11y_live_t;
/**
 * @brief Ordered, borrowed relation targets.
 *
 * A zero count permits `NULL`. Every target ID is nonzero and may name a
 * node outside the current snapshot.
 */
typedef struct { const uint64_t *ids; size_t count; } rmgui_a11y_ids_t;

/**
 * @brief Semantic metadata that can be attached to a layout node.
 *
 * `name`, `description` and `value_text` are borrowed NUL-terminated UTF-8
 * strings; `NULL` means absent. The strings and relation arrays must outlive
 * every snapshot borrowing them, even after record replacement.
 *
 * Numeric values use caller-defined integer units. When `has_numeric` is 1,
 * `minimum <= value <= maximum` and `step >= 0` must hold.
 *
 * `level`, `pos_in_set` and `set_size` are one-based or zero when unspecified.
 * `pos_in_set` cannot exceed a nonzero `set_size`.
 */
typedef struct {
    rmgui_a11y_role_t role;
    const char *name, *description, *value_text;
    int64_t value, minimum, maximum, step;
    uint32_t states, level, pos_in_set, set_size;
    rmgui_a11y_orientation_t orientation;
    rmgui_a11y_live_t live;
    rmgui_a11y_ids_t labelled_by, controls, owns, flows_to;
    uint64_t active_descendant;
    uint8_t has_numeric;
} rmgui_a11y_record_t;

#endif /* RMGUI_A11Y_TYPES_H */
