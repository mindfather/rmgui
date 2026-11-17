/* Fixed-point spinbutton composed with the existing editable field. */
#ifndef RMGUI_SPINBOX_H
#define RMGUI_SPINBOX_H
#include "field.h"
#include "style_ext.h"
#include "a11y_types.h"
/* All numeric quantities use integer units of 10^-decimals, decimals 0..9.
 * Bounds may be equal; step/page_step are positive. Timings are ms;
 * repeat_interval_ms and fast_interval_ms >0. Acceleration begins at
 * accelerate_ms from press (0 means immediately). Caller may change timing
 * only while not holding. suffix is borrowed UTF-8, NULL means absent. */
typedef struct {
    int32_t minimum, maximum, step, page_step;
    uint32_t repeat_delay_ms, repeat_interval_ms, accelerate_ms, fast_interval_ms;
    uint8_t decimals;
} rmgui_spinbox_config_t;
/* Caller-owned, no allocation. field is the real rmgui_field_t, not a second
 * editor. Configure its host/history/preedit/clipboard after init; do not
 * change multiline/actions or bind it separately. Host may set DISABLED.
 * Other members are read-only except suffix. Pending bytes may be invalid;
 * value always remains the last valid committed number. */
typedef struct {
    rmgui_field_t field;
    rmgui_spinbox_config_t config;
    const char *suffix;
    int32_t value;
    uint64_t held_ms, next_repeat_ms;
    int8_t hold;
} rmgui_spinbox_t;
typedef struct { rmgui_rect_t field, suffix, increment, decrement; } rmgui_spinbox_geometry_t;
/* Initialize canonical decimal text into storage (capacity EXCLUDES NUL).
 * capacity must fit both formatted bounds, <= RMGUI_FIELD_CAPACITY_MAX.
 * storage/self/config must not overlap. Returns 0, or -1 invalid with self
 * AND storage unchanged. Any previous state must be retired before init. */
int rmgui_spinbox_init(rmgui_spinbox_t *, char *storage, size_t capacity,
    const rmgui_spinbox_config_t *, int32_t value);
/* Set a bounded value, replacing draft with canonical fixed-point text.
 * commit accepts optional '-', digits, optional '.' followed by 1..decimals
 * digits; no whitespace/exponents/rounding. Missing fractional places are
 * zero-padded. Invalid/out-of-range commit returns -1 with all state/storage
 * unchanged. revert restores value without accepting draft. All return 0
 * success, -1 invalid/unbound/refused unchanged. */
int rmgui_spinbox_set(rmgui_spinbox_t *, int32_t value);
int rmgui_spinbox_commit(rmgui_spinbox_t *);
int rmgui_spinbox_revert(rmgui_spinbox_t *);
/* Extension class requires nonnegative LENGTH button-width, suffix-width,
 * COLOR background/border/text. Widths reserve the right strip; buttons
 * split vertically. Too-small rect shrinks strips, never negative. 0 success,
 * -1 invalid unchanged. This same geometry is used by input and painters. */
int rmgui_spinbox_geometry(rmgui_rect_t, const rmgui_style_ext_resolved_t *,
    rmgui_spinbox_geometry_t *out);
/* Lay out the existing field in geometry.field using supplied TEXT_FIELD
 * style and metrics. Return field_layout status; invalid geometry refuses
 * unchanged. Caller repeats after set/commit/revert/step and before paint. */
int rmgui_spinbox_layout(const rmgui_spinbox_t *, const rmgui_style_resolved_t *,
    const rmgui_style_ext_resolved_t *, const rmgui_field_metrics_t *,
    rmgui_rect_t, rmgui_field_layout_t *);
/* KEY UP/DOWN step, PAGE_UP/DOWN page, wheel positive decrements, primary
 * button press steps immediately then captures for dt repeat. Drag outside
 * that button cancels repeat; release/leave/focus loss cancels capture.
 * ENTER/focus loss commit; invalid draft reverts with CANCEL. ESC reverts.
 * Other editing is delegated to field_input (including clipboard/IME).
 * Numeric steps discard a pending draft. At bounds actions are consumed
 * without CHANGE. DISABLED refuses inside press and ignores value actions.
 * Invalid pointers/geometry yield zero result unchanged. Layout must have
 * been produced by spinbox_layout. Re-layout after repaint before painting. */
rmgui_input_result_t rmgui_spinbox_input(rmgui_spinbox_t *,
    rmgui_field_layout_t *, rmgui_rect_t,
    const rmgui_style_ext_resolved_t *, const rmgui_input_t *);
/* Advance a held button; accelerated repeats are dt-partition invariant.
 * Returns 1 if committed value or draft changed, 0 idle/boundary/dt=0,
 * -1 NULL/invalid state unchanged. Caller re-layouts on 1. */
int rmgui_spinbox_step(rmgui_spinbox_t *, uint32_t dt_ms);
/* Accessibility helper replaces out with SPINBUTTON and numeric value,
 * minimum/maximum/step in fixed-point units, name and canonical/draft text
 * borrowed. Action direction -1/+1 steps, 0 sets exact value; disabled and
 * invalid actions return -1 unchanged. Helpers do not depend on a11y module. */
int rmgui_spinbox_a11y(const rmgui_spinbox_t *, const char *name,
    rmgui_a11y_record_t *out);
int rmgui_spinbox_action(rmgui_spinbox_t *, int direction, int32_t value);
/* Pure CPU/RECORD painters: field uses caller's resolved TEXT_FIELD style;
 * suffix/button chrome uses caller-resolved extension class above. No style
 * lookup/registration, timing or input. Prepare field/suffix glyphs before
 * RECORD; resources remain immutable through submit/discard. No allocation
 * by these controls; existing CPU font drawing obeys font cache contract.
 * Invalid geometry paints nothing; target failures latch. */
void rmgui_spinbox_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t clip, const rmgui_spinbox_t *,
    const rmgui_field_layout_t *, rmgui_field_caret_t);
void rmgui_spinbox_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t clip, const rmgui_spinbox_t *,
    const rmgui_field_layout_t *, rmgui_field_caret_t);
#endif
