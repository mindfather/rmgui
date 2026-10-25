/* image_button.c — sprite-sheet selection, painting and REST hit coverage. */
#include "image_button.h"

#include "paint_internal.h"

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

void rmgui_image_button_paint_to(rmgui_target_t *fb, const rmgui_fb_t *sheet,
                             unsigned frame_count,
                             const rmgui_style_resolved_t *rs,
                             rmgui_rect_t rect, rmgui_rect_t clip,
                             rmgui_style_states_t states)
{
    int height;
    unsigned frame;

    if (!valid_sheet(sheet, frame_count) || fb == NULL ||
        (fb->kind == RMGUI_TARGET_CPU &&
         (fb->destination.cpu == NULL || fb->destination.cpu->pixels == NULL ||
          fb->destination.cpu == sheet || fb->destination.cpu->pixels == sheet->pixels)) ||
        fb->width <= 0 || fb->height <= 0 || rect.w <= 0 || rect.h <= 0 ||
        clip.w <= 0 || clip.h <= 0)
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
