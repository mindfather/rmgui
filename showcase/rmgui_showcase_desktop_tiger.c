/* Link scaffold: replaced wholesale by the platform shell implementation. */
#include "rmgui_showcase_desktop_shell.h"

void desktop_tiger_reset(void) {}
int desktop_tiger_arrange(const desktop_shell_frame_t *frame, desktop_shell_layout_t *out)
{
    (void)frame; (void)out;
    return -1;
}
void desktop_tiger_paint(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *frame,
                        const desktop_shell_layout_t *layout, desktop_shell_layer_t layer,
                        rmgui_rect_t clip)
{
    (void)target; (void)prepare; (void)frame; (void)layout; (void)layer; (void)clip;
}
void desktop_tiger_paint_window(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *frame,
                               const desktop_shell_layout_t *layout, int window_id, rmgui_rect_t clip)
{
    (void)target; (void)prepare; (void)frame; (void)layout; (void)window_id; (void)clip;
}
int desktop_tiger_input(const desktop_shell_frame_t *frame, const desktop_shell_layout_t *layout,
                       const rmgui_input_t *input, desktop_shell_command_t *out)
{
    (void)frame; (void)layout; (void)input; (void)out;
    return 0;
}
desktop_shell_animation_t desktop_tiger_advance(const desktop_shell_frame_t *frame)
{
    desktop_shell_animation_t none = {0};
    (void)frame;
    return none;
}
void desktop_tiger_receipt(const desktop_shell_frame_t *frame, const desktop_shell_layout_t *layout,
                          desktop_shell_receipt_t *out)
{
    (void)frame; (void)layout; (void)out;
}
