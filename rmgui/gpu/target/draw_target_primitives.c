#include "draw_target.h"
#include "target_clip.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static int cpu(const rmgui_target_t *t)
{
    return t != NULL && t->kind == RMGUI_TARGET_CPU;
}

static rmgui_draw_command_t *basic(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t rect, rmgui_color_t color, int value)
{
    rmgui_draw_command_t *c = rmgui_target_command(t, op);
    if (c != NULL) {
        rmgui_target_basic_args_t a = {0};
        a.color = color;
        a.values[0] = value;
        c->rect = rect;
        memcpy(c->data, &a, sizeof a);
    }
    return c;
}

#define RECT_TARGET(name, op) \
void name##_to(rmgui_target_t *t, rmgui_rect_t rect, rmgui_color_t color) \
{ \
    if (cpu(t)) { name(t->destination.cpu, rect, color); return; } \
    if (t != NULL) (void)basic(t, op, rect, color, 0); \
}
RECT_TARGET(rmgui_fb_fill_rect, RMGUI_CMD_REPLACE)
RECT_TARGET(rmgui_draw_fill_rect, RMGUI_CMD_RECT)
RECT_TARGET(rmgui_draw_rect, RMGUI_CMD_OUTLINE)
#undef RECT_TARGET

void rmgui_fb_clear_to(rmgui_target_t *t, rmgui_color_t color)
{
    if (cpu(t)) { rmgui_fb_clear(t->destination.cpu, color); return; }
    if (t != NULL)
        (void)basic(t, RMGUI_CMD_REPLACE,
                    (rmgui_rect_t){0, 0, t->width, t->height}, color, 0);
}

void rmgui_draw_pixel_to(rmgui_target_t *t, int x, int y, rmgui_color_t color)
{
    if (cpu(t)) { rmgui_draw_pixel(t->destination.cpu, x, y, color); return; }
    if (t != NULL)
        (void)basic(t, RMGUI_CMD_PIXEL, (rmgui_rect_t){x,y,1,1}, color, 0);
}

#define RUN_TARGET(name, op) \
void name##_to(rmgui_target_t *t, int x, int y, int n, rmgui_color_t color) \
{ \
    if (cpu(t)) { name(t->destination.cpu, x, y, n, color); return; } \
    if (t != NULL) (void)basic(t, op, (rmgui_rect_t){x,y,n,0}, color, 0); \
}
RUN_TARGET(rmgui_draw_hline, RMGUI_CMD_HLINE)
RUN_TARGET(rmgui_draw_vline, RMGUI_CMD_VLINE)
#undef RUN_TARGET

void rmgui_draw_fill_rounded_to(rmgui_target_t *t, rmgui_rect_t rect,
                               int radius, rmgui_color_t color)
{
    if (cpu(t)) {
        rmgui_fb_t *fb = t->destination.cpu;
        if (fb != NULL)
            rmgui__target_rounded_clip(fb, (rmgui_rect_t){0, 0, fb->width, fb->height},
                                       rect, radius, color, t->antialias);
        return;
    }
    rmgui_draw_command_t *c = t != NULL ? basic(t, RMGUI_CMD_ROUNDED, rect, color, radius) : NULL;
    if (c != NULL)
        c->flags = t->antialias == RMGUI_ANTIALIAS_ON ? RMGUI_ANTIALIAS_ON : RMGUI_ANTIALIAS_OFF;
}

/* A one-pixel butt-capped AA line between pixel centres, each end extended
 * half a pixel so the endpoint pixels stay covered; a point is one pixel. */
static int aa_line(rmgui_target_t *t, int x0, int y0, int x1, int y1,
                   rmgui_color_t color)
{
    enum { LIMIT = 32766 };
    if (x0 < -LIMIT || x0 > LIMIT || y0 < -LIMIT || y0 > LIMIT ||
        x1 < -LIMIT || x1 > LIMIT || y1 < -LIMIT || y1 > LIMIT)
        return 0;
    double dx = (double)x1 - x0, dy = (double)y1 - y0, length = sqrt(dx * dx + dy * dy);
    double ux = length > 0 ? dx / length : 1, uy = length > 0 ? dy / length : 0;
    rmgui_draw_point_t from = {(int32_t)floor((x0 + 0.5 - 0.5 * ux) * 65536.0 + 0.5),
                               (int32_t)floor((y0 + 0.5 - 0.5 * uy) * 65536.0 + 0.5)};
    rmgui_draw_point_t to = {(int32_t)floor((x1 + 0.5 + 0.5 * ux) * 65536.0 + 0.5),
                             (int32_t)floor((y1 + 0.5 + 0.5 * uy) * 65536.0 + 0.5)};
    rmgui_draw_aa_line_to(t, (rmgui_rect_t){0, 0, t->width, t->height}, from, to,
                          65536, RMGUI_DRAW_CAP_BUTT, color, RMGUI_DRAW_MODE_OVER);
    return 1;
}

