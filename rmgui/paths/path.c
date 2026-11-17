#include "path.h"
#include "target_contours.h"

#include <limits.h>
#include <string.h>

static int append(rmgui_path_t *p, rmgui_path_verb_t verb,
    const rmgui_draw_point_t *points, size_t count, int32_t rx, int32_t ry,
    int32_t rotation, unsigned flags)
{
    if (p == NULL || p->commands == NULL || p->command_count >= p->command_capacity ||
        p->point_count > p->point_capacity || count > p->point_capacity - p->point_count ||
        (count != 0 && p->points == NULL) ||
        (verb != RMGUI_PATH_MOVE && p->command_count == 0))
        return -1;
    rmgui_path_command_t c = {verb, p->point_count, rx, ry, rotation, flags};
    if (count != 0)
        memcpy(p->points + p->point_count, points, count * sizeof *points);
    p->commands[p->command_count++] = c;
    p->point_count += count;
    return 0;
}

int rmgui_path_move_to(rmgui_path_t *p, rmgui_draw_point_t a)
{
    return append(p, RMGUI_PATH_MOVE, &a, 1, 0, 0, 0, 0);
}
int rmgui_path_line_to(rmgui_path_t *p, rmgui_draw_point_t a)
{
    return append(p, RMGUI_PATH_LINE, &a, 1, 0, 0, 0, 0);
}
int rmgui_path_quad_to(rmgui_path_t *p, rmgui_draw_point_t a, rmgui_draw_point_t b)
{
    rmgui_draw_point_t v[2] = {a, b};
    return append(p, RMGUI_PATH_QUAD, v, 2, 0, 0, 0, 0);
}
int rmgui_path_cubic_to(rmgui_path_t *p, rmgui_draw_point_t a,
    rmgui_draw_point_t b, rmgui_draw_point_t c)
{
    rmgui_draw_point_t v[3] = {a, b, c};
    return append(p, RMGUI_PATH_CUBIC, v, 3, 0, 0, 0, 0);
}
int rmgui_path_arc_to(rmgui_path_t *p, rmgui_draw_point_t a, int32_t rx,
    int32_t ry, int32_t rotation, unsigned flags)
{
    if (rx < 0 || ry < 0 || flags > 3)
        return -1;
    return append(p, RMGUI_PATH_ARC, &a, 1, rx, ry, rotation, flags);
}
int rmgui_path_close(rmgui_path_t *p)
{
    return append(p, RMGUI_PATH_CLOSE, NULL, 0, 0, 0, 0, 0);
}

static uint64_t root(uint64_t n)
{
    uint64_t bit = UINT64_C(1) << 62, result = 0;
    while (bit > n) bit /= 4;
    while (bit != 0) {
        if (n >= result + bit) {
            n -= result + bit;
            result = result / 2 + bit;
        } else result /= 2;
        bit /= 4;
    }
    return result;
}

static const int32_t angles[31] = {
    536870912,316933406,167458907,85004756,42667331,21354465,10679838,
    5340245,2670163,1335087,667544,333772,166886,83443,41722,20861,
    10430,5215,2608,1304,652,326,163,81,41,20,10,5,3,1,1
};

static void sincos_turn(int64_t turn, int64_t *co, int64_t *si)
{
    turn %= INT64_C(4294967296);
    if (turn > INT32_MAX) turn -= INT64_C(4294967296);
    if (turn < INT32_MIN) turn += INT64_C(4294967296);
    int sign = 1;
    if (turn > INT64_C(1073741824)) { turn -= INT64_C(2147483648); sign = -1; }
    if (turn < -INT64_C(1073741824)) { turn += INT64_C(2147483648); sign = -1; }
    int64_t x = 652032874, y = 0;
    for (int i = 0; i < 31; ++i) {
        int64_t d = INT64_C(1) << i;
        int64_t nx = turn >= 0 ? x - y / d : x + y / d;
        y = turn >= 0 ? y + x / d : y - x / d;
        x = nx;
        turn += turn >= 0 ? -angles[i] : angles[i];
    }
    *co = x * sign;
    *si = y * sign;
}

static int64_t angle_of(int64_t x, int64_t y)
{
    int64_t angle = 0;
    if (x < 0) {
        x = -x; y = -y;
        angle = INT64_C(2147483648);
    }
    x *= 16384; y *= 16384;
    for (int i = 0; i < 31; ++i) {
        int64_t d = INT64_C(1) << i;
        int64_t nx = y > 0 ? x + y / d : x - y / d;
        angle += y > 0 ? angles[i] : -angles[i];
        y = y > 0 ? y - x / d : y + x / d;
        x = nx;
    }
    return angle;
}

