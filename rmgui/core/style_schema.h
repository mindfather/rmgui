/*
 * The style schema: one row per declared field of rmgui_style_snapshot_t,
 * giving its KDL spelling, section, storage kind, byte offset and valid
 * range. The rows are the single authority for the codec, for
 * rmgui_style_validate and for editors that expose the declaration field by
 * field. Rows are read-only static data; every accessor is reentrant.
 */
#ifndef RMGUI_STYLE_SCHEMA_H
#define RMGUI_STYLE_SCHEMA_H

#include <stddef.h>
#include <stdint.h>

#include "style.h"

/* A KDL container: a token group or one template (in class order). */
typedef enum {
    RMGUI_STYLE_SECTION_TOKENS_SPACING,
    RMGUI_STYLE_SECTION_TOKENS_COLORS,
    RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY,
    RMGUI_STYLE_SECTION_BUTTON,
    RMGUI_STYLE_SECTION_DROPDOWN,
    RMGUI_STYLE_SECTION_SLIDER,
    RMGUI_STYLE_SECTION_RADIO,
    RMGUI_STYLE_SECTION_LIST_ROW,
    RMGUI_STYLE_SECTION_FIELD,
    RMGUI_STYLE_SECTION_TAB,
    RMGUI_STYLE_SECTION_WINDOW_FRAME,
    RMGUI_STYLE_SECTION_CONTEXT_MENU,
    RMGUI_STYLE_SECTION_COUNT
} rmgui_style_section_t;

/* How a row's value is stored: INT and TEXT_STYLE rows are one int16_t, a
 * COLOR row is four bytes r, g, b, a. */
typedef enum {
    RMGUI_STYLE_FIELD_KIND_INT,
    RMGUI_STYLE_FIELD_KIND_COLOR,
    RMGUI_STYLE_FIELD_KIND_TEXT_STYLE
} rmgui_style_field_kind_t;

/* Row flag: an INT row that accepts only an integer literal, never a spacing
 * token name (the spacing and typography tokens themselves). */
#define RMGUI_STYLE_FIELD_LITERAL 0x01u
/* Row flag: a COLOR row that is one entry of a window-frame palette
 * (cursor_pal / orb_pal), written as part of a flat palette node in KDL. */
#define RMGUI_STYLE_FIELD_PALETTE 0x02u

/*
 * One schema row. Read the name with rmgui_style_field_name and the value
 * with the rmgui_style_field_* accessors. For INT rows `min..max` is the
 * inclusive valid range; TEXT_STYLE rows are 0..RMGUI_STYLE_TEXT_COUNT-1;
 * COLOR rows have no range (0..255 per channel).
 */
typedef struct {
    uint16_t name_offset; /* private: position of the name in the name pool */
    uint16_t offset;      /* byte offset inside rmgui_style_snapshot_t */
    int16_t min, max;
    uint8_t section;      /* rmgui_style_section_t */
    uint8_t kind;         /* rmgui_style_field_kind_t */
    uint8_t flags;        /* RMGUI_STYLE_FIELD_* set */
} rmgui_style_field_t;

/* Number of rows; every snapshot field is exactly one row. */
size_t rmgui_style_schema_field_count(void);
/* Row `index` in table order (sections in enum order, each section's rows
 * contiguous), or NULL when index >= rmgui_style_schema_field_count(). */
const rmgui_style_field_t *rmgui_style_schema_field(size_t index);
/* The rows of `section` as one contiguous run: stores the run length in
 * `*count` (when non-NULL) and returns its first row; returns NULL and
 * stores 0 for an out-of-range section. */
const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t section,
                                                             size_t *count);
/* KDL spelling of a section ("tokens.spacing", "button", ...); "" for an
 * out-of-range section. */
const char *rmgui_style_schema_section_name(rmgui_style_section_t section);
/* The template section of `class_id`; RMGUI_STYLE_SECTION_COUNT for an
 * out-of-range class. */
rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id);

/* The row's normalized KDL leaf name ("pad_x"; KDL also accepts "pad-x").
 * Precondition: `field` is a row of this table. */
const char *rmgui_style_field_name(const rmgui_style_field_t *field);
/* The value of an INT or TEXT_STYLE row; 0 for a COLOR row or a NULL
 * argument. */
int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *field);
/* Stores `value` clamped to the row's range into an INT or TEXT_STYLE row.
 * Returns 1 when the stored value changed, 0 when it did not (same value, a
 * COLOR row, or a NULL argument). */
int rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value);
/* The value of a COLOR row; transparent black for another kind or a NULL
 * argument. */
rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field);
/* Stores `color` into a COLOR row. Returns 1 when the stored value changed,
 * 0 when it did not (same value, another kind, or a NULL argument). */
int rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                                const rmgui_style_field_t *field,
                                rmgui_color_t color);

#endif /* RMGUI_STYLE_SCHEMA_H */
