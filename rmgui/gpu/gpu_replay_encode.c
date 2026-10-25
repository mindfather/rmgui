#include "gpu_replay_internal.h"
#include "target_composite.h"

#include <limits.h>
#include <string.h>

_Static_assert(sizeof(replay_vertex_t) == 128, "replay instance size");

typedef struct { int64_t x, y, w, h; } encode_rect_t;
typedef struct {
    int64_t start, extent, period, origin;
    int source, count, tiled;
} encode_axis_t;

static int64_t maximum(int64_t a, int64_t b) { return a > b ? a : b; }
static int64_t minimum(int64_t a, int64_t b) { return a < b ? a : b; }

static encode_rect_t wide_rect(rmgui_rect_t r)
{
    return (encode_rect_t){r.x, r.y, r.w, r.h};
}

static rmgui_rect_t intersect(rmgui_replay_t *r, encode_rect_t a,
                             encode_rect_t b)
{
    int64_t x = maximum(maximum(a.x, b.x), 0);
    int64_t y = maximum(maximum(a.y, b.y), 0);
    int64_t right = minimum(minimum(a.x + a.w, b.x + b.w), r->width);
    int64_t bottom = minimum(minimum(a.y + a.h, b.y + b.h), r->height);
    if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0 ||
        right <= x || bottom <= y)
        return (rmgui_rect_t){0, 0, 0, 0};
    return (rmgui_rect_t){(int)x, (int)y, (int)(right-x), (int)(bottom-y)};
}

static encode_rect_t viewport(const rmgui_replay_t *r)
{
    return (encode_rect_t){0, 0, r->width, r->height};
}

static void set_color(replay_vertex_t *v, rmgui_color_t c)
{
    v->color[0] = c.r / 255.0f;
    v->color[1] = c.g / 255.0f;
    v->color[2] = c.b / 255.0f;
    v->color[3] = c.a / 255.0f;
}

static replay_draw_t draw_base(rmgui_rect_t clip, rmgui_color_t color,
                                unsigned kind, unsigned blend)
{
    replay_draw_t d = {0};
    d.clip = clip;
    d.kind = kind;
    d.blend = blend;
    d.mask = UINT_MAX;
    set_color(&d.vertex, color);
    return d;
}

static void set_rect(float out[4], encode_rect_t a)
{
    out[0] = (float)a.x; out[1] = (float)a.y;
    out[2] = (float)a.w; out[3] = (float)a.h;
}