static int vertex(rmgui_draw_vertex_t *v, size_t capacity, size_t *count,
    int64_t x, int64_t y, unsigned move)
{
    if (*count == capacity || x < INT32_MIN || x > INT32_MAX ||
        y < INT32_MIN || y > INT32_MAX)
        return -1;
    v[(*count)++] = (rmgui_draw_vertex_t){{(int32_t)x, (int32_t)y}, move};
    return 0;
}

static rmgui_draw_point_t midpoint(rmgui_draw_point_t a, rmgui_draw_point_t b)
{
    return (rmgui_draw_point_t){(int32_t)(((int64_t)a.x_q16 + b.x_q16) / 2),
        (int32_t)(((int64_t)a.y_q16 + b.y_q16) / 2)};
}

static int64_t absolute(int64_t v) { return v < 0 ? -v : v; }

static int curve(rmgui_draw_vertex_t *v, size_t cap, size_t *count,
    rmgui_draw_point_t a, rmgui_draw_point_t b, rmgui_draw_point_t c,
    rmgui_draw_point_t d)
{
    struct piece { rmgui_draw_point_t a,b,c,d; } stack[32];
    size_t depth = 1;
    stack[0] = (struct piece){a,b,c,d};
    while (depth != 0) {
        struct piece p = stack[--depth];
        int flat = absolute(3 * (int64_t)p.b.x_q16 - 2 * (int64_t)p.a.x_q16 - p.d.x_q16) <= 192 &&
            absolute(3 * (int64_t)p.b.y_q16 - 2 * (int64_t)p.a.y_q16 - p.d.y_q16) <= 192 &&
            absolute(3 * (int64_t)p.c.x_q16 - p.a.x_q16 - 2 * (int64_t)p.d.x_q16) <= 192 &&
            absolute(3 * (int64_t)p.c.y_q16 - p.a.y_q16 - 2 * (int64_t)p.d.y_q16) <= 192;
        if (flat) {
            if (vertex(v, cap, count, p.d.x_q16, p.d.y_q16, 0) != 0) return -1;
            continue;
        }
        if (depth + 2 > sizeof stack / sizeof stack[0]) return -1;
        rmgui_draw_point_t ab=midpoint(p.a,p.b),bc=midpoint(p.b,p.c),cd=midpoint(p.c,p.d);
        rmgui_draw_point_t abc=midpoint(ab,bc),bcd=midpoint(bc,cd),m=midpoint(abc,bcd);
        stack[depth++] = (struct piece){m,bcd,cd,p.d};
        stack[depth++] = (struct piece){p.a,ab,abc,m};
    }
    return 0;
}

static size_t arc_steps(int64_t radius, int64_t sweep)
{
    size_t steps = 1;
    /* 7 radians per turn is an upper bound. Keep half-angle displacement
     * <= sqrt(2 * radius * tolerance), using division before multiplication. */
    uint64_t allowed = root((uint64_t)radius * 256);
    if (allowed == 0) allowed = 1;
    while ((uint64_t)absolute(sweep) / steps >
        allowed * UINT64_C(4294967296) / ((uint64_t)radius * 7))
        steps *= 2;
    return steps;
}

