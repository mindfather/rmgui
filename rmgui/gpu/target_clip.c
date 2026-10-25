#include "target_clip.h"
#include "draw_internal.h"
#include "fb_internal.h"

#include <string.h>

static void replace(rmgui_fb_t *dst, rmgui_rect_t rect, rmgui_rect_t clip,
                    rmgui_color_t color)
{
    int left, right, top, bottom;
    if (!rmgui__clip_span(rect.x, (int64_t)rect.x + rect.w, clip.x, clip.w,
                         dst->width, &left, &right) ||
        !rmgui__clip_span(rect.y, (int64_t)rect.y + rect.h, clip.y, clip.h,
                         dst->height, &top, &bottom))
        return;
    rmgui_fb_fill_rect(dst, (rmgui_rect_t){left, top, right - left, bottom - top},
                       color);
}

static void outline(rmgui_fb_t *dst, rmgui_rect_t rect, rmgui_rect_t clip,
                    rmgui_color_t color)
{
    if (rect.w <= 0 || rect.h <= 0)
        return;
    int64_t right = (int64_t)rect.x + rect.w;
    int64_t bottom = (int64_t)rect.y + rect.h;
    rmgui__draw_fill_clip(dst, clip, rect.x, rect.y, right,
                            (int64_t)rect.y + 1, color);
    if (rect.h > 1)
        rmgui__draw_fill_clip(dst, clip, rect.x, bottom - 1, right, bottom,
                                color);
    if (rect.h > 2) {
        rmgui__draw_fill_clip(dst, clip, rect.x, (int64_t)rect.y + 1,
                                (int64_t)rect.x + 1, bottom - 1, color);
        if (rect.w > 1)
            rmgui__draw_fill_clip(dst, clip, right - 1, (int64_t)rect.y + 1,
                                    right, bottom - 1, color);
    }
}

static const rmgui_fb_t *source(const rmgui_draw_stream_t *stream, uint32_t id,
                               rmgui_fb_t *view)
{
    const rmgui_draw_resource_t *resource = &stream->resources[id];
    if (resource->kind == RMGUI_RESOURCE_PINNED_RGBA ||
        resource->kind == RMGUI_RESOURCE_CAPTURE_RGBA)
        return resource->borrowed;
    *view = (rmgui_fb_t){resource->width, resource->height,
                        stream->payload + resource->offset};
    return view;
}

int rmgui__target_clip_replay(const rmgui_draw_stream_t *stream,
                               const rmgui_draw_command_t *command,
                               rmgui_fb_t *dst)
{
    rmgui_target_basic_args_t basic;
    memcpy(&basic, command->data, sizeof basic);
    rmgui_rect_t rect = command->rect, clip = command->clip;
    switch ((rmgui_target_op_t)command->op) {
    case RMGUI_CMD_REPLACE:
        replace(dst, rect, clip, basic.color);
        break;
    case RMGUI_CMD_RECT:
        rmgui__draw_fill_clip(dst, clip, rect.x, rect.y,
                                (int64_t)rect.x + rect.w,
                                (int64_t)rect.y + rect.h, basic.color);
        break;
    case RMGUI_CMD_PIXEL:
        rmgui__draw_fill_clip(dst, clip, rect.x, rect.y,
                                (int64_t)rect.x + 1, (int64_t)rect.y + 1,
                                basic.color);
        break;
    case RMGUI_CMD_HLINE:
        rmgui__draw_fill_clip(dst, clip, rect.x, rect.y,
                                (int64_t)rect.x + rect.w,
                                (int64_t)rect.y + 1, basic.color);
        break;
    case RMGUI_CMD_VLINE:
        rmgui__draw_fill_clip(dst, clip, rect.x, rect.y,
                                (int64_t)rect.x + 1,
                                (int64_t)rect.y + rect.w, basic.color);
        break;
    case RMGUI_CMD_OUTLINE:
        outline(dst, rect, clip, basic.color);
        break;
    case RMGUI_CMD_ROUNDED:
        rmgui__draw_rounded_clip(dst, clip, rect, basic.values[0], basic.color);
        break;
    case RMGUI_CMD_LINE:
        rmgui__draw_line_clip(dst, clip, rect.x, rect.y, rect.w, rect.h,
                                basic.color);
        break;
    case RMGUI_CMD_VGRAD: {
        rmgui_target_array_args_t array;
        memcpy(&array, command->data, sizeof array);
        const rmgui_draw_vgrad_stop_t *stops = (const void *)(stream->payload +
                                                             array.offset);
        rmgui__draw_vgrad_clip(dst, clip, rect, stops, array.count);
        break;
    }
    case RMGUI_CMD_BLIT:
    case RMGUI_CMD_BLIT_SCALED:
    case RMGUI_CMD_BLIT_STRETCH: {
        rmgui_fb_t view;
        const rmgui_fb_t *src = source(stream, command->resource, &view);
        if (command->op == RMGUI_CMD_BLIT) {
            rmgui__fb_blit_clip(dst, src, rect.x, rect.y, clip);
        } else if (command->op == RMGUI_CMD_BLIT_SCALED) {
            rmgui_target_blit_args_t blit;
            int scale;
            memcpy(&blit, command->data, sizeof blit);
            memcpy(&scale, &blit.extra, sizeof scale);
            rmgui__fb_blit_scaled_clip(dst, src, rect.x, rect.y, scale, clip);
        } else {
            rmgui__fb_blit_stretch_clip(dst, src, rect, clip);
        }
        break;
    }
    default:
        return 0;
    }
    return 1;
}
