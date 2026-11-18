#ifndef RMGUI_A11Y_CONTROLS_INTERNAL_H
#define RMGUI_A11Y_CONTROLS_INTERNAL_H
#include "a11y.h"
/* Internal adapters for already validated control bindings. */
int rmgui__a11y_control_record(const rmgui_a11y_binding_t *, rmgui_a11y_record_t *);
int rmgui__a11y_control_action(const rmgui_a11y_binding_t *, const rmgui_a11y_action_t *, rmgui_input_result_t *);
rmgui_input_result_t rmgui__a11y_control_focus(const rmgui_a11y_binding_t *, const rmgui_input_t *);
#endif