static int arc_vertices(rmgui_draw_vertex_t *v, size_t cap, size_t *count,
    rmgui_draw_point_t a, rmgui_draw_point_t b, int64_t rx, int64_t ry,
    int32_t rotation, unsigned flags)
{
    if (rx == 0 || ry == 0)
        return vertex(v,cap,count,b.x_q16,b.y_q16,0);
    if (a.x_q16 == b.x_q16 && a.y_q16 == b.y_q16) return 0;
    int64_t co,si;
    sincos_turn((int64_t)rotation * 65536,&co,&si);
    int64_t dx=((int64_t)a.x_q16-b.x_q16)/2,dy=((int64_t)a.y_q16-b.y_q16)/2;
    int64_t px=(co*dx+si*dy)/1073741824,py=(-si*dx+co*dy)/1073741824;
    int64_t axis_x=px*65536/rx,axis_y=py*65536/ry;
    if (absolute(axis_x)>65536 || absolute(axis_y)>65536) {
        int64_t scale=absolute(axis_x)>absolute(axis_y)?absolute(axis_x):absolute(axis_y);
        if(rx>(INT64_C(2147483646)*65536)/scale ||
            ry>(INT64_C(2147483646)*65536)/scale)return -1;
        rx=rx*scale/65536+1; ry=ry*scale/65536+1;
    }
    int64_t nx=px*1073741824/rx,ny=py*1073741824/ry;
    uint64_t norm=(uint64_t)(nx*nx+ny*ny);
    if (norm > (UINT64_C(1)<<60)) {
        int64_t scale=(int64_t)root(norm)+1;
        if(rx>(INT64_C(2147483646)*1073741824)/scale ||
            ry>(INT64_C(2147483646)*1073741824)/scale)return -1;
        rx=rx*scale/1073741824+1; ry=ry*scale/1073741824+1;
        nx=px*1073741824/rx; ny=py*1073741824/ry;
        norm=(uint64_t)(nx*nx+ny*ny);
    }
    int64_t ux=px*ry,uy=py*rx;
    int64_t divisor=(absolute(ux)>absolute(uy)?absolute(ux):absolute(uy))/536870912+1;
    ux/=divisor;uy/=divisor;
    int64_t length=(int64_t)root((uint64_t)(ux*ux+uy*uy));
    if(length==0)return vertex(v,cap,count,b.x_q16,b.y_q16,0);
    int64_t gain=(int64_t)root((UINT64_C(1)<<60)-norm);
    if (((flags&1)!=0)==((flags&2)!=0)) gain=-gain;
    int64_t cxn=uy*gain/length,cyn=-ux*gain/length;
    int64_t cpx=rx*cxn/1073741824,cpy=ry*cyn/1073741824;
    int64_t cx=((int64_t)a.x_q16+b.x_q16)/2+(co*cpx-si*cpy)/1073741824;
    int64_t cy=((int64_t)a.y_q16+b.y_q16)/2+(si*cpx+co*cpy)/1073741824;
    int64_t start=angle_of(nx-cxn,ny-cyn),end=angle_of(-nx-cxn,-ny-cyn);
    int64_t sweep=(end-start)%INT64_C(4294967296);
    if ((flags&2)!=0) { if(sweep<0)sweep+=INT64_C(4294967296); }
    else if(sweep>0)sweep-=INT64_C(4294967296);
    int64_t radius=rx>ry?rx:ry;
    size_t steps=arc_steps(radius,sweep);
    if (steps > cap-*count) return -1;
    for (size_t i=1;i<steps;++i) {
        int64_t c,s;
        sincos_turn(start+sweep*(int64_t)i/(int64_t)steps,&c,&s);
        int64_t x=rx*c/1073741824,y=ry*s/1073741824;
        if(vertex(v,cap,count,cx+(co*x-si*y)/1073741824,
            cy+(si*x+co*y)/1073741824,0)!=0)return -1;
    }
    return vertex(v,cap,count,b.x_q16,b.y_q16,0);
}