void rmgui_draw_line_to(rmgui_target_t *t, int x0, int y0, int x1, int y1,
                        rmgui_color_t color)
{
    if (t != NULL && t->antialias == RMGUI_ANTIALIAS_ON &&
        aa_line(t, x0, y0, x1, y1, color))
        return;
    if (cpu(t)) { rmgui_draw_line(t->destination.cpu,x0,y0,x1,y1,color); return; }
    if (t != NULL) (void)basic(t, RMGUI_CMD_LINE,(rmgui_rect_t){x0,y0,x1,y1},color,0);
}

void rmgui_draw_vgrad_to(rmgui_target_t *t, rmgui_rect_t rect,
    const rmgui_draw_vgrad_stop_t *stops, int count)
{
    if (cpu(t)) { rmgui_draw_vgrad(t->destination.cpu,rect,stops,count); return; }
    if (t == NULL || stops == NULL || count <= 0) return;
    size_t offset = rmgui_target_payload(t, stops, (size_t)count * sizeof *stops,
                                        _Alignof(rmgui_draw_vgrad_stop_t));
    if (offset == SIZE_MAX) return;
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_VGRAD);
    if (c != NULL) {
        rmgui_target_array_args_t a = {(uint32_t)offset,count,{0,0,0,0}};
        c->rect = rect;
        memcpy(c->data,&a,sizeof a);
    }
}

static int clamp_int(int64_t n)
{
    return n < INT_MIN ? INT_MIN : n > INT_MAX ? INT_MAX : (int)n;
}

static void bevel(rmgui_target_t *t, rmgui_rect_t r,
                   rmgui_color_t light, rmgui_color_t dark)
{
    if (r.w <= 0 || r.h <= 0) return;
    light.a = dark.a = 255;
    rmgui_draw_hline_to(t,r.x,r.y,r.w,light);
    if (r.h > 1)
        rmgui_draw_hline_to(t,r.x,clamp_int((int64_t)r.y+r.h-1),r.w,dark);
    if (r.h > 2) {
        rmgui_draw_vline_to(t,r.x,clamp_int((int64_t)r.y+1),r.h-2,light);
        if (r.w > 1)
            rmgui_draw_vline_to(t,clamp_int((int64_t)r.x+r.w-1),
                                clamp_int((int64_t)r.y+1),r.h-2,dark);
    }
}

void rmgui_draw_bevel_raised_to(rmgui_target_t *t,rmgui_rect_t r,
    rmgui_color_t light,rmgui_color_t dark)
{
    if (cpu(t)) { rmgui_draw_bevel_raised(t->destination.cpu,r,light,dark); return; }
    bevel(t,r,light,dark);
}
void rmgui_draw_bevel_recessed_to(rmgui_target_t *t,rmgui_rect_t r,
    rmgui_color_t light,rmgui_color_t dark)
{
    if (cpu(t)) { rmgui_draw_bevel_recessed(t->destination.cpu,r,light,dark); return; }
    bevel(t,r,dark,light);
}