static rmgui_replay_result_t append(rmgui_replay_t *r, const replay_draw_t *d)
{
    rmgui_rect_t clip = intersect(r,wide_rect(d->clip),wide_rect(r->damage));
    encode_rect_t bounds={(int64_t)d->vertex.rect[0],(int64_t)d->vertex.rect[1],
        (int64_t)d->vertex.rect[2],(int64_t)d->vertex.rect[3]};
    rmgui_rect_t visible=intersect(r,bounds,wide_rect(clip));
    if (visible.w<=0 || visible.h<=0) return RMGUI_REPLAY_OK;
    if (clip.w <= 0 || clip.h <= 0) return RMGUI_REPLAY_OK;
    if (r->draw_count >= r->desc.instances)
        return rmgui__replay_capacity(r,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    if ((size_t)d->polygon_count > r->polygon_capacity - r->polygon_count)
        return rmgui__replay_capacity(r,RMGUI_REPLAY_CAPACITY_STAGING,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    r->polygon_count += (size_t)d->polygon_count;
    r->draws[r->draw_count] = *d;
    r->draws[r->draw_count++].clip = clip;
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t solid(rmgui_replay_t *r, encode_rect_t rect,
                                   rmgui_color_t color, unsigned blend)
{
    rmgui_rect_t clip = intersect(r, rect, viewport(r));
    if ((int64_t)clip.x+clip.w > ((int64_t)1 << 24) ||
        (int64_t)clip.y+clip.h > ((int64_t)1 << 24))
        return RMGUI_REPLAY_REFUSED;
    if (clip.w<=0 || clip.h<=0) return RMGUI_REPLAY_OK;
    replay_draw_t d = draw_base((rmgui_rect_t){0,0,r->width,r->height},
        color,REPLAY_SOLID,blend);
    set_rect(d.vertex.rect, wide_rect(clip));
    return append(r, &d);
}

static int payload(const rmgui_draw_stream_t *s, size_t offset, void *out,
                    size_t bytes)
{
    if (offset > s->payload_bytes || bytes > s->payload_bytes - offset ||
        (bytes != 0 && s->payload == NULL))
        return 0;
    memcpy(out, s->payload + offset, bytes);
    return 1;
}

static int array_valid(const rmgui_draw_stream_t *s, uint32_t offset,
                       int count, size_t element)
{
    return count > 0 && offset <= s->payload_bytes &&
        (size_t)count <= (s->payload_bytes-offset)/element && s->payload != NULL;
}

static uint64_t square_root(uint64_t value, uint64_t bound)
{
    uint64_t lo = 0, hi = bound;
    while (lo < hi) {
        uint64_t mid = lo + (hi-lo+1)/2;
        if (mid <= value / mid) lo = mid;
        else hi = mid-1;
    }
    return lo;
}

/* Legacy rounded rows use integer square-root and Bresenham lines use
 * half-toward-start integer ties. Bounded row/pixel instances preserve those
 * rules without depending on backend-dependent floating-point raster ties. */
static rmgui_replay_result_t rounded(rmgui_replay_t *r, rmgui_rect_t rect,
                                     int radius, rmgui_color_t color)
{
    rmgui_rect_t clip = intersect(r, wide_rect(rect), viewport(r));
    int limit = minimum(rect.w, rect.h)/2;
    if (radius > limit) radius = limit;
    if (radius <= 0) return solid(r, wide_rect(rect), color, REPLAY_OVER);
    for (int y = clip.y; y < clip.y + clip.h; ++y) {
        int64_t row = (int64_t)y - rect.y;
        int64_t edge = minimum(row, (int64_t)rect.h-1-row), inset = 0;
        if (edge < radius) {
            uint64_t cy = (uint64_t)(radius-edge);
            inset = radius - (int64_t)square_root((uint64_t)radius*radius-cy*cy,
                                                  (uint64_t)radius);
        }
        rmgui_replay_result_t status = solid(r,
            (encode_rect_t){(int64_t)rect.x+inset, y, rect.w-2*inset, 1},
            color, REPLAY_OVER);
        if (status != RMGUI_REPLAY_OK) return status;
    }
    return RMGUI_REPLAY_OK;
}

static uint64_t muldiv(uint64_t a, uint64_t b, uint64_t bias,
                       uint64_t den, uint64_t *remainder)
{
    uint64_t result = (a/den)*b + bias/den;
    uint64_t rem = bias%den, part = a%den;
    while (b != 0) {
        uint64_t chunk = minimum((int64_t)b, (int64_t)1 << 28);
        uint64_t sum = rem + part*chunk;
        result += sum/den;
        rem = sum%den;
        b -= chunk;
    }
    *remainder = rem;
    return result;
}

static rmgui_replay_result_t line(rmgui_replay_t *r, rmgui_rect_t a,
                                  rmgui_color_t color)
{
    int64_t dx = (int64_t)a.w-a.x, dy = (int64_t)a.h-a.y;
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int xmajor = dx >= dy;
    int64_t start = xmajor ? a.x : a.y, span = xmajor ? dx : dy;
    int64_t minor = xmajor ? a.y : a.x, delta = xmajor ? dy : dx;
    int sign = xmajor ? sx : sy, minor_sign = xmajor ? sy : sx;
    int limit = xmajor ? r->width : r->height;
    int64_t lo = sign > 0 ? maximum(0, -start) : maximum(0, start-limit+1);
    int64_t hi = minimum(span, sign > 0 ? limit-1-start : start);
    if (lo > hi) return RMGUI_REPLAY_OK;
    uint64_t den = span ? 2*(uint64_t)span : 1, rem;
    int minor_limit = xmajor ? r->height : r->width;
    int64_t minor_lo = minor_sign > 0 ? maximum(0, -minor) :
        maximum(0, minor-minor_limit+1);
    int64_t minor_hi = minimum(delta, minor_sign > 0 ? minor_limit-1-minor : minor);
    if (minor_lo > minor_hi) return RMGUI_REPLAY_OK;
    uint64_t inc = 2*(uint64_t)delta, unused;
    if (minor_lo > 0) {
        int64_t first = (int64_t)muldiv(den,(uint64_t)minor_lo-1,
            (uint64_t)span+inc,inc,&unused);
        lo = maximum(lo,first);
    }
    if (minor_hi < delta) {
        int64_t last = (int64_t)muldiv(den,(uint64_t)minor_hi,
            (uint64_t)span+inc,inc,&unused)-1;
        hi = minimum(hi,last);
    }
    if (lo > hi) return RMGUI_REPLAY_OK;
    int64_t offset = (int64_t)muldiv(2*(uint64_t)delta, (uint64_t)lo,
                                     span ? (uint64_t)span-1 : 0, den, &rem);
    for (int64_t i = lo; i <= hi; ++i) {
        int64_t major_at = start + sign*i, minor_at = minor+minor_sign*offset;
        rmgui_replay_result_t status = solid(r,
            (encode_rect_t){xmajor ? major_at : minor_at,
                            xmajor ? minor_at : major_at, 1, 1}, color, REPLAY_OVER);
        if (status != RMGUI_REPLAY_OK) return status;
        rem += 2*(uint64_t)delta;
        if (rem >= den) { rem -= den; ++offset; }
    }
    return RMGUI_REPLAY_OK;
}

static rmgui_draw_vgrad_stop_t gradient_stop(const rmgui_draw_stream_t *s,
                                            uint32_t offset, int i)
{
    rmgui_draw_vgrad_stop_t stop;
    memcpy(&stop, s->payload+offset+(size_t)i*sizeof stop, sizeof stop);
    return stop;
}

static rmgui_replay_result_t gradient(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_target_array_args_t a;
    memcpy(&a, c->data, sizeof a);
    if (!array_valid(s, a.offset, a.count, sizeof(rmgui_draw_vgrad_stop_t)))
        return RMGUI_REPLAY_INVALID;
    rmgui_rect_t clip = intersect(r, wide_rect(c->rect), viewport(r));
    rmgui_draw_vgrad_stop_t first = gradient_stop(s, a.offset, 0);
    rmgui_draw_vgrad_stop_t last = gradient_stop(s, a.offset, a.count-1);
    int segment = 0;
    for (int y = clip.y; y < clip.y+clip.h;) {
        int64_t row = (int64_t)y-c->rect.y;
        int end = clip.y+clip.h;
        rmgui_draw_vgrad_stop_t from=first, to=first;
        uint64_t numerator=0, denominator=1;
        if (row <= first.row) {
            int64_t boundary=(int64_t)c->rect.y+first.row+1;
            if (boundary < end) end=(int)boundary;
        } else if (row >= last.row) {
            from=to=last;
        } else {
            to = gradient_stop(s,a.offset,segment+1);
            while (segment+2 < a.count && row >= to.row)
                to=gradient_stop(s,a.offset,++segment+1);
            from=gradient_stop(s,a.offset,segment);
            numerator=(uint64_t)(row-from.row);
            denominator=(uint64_t)((int64_t)to.row-from.row);
            int64_t boundary=(int64_t)c->rect.y+to.row;
            if (boundary < end) end=(int)boundary;
        }
        from.color.a=255;
        replay_draw_t d=draw_base(clip,from.color,REPLAY_VGRAD,REPLAY_REPLACE);
        set_rect(d.vertex.rect,(encode_rect_t){clip.x,y,clip.w,end-y});
        d.vertex.p0[0]=(float)(numerator & 65535);
        d.vertex.p0[1]=(float)(numerator >> 16);
        d.vertex.p0[2]=(float)(denominator & 65535);
        d.vertex.p0[3]=(float)(denominator >> 16);
        d.vertex.p1[0]=(float)((int)to.color.r-from.color.r);
        d.vertex.p1[1]=(float)((int)to.color.g-from.color.g);
        d.vertex.p1[2]=(float)((int)to.color.b-from.color.b);
        rmgui_replay_result_t status=append(r,&d);
        if (status != RMGUI_REPLAY_OK) return status;
        y=end;
    }
    return RMGUI_REPLAY_OK;
}

static int64_t q8(int32_t value)
{
    int64_t v = (int64_t)value+128;
    return v >= 0 ? v/256 : -((-v+255)/256);
}

static float shape_coordinate(int32_t value) { return (float)q8(value)/256.0f; }
static void polygon_vertex(const replay_draw_t *d, int index, int64_t out[2])
{
    if (d->polygon) {
        rmgui_draw_point_t p;
        memcpy(&p, d->polygon + (size_t)index * sizeof p, sizeof p);
        out[0] = q8(p.x_q16); out[1] = q8(p.y_q16);
    } else {
        out[0] = d->corners[2 * index]; out[1] = d->corners[2 * index + 1];
    }
}

static int polygon_orientation(const replay_draw_t *d)
{
    int64_t a[2], b[2], c[2];
    polygon_vertex(d, 0, a); polygon_vertex(d, 1, b);
    for (int i = 0; i < d->polygon_count; ++i) {
        polygon_vertex(d, (i + 2) % d->polygon_count, c);
        int64_t turn = (b[0]-a[0])*(c[1]-b[1]) - (b[1]-a[1])*(c[0]-b[0]);
        if (turn) return turn > 0 ? 1 : -1;
        memcpy(a, b, sizeof a); memcpy(b, c, sizeof b);
    }
    return 0;
}

static int64_t round_away(int64_t value, int64_t denominator)
{
    return value >= 0 ? (value + denominator/2)/denominator :
        -((-value + denominator/2)/denominator);
}

static void line_corners(replay_draw_t *d, int64_t fx, int64_t fy,
                         int64_t tx, int64_t ty, int64_t half)
{
    int64_t ex=tx-fx, ey=ty-fy;
    while (ex > -((int64_t)1<<23) && ex < ((int64_t)1<<23) &&
           ey > -((int64_t)1<<23) && ey < ((int64_t)1<<23)) {
        ex*=2; ey*=2;
    }
    int64_t length=(int64_t)square_root((uint64_t)(ex*ex+ey*ey)*4096, INT_MAX);
    int64_t nx=round_away(-ey*half*64,length), ny=round_away(ex*half*64,length);
    int64_t vertices[8]={fx+nx,fy+ny,tx+nx,ty+ny,tx-nx,ty-ny,fx-nx,fy-ny};
    for (int i=0;i<8;++i) d->corners[i]=(int32_t)vertices[i];
    d->polygon_count=4;
    d->polygon_orientation=polygon_orientation(d);
}

static int64_t floor_coordinate(float value)
{
    int64_t truncated = (int64_t)value;
    return truncated-(value < (float)truncated);
}

static rmgui_rect_t shape_bounds(rmgui_replay_t *r, const replay_draw_t *d)
{
    float left,top,right,bottom;
    if (d->polygon_count) {
        int64_t point[2];
        polygon_vertex(d,0,point);
        left=right=(float)point[0]/256.0f; top=bottom=(float)point[1]/256.0f;
        for (int i=1;i<d->polygon_count;++i) {
            polygon_vertex(d,i,point);
            float x=(float)point[0]/256.0f,y=(float)point[1]/256.0f;
            if (x<left) left=x;
            if (x>right) right=x;
            if (y<top) top=y;
            if (y>bottom) bottom=y;
        }
        if (d->kind==REPLAY_LINE && d->vertex.p1[1]>0) {
            float half=d->vertex.p1[0]/2;
            for (int i=0;i<2;++i) {
                float x=d->vertex.p0[2*i], y=d->vertex.p0[2*i+1];
                if (x-half<left) left=x-half;
                if (x+half>right) right=x+half;
                if (y-half<top) top=y-half;
                if (y+half>bottom) bottom=y+half;
            }
        }
    } else if (d->kind == REPLAY_LINE) {
        float ax=d->vertex.p0[0],ay=d->vertex.p0[1];
        float bx=d->vertex.p0[2],by=d->vertex.p0[3],half=d->vertex.p1[0]/2;
        left=(ax<bx ? ax : bx)-half; right=(ax>bx ? ax : bx)+half;
        top=(ay<by ? ay : by)-half; bottom=(ay>by ? ay : by)+half;
    } else {
        float radius=d->vertex.p0[2];
        left=d->vertex.p0[0]-radius; right=d->vertex.p0[0]+radius;
        top=d->vertex.p0[1]-radius; bottom=d->vertex.p0[1]+radius;
    }
    int64_t x=floor_coordinate(left),y=floor_coordinate(top);
    return intersect(r,(encode_rect_t){x,y,floor_coordinate(right)-x+1,
        floor_coordinate(bottom)-y+1},wide_rect(d->clip));
}

static rmgui_replay_result_t analytic(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    if (c->flags & ~3u) return RMGUI_REPLAY_REFUSED;
    if (c->op != RMGUI_CMD_AA_LINE && (c->flags & 2u))
        return RMGUI_REPLAY_REFUSED;
    rmgui_rect_t clip = intersect(r, wide_rect(c->clip), viewport(r));
    unsigned blend = c->flags & 1u ? REPLAY_ADD : REPLAY_OVER;
    replay_draw_t d;
    if (c->op == RMGUI_CMD_AA_POLYGON) {
        rmgui_target_array_args_t a;
        memcpy(&a, c->data, sizeof a);
        if (a.count < 3 || !array_valid(s, a.offset, a.count, sizeof(rmgui_draw_point_t)))
            return RMGUI_REPLAY_INVALID;
        if ((size_t)a.count > r->polygon_capacity)
            return rmgui__replay_capacity(r,RMGUI_REPLAY_CAPACITY_STAGING,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        d = draw_base(clip, a.color, REPLAY_POLYGON, blend);
        d.polygon_count = a.count;
        d.polygon = s->payload+a.offset;
        d.polygon_orientation = polygon_orientation(&d);
        if (!d.polygon_orientation) return RMGUI_REPLAY_OK;
    } else {
        rmgui_target_aa_args_t a;
        memcpy(&a, c->data, sizeof a);
        unsigned kind = c->op == RMGUI_CMD_AA_LINE ? REPLAY_LINE :
            c->op == RMGUI_CMD_AA_RING ? REPLAY_RING : REPLAY_DISC;
        d = draw_base(clip, a.color, kind, blend);
        d.vertex.p0[0] = shape_coordinate(a.from.x_q16);
        d.vertex.p0[1] = shape_coordinate(a.from.y_q16);
        if (kind == REPLAY_LINE) {
            if (a.width <= 0) return RMGUI_REPLAY_OK;
            d.vertex.p0[2] = shape_coordinate(a.to.x_q16);
            d.vertex.p0[3] = shape_coordinate(a.to.y_q16);
            d.vertex.p1[0] = (float)(((int64_t)a.width+256)/512)/128.0f;
            d.vertex.p1[1] = (float)((c->flags >> 1)&1u);
            int64_t fx=q8(a.from.x_q16),fy=q8(a.from.y_q16);
            int64_t tx=q8(a.to.x_q16),ty=q8(a.to.y_q16);
            int64_t half=((int64_t)a.width+256)/512;
            if (!half) return RMGUI_REPLAY_OK;
            if (fx==tx && fy==ty) {
                if (!(c->flags&2u)) return RMGUI_REPLAY_OK;
                d.kind=REPLAY_DISC;
                d.vertex.p0[2]=(float)half/256.0f;
                d.vertex.p0[3]=0;
            } else {
                line_corners(&d,fx,fy,tx,ty,half);
                if (!d.polygon_orientation) return RMGUI_REPLAY_OK;
            }
        } else {
            if (q8(a.width) <= 0 || (kind == REPLAY_RING && q8(a.to.x_q16) >= q8(a.width)))
                return RMGUI_REPLAY_OK;
            d.vertex.p0[2] = shape_coordinate(a.width);
            d.vertex.p0[3] = kind == REPLAY_RING ?
                (float)maximum(q8(a.to.x_q16), 0)/256.0f : 0;
        }
    }
    rmgui_rect_t bounds=shape_bounds(r,&d);
    if (bounds.w<=0 || bounds.h<=0) return RMGUI_REPLAY_OK;
    set_rect(d.vertex.rect,wide_rect(bounds));
    return append(r, &d);
}

static int texture_index(const rmgui_replay_t *r, const rmgui_draw_stream_t *s,
                         const unsigned *map, uint32_t id, unsigned *index,
                         int channels)
{
    if (map == NULL || id >= s->resource_count || (map[id]&0x80000000u) ||
        map[id] >= r->store->texture_count || r->store->textures[map[id]].channels != channels)
        return 0;
    *index = map[id];
    return 1;
}

static int valid_source(const rmgui__gpu_texture_t *t, rmgui_rect_t src)
{
    return src.x >= 0 && src.y >= 0 && src.w > 0 && src.h > 0 &&
        (int64_t)src.x+src.w <= t->width && (int64_t)src.y+src.h <= t->height;
}

static int exact_rect(encode_rect_t a)
{
    const int64_t bound = (int64_t)1 << 24;
    return a.x >= -bound && a.x <= bound && a.y >= -bound && a.y <= bound &&
        a.w >= 0 && a.w <= bound && a.h >= 0 && a.h <= bound &&
        a.x+a.w <= bound && a.y+a.h <= bound;
}

static rmgui_replay_result_t texture_quad(rmgui_replay_t *r, unsigned texture,
    rmgui_rect_t src, encode_rect_t dst, rmgui_rect_t clip,
    rmgui_color_t tint, unsigned blend, int linear, int sampling,
    encode_rect_t mask_rect, float radius, float repeat_y, unsigned mask,
    encode_rect_t shape_rect)
{
    rmgui_rect_t visible=intersect(r,dst,wide_rect(clip));
    if (visible.w<=0 || visible.h<=0) return RMGUI_REPLAY_OK;
    clip=intersect(r,wide_rect(clip),viewport(r));
    if (!exact_rect(dst) || !exact_rect(mask_rect) || !exact_rect(wide_rect(src)) ||
        (mask != UINT_MAX && !exact_rect(shape_rect)))
        return RMGUI_REPLAY_REFUSED;
    replay_draw_t d = draw_base(clip, tint, REPLAY_TEXTURE, blend);
    d.texture = texture; d.mask = mask; d.linear = linear;
    set_rect(d.vertex.rect, dst);
    set_rect(d.vertex.p0, mask_rect);
    set_rect(d.vertex.p2, shape_rect);
    d.vertex.p1[0] = (float)radius;
    d.vertex.p1[1] = (float)sampling;
    d.vertex.p1[3] = repeat_y;
    d.vertex.uv[0] = (float)src.x; d.vertex.uv[1] = (float)src.y;
    d.vertex.uv[2] = (float)((int64_t)src.x+src.w);
    d.vertex.uv[3] = (float)((int64_t)src.y+src.h);
    return append(r, &d);
}

static int64_t period(int count, int scale)
{
    return maximum(((int64_t)count*scale+50)/100, 1);
}

static int64_t tile_start(int64_t at, int64_t origin, int64_t size)
{
    int64_t rem = (at-origin)%size;
    if (rem < 0) rem += size;
    return at-rem;
}

static rmgui_replay_result_t fill_region(rmgui_replay_t *r, unsigned texture,
    rmgui_rect_t clip, encode_axis_t ax, encode_axis_t ay, rmgui_color_t tint)
{
    if (ax.count <= 0 || ay.count <= 0 || ax.extent <= 0 || ay.extent <= 0)
        return RMGUI_REPLAY_OK;
    rmgui_rect_t visible = intersect(r,
        (encode_rect_t){ax.start,ay.start,ax.extent,ay.extent}, wide_rect(clip));
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_REPLAY_OK;
    int64_t xfirst = ax.tiled ? tile_start(visible.x,ax.origin,ax.period) : ax.start;
    int64_t yfirst = ay.tiled ? tile_start(visible.y,ay.origin,ay.period) : ay.start;
    int64_t w = ax.tiled ? ax.period : ax.extent;
    int64_t h = ay.tiled ? ay.period : ay.extent;
    int64_t xlast = ax.tiled ?
        tile_start((int64_t)visible.x+visible.w-1,ax.origin,ax.period) : ax.start;
    int64_t ylast = ay.tiled ?
        tile_start((int64_t)visible.y+visible.h-1,ay.origin,ay.period) : ay.start;
    if (!exact_rect((encode_rect_t){xfirst,yfirst,w,h}) ||
        !exact_rect((encode_rect_t){xlast,ylast,w,h}))
        return RMGUI_REPLAY_REFUSED;
    encode_rect_t dst = {xfirst,yfirst,
        ax.tiled ? (int64_t)visible.x+visible.w-xfirst : w,
        ay.tiled ? (int64_t)visible.y+visible.h-yfirst : h};
    int sampling = ax.tiled ? (ay.tiled ? 6 : 7) : (ay.tiled ? 8 : 1);
    const int64_t bound = (int64_t)1 << 24;
    int columns = dst.w > bound ? 2 : 1, rows = dst.h > bound ? 2 : 1;
    int64_t xs[3] = {dst.x,dst.x+dst.w,dst.x+dst.w};
    int64_t ys[3] = {dst.y,dst.y+dst.h,dst.y+dst.h};
    /* A visible tiled axis starts less than one period before zero. The
     * last-tile bound therefore needs at most two tile-aligned exact spans. */
    if (columns == 2) xs[1] = dst.x + bound/ax.period*ax.period;
    if (rows == 2) ys[1] = dst.y + bound/ay.period*ay.period;
    for (int row=0;row<rows;++row) {
        for (int col=0;col<columns;++col) {
            encode_rect_t quad = {xs[col],ys[row],xs[col+1]-xs[col],ys[row+1]-ys[row]};
            rmgui_replay_result_t status = texture_quad(r, texture,
                (rmgui_rect_t){ax.source,ay.source,ax.count,ay.count},
                quad, visible, tint, REPLAY_OVER, 0, sampling, wide_rect(visible),
                ax.tiled ? (float)ax.period : 0, ay.tiled ? (float)ay.period : 0,
                UINT_MAX, quad);
            if (status != RMGUI_REPLAY_OK) return status;
        }
    }
    return RMGUI_REPLAY_OK;
}

static void borders(int extent, int near, int far, int scale,
                     int64_t *a, int64_t *b)
{
    *a = ((int64_t)near*scale+50)/100;
    *b = ((int64_t)far*scale+50)/100;
    if (*a+*b > extent) {
        *a = (int64_t)((uint64_t)extent*(uint64_t)*a/(uint64_t)(*a+*b));
        *b = extent-*a;
    }
}

static rmgui_replay_result_t image_fill(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,
    const rmgui_target_blit_args_t *a, unsigned texture)
{
    int shaded=c->op==RMGUI_CMD_NINE_SHADE || c->op==RMGUI_CMD_TILE_SHADE;
    rmgui_target_shade_args_t shade={0};
    if (shaded && !payload(s,a->extra,&shade,sizeof shade)) return RMGUI_REPLAY_INVALID;
    if (c->op == RMGUI_CMD_TILE || c->op == RMGUI_CMD_TILE_SHADE) {
        rmgui_target_tile_args_t args;
        if (shaded)
            args=(rmgui_target_tile_args_t){shade.origin_x,shade.origin_y,shade.scale};
        else if (!payload(s,a->extra,&args,sizeof args)) return RMGUI_REPLAY_INVALID;
        if (args.scale < 1 || args.scale > 400) return RMGUI_REPLAY_REFUSED;
        encode_axis_t ax = {c->rect.x,c->rect.w,period(a->src.w,args.scale),
                            args.origin_x,a->src.x,a->src.w,1};
        encode_axis_t ay = {c->rect.y,c->rect.h,period(a->src.h,args.scale),
                            args.origin_y,a->src.y,a->src.h,1};
        return fill_region(r,texture,c->clip,ax,ay,a->tint);
    }
    rmgui_target_nine_args_t args;
    if (shaded) args=(rmgui_target_nine_args_t){shade.patch,shade.scale};
    else if (!payload(s,a->extra,&args,sizeof args)) return RMGUI_REPLAY_INVALID;
    rmgui_nine_insets_t in = args.patch.insets;
    if (args.scale < 1 || args.scale > 400 || in.left < 0 || in.right < 0 ||
        in.top < 0 || in.bottom < 0 || (int64_t)in.left+in.right > a->src.w ||
        (int64_t)in.top+in.bottom > a->src.h)
        return RMGUI_REPLAY_REFUSED;
    if (c->rect.w <= 0 || c->rect.h <= 0) return RMGUI_REPLAY_OK;
    int64_t left,right,top,bottom;
    borders(c->rect.w,in.left,in.right,args.scale,&left,&right);
    borders(c->rect.h,in.top,in.bottom,args.scale,&top,&bottom);
    int sw[3] = {in.left,a->src.w-in.left-in.right,in.right};
    int sh[3] = {in.top,a->src.h-in.top-in.bottom,in.bottom};
    int64_t dw[3] = {left,c->rect.w-left-right,right};
    int64_t dh[3] = {top,c->rect.h-top-bottom,bottom};
    encode_axis_t ax[3],ay[3];
    int64_t x=c->rect.x,y=c->rect.y;
    int sx=a->src.x,sy=a->src.y;
    for (int i=0;i<3;++i) {
        ax[i]=(encode_axis_t){x,dw[i],period(sw[i],args.scale),x,sx,sw[i],0};
        ay[i]=(encode_axis_t){y,dh[i],period(sh[i],args.scale),y,sy,sh[i],0};
        x+=dw[i]; y+=dh[i]; sx+=sw[i]; sy+=sh[i];
    }
    for (int row=0;row<3;++row) {
        for (int col=0;col<3;++col) {
            int middle=row==1 && col==1;
            if (middle && args.patch.skip_center) continue;
            int tiled=middle ? args.patch.tile_center : args.patch.tile_edges;
            encode_axis_t horizontal=ax[col],vertical=ay[row];
            horizontal.tiled=col==1 && tiled;
            vertical.tiled=row==1 && tiled;
            rmgui_replay_result_t status=fill_region(r,texture,c->clip,
                horizontal,vertical,a->tint);
            if (status != RMGUI_REPLAY_OK) return status;
        }
    }
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t blit(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, const unsigned *map)
{
    rmgui_target_blit_args_t a;
    memcpy(&a,c->data,sizeof a);
    if (c->resource>=s->resource_count) return RMGUI_REPLAY_INVALID;
    const rmgui_draw_resource_t *resource=&s->resources[c->resource];
    if (resource->width<0 || resource->height<0) return RMGUI_REPLAY_INVALID;
    if (resource->width==0 || resource->height==0) return RMGUI_REPLAY_OK;
    if (c->op==RMGUI_CMD_BLIT_SHAPED) {
        if (a.extra>=s->resource_count) return RMGUI_REPLAY_INVALID;
        const rmgui_draw_resource_t *shape=&s->resources[a.extra];
        if (shape->width<0 || shape->height<0) return RMGUI_REPLAY_INVALID;
        if (shape->width==0 || shape->height==0) return RMGUI_REPLAY_OK;
    }
    unsigned texture;
    if (!texture_index(r,s,map,c->resource,&texture,4)) return RMGUI_REPLAY_INVALID;
    const rmgui__gpu_texture_t *t=&r->store->textures[texture];
    encode_rect_t dst=wide_rect(c->rect),mask_rect;
    rmgui_rect_t clip={0,0,r->width,r->height};
    rmgui_color_t tint={255,255,255,255};
    unsigned blend=REPLAY_REPLACE,mask=UINT_MAX;
    int linear=0,sampling=2;
    float radius=0.0f;
    if (c->op==RMGUI_CMD_BLIT || c->op==RMGUI_CMD_BLIT_SCALED ||
        c->op==RMGUI_CMD_BLIT_STRETCH) {
        a.src=(rmgui_rect_t){0,0,t->width,t->height};
        if (c->op==RMGUI_CMD_BLIT || c->op==RMGUI_CMD_BLIT_SCALED) {
            int scale=1;
            if (c->op==RMGUI_CMD_BLIT_SCALED) memcpy(&scale,&a.extra,sizeof scale);
            if (scale<=0) return RMGUI_REPLAY_REFUSED;
            dst.w=(int64_t)t->width*scale; dst.h=(int64_t)t->height*scale;
        } else sampling=1;
    } else {
        clip=c->clip;
        if (c->op==RMGUI_CMD_NINE || c->op==RMGUI_CMD_TILE ||
            c->op==RMGUI_CMD_NINE_SHADE || c->op==RMGUI_CMD_TILE_SHADE) {
            if (!valid_source(t,a.src)) return RMGUI_REPLAY_INVALID;
            size_t first=r->draw_count;
            int shaded=c->op==RMGUI_CMD_NINE_SHADE || c->op==RMGUI_CMD_TILE_SHADE;
            rmgui_target_shade_args_t shade={0};
            if (shaded) {
                if (!payload(s,a.extra,&shade,sizeof shade)) return RMGUI_REPLAY_INVALID;
                a.tint=shade.high;
            }
            rmgui_replay_result_t result=image_fill(r,s,c,&a,texture);
            if (result != RMGUI_REPLAY_OK || !shaded) return result;
            for (size_t i=first;i<r->draw_count;++i) {
                replay_draw_t *d=&r->draws[i];
                d->kind=REPLAY_SHADE;
                d->vertex.p0[0]=shade.low.r; d->vertex.p0[1]=shade.low.g;
                d->vertex.p0[2]=shade.low.b; d->vertex.p0[3]=shade.low.a;
                d->vertex.p2[0]=shade.middle.r; d->vertex.p2[1]=shade.middle.g;
                d->vertex.p2[2]=shade.middle.b; d->vertex.p2[3]=shade.middle.a;
                d->vertex.p1[2]=(float)shade.stops;
            }
            return RMGUI_REPLAY_OK;
        }
        linear=1; sampling=0;
    }
    if (!valid_source(t,a.src)) return RMGUI_REPLAY_INVALID;
    mask_rect=dst;
    if (c->op==RMGUI_CMD_BLIT_MASKED) {
        rmgui_target_mask_args_t args;
        if (!payload(s,a.extra,&args,sizeof args)) return RMGUI_REPLAY_INVALID;
        mask_rect=wide_rect(args.mask);
        radius=(float)maximum(minimum((int64_t)args.radius*2,
            minimum(args.mask.w,args.mask.h)),0)/2.0f;
        if (radius>65536.0f) radius=65536.0f;
        tint=a.tint; blend=REPLAY_OVER;
    } else if (c->op==RMGUI_CMD_BLIT_SHAPED) {
        if (!texture_index(r,s,map,a.extra,&mask,1)) return RMGUI_REPLAY_INVALID;
        tint=a.tint; blend=REPLAY_OVER;
    }
    if (c->op==RMGUI_CMD_BLIT_FILTERED || c->op==RMGUI_CMD_BLIT_MASKED ||
        c->op==RMGUI_CMD_BLIT_SHAPED) {
        if (dst.w<=0 || dst.h<=0) return RMGUI_REPLAY_OK;
        if ((int64_t)a.src.w>7*dst.w || (int64_t)a.src.h>7*dst.h)
            return RMGUI_REPLAY_REFUSED;
        sampling=5;
        linear=0;
    }
    clip=intersect(r,wide_rect(clip),mask_rect);
    return texture_quad(r,texture,a.src,dst,clip,tint,blend,linear,sampling,
                         mask_rect,radius,0,mask,dst);
}

static rmgui_replay_result_t composite(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, const unsigned *map)
{
    rmgui_target_blit_args_t a;
    rmgui_target_composite_args_t args;
    memcpy(&a,c->data,sizeof a);
    if (!payload(s,a.extra,&args,sizeof args) || c->resource>=s->resource_count)
        return RMGUI_REPLAY_INVALID;
    const rmgui_draw_resource_t *source=&s->resources[c->resource];
    if (source->width<0 || source->height<0) return RMGUI_REPLAY_INVALID;
    unsigned mask=UINT_MAX;
    if (args.shape_resource!=UINT32_MAX) {
        if (args.shape_resource>=s->resource_count) return RMGUI_REPLAY_INVALID;
        const rmgui_draw_resource_t *shape=&s->resources[args.shape_resource];
        if (shape->width<0 || shape->height<0) return RMGUI_REPLAY_INVALID;
        if (shape->width==0 || shape->height==0) return RMGUI_REPLAY_OK;
    }
    if (source->width==0 || source->height==0 || a.tint.a==0)
        return RMGUI_REPLAY_OK;
    encode_rect_t dst=wide_rect(c->rect);
    rmgui_rect_t clip=intersect(r,dst,wide_rect(c->clip));
    clip=intersect(r,wide_rect(clip),wide_rect(args.mask));
    if (args.shape_resource!=UINT32_MAX)
        clip=intersect(r,wide_rect(clip),wide_rect(args.shape_rect));
    if (clip.w<=0 || clip.h<=0) return RMGUI_REPLAY_OK;
    unsigned texture;
    if (!texture_index(r,s,map,c->resource,&texture,4))
        return RMGUI_REPLAY_INVALID;
    if (!valid_source(&r->store->textures[texture],a.src) ||
        (uint64_t)a.src.w*(uint64_t)a.src.h>((uint64_t)1<<47))
        return RMGUI_REPLAY_OK;
    if (!args.nearest &&
        ((int64_t)a.src.w>7*dst.w || (int64_t)a.src.h>7*dst.h))
        return RMGUI_REPLAY_REFUSED;
    if (args.shape_resource!=UINT32_MAX &&
        !texture_index(r,s,map,args.shape_resource,&mask,1))
        return RMGUI_REPLAY_INVALID;
    float radius=(float)maximum(minimum((int64_t)args.radius*2,
        minimum(args.mask.w,args.mask.h)),0)/2.0f;
    if (radius>65536.0f) radius=65536.0f;
    return texture_quad(r,texture,a.src,dst,clip,a.tint,REPLAY_OVER,0,
        args.nearest ? 2 : 5,wide_rect(args.mask),radius,0,mask,
        wide_rect(args.shape_rect));
}

static rmgui_replay_result_t glyph(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,const unsigned *map)
{
    if (c->resource>=s->resource_count ||
        s->resources[c->resource].kind!=RMGUI_RESOURCE_GLYPH)
        return RMGUI_REPLAY_INVALID;
    const rmgui_draw_resource_t *resource=&s->resources[c->resource];
    if (resource->width<0 || resource->height<0) return RMGUI_REPLAY_INVALID;
    if (resource->width==0 || resource->height==0) return RMGUI_REPLAY_OK;
    if (map==NULL || !(map[c->resource]&0x80000000u)) return RMGUI_REPLAY_INVALID;
    unsigned slot=map[c->resource]&0x7fffffffu;
    if (slot>=r->desc.glyphs || r->store->glyphs==NULL) return RMGUI_REPLAY_INVALID;
    const rmgui__gpu_glyph_t *entry=&r->store->glyphs[slot];
    if (!entry->occupied || entry->width!=resource->width ||
        entry->height!=resource->height || entry->x<1 || entry->y<1 ||
        (int64_t)entry->x+entry->width>=r->desc.atlas_width ||
        (int64_t)entry->y+entry->height>=r->desc.atlas_height)
        return RMGUI_REPLAY_INVALID;
    rmgui_target_basic_args_t a;
    memcpy(&a,c->data,sizeof a);
    rmgui_rect_t clip=intersect(r,
        (encode_rect_t){c->rect.x,c->rect.y,resource->width,resource->height},wide_rect(c->clip));
    if (clip.w <= 0 || clip.h <= 0) return RMGUI_REPLAY_OK;
    if (!exact_rect((encode_rect_t){c->rect.x,c->rect.y,
                                   resource->width,resource->height}))
        return RMGUI_REPLAY_REFUSED;
    replay_draw_t d=draw_base(intersect(r,wide_rect(c->clip),viewport(r)),
        a.color,REPLAY_GLYPH,REPLAY_OVER);
    d.texture=1;
    set_rect(d.vertex.rect,(encode_rect_t){c->rect.x,c->rect.y,resource->width,resource->height});
    d.vertex.uv[0]=(float)entry->x;
    d.vertex.uv[1]=(float)entry->y;
    d.vertex.uv[2]=(float)(entry->x+entry->width);
    d.vertex.uv[3]=(float)(entry->y+entry->height);
    return append(r,&d);
}

static rmgui_replay_result_t dispatch(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,const unsigned *map)
{
    if (c->op>=RMGUI_CMD_AA_DISC && c->op<=RMGUI_CMD_AA_POLYGON)
        return analytic(r,s,c);
    if (c->flags!=0) return RMGUI_REPLAY_REFUSED;
    rmgui_target_basic_args_t a;
    memcpy(&a,c->data,sizeof a);
    encode_rect_t rect=wide_rect(c->rect);
    switch (c->op) {
    case RMGUI_CMD_REPLACE: return solid(r,rect,a.color,REPLAY_REPLACE);
    case RMGUI_CMD_RECT: return solid(r,rect,a.color,REPLAY_OVER);
    case RMGUI_CMD_PIXEL:
        rect.w=rect.h=1; return solid(r,rect,a.color,REPLAY_OVER);
    case RMGUI_CMD_HLINE:
        rect.h=1; return solid(r,rect,a.color,REPLAY_OVER);
    case RMGUI_CMD_VLINE:
        rect.h=rect.w; rect.w=1; return solid(r,rect,a.color,REPLAY_OVER);
    case RMGUI_CMD_OUTLINE: {
        if (rect.w<=0 || rect.h<=0) return RMGUI_REPLAY_OK;
        encode_rect_t edges[4]={{rect.x,rect.y,rect.w,1},
            {rect.x,rect.y+rect.h-1,rect.w,rect.h>1 ? 1 : 0},
            {rect.x,rect.y+1,1,rect.h-2},
            {rect.x+rect.w-1,rect.y+1,rect.w>1 ? 1 : 0,rect.h-2}};
        for (int i=0;i<4;++i) {
            rmgui_replay_result_t status=solid(r,edges[i],a.color,REPLAY_OVER);
            if (status!=RMGUI_REPLAY_OK) return status;
        }
        return RMGUI_REPLAY_OK;
    }
    case RMGUI_CMD_ROUNDED: return rounded(r,c->rect,a.values[0],a.color);
    case RMGUI_CMD_LINE: return line(r,c->rect,a.color);
    case RMGUI_CMD_VGRAD: return gradient(r,s,c);
    case RMGUI_CMD_BLIT: case RMGUI_CMD_BLIT_SCALED:
    case RMGUI_CMD_BLIT_STRETCH: case RMGUI_CMD_BLIT_FILTERED:
    case RMGUI_CMD_BLIT_MASKED: case RMGUI_CMD_BLIT_SHAPED:
    case RMGUI_CMD_NINE: case RMGUI_CMD_TILE:
    case RMGUI_CMD_NINE_SHADE: case RMGUI_CMD_TILE_SHADE: return blit(r,s,c,map);
    case RMGUI_CMD_COMPOSITE: return composite(r,s,c,map);
    case RMGUI_CMD_GLYPH: return glyph(r,s,c,map);
    case RMGUI_CMD_LAYER: return RMGUI_REPLAY_REFUSED;
    default: return RMGUI_REPLAY_REFUSED;
    }
}

rmgui_replay_result_t rmgui__replay_encode(rmgui_replay_t *r,
    const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,const unsigned *map)
{
    if (r==NULL || s==NULL || c==NULL || r->width<=0 || r->height<=0 ||
        r->draws==NULL || r->draw_count>r->desc.instances ||
        (s->resource_count!=0 && s->resources==NULL))
        return RMGUI_REPLAY_ARGS;
    size_t first=r->draw_count;
    rmgui_replay_result_t status=dispatch(r,s,c,map);
    if (status!=RMGUI_REPLAY_OK) r->draw_count=first;
    return status;
}