static int flatten(const rmgui_path_t *p, rmgui_path_scratch_t *s, size_t *count)
{
    if(p==NULL || s==NULL || (s->vertex_capacity!=0 && s->vertices==NULL) ||
        p->command_count>p->command_capacity || p->point_count>p->point_capacity ||
        (p->command_count!=0 && p->commands==NULL) ||
        (p->point_count!=0 && p->points==NULL))return -1;
    *count=0;
    rmgui_draw_point_t current={0,0},start={0,0};
    int moved=0,closed=0;
    for(size_t i=0;i<p->command_count;++i) {
        const rmgui_path_command_t *c=&p->commands[i];
        size_t n=c->verb==RMGUI_PATH_CLOSE?0:c->verb==RMGUI_PATH_CUBIC?3:c->verb==RMGUI_PATH_QUAD?2:1;
        if(c->verb<RMGUI_PATH_MOVE || c->verb>RMGUI_PATH_CLOSE ||
            c->point>p->point_count || n>p->point_count-c->point ||
            (c->verb!=RMGUI_PATH_MOVE && !moved))return -1;
        const rmgui_draw_point_t *q=n?p->points+c->point:NULL;
        if(closed && c->verb!=RMGUI_PATH_MOVE && c->verb!=RMGUI_PATH_CLOSE) {
            if(vertex(s->vertices,s->vertex_capacity,count,current.x_q16,current.y_q16,1)!=0)return -1;
            closed=0;
        }
        switch(c->verb) {
        case RMGUI_PATH_MOVE:
            current=start=q[0]; moved=1; closed=0;
            if(vertex(s->vertices,s->vertex_capacity,count,current.x_q16,current.y_q16,1)!=0)return -1;
            break;
        case RMGUI_PATH_LINE:
            if(vertex(s->vertices,s->vertex_capacity,count,q[0].x_q16,q[0].y_q16,0)!=0)return -1;
            current=q[0]; break;
        case RMGUI_PATH_QUAD: {
            rmgui_draw_point_t b={(int32_t)(((int64_t)current.x_q16+2*(int64_t)q[0].x_q16)/3),
                (int32_t)(((int64_t)current.y_q16+2*(int64_t)q[0].y_q16)/3)};
            rmgui_draw_point_t d={(int32_t)(((int64_t)q[1].x_q16+2*(int64_t)q[0].x_q16)/3),
                (int32_t)(((int64_t)q[1].y_q16+2*(int64_t)q[0].y_q16)/3)};
            if(curve(s->vertices,s->vertex_capacity,count,current,b,d,q[1])!=0)return -1;
            current=q[1]; break;
        }
        case RMGUI_PATH_CUBIC:
            if(curve(s->vertices,s->vertex_capacity,count,current,q[0],q[1],q[2])!=0)return -1;
            current=q[2]; break;
        case RMGUI_PATH_ARC:
            if(c->radius_x_q16<0 || c->radius_y_q16<0 || c->flags>3 ||
                arc_vertices(s->vertices,s->vertex_capacity,count,current,q[0],c->radius_x_q16,
                    c->radius_y_q16,c->rotation_q16,c->flags)!=0)return -1;
            current=q[0]; break;
        case RMGUI_PATH_CLOSE:
            if(!closed && (current.x_q16!=start.x_q16 || current.y_q16!=start.y_q16) &&
                vertex(s->vertices,s->vertex_capacity,count,start.x_q16,start.y_q16,0)!=0)return -1;
            current=start; closed=1; break;
        }
    }
    return 0;
}

static int shape_room(const rmgui_path_t *p,size_t commands,size_t points)
{
    return p!=NULL && p->commands!=NULL && p->points!=NULL &&
        p->command_count<=p->command_capacity && commands<=p->command_capacity-p->command_count &&
        p->point_count<=p->point_capacity && points<=p->point_capacity-p->point_count;
}

int rmgui_path_rect(rmgui_path_t *p,rmgui_draw_point_t a,int32_t w,int32_t h)
{
    int64_t x=(int64_t)a.x_q16+w,y=(int64_t)a.y_q16+h;
    if(w<=0 || h<=0 || x>INT32_MAX || y>INT32_MAX || !shape_room(p,5,4))return -1;
    if(rmgui_path_move_to(p,a)!=0 ||
        rmgui_path_line_to(p,(rmgui_draw_point_t){(int32_t)x,a.y_q16})!=0 ||
        rmgui_path_line_to(p,(rmgui_draw_point_t){(int32_t)x,(int32_t)y})!=0 ||
        rmgui_path_line_to(p,(rmgui_draw_point_t){a.x_q16,(int32_t)y})!=0)return -1;
    return rmgui_path_close(p);
}

int rmgui_path_rounded_rect(rmgui_path_t *p,rmgui_draw_point_t a,int32_t w,int32_t h,int32_t r)
{
    int64_t x=(int64_t)a.x_q16+w,y=(int64_t)a.y_q16+h;
    if(w<=0 || h<=0 || r<0 || x>INT32_MAX || y>INT32_MAX || !shape_room(p,10,9))return -1;
    if(r>w/2)r=w/2;
    if(r>h/2)r=h/2;
    rmgui_draw_point_t v[9]={{a.x_q16+r,a.y_q16},{(int32_t)x-r,a.y_q16},
        {(int32_t)x,a.y_q16+r},{(int32_t)x,(int32_t)y-r},{(int32_t)x-r,(int32_t)y},
        {a.x_q16+r,(int32_t)y},{a.x_q16,(int32_t)y-r},{a.x_q16,a.y_q16+r},
        {a.x_q16+r,a.y_q16}};
    if(rmgui_path_move_to(p,v[0])!=0)return -1;
    for(int i=1;i<9;++i) {
        int result=i%2?rmgui_path_line_to(p,v[i]):rmgui_path_arc_to(p,v[i],r,r,0,2);
        if(result!=0)return -1;
    }
    return rmgui_path_close(p);
}