static void aa(rmgui_target_t *t,rmgui_target_op_t op,rmgui_rect_t clip,
    rmgui_draw_point_t from,rmgui_draw_point_t to,int32_t width,
    rmgui_color_t color,rmgui_draw_mode_t mode,rmgui_draw_cap_t cap)
{
    rmgui_draw_command_t *c = rmgui_target_command(t,op);
    if (c != NULL) {
        rmgui_target_aa_args_t a = {from,to,width,color};
        c->clip=clip;
        c->flags=(uint16_t)((unsigned)mode | ((unsigned)cap << 1));
        memcpy(c->data,&a,sizeof a);
    }
}
void rmgui_draw_aa_disc_to(rmgui_target_t *t,rmgui_rect_t clip,
    rmgui_draw_point_t p,int32_t radius,rmgui_color_t color,rmgui_draw_mode_t mode)
{
    if (cpu(t)) { rmgui_draw_aa_disc(t->destination.cpu,clip,p,radius,color,mode); return; }
    if (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) return;
    aa(t,RMGUI_CMD_AA_DISC,clip,p,(rmgui_draw_point_t){0,0},radius,color,mode,0);
}
void rmgui_draw_aa_ring_to(rmgui_target_t *t,rmgui_rect_t clip,
    rmgui_draw_point_t p,int32_t outer,int32_t inner,
    rmgui_color_t color,rmgui_draw_mode_t mode)
{
    if (cpu(t)) { rmgui_draw_aa_ring(t->destination.cpu,clip,p,outer,inner,color,mode); return; }
    if (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) return;
    aa(t,RMGUI_CMD_AA_RING,clip,p,(rmgui_draw_point_t){inner,0},outer,color,mode,0);
}
void rmgui_draw_aa_line_to(rmgui_target_t *t,rmgui_rect_t clip,
    rmgui_draw_point_t from,rmgui_draw_point_t to,int32_t width,
    rmgui_draw_cap_t cap,rmgui_color_t color,rmgui_draw_mode_t mode)
{
    if (cpu(t)) { rmgui_draw_aa_line(t->destination.cpu,clip,from,to,width,cap,color,mode); return; }
    if ((mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) ||
        (cap != RMGUI_DRAW_CAP_BUTT && cap != RMGUI_DRAW_CAP_ROUND)) return;
    aa(t,RMGUI_CMD_AA_LINE,clip,from,to,width,color,mode,cap);
}
void rmgui_draw_aa_polygon_to(rmgui_target_t *t,rmgui_rect_t clip,
    const rmgui_draw_point_t *points,int count,rmgui_color_t color,rmgui_draw_mode_t mode)
{
    if (cpu(t)) { rmgui_draw_aa_polygon(t->destination.cpu,clip,points,count,color,mode); return; }
    if (points == NULL || count < 3 ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD)) return;
    if ((size_t)count > SIZE_MAX / sizeof *points) {
        if (t != NULL && t->kind == RMGUI_TARGET_RECORD &&
            t->destination.record->status == RMGUI_TARGET_OK) {
            t->destination.record->status = RMGUI_TARGET_CAPACITY;
            t->destination.record->operation = "polygon payload capacity";
        }
        return;
    }
    size_t offset=rmgui_target_payload(t,points,(size_t)count*sizeof *points,_Alignof(rmgui_draw_point_t));
    if (offset == SIZE_MAX) return;
    rmgui_draw_command_t *c=rmgui_target_command(t,RMGUI_CMD_AA_POLYGON);
    if (c != NULL) {
        rmgui_target_array_args_t a={(uint32_t)offset,count,color};
        c->clip=clip;
        c->flags=(uint16_t)mode;
        memcpy(c->data,&a,sizeof a);
    }
}

