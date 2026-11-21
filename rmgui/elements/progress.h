#ifndef RMGUI_PROGRESS_H
#define RMGUI_PROGRESS_H

#include <stdint.h>
#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

typedef enum { RMGUI_PROGRESS_DETERMINATE,
               RMGUI_PROGRESS_INDETERMINATE } rmgui_progress_mode_t;
typedef enum { RMGUI_PROGRESS_HORIZONTAL,
               RMGUI_PROGRESS_VERTICAL } rmgui_progress_orientation_t;
typedef enum { RMGUI_PROGRESS_FILL_SMOOTH,
               RMGUI_PROGRESS_FILL_SEGMENTED,
               RMGUI_PROGRESS_FILL_BARBERSHOP } rmgui_progress_fill_t;
typedef struct {
    uint32_t maximum, value;
    const char *label;
    uint16_t phase_ms, stripe_phase_ms;
    uint8_t mode, orientation, reduced_motion;
} rmgui_progress_t;

/** Prepare the optional NUL-terminated display text before recording. The
 * retained label remains the accessibility name. Emits no commands; returns
 * 0 or -1 for invalid arguments, style or preparation. */
int rmgui_progress_prepare(const rmgui_ui_t *ui, const rmgui_progress_t *progress,
                           const char *text);

/** Draw the current bar with optional NUL-terminated display text. Does not
 * advance animation. Returns 0 or -1 for invalid arguments or style; paint
 * errors latch on the target. */
int rmgui_progress_draw(const rmgui_ui_t *ui, const rmgui_progress_t *progress,
                        rmgui_rect_t box, const char *text);

typedef struct {
    uint32_t minimum, maximum, value;
    const char *label;
    uint8_t indeterminate;
} rmgui_progress_accessibility_t;

int rmgui_progress_init(rmgui_progress_t *self, uint32_t maximum,
                       uint32_t value, rmgui_progress_mode_t mode,
                       rmgui_progress_orientation_t orientation,
                       const char *label);
int rmgui_progress_set_value(rmgui_progress_t *self, uint32_t value);
int rmgui_progress_measure(const rmgui_style_resolved_t *rs,
                       rmgui_progress_orientation_t orientation,
                       rmgui_size_t *minimum, rmgui_size_t *preferred);
void rmgui_progress_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                       const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip,
                       const rmgui_progress_t *self, const char *text);
int rmgui_progress_step(rmgui_progress_t *self,
                       const rmgui_style_resolved_t *rs, uint16_t dt_ms);
int rmgui_progress_accessibility(const rmgui_progress_t *self,
                       rmgui_progress_accessibility_t *out);

void rmgui_progress_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_progress_t *, const char *);

#endif /* RMGUI_PROGRESS_H */
