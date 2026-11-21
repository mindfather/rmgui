/* image_button.c — sprite-sheet selection, painting and REST hit coverage. */
#include "image_button.h"

#include "paint_internal.h"
#include "ui_internal.h"

static int valid_sheet(const rmgui_fb_t *sheet, unsigned frame_count)
{
    return sheet != NULL && sheet->pixels != NULL && sheet->width > 0 &&
           sheet->height > 0 && frame_count >= 1 && frame_count <= 4 &&
           sheet->height >= (int)frame_count &&
           sheet->height % (int)frame_count == 0;
}

static rmgui_fb_t frame_view(const rmgui_fb_t *sheet, unsigned frame_count,
                              unsigned frame)
{
    int height = sheet->height / (int)frame_count;
    rmgui_fb_t view = {sheet->width, height,
        sheet->pixels + (size_t)frame * (size_t)height *
                        (size_t)sheet->width * RMGUI_FB_BYTES_PER_PIXEL};
    return view;
}

unsigned rmgui_image_button_frame(rmgui_style_states_t states,
                                 unsigned frame_count)
{
    unsigned frame = 0;

    if (frame_count < 1 || frame_count > 4)
        return 0;
    if (states & RMGUI_STYLE_STATE_DISABLED)
        frame = 3;
    else if (states & RMGUI_STYLE_STATE_PRESSED)
        frame = 2;
    else if (states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_FOCUSED))
        frame = 1;
    return frame < frame_count ? frame : 0;
}

rmgui_size_t rmgui_image_button_measure(const rmgui_fb_t *sheet,
                                       unsigned frame_count)
{
    rmgui_size_t size = {0, 0};

    if (valid_sheet(sheet, frame_count)) {
        size.w = sheet->width;
        size.h = sheet->height / (int)frame_count;
    }
    return size;
}

static int valid_target(const rmgui_target_t *target, const rmgui_fb_t *sheet)
{
    return target != NULL && target->width > 0 && target->height > 0 &&
        (target->kind != RMGUI_TARGET_CPU ||
         (target->destination.cpu != NULL && target->destination.cpu != sheet &&
          target->destination.cpu->pixels != NULL &&
          target->destination.cpu->pixels != sheet->pixels));
}

static void paint_frame(rmgui_target_t *fb, const rmgui_fb_t *sheet,
                        unsigned frame_count, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip, rmgui_style_states_t states)
{
    int height;
    unsigned frame;

    if (rect.w <= 0 || rect.h <= 0 || clip.w <= 0 || clip.h <= 0)
        return;
    height = sheet->height / (int)frame_count;
    frame = rmgui_image_button_frame(states, frame_count);
    rmgui_fb_blit_masked_to(fb, sheet,
                         (rmgui_rect_t){0, (int)frame * height, sheet->width, height},
                         rect, clip, rect, 0,
                         (rmgui_color_t){255, 255, 255, 255});
    if ((states & RMGUI_STYLE_STATE_DISABLED) && frame_count < 4 && rs != NULL)
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip,
                          rs->overlay_disabled);
}

void rmgui_image_button_paint_to(rmgui_target_t *fb, const rmgui_fb_t *sheet,
                             unsigned frame_count,
                             const rmgui_style_resolved_t *rs,
                             rmgui_rect_t rect, rmgui_rect_t clip,
                             rmgui_style_states_t states)
{
    if (valid_sheet(sheet, frame_count) && valid_target(fb, sheet))
        paint_frame(fb, sheet, frame_count, rs, rect, clip, states);
}

void rmgui_image_button_paint(rmgui_fb_t *fb, const rmgui_fb_t *sheet,
                             unsigned frame_count, const rmgui_style_resolved_t *rs,
                             rmgui_rect_t rect, rmgui_rect_t clip,
                             rmgui_style_states_t states)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_image_button_paint_to(&target, sheet, frame_count, rs, rect, clip, states);
}

int rmgui_image_button_shape(rmgui_mask_t *mask, const rmgui_fb_t *sheet,
                             unsigned frame_count)
{
    rmgui_fb_t view;

    if (!valid_sheet(sheet, frame_count))
        return -1;
    view = frame_view(sheet, frame_count, 0);
    return rmgui_mask_from_alpha(mask, &view);
}

int rmgui_image_button_draw(const rmgui_ui_t *ui,
                            const rmgui_image_button_view_t *button, rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    const rmgui_style_resolved_t *overlay = NULL;
    if (ui == NULL || button == NULL || !valid_sheet(button->sheet, button->frame_count) ||
        !valid_target(ui->target, button->sheet))
        return -1;
    if ((button->state.states & RMGUI_STYLE_STATE_DISABLED) && button->frame_count < 4) {
        if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_BUTTON, button->state.states, &style) != 0)
            return -1;
        overlay = &style;
    }
    paint_frame(ui->target, button->sheet, button->frame_count,
        overlay, box, ui->clip, button->state.states);
    return 0;
}