static void blit(rmgui_target_t *t,rmgui_target_op_t op,const rmgui_fb_t *src,
    rmgui_rect_t source,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_color_t tint,uint32_t extra)
{
    if (t == NULL || src == NULL) return;
    uint32_t id=rmgui_target_source(t,src,0);
    if (id == UINT32_MAX) return;
    rmgui_draw_command_t *c=rmgui_target_command(t,op);
    if (c != NULL) {
        rmgui_target_blit_args_t a={source,tint,extra};
        c->resource=id;
        c->rect=rect;
        if (op!=RMGUI_CMD_BLIT && op!=RMGUI_CMD_BLIT_SCALED &&
            op!=RMGUI_CMD_BLIT_STRETCH)
            c->clip=clip;
        memcpy(c->data,&a,sizeof a);
    }
}
void rmgui_fb_blit_to(rmgui_target_t *t,const rmgui_fb_t *src,int x,int y)
{
    if (cpu(t)) { rmgui_fb_blit(t->destination.cpu,src,x,y); return; }
    blit(t,RMGUI_CMD_BLIT,src,(rmgui_rect_t){0,0,0,0},(rmgui_rect_t){x,y,0,0},(rmgui_rect_t){0,0,0,0},(rmgui_color_t){0,0,0,0},0);
}
void rmgui_fb_blit_scaled_to(rmgui_target_t *t,const rmgui_fb_t *src,int x,int y,int k)
{
    if (cpu(t)) { rmgui_fb_blit_scaled(t->destination.cpu,src,x,y,k); return; }
    blit(t,RMGUI_CMD_BLIT_SCALED,src,(rmgui_rect_t){0,0,0,0},(rmgui_rect_t){x,y,0,0},(rmgui_rect_t){0,0,0,0},(rmgui_color_t){0,0,0,0},(uint32_t)k);
}
void rmgui_fb_blit_stretch_to(rmgui_target_t *t,const rmgui_fb_t *src,rmgui_rect_t rect)
{
    if (cpu(t)) { rmgui_fb_blit_stretch(t->destination.cpu,src,rect); return; }
    blit(t,RMGUI_CMD_BLIT_STRETCH,src,(rmgui_rect_t){0,0,0,0},rect,(rmgui_rect_t){0,0,0,0},(rmgui_color_t){0,0,0,0},0);
}
void rmgui_fb_blit_filtered_to(rmgui_target_t *t,const rmgui_fb_t *src,
    rmgui_rect_t source,rmgui_rect_t rect,rmgui_rect_t clip)
{
    if (cpu(t)) { rmgui_fb_blit_filtered(t->destination.cpu,src,source,rect,clip); return; }
    blit(t,RMGUI_CMD_BLIT_FILTERED,src,source,rect,clip,(rmgui_color_t){0,0,0,0},0);
}
void rmgui_fb_blit_masked_to(rmgui_target_t *t,const rmgui_fb_t *src,
    rmgui_rect_t source,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_rect_t mask,
    int radius,rmgui_color_t tint)
{
    if (cpu(t)) { rmgui_fb_blit_masked(t->destination.cpu,src,source,rect,clip,mask,radius,tint); return; }
    rmgui_target_mask_args_t a={mask,radius};
    size_t offset=rmgui_target_payload(t,&a,sizeof a,_Alignof(rmgui_target_mask_args_t));
    if (offset != SIZE_MAX)
        blit(t,RMGUI_CMD_BLIT_MASKED,src,source,rect,clip,tint,(uint32_t)offset);
}
void rmgui_fb_blit_shaped_to(rmgui_target_t *t,const rmgui_fb_t *src,
    rmgui_rect_t source,rmgui_rect_t rect,rmgui_rect_t clip,const rmgui_mask_t *shape,rmgui_color_t tint)
{
    if (cpu(t)) { rmgui_fb_blit_shaped(t->destination.cpu,src,source,rect,clip,shape,tint); return; }
    if (shape == NULL) return;
    uint32_t id=rmgui_target_mask(t,shape);
    if (id != UINT32_MAX) blit(t,RMGUI_CMD_BLIT_SHAPED,src,source,rect,clip,tint,id);
}
int rmgui_draw_nine_patch_to(rmgui_target_t *t,rmgui_rect_t clip,rmgui_rect_t dst,
    const rmgui_fb_t *sheet,rmgui_rect_t src,const rmgui_nine_patch_t *patch,int scale,rmgui_color_t tint)
{
    if (cpu(t)) return rmgui_draw_nine_patch(t->destination.cpu,clip,dst,sheet,src,patch,scale,tint);
    rmgui_fb_t empty={0};
    if (t == NULL || rmgui_draw_nine_patch(&empty,clip,dst,sheet,src,patch,scale,tint)!=0) return -1;
    rmgui_target_nine_args_t a={*patch,scale};
    size_t offset=rmgui_target_payload(t,&a,sizeof a,_Alignof(rmgui_target_nine_args_t));
    if (offset == SIZE_MAX) return -1;
    blit(t,RMGUI_CMD_NINE,sheet,src,dst,clip,tint,(uint32_t)offset);
    return t->destination.record->status==RMGUI_TARGET_OK ? 0 : -1;
}
int rmgui_draw_tile_to(rmgui_target_t *t,rmgui_rect_t clip,rmgui_rect_t dst,
    const rmgui_fb_t *sheet,rmgui_rect_t src,int x,int y,int scale,rmgui_color_t tint)
{
    if (cpu(t)) return rmgui_draw_tile(t->destination.cpu,clip,dst,sheet,src,x,y,scale,tint);
    rmgui_fb_t empty={0};
    if (t == NULL || rmgui_draw_tile(&empty,clip,dst,sheet,src,x,y,scale,tint)!=0) return -1;
    rmgui_target_tile_args_t a={x,y,scale};
    size_t offset=rmgui_target_payload(t,&a,sizeof a,_Alignof(rmgui_target_tile_args_t));
    if (offset == SIZE_MAX) return -1;
    blit(t,RMGUI_CMD_TILE,sheet,src,dst,clip,tint,(uint32_t)offset);
    return t->destination.record->status==RMGUI_TARGET_OK ? 0 : -1;
}