int rmgui_path_ellipse(rmgui_path_t *p,rmgui_draw_point_t c,int32_t rx,int32_t ry)
{
    if(rx<=0 || ry<=0 || (int64_t)c.x_q16-rx<INT32_MIN ||
        (int64_t)c.x_q16+rx>INT32_MAX || (int64_t)c.y_q16-ry<INT32_MIN ||
        (int64_t)c.y_q16+ry>INT32_MAX || !shape_room(p,4,3))return -1;
    rmgui_draw_point_t a={c.x_q16+rx,c.y_q16},b={c.x_q16-rx,c.y_q16};
    if(rmgui_path_move_to(p,a)!=0 || rmgui_path_arc_to(p,b,rx,ry,0,2)!=0 ||
        rmgui_path_arc_to(p,a,rx,ry,0,2)!=0)return -1;
    return rmgui_path_close(p);
}

static int polygon(rmgui_path_scratch_t *s,size_t *count,
    const rmgui_draw_point_t *p,size_t n)
{
    if(s->geometry==NULL || *count>s->geometry_capacity ||
        n>s->geometry_capacity-*count)return -1;
    int64_t ax=((int64_t)p[1].x_q16-p[0].x_q16)/256;
    int64_t ay=((int64_t)p[1].y_q16-p[0].y_q16)/256;
    int64_t bx=((int64_t)p[2].x_q16-p[1].x_q16)/256;
    int64_t by=((int64_t)p[2].y_q16-p[1].y_q16)/256;
    int reverse=ax*by-ay*bx<0;
    for(size_t i=0;i<n;++i) {
        size_t j=reverse?n-1-i:i;
        if(vertex(s->geometry,s->geometry_capacity,count,p[j].x_q16,p[j].y_q16,i==0)!=0)
            return -1;
    }
    return 0;
}

static int circle(rmgui_path_scratch_t *s,size_t *count,
    rmgui_draw_point_t c,int64_t radius)
{
    size_t steps=arc_steps(radius,INT64_C(4294967296));
    if(steps<4)steps=4;
    if(s->geometry==NULL || *count>s->geometry_capacity ||
        steps>s->geometry_capacity-*count)return -1;
    for(size_t i=0;i<steps;++i) {
        int64_t co,si;
        sincos_turn(INT64_C(4294967296)*(int64_t)i/(int64_t)steps,&co,&si);
        if(vertex(s->geometry,s->geometry_capacity,count,
            c.x_q16+radius*co/1073741824,c.y_q16+radius*si/1073741824,i==0)!=0)return -1;
    }
    return 0;
}

static int point_checked(int64_t x,int64_t y,rmgui_draw_point_t *p)
{
    if(x<INT32_MIN || x>INT32_MAX || y<INT32_MIN || y>INT32_MAX)return -1;
    *p=(rmgui_draw_point_t){(int32_t)x,(int32_t)y};
    return 0;
}

static int64_t direction(rmgui_draw_point_t a,rmgui_draw_point_t b,
    int64_t *dx,int64_t *dy)
{
    *dx=(int64_t)b.x_q16-a.x_q16;
    *dy=(int64_t)b.y_q16-a.y_q16;
    int64_t scale=absolute(*dx)>INT32_MAX || absolute(*dy)>INT32_MAX?2:1;
    int64_t x=*dx/scale,y=*dy/scale;
    return (int64_t)root((uint64_t)(x*x+y*y))*scale;
}

static int segment(rmgui_path_scratch_t *s,size_t *count,
    rmgui_draw_point_t a,rmgui_draw_point_t b,int64_t half,
    rmgui_path_cap_t first,rmgui_path_cap_t last)
{
    int64_t dx,dy;
    int64_t length=direction(a,b,&dx,&dy);
    if(length==0) {
        if(first==RMGUI_PATH_CAP_ROUND || last==RMGUI_PATH_CAP_ROUND)
            return circle(s,count,a,half);
        return 0;
    }
    int64_t nx=-dy*half/length,ny=dx*half/length;
    int64_t ex=dx*half/length,ey=dy*half/length;
    int64_t ax=a.x_q16,ay=a.y_q16,bx=b.x_q16,by=b.y_q16;
    if(first==RMGUI_PATH_CAP_SQUARE) {ax-=ex;ay-=ey;}
    if(last==RMGUI_PATH_CAP_SQUARE) {bx+=ex;by+=ey;}
    rmgui_draw_point_t p[4];
    if(point_checked(ax+nx,ay+ny,&p[0])!=0 ||
        point_checked(ax-nx,ay-ny,&p[1])!=0 ||
        point_checked(bx-nx,by-ny,&p[2])!=0 ||
        point_checked(bx+nx,by+ny,&p[3])!=0 || polygon(s,count,p,4)!=0)return -1;
    if(first==RMGUI_PATH_CAP_ROUND && circle(s,count,a,half)!=0)return -1;
    if(last==RMGUI_PATH_CAP_ROUND && circle(s,count,b,half)!=0)return -1;
    return 0;
}

