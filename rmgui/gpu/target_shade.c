#include "target_shade.h"
#include "../core/image_fill_internal.h"

#include <string.h>

static int invalid(rmgui_target_t *t)
{
    if (t != NULL && t->kind == RMGUI_TARGET_RECORD &&
        t->destination.record != NULL) {
        rmgui_draw_stream_t *s = t->destination.record;
        if (s->status == RMGUI_TARGET_OK) {
            s->status = s->phase == 0 ? RMGUI_TARGET_INVALID : RMGUI_TARGET_STATE;
            s->operation = "shade arguments";
        }
    }
    return -1;
}

static int shade_call(rmgui_fb_t *dst, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t rect, const rmgui_fb_t *sheet,
    rmgui_rect_t src, const rmgui_target_shade_args_t *p)
{
    if (dst == NULL || p == NULL || (p->stops != 2 && p->stops != 3))
        return -1;
    rmgui_target_t t = rmgui_target_cpu(dst);
    if (op == RMGUI_CMD_NINE_SHADE) {
        if (p->stops == 2)
            return rmgui__draw_nine_patch_ramp_to(&t, clip, rect, sheet, src,
                &p->patch, p->scale, p->low, p->high);
        return rmgui__draw_nine_patch_bevel_to(&t, clip, rect, sheet, src,
            &p->patch, p->scale, p->low, p->middle, p->high);
    }
    if (op == RMGUI_CMD_TILE_SHADE) {
        if (p->stops == 2)
            return rmgui__draw_tile_ramp_to(&t, clip, rect, sheet, src,
                p->origin_x, p->origin_y, p->scale, p->low, p->high);
        return rmgui__draw_tile_bevel_to(&t, clip, rect, sheet, src,
            p->origin_x, p->origin_y, p->scale, p->low, p->middle, p->high);
    }
    return -1;
}

int rmgui__target_shade_record(rmgui_target_t *t, rmgui_target_op_t op,
    rmgui_rect_t clip, rmgui_rect_t dst, const rmgui_fb_t *sheet,
    rmgui_rect_t src, const rmgui_target_shade_args_t *p)
{
    rmgui_fb_t empty = {0};
    if (t == NULL || t->kind != RMGUI_TARGET_RECORD ||
        shade_call(&empty, op, clip, dst, sheet, src, p) != 0)
        return invalid(t);
    size_t offset = rmgui_target_payload(t, p, sizeof *p,
        _Alignof(rmgui_target_shade_args_t));
    if (offset == SIZE_MAX)
        return -1;
    uint32_t id = rmgui_target_source(t, sheet, 0);
    if (id == UINT32_MAX)
        return -1;
    rmgui_draw_command_t *c = rmgui_target_command(t, op);
    if (c == NULL)
        return -1;
    rmgui_target_blit_args_t a = {0};
    a.src = src;
    a.extra = (uint32_t)offset;
    c->rect = dst;
    c->clip = clip;
    c->resource = id;
    memcpy(c->data, &a, sizeof a);
    return 0;
}

static int span(const rmgui_draw_stream_t *s, size_t offset, size_t bytes)
{
    return s->payload != NULL && offset <= s->payload_bytes &&
        bytes <= s->payload_bytes - offset;
}

static const rmgui_fb_t *load(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_target_blit_args_t *a,
    rmgui_target_shade_args_t *p, rmgui_fb_t *view)
{
    if (s == NULL || c == NULL || c->flags != 0 ||
        (c->op != RMGUI_CMD_NINE_SHADE && c->op != RMGUI_CMD_TILE_SHADE) ||
        s->resources == NULL || c->resource >= s->resource_count)
        return NULL;
    memcpy(a, c->data, sizeof *a);
    if (!span(s, a->extra, sizeof *p) ||
        ((uintptr_t)(s->payload + a->extra) &
         (_Alignof(rmgui_target_shade_args_t) - 1)) != 0)
        return NULL;
    memcpy(p, s->payload + a->extra, sizeof *p);
    if (p->stops != 2 && p->stops != 3)
        return NULL;
    const rmgui_draw_resource_t *r = &s->resources[c->resource];
    if (r->kind == RMGUI_RESOURCE_PINNED_RGBA ||
        r->kind == RMGUI_RESOURCE_CAPTURE_RGBA)
        return r->borrowed;
    if (r->kind != RMGUI_RESOURCE_SNAPSHOT_RGBA ||
        !span(s, r->offset, r->bytes))
        return NULL;
    *view = (rmgui_fb_t){r->width, r->height, s->payload + r->offset};
    return view;
}

int rmgui__target_shade_valid(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    rmgui_target_blit_args_t a;
    rmgui_target_shade_args_t p;
    rmgui_fb_t empty = {0}, view;
    const rmgui_fb_t *sheet = load(s, c, &a, &p, &view);
    return sheet != NULL && shade_call(&empty, (rmgui_target_op_t)c->op,
        c->clip, c->rect, sheet, a.src, &p) == 0;
}

int rmgui__target_shade_replay(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_fb_t *dst)
{
    rmgui_target_blit_args_t a;
    rmgui_target_shade_args_t p;
    rmgui_fb_t view;
    const rmgui_fb_t *sheet = load(s, c, &a, &p, &view);
    if (sheet == NULL)
        return -1;
    return shade_call(dst, (rmgui_target_op_t)c->op,
        c->clip, c->rect, sheet, a.src, &p);
}
