#include "target_native_geometry.h"

#include <string.h>

void rmgui_draw_aa_ellipse_to(rmgui_target_t *target, rmgui_rect_t clip,
    rmgui_draw_point_t centre, int32_t rx_q16, int32_t ry_q16,
    rmgui_color_t color, rmgui_draw_mode_t mode)
{
    if (target == NULL)
        return;
    if (target->kind == RMGUI_TARGET_CPU) {
        rmgui_draw_aa_ellipse(target->destination.cpu, clip, centre,
            rx_q16, ry_q16, color, mode);
        return;
    }
    if (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD)
        return;
    rmgui_draw_command_t *command =
        rmgui_target_command(target, RMGUI_CMD_AA_ELLIPSE);
    if (command != NULL) {
        rmgui_target_aa_args_t args = {
            centre, {rx_q16, ry_q16}, 0, color
        };
        command->clip = clip;
        command->flags = (uint16_t)mode;
        memcpy(command->data, &args, sizeof args);
    }
}
