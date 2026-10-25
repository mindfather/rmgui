/* Caller-owned progress activity, geometry, painting and accessibility data. */
#ifndef RMGUI_PROGRESS_H
#define RMGUI_PROGRESS_H

#include <stdint.h>
#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"

/* Activity mode is independent of the resolved fill presentation. */
typedef enum { RMGUI_PROGRESS_DETERMINATE,
               RMGUI_PROGRESS_INDETERMINATE } rmgui_progress_mode_t;
/* Horizontal fills left-to-right; vertical fills bottom-to-top. */
typedef enum { RMGUI_PROGRESS_HORIZONTAL,
               RMGUI_PROGRESS_VERTICAL } rmgui_progress_orientation_t;
/* Style fill-mode values, applicable to either activity mode. */
typedef enum { RMGUI_PROGRESS_FILL_SMOOTH,
               RMGUI_PROGRESS_FILL_SEGMENTED,
               RMGUI_PROGRESS_FILL_BARBERSHOP } rmgui_progress_fill_t;
/* maximum is positive and value <= maximum. label is borrowed NUL-terminated
 * metadata, not automatically painted. Host-writeable mode/orientation must
 * be valid enums and reduced_motion 0/1. Phases are private to init/step. */
typedef struct {
    uint32_t maximum, value;
    const char *label;
    uint16_t phase_ms, stripe_phase_ms;
    uint8_t mode, orientation, reduced_motion;
} rmgui_progress_t;
/* Plain bytes-out progressbar metadata. Indeterminate value is retained, not
 * announced as a percentage; host bridges expose current only if determinate. */
typedef struct {
    uint32_t minimum, maximum, value;
    const char *label;
    uint8_t indeterminate;
} rmgui_progress_accessibility_t;

/* Initialize phases/reduced_motion to zero. NULL label means empty name.
 * Returns 0; invalid self, zero maximum, value > maximum or invalid enum
 * returns -1 with self unchanged. */
int rmgui_progress_init(rmgui_progress_t *self, uint32_t maximum,
                       uint32_t value, rmgui_progress_mode_t mode,
                       rmgui_progress_orientation_t orientation,
                       const char *label);
/* Returns 0 for a valid value; -1 for invalid self/value, unchanged. */
int rmgui_progress_set_value(rmgui_progress_t *self, uint32_t value);
/* Return resolved length/thickness sizes, swapped for vertical. Minimum
 * thickness is at least 2*(border_width+padding)+1, and preferred thickness
 * is at least that raised minimum even at small UI scales. Font/text do not
 * affect sizes. Invalid/NULL inputs return -1 leaving both outputs unchanged. */
int rmgui_progress_measure(const rmgui_style_resolved_t *rs,
                       rmgui_progress_orientation_t orientation,
                       rmgui_size_t *minimum, rmgui_size_t *preferred);
/* Paint clipped to rect, clip and framebuffer. NULL font or empty/NULL text
 * paints no text; other NULL/invalid inputs paint nothing. Determinate extent
 * is floor(inner_extent*value/maximum). Segments light only complete visible
 * candidates. Indeterminate sweeps triangularly; reduced motion centres it.
 * BARBERSHOP tiles stripes with phase-anchored device origin; reduced motion
 * uses offset zero. Missing skins paint each complete procedural part.
 * No allocation or mutation of self or borrowed assets occurs. */
void rmgui_progress_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                       const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip,
                       const rmgui_progress_t *self, const char *text);
/* Advance activity only if indeterminate, stripes only if BARBERSHOP,
 * normalizing retained phases modulo current positive style periods first.
 * Fixed valid style/mode/preferences preserve partition invariance.
 * Returns 1 if either phase changes; NULL/invalid, dt=0, DISABLED or reduced
 * motion changes nothing and returns 0. No clocks/timers/allocation. */
int rmgui_progress_step(rmgui_progress_t *self,
                       const rmgui_style_resolved_t *rs, uint16_t dt_ms);
/* Write minimum=0, exact maximum/value/name and indeterminate flag. Invalid
 * self or NULL output returns -1 unchanged; success returns 0. */
int rmgui_progress_accessibility(const rmgui_progress_t *self,
                       rmgui_progress_accessibility_t *out);

/* Explicit progress destination with identical track, fill and phase behavior.
 * RECORD requires prepared text glyphs and immutable sheets; failures latch. */
void rmgui_progress_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_progress_t *, const char *);

#endif /* RMGUI_PROGRESS_H */
