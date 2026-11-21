#include "tooltip.h"
#include <limits.h>
#include "paint_internal.h"
#include "ui_internal.h"

int rmgui_tooltip_group_init(rmgui_tooltip_group_t *g, uint32_t delay,
    uint32_t hide, uint32_t warm)
{
    if (!g) return -1;
    *g = (rmgui_tooltip_group_t){.delay_ms=delay, .hide_ms=hide, .warm_ms=warm};
    return 0;
}
static void close_tip(rmgui_tooltip_group_t *g)
{
    if (g->visible) g->warm_remaining_ms = g->warm_ms;
    g->active = NULL;
    g->visible = g->hiding = 0;
    g->remaining_ms = 0;
}
int rmgui_tooltip_input(rmgui_tooltip_group_t *g, rmgui_tooltip_t *s,
    rmgui_rect_t anchor, const rmgui_input_t *in)
{
    int before, after, changed = 0;
    uint8_t pointer, focus;
    if (!g || !s || !in || anchor.w <= 0 || anchor.h <= 0) return -1;
    before = s->pointer || s->focus;
    pointer = s->pointer; focus = s->focus;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        s->pointer = (uint8_t)rmgui__paint_contains(anchor, in->u.pointer.x, in->u.pointer.y);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE: s->pointer = 0; break;
    case RMGUI_INPUT_KIND_FOCUS_IN: s->focus = 1; break;
    case RMGUI_INPUT_KIND_FOCUS_OUT: s->focus = 0; break;
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_AUX_PRESS:
    case RMGUI_INPUT_KIND_TOUCH_DOWN:
    case RMGUI_INPUT_KIND_WHEEL:
        if (g->active) { g->active->blocked = 1; close_tip(g); return 1; }
        return 0;
    case RMGUI_INPUT_KIND_KEY:
        if (in->u.key.key == RMGUI_INPUT_KEY_ESCAPE && g->active) {
            g->active->blocked = 1; close_tip(g); return 1;
        }
        return 0;
    default: return 0;
    }
    after = s->pointer || s->focus;
    changed = pointer != s->pointer || focus != s->focus;
    if (!after && s->blocked) { s->blocked = 0; changed = 1; }
    if (after && !s->blocked) {
        if (g->active != s && !before) {
            close_tip(g);
            g->active = s;
            g->remaining_ms = g->warm_remaining_ms ? 0 : g->delay_ms;
            g->visible = g->remaining_ms == 0;
            changed = 1;
        } else if (g->active == s && g->hiding) {
            g->hiding = 0; g->remaining_ms = 0; changed = 1;
        }
    } else if (!after && g->active == s) {
        if (!g->visible || g->hide_ms == 0) { close_tip(g); changed = 1; }
        else if (!g->hiding) {
            g->hiding = 1; g->remaining_ms = g->hide_ms; changed = 1;
        }
    }
    return changed;
}
static uint32_t subtract_ms(uint32_t timer, uint32_t dt)
{ return timer > dt ? timer - dt : 0; }
int rmgui_tooltip_step(rmgui_tooltip_group_t *g, uint32_t dt)
{
    int changed;
    if (!g) return -1;
    if (!dt) return 0;
    changed = g->warm_remaining_ms != 0 || (g->active && g->remaining_ms != 0);
    g->warm_remaining_ms = subtract_ms(g->warm_remaining_ms, dt);
    if (g->active && g->remaining_ms) {
        uint32_t remaining = g->remaining_ms;
        g->remaining_ms = subtract_ms(remaining, dt);
        if (!g->remaining_ms) {
            if (g->hiding) {
                close_tip(g);
                g->warm_remaining_ms = subtract_ms(g->warm_remaining_ms, dt - remaining);
            } else g->visible = 1;
        }
    }
    return changed;
}
int rmgui_tooltip_visible(const rmgui_tooltip_group_t *g, const rmgui_tooltip_t *s)
{ return g && s && g->active == s && g->visible; }
static int valid_rect(rmgui_rect_t r)
{
    return r.w > 0 && r.h > 0 && (int64_t)r.x+r.w <= INT_MAX &&
        (int64_t)r.y+r.h <= INT_MAX;
}
static int64_t clamp64(int64_t n, int64_t lo, int64_t hi)
{ return n < lo ? lo : n > hi ? hi : n; }
int rmgui_tooltip_place(rmgui_rect_t a, rmgui_rect_t b, rmgui_size_t size,
    rmgui_tooltip_side_t side, int gap, int arrow, int padding,
    rmgui_tooltip_placement_t *out)
{
    rmgui_tooltip_placement_t p = {0};
    int64_t room[4], x, y, w, h, need;
    int opposite;
    if (!out || !valid_rect(a) || !valid_rect(b) || size.w <= 0 || size.h <= 0 ||
        side < RMGUI_TOOLTIP_TOP || side > RMGUI_TOOLTIP_RIGHT || gap < 0 ||
        arrow < 0 || padding < 0) return -1;
    w = size.w < b.w ? size.w : b.w;
    h = size.h < b.h ? size.h : b.h;
    room[0]=(int64_t)a.y-b.y; room[1]=(int64_t)b.y+b.h-a.y-a.h;
    room[2]=(int64_t)a.x-b.x; room[3]=(int64_t)b.x+b.w-a.x-a.w;
    opposite = (int)side ^ 1;
    need = (side < RMGUI_TOOLTIP_LEFT ? h : w) + gap + arrow;
    if (room[side] < need && room[opposite] > room[side]) side=(rmgui_tooltip_side_t)opposite;
    x=(int64_t)a.x+((int64_t)a.w-w)/2;
    y=(int64_t)a.y+((int64_t)a.h-h)/2;
    if (side == RMGUI_TOOLTIP_TOP) y=(int64_t)a.y-gap-arrow-h;
    if (side == RMGUI_TOOLTIP_BOTTOM) y=(int64_t)a.y+a.h+gap+arrow;
    if (side == RMGUI_TOOLTIP_LEFT) x=(int64_t)a.x-gap-arrow-w;
    if (side == RMGUI_TOOLTIP_RIGHT) x=(int64_t)a.x+a.w+gap+arrow;
    x=clamp64(x,b.x,(int64_t)b.x+b.w-w);
    y=clamp64(y,b.y,(int64_t)b.y+b.h-h);
    p.rect=(rmgui_rect_t){(int)x,(int)y,(int)w,(int)h}; p.side=side;
    p.content=rmgui_paint_content_box(p.rect,(rmgui_paint_inset_t){padding,padding});
    if (arrow) {
        int64_t n=arrow, cross, space;
        if (side < RMGUI_TOOLTIP_LEFT) {
            if (n > w/2) n=w/2;
            space=side == RMGUI_TOOLTIP_TOP ? (int64_t)a.y-gap-y-h : y-((int64_t)a.y+a.h+gap);
            if (n > space) n=space;
            if (n > 0) {
                cross=clamp64((int64_t)a.x+a.w/2,x+n,x+w-n);
                p.arrow=(rmgui_rect_t){(int)(cross-n),side==RMGUI_TOOLTIP_TOP?(int)(y+h):(int)(y-n),(int)(2*n),(int)n};
            }
        } else {
            if (n > h/2) n=h/2;
            space=side == RMGUI_TOOLTIP_LEFT ? (int64_t)a.x-gap-x-w : x-((int64_t)a.x+a.w+gap);
            if (n > space) n=space;
            if (n > 0) {
                cross=clamp64((int64_t)a.y+a.h/2,y+n,y+h-n);
                p.arrow=(rmgui_rect_t){side==RMGUI_TOOLTIP_LEFT?(int)(x+w):(int)(x-n),(int)(cross-n),(int)n,(int)(2*n)};
            }
        }
        p.arrow=rmgui_rect_intersect(p.arrow,b);
    }
    *out=p; return 0;
}
static int paint_tooltip(rmgui_target_t *target,
    const rmgui_style_ext_resolved_t *ext, const rmgui_tooltip_placement_t *p,
    rmgui_rect_t clip, rmgui_tooltip_content_fn content, void *user)
{
    const rmgui_style_ext_resolved_property_t *bg=rmgui_style_ext_get_name(ext,"background"),
        *border=rmgui_style_ext_get_name(ext,"border"),
        *width=rmgui_style_ext_get_name(ext,"border-width");
    rmgui_style_resolved_t style={0};
    if (!target || !p || !bg || !border || !width || bg->kind != RMGUI_STYLE_EXT_COLOR ||
        border->kind != RMGUI_STYLE_EXT_COLOR || width->kind != RMGUI_STYLE_EXT_LENGTH ||
        width->integer < 0) return -1;
    style.background=bg->color; style.border=border->color; style.border_width=width->integer;
    rmgui_paint_box_clipped_to(target,p->rect,clip,&style);
    /* Each arrow band is disjoint, so translucent colours blend once. */
    for (int i=0, n=p->side<RMGUI_TOOLTIP_LEFT?p->arrow.h:p->arrow.w; i<n; ++i) {
        int inset=(p->side==RMGUI_TOOLTIP_TOP || p->side==RMGUI_TOOLTIP_LEFT)?i:n-1-i;
        if (p->side<RMGUI_TOOLTIP_LEFT)
            rmgui__paint_rule_to(target,p->arrow.x+inset,p->arrow.y+i,
                p->arrow.w-2*inset,1,clip,bg->color);
        else rmgui__paint_rule_to(target,p->arrow.x+i,p->arrow.y+inset,1,
                p->arrow.h-2*inset,clip,bg->color);
    }
    if (content) content(target,p->content,rmgui_rect_intersect(p->content,clip),user);
    return 0;
}

