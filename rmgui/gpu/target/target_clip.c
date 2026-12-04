#include "target_clip.h"
#include "draw_internal.h"
#include "draw_math.h"
#include "fb_internal.h"
#include "target_hsv.h"

#include <math.h>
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

static void draw_hsv_plane(rmgui_fb_t *dst,rmgui_rect_t rect,rmgui_rect_t clip,
    unsigned hue)
{
    if (!dst || !dst->pixels) return;
    int x0,x1,y0,y1;
    if (!rmgui__clip_span(rect.x,(int64_t)rect.x+rect.w,clip.x,clip.w,dst->width,&x0,&x1) ||
        !rmgui__clip_span(rect.y,(int64_t)rect.y+rect.h,clip.y,clip.h,dst->height,&y0,&y1))
        return;
    unsigned sector=hue/600,rise=rmgui__hsv_rise(hue,sector);
    unsigned extent=(unsigned)rect.w-1;
    uint64_t start=(uint64_t)((int64_t)x0-rect.x)*1000+extent/2;
    for (int y=y0;y<y1;++y) {
        unsigned value=1000-(unsigned)(((uint64_t)((int64_t)y-rect.y)*1000+extent/2)/extent);
        unsigned char *pixel=dst->pixels+4*((size_t)y*(size_t)dst->width+(size_t)x0);
        uint64_t pos=start;
        for (int x=x0;x<x1;++x,pixel+=4,pos+=1000) {
            rmgui_color_t color=rmgui__hsv_color(sector,rise,(unsigned)(pos/extent),value,255);
            memcpy(pixel,&color,4);
        }
    }
}

void rmgui__draw_hsv_plane_to(rmgui_target_t *t,rmgui_rect_t rect,
    rmgui_rect_t clip,unsigned hue)
{
    if (t == NULL) return;
    if (t->kind == RMGUI_TARGET_CPU) {
        draw_hsv_plane(t->destination.cpu,rect,clip,hue);
        return;
    }
    int x0,x1,y0,y1;
    if (!rmgui__clip_span(rect.x,(int64_t)rect.x+rect.w,clip.x,clip.w,t->width,&x0,&x1) ||
        !rmgui__clip_span(rect.y,(int64_t)rect.y+rect.h,clip.y,clip.h,t->height,&y0,&y1))
        return;
    rmgui_draw_command_t *cmd=rmgui_target_command(t,RMGUI_CMD_RECT);
    if (cmd != NULL) {
        const rmgui_target_basic_args_t args={.values={(int)hue}};
        cmd->rect=rect;
        cmd->clip=(rmgui_rect_t){x0,y0,x1-x0,y1-y0};
        cmd->flags=RMGUI__RECT_HSV;
        memcpy(cmd->data,&args,sizeof args);
    }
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

/* ON: the native display-AA rounded contract with an exact gradient. Each
 * corner arc is centred r + 1/2 px inside its corner; a pixel whose centre
 * lies past an arc centre on both axes covers clamp(1/2 - (|d| - r)), every
 * other pixel is whole. The radius clamps to half the shorter edge, as on
 * native; OFF keeps the legacy integer clamp and rows. */
void rmgui__target_rounded_clip(rmgui_fb_t *dst, rmgui_rect_t clip,
    rmgui_rect_t rect, int radius, rmgui_color_t color, unsigned antialias)
{
    double r = radius < 0 ? 0 : radius, limit = (rect.w < rect.h ? rect.w : rect.h) / 2.0;
    if (r > limit)
        r = limit;
    if (antialias != RMGUI_ANTIALIAS_ON || r <= 0) {
        rmgui__draw_rounded_clip(dst, clip, rect, radius, color);
        return;
    }
    int left, right, top, bottom;
    if (color.a == 0 ||
        !rmgui__clip_span(rect.x, (int64_t)rect.x + rect.w, clip.x, clip.w,
                          dst->width, &left, &right) ||
        !rmgui__clip_span(rect.y, (int64_t)rect.y + rect.h, clip.y, clip.h,
                          dst->height, &top, &bottom))
        return;
    int64_t band = (int64_t)ceil(r), x0 = rect.x, y0 = rect.y;
    int64_t x1 = x0 + rect.w, y1 = y0 + rect.h;
    double cx = x0 + rect.w / 2.0, cy = y0 + rect.h / 2.0;
    for (int y = top; y < bottom; ++y) {
        double py = y + 0.5, dy = py < cy ? y0 + r + 0.5 - py : py - (y1 - r - 0.5);
        if (dy <= 0) {
            rmgui__draw_fill_clip(dst, clip, left, y, right, (int64_t)y + 1, color);
            continue;
        }
        /* Columns [x0 + band, x1 - band) lie between the arc centres. */
        rmgui__draw_fill_clip(dst, clip, x0 + band, y, x1 - band, (int64_t)y + 1, color);
        uint8_t *row = dst->pixels + (size_t)y * (size_t)dst->width * 4;
        for (int x = left; x < right; ++x) {
            if (x >= x0 + band && x < x1 - band) {
                x = (int)(x1 - band < right ? x1 - band : right) - 1;
                continue;
            }
            double px = x + 0.5, dx = px < cx ? x0 + r + 0.5 - px : px - (x1 - r - 0.5);
            double coverage = dx <= 0 ? 1 : 0.5 - (sqrt(dx * dx + dy * dy) - r);
            if (coverage <= 0)
                continue;
            unsigned alpha = coverage >= 1 ? color.a : (unsigned)(color.a * coverage + 0.5);
            if (alpha)
                blend_over(row + (size_t)x * 4, color.r, color.g, color.b, (uint8_t)alpha);
        }
    }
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
        if (command->flags==RMGUI__RECT_HSV) {
            draw_hsv_plane(dst,rect,clip,(unsigned)basic.values[0]);
            break;
        }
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
        rmgui__target_rounded_clip(dst, clip, rect, basic.values[0], basic.color,
                                   command->flags);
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
