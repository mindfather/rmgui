#include "native_image.h"
#include <string.h>

static int payload(const rmgui_draw_stream_t *s, size_t offset, void *out, size_t size)
{
    if (offset>s->payload_bytes || size>s->payload_bytes-offset) return 0;
    memcpy(out,s->payload+offset,size); return 1;
}

static void color(float out[4], rmgui_color_t c)
{
    out[0]=c.r/255.0f; out[1]=c.g/255.0f;
    out[2]=c.b/255.0f; out[3]=c.a/255.0f;
}

static void borders(int extent, int near, int far, int scale, float *a, float *b)
{
    int64_t n=((int64_t)near*scale+50)/100;
    int64_t f=((int64_t)far*scale+50)/100;
    if (n+f>extent) { n=(int64_t)((uint64_t)extent*(uint64_t)n/(uint64_t)(n+f)); f=extent-n; }
    *a=(float)n; *b=(float)f;
}

rmgui_replay_result_t rmgui__native_sprites_parameters(rmgui__native_context_t *c,
    const rmgui_target_blit_args_t *a, float p[RMGUI_NATIVE_IMAGE_ROWS][4])
{
    unsigned op=c->command->op;
    int shaded=op==RMGUI_CMD_NINE_SHADE || op==RMGUI_CMD_TILE_SHADE;
    int tiled=op==RMGUI_CMD_TILE || op==RMGUI_CMD_TILE_SHADE;
    rmgui_target_shade_args_t shade={0};
    rmgui_target_nine_args_t nine={0};
    rmgui_target_tile_args_t tile={0};
    if (shaded) {
        if (!payload(c->stream,a->extra,&shade,sizeof shade)) return RMGUI_REPLAY_INVALID;
        nine=(rmgui_target_nine_args_t){shade.patch,shade.scale};
        tile=(rmgui_target_tile_args_t){shade.origin_x,shade.origin_y,shade.scale};
        color(p[7],shade.low); color(p[8],shade.middle); color(p[9],shade.high);
        p[6][3]=(float)shade.stops;
    } else if (tiled) {
        if (!payload(c->stream,a->extra,&tile,sizeof tile)) return RMGUI_REPLAY_INVALID;
    } else if (!payload(c->stream,a->extra,&nine,sizeof nine)) return RMGUI_REPLAY_INVALID;
    int scale=tiled ? tile.scale : nine.scale;
    if (scale<1 || scale>400) return RMGUI_REPLAY_REFUSED;
    p[0][0]=tiled ? 4.0f : 3.0f;
    p[6][0]=(float)scale;
    if (tiled) {
        p[5][0]=(float)tile.origin_x; p[5][1]=(float)tile.origin_y;
        int64_t x=((int64_t)a->src.w*scale+50)/100;
        int64_t y=((int64_t)a->src.h*scale+50)/100;
        p[5][2]=(float)(x>0 ? x : 1); p[5][3]=(float)(y>0 ? y : 1);
    } else {
        rmgui_nine_insets_t in=nine.patch.insets;
        if (in.left<0 || in.right<0 || in.top<0 || in.bottom<0 ||
            (int64_t)in.left+in.right>a->src.w || (int64_t)in.top+in.bottom>a->src.h)
            return RMGUI_REPLAY_REFUSED;
        p[3][0]=(float)in.left; p[3][1]=(float)in.top;
        p[3][2]=(float)in.right; p[3][3]=(float)in.bottom;
        borders(c->command->rect.w,in.left,in.right,scale,&p[4][0],&p[4][2]);
        borders(c->command->rect.h,in.top,in.bottom,scale,&p[4][1],&p[4][3]);
        p[6][1]=(float)((nine.patch.tile_edges ? 1 : 0)+(nine.patch.tile_center ? 2 : 0));
        p[6][2]=nine.patch.skip_center ? 1.0f : 0.0f;
    }
    return RMGUI_REPLAY_OK;
}
