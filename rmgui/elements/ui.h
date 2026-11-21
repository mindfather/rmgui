#ifndef RMGUI_UI_H
#define RMGUI_UI_H

#include "button.h"
#include "choice.h"
#include "slider.h"

/**
 * Shared, borrowed settings for the typed controls. The host supplies the
 * clip in target coordinates; a zero clip is empty. A NULL theme uses
 * the built-in style, and a NULL skin binding uses plain painting.
 * A zero font_px or scale_percent means 17 logical px or 100%, respectively.
 * Nothing retains this context. Slider input uses only theme and scale.
 */
typedef struct {
    rmgui_target_t *target;
    rmgui_font_t *font;
    rmgui_rect_t clip;
    const rmgui_style_snapshot_t *theme;
    int font_px;
    int scale_percent;
    const rmgui_skin_binding_t *skins;
} rmgui_ui_t;

/** A zero-initialized button with an optional borrowed, NUL-terminated label. */
typedef struct {
    rmgui_button_t state;
    const char *label;
} rmgui_button_view_t;

/** A retained slider with optional borrowed tick marks (not snap points). */
typedef struct {
    rmgui_slider_t state;
    const int64_t *detents;
    size_t detent_count;
} rmgui_slider_view_t;

/** A checkbox or radio group with optional borrowed labels, one per option.
 * A NULL label array or entry paints just the indicator. */
typedef struct {
    rmgui_choice_t state;
    const char *const *labels;
} rmgui_choice_view_t;

/** Initialize the range and value, clearing state, capture and detents on success.
 * Returns 0, or -1 without changing the slider if the arguments are invalid. */
int rmgui_slider_view_init(rmgui_slider_view_t *slider, int64_t minimum,
                          int64_t maximum, int64_t value);

/** Clamp a host-assigned value to the initialized range. Return 1 if it changed,
 * otherwise 0. Does not synthesize an input event or change focus or capture. */
int rmgui_slider_view_set_value(rmgui_slider_view_t *slider, int64_t value);

/** Route one event to the button at box; the host owns focus and capture routing. */
rmgui_input_result_t rmgui_button_event(rmgui_button_view_t *button, rmgui_rect_t box,
                                       const rmgui_input_t *event);

/** Route one event to the slider at box. Use the same valid theme and scale as
 * for drawing. NULL ui uses default input metrics. Pointer events with a scale
 * outside 1..400 (other than the default sentinel 0) report REFUSED without
 * changing state; keyboard and focus events do not consult ui. */
rmgui_input_result_t rmgui_slider_event(const rmgui_ui_t *ui, rmgui_slider_view_t *slider,
                                       rmgui_rect_t box, const rmgui_input_t *event);

/** Prepare the current button label before recording any commands. CPU targets
 * and unlabelled buttons need no preparation. Returns 0 on success, -1 on error. */
int rmgui_button_prepare(const rmgui_ui_t *ui, const rmgui_button_view_t *button);

/** Draw the button with its current style. A NULL font omits text. Returns -1
 * for invalid arguments or style, otherwise 0; check the target for paint errors. */
int rmgui_button_draw(const rmgui_ui_t *ui, const rmgui_button_view_t *button,
                      rmgui_rect_t box);

/** Draw the slider with its current style; nonzero detent_count requires detents.
 * Returns -1 for invalid arguments or style, otherwise 0; check the target
 * for paint errors. */
int rmgui_slider_draw(const rmgui_ui_t *ui, const rmgui_slider_view_t *slider,
                      rmgui_rect_t box);

/** Initialize a choice group. Selection bytes remain caller-owned and writable;
 * radio groups require exactly one selected option. The labels, if supplied,
 * are count pointers to NUL-terminated strings or NULL. Both arrays must
 * outlive use of the group and must not alias choice. Returns 0, or -1 leaving
 * choice and the arrays unchanged. */
int rmgui_choice_view_init(rmgui_choice_view_t *choice, rmgui_choice_kind_t kind,
                          size_t count, uint8_t *selected, size_t capacity,
                          const char *const *labels);

/** Route one event to the group using count arranged boxes in option order.
 * Input updates the selection bytes; the host still routes focus and capture. */
rmgui_input_result_t rmgui_choice_event(rmgui_choice_view_t *choice,
                                       const rmgui_rect_t *boxes,
                                       const rmgui_input_t *event);

/** Prepare one option's label before recording any commands. CPU targets
 * and unlabelled options need no preparation. Returns 0 on success, -1 on error. */
int rmgui_choice_prepare(const rmgui_ui_t *ui, const rmgui_choice_view_t *choice,
                         size_t option);

/** Draw one option with its current state-derived style. A NULL font omits text.
 * Returns -1 for invalid arguments or style, otherwise 0; check the target
 * for paint errors. */
int rmgui_choice_draw(const rmgui_ui_t *ui, const rmgui_choice_view_t *choice,
                      size_t option, rmgui_rect_t box);

#endif /* RMGUI_UI_H */