static int join(rmgui_path_scratch_t *s,size_t *count,rmgui_draw_point_t a,
    rmgui_draw_point_t b,rmgui_draw_point_t c,const rmgui_path_stroke_t *style)
{
    int64_t half=((int64_t)style->width_q16+1)/2;
    int64_t dx,dy,ex,ey;
    int64_t len=direction(a,b,&dx,&dy),next=direction(b,c,&ex,&ey);
    int64_t cross=(dx/256)*(ey/256)-(dy/256)*(ex/256);
    if(len==0 || next==0)return 0;
    if(cross==0) {
        if(style->join==RMGUI_PATH_JOIN_ROUND && (dx/256)*(ex/256)+(dy/256)*(ey/256)<0)
            return circle(s,count,b,half);
        return 0;
    }
    int sign=cross>0?-1:1;
    int64_t nx=-dy*65536/len*sign,ny=dx*65536/len*sign;
    int64_t mx=-ey*65536/next*sign,my=ex*65536/next*sign;
    if(style->join==RMGUI_PATH_JOIN_ROUND) {
        int64_t start=cross>0?angle_of(nx,ny):angle_of(mx,my);
        int64_t end=cross>0?angle_of(mx,my):angle_of(nx,ny);
        int64_t sweep=(end-start)%INT64_C(4294967296);
        if(sweep<0)sweep+=INT64_C(4294967296);
        size_t steps=arc_steps(half,sweep);
        if(s->geometry==NULL || *count>s->geometry_capacity ||
            steps+2>s->geometry_capacity-*count ||
            vertex(s->geometry,s->geometry_capacity,count,b.x_q16,b.y_q16,1)!=0)return -1;
        for(size_t i=0;i<=steps;++i) {
            int64_t co,si;
            sincos_turn(start+sweep*(int64_t)i/(int64_t)steps,&co,&si);
            if(vertex(s->geometry,s->geometry_capacity,count,
                b.x_q16+half*co/1073741824,b.y_q16+half*si/1073741824,0)!=0)return -1;
        }
        return 0;
    }
    rmgui_draw_point_t p[4];
    if(point_checked(b.x_q16+nx*half/65536,b.y_q16+ny*half/65536,&p[0])!=0 ||
        point_checked(b.x_q16+mx*half/65536,b.y_q16+my*half/65536,&p[2])!=0)return -1;
    p[1]=b;
    int64_t denominator=65536+(nx*mx+ny*my)/65536;
    if(style->join==RMGUI_PATH_JOIN_MITER && denominator>0) {
        int64_t ox=(nx+mx)*half/denominator,oy=(ny+my)*half/denominator;
        uint64_t qx=(uint64_t)(absolute(ox)/256),qy=(uint64_t)(absolute(oy)/256);
        if((uint64_t)absolute(ox)>UINT32_MAX || (uint64_t)absolute(oy)>UINT32_MAX)return -1;
        uint64_t length=root(qx*qx+qy*qy);
        int64_t limit=half*style->miter_limit_q16/65536;
        if(length<=(uint64_t)(limit/256)) {
            if(point_checked(b.x_q16+ox,b.y_q16+oy,&p[1])!=0)return -1;
            p[3]=b;
            return polygon(s,count,p,4);
        }
    }
    return polygon(s,count,p,3);
}

static int style_valid(const rmgui_path_stroke_t *p,int64_t *period)
{
    if(p==NULL || p->width_q16<=0 || p->miter_limit_q16<65536 ||
        p->cap>RMGUI_PATH_CAP_SQUARE || p->cap<RMGUI_PATH_CAP_BUTT ||
        p->join>RMGUI_PATH_JOIN_BEVEL || p->join<RMGUI_PATH_JOIN_MITER ||
        (p->dash_count!=0 && p->dashes_q16==NULL))return 0;
    *period=0;
    int64_t limit=p->dash_count%2?INT64_MAX/2:INT64_MAX;
    for(size_t i=0;i<p->dash_count;++i) {
        if(p->dashes_q16[i]<0 || *period>limit-p->dashes_q16[i])return 0;
        *period+=p->dashes_q16[i];
    }
    if(p->dash_count%2)*period*=2;
    return 1;
}