void rmgui_tooltip_paint_to(rmgui_target_t *target,
    const rmgui_style_ext_resolved_t *ext, const rmgui_tooltip_placement_t *p,
    rmgui_rect_t clip, rmgui_tooltip_content_fn content, void *user)
{
    (void)paint_tooltip(target, ext, p, clip, content, user);
}
void rmgui_tooltip_paint(rmgui_fb_t *fb, const rmgui_style_ext_resolved_t *ext,
    const rmgui_tooltip_placement_t *p, rmgui_rect_t clip,
    rmgui_tooltip_content_fn content, void *user)
{
    rmgui_target_t target=rmgui_target_cpu(fb);
    rmgui_tooltip_paint_to(&target,ext,p,clip,content,user);
}

int rmgui_tooltip_event(rmgui_tooltip_view_t *tooltip, rmgui_rect_t anchor,
    const rmgui_input_t *event)
{
    if (!tooltip) return -1;
    return rmgui_tooltip_input(tooltip->group, &tooltip->state, anchor, event);
}

int rmgui_tooltip_draw(const rmgui_ui_t *ui, const rmgui_tooltip_view_t *tooltip,
    const rmgui_style_ext_resolved_t *style, const rmgui_tooltip_placement_t *placement)
{
    if (!ui || !ui->target || !tooltip || !tooltip->group) return -1;
    if (!rmgui_tooltip_visible(tooltip->group, &tooltip->state)) return 0;
    if (!placement || !valid_rect(placement->rect) || placement->side < RMGUI_TOOLTIP_TOP ||
        placement->side > RMGUI_TOOLTIP_RIGHT) return -1;
    return paint_tooltip(ui->target, style, placement, ui->clip, tooltip->content, tooltip->user);
}