static rmgui_draw_point_t interpolate(rmgui_draw_point_t a,
    rmgui_draw_point_t b,int64_t distance,int64_t length)
{
    int64_t t=length?distance*1073741824/length:0;
    return (rmgui_draw_point_t){
        (int32_t)(a.x_q16+((int64_t)b.x_q16-a.x_q16)*t/1073741824),
        (int32_t)(a.y_q16+((int64_t)b.y_q16-a.y_q16)*t/1073741824)};
}

static int dash_dot(rmgui_path_scratch_t *s,size_t *count,rmgui_draw_point_t p,
    int64_t dx,int64_t dy,int64_t length,int64_t half,rmgui_path_cap_t cap)
{
    if(cap==RMGUI_PATH_CAP_BUTT)return 0;
    if(cap==RMGUI_PATH_CAP_ROUND)return circle(s,count,p,half);
    int64_t ex=length?dx*half/length:half,ey=length?dy*half/length:0;
    rmgui_draw_point_t corners[4];
    if(point_checked(p.x_q16-ex-ey,p.y_q16-ey+ex,&corners[0])!=0 ||
        point_checked(p.x_q16-ex+ey,p.y_q16-ey-ex,&corners[1])!=0 ||
        point_checked(p.x_q16+ex+ey,p.y_q16+ey-ex,&corners[2])!=0 ||
        point_checked(p.x_q16+ex-ey,p.y_q16+ey+ex,&corners[3])!=0)return -1;
    return polygon(s,count,corners,4);
}

static int stroke_geometry(rmgui_path_scratch_t *s,size_t n,
    const rmgui_path_stroke_t *style,size_t *count)
{
    int64_t period;
    if(!style_valid(style,&period))return -1;
    *count=0;
    size_t first=0;
    while(first<n) {
        size_t end=first+1;
        while(end<n && !s->vertices[end].move)++end;
        int closed=end>first+1 &&
            s->vertices[first].point.x_q16==s->vertices[end-1].point.x_q16 &&
            s->vertices[first].point.y_q16==s->vertices[end-1].point.y_q16;
        int64_t phase=period==0?0:style->dash_offset_q16%period;
        if(phase<0)phase+=period;
        size_t dash=0;
        int on=1;
        if(period!=0) {
            while(phase>=style->dashes_q16[dash] &&
                (phase>0 || style->dashes_q16[dash]>0)) {
                phase-=style->dashes_q16[dash];
                dash=(dash+1)%style->dash_count; on=!on;
            }
        }
        int64_t remaining=period==0?0:style->dashes_q16[dash]-phase;
        int merge_closed=0;
        if(period!=0 && closed && on) {
            int64_t tail=style->dash_offset_q16%period;
            if(tail<0)tail+=period;
            for(size_t i=first+1;i<end;++i) {
                int64_t dx,dy;
                int64_t step=direction(s->vertices[i-1].point,s->vertices[i].point,&dx,&dy)%period;
                tail=step>=period-tail?tail-(period-step):tail+step;
            }
            tail=tail==0?period-1:tail-1;
            size_t index=0;
            int tail_on=1;
            while(tail>=style->dashes_q16[index]) {
                tail-=style->dashes_q16[index];
                index=(index+1)%style->dash_count;tail_on=!tail_on;
            }
            merge_closed=tail_on;
        }
        for(size_t i=first+1;i<end;++i) {
            rmgui_draw_point_t a=s->vertices[i-1].point,b=s->vertices[i].point;
            if(period==0) {
                rmgui_path_cap_t ca=!closed && i==first+1?style->cap:RMGUI_PATH_CAP_BUTT;
                rmgui_path_cap_t cb=!closed && i+1==end?style->cap:RMGUI_PATH_CAP_BUTT;
                if(segment(s,count,a,b,((int64_t)style->width_q16+1)/2,ca,cb)!=0)return -1;
                if(i+1<end && join(s,count,a,b,s->vertices[i+1].point,style)!=0)return -1;
            } else {
                int64_t dx,dy;
                int64_t length=direction(a,b,&dx,&dy);
                int64_t distance=0;
                while(distance<length || (distance==length && i+1==end && remaining==0)) {
                    int64_t step=remaining<length-distance?remaining:length-distance;
                    rmgui_draw_point_t p=interpolate(a,b,distance,length);
                    rmgui_draw_point_t q=interpolate(a,b,distance+step,length);
                    rmgui_path_cap_t ca=(distance==0 && i==first+1) ||
                        remaining==style->dashes_q16[dash]?style->cap:RMGUI_PATH_CAP_BUTT;
                    rmgui_path_cap_t cb=step==remaining ||
                        (distance+step==length && i+1==end)?style->cap:RMGUI_PATH_CAP_BUTT;
                    if(merge_closed && distance==0 && i==first+1)ca=RMGUI_PATH_CAP_BUTT;
                    if(merge_closed && distance+step==length && i+1==end)cb=RMGUI_PATH_CAP_BUTT;
                    if(on) {
                        int result=step==0
                            ?dash_dot(s,count,p,dx,dy,length,((int64_t)style->width_q16+1)/2,style->cap)
                            :segment(s,count,p,q,((int64_t)style->width_q16+1)/2,ca,cb);
                        if(result!=0)return -1;
                    }
                    distance+=step; remaining-=step;
                    if(remaining==0) {
                        dash=(dash+1)%style->dash_count;on=!on;
                        remaining=style->dashes_q16[dash];
                    }
                }
                if(on && remaining!=style->dashes_q16[dash] && i+1<end &&
                    join(s,count,a,b,s->vertices[i+1].point,style)!=0)return -1;
            }
        }
        if((period==0 || merge_closed) && closed && end>first+2 &&
            join(s,count,s->vertices[end-2].point,s->vertices[first].point,
                s->vertices[first+1].point,style)!=0)return -1;
        first=end;
    }
    return 0;
}

int rmgui_path_fill(rmgui_fb_t *fb,rmgui_rect_t clip,const rmgui_path_t *path,
    rmgui_draw_fill_rule_t rule,rmgui_color_t color,rmgui_draw_mode_t mode,
    rmgui_path_scratch_t *scratch)
{
    size_t count;
    if(flatten(path,scratch,&count)!=0)return -1;
    return rmgui_draw_aa_contours(fb,clip,scratch->vertices,count,rule,color,mode,
        scratch->crossings,scratch->crossing_capacity);
}

int rmgui_path_stroke(rmgui_fb_t *fb,rmgui_rect_t clip,const rmgui_path_t *path,
    const rmgui_path_stroke_t *style,rmgui_color_t color,rmgui_draw_mode_t mode,
    rmgui_path_scratch_t *scratch)
{
    size_t count,geometry;
    if(flatten(path,scratch,&count)!=0 || stroke_geometry(scratch,count,style,&geometry)!=0)return -1;
    return rmgui_draw_aa_contours(fb,clip,scratch->geometry,geometry,
        RMGUI_DRAW_FILL_NONZERO,color,mode,scratch->crossings,scratch->crossing_capacity);
}

static int target_invalid(rmgui_target_t *target)
{
    if(target!=NULL && target->kind==RMGUI_TARGET_RECORD && target->destination.record!=NULL) {
        rmgui_draw_stream_t *s=target->destination.record;
        if(s->status==RMGUI_TARGET_OK) {
            s->status=s->phase==0?RMGUI_TARGET_INVALID:RMGUI_TARGET_STATE;
            s->operation="path arguments";
        }
    }
    return -1;
}

int rmgui_path_fill_to(rmgui_target_t *target,rmgui_rect_t clip,const rmgui_path_t *path,
    rmgui_draw_fill_rule_t rule,rmgui_color_t color,rmgui_draw_mode_t mode,
    rmgui_path_scratch_t *scratch)
{
    size_t count;
    if(target==NULL || flatten(path,scratch,&count)!=0)return target_invalid(target);
    return rmgui_draw_aa_contours_to(target,clip,scratch->vertices,count,rule,color,mode,
        scratch->crossings,scratch->crossing_capacity);
}

int rmgui_path_stroke_to(rmgui_target_t *target,rmgui_rect_t clip,const rmgui_path_t *path,
    const rmgui_path_stroke_t *style,rmgui_color_t color,rmgui_draw_mode_t mode,
    rmgui_path_scratch_t *scratch)
{
    size_t count,geometry;
    if(target==NULL || flatten(path,scratch,&count)!=0 ||
        stroke_geometry(scratch,count,style,&geometry)!=0)return target_invalid(target);
    return rmgui__draw_aa_contours_to_op(target,clip,scratch->geometry,geometry,
        RMGUI_DRAW_FILL_NONZERO,color,mode,scratch->crossings,scratch->crossing_capacity,
        RMGUI_CMD_PATH_STROKE);
}
