#include "image_svg_internal.h"
#include <ctype.h>
#include <limits.h>
typedef struct { rmgui_path_t *path; int range; } svg_geometry;

static int point(svg_matrix m, double x, double y, rmgui_draw_point_t *out)
{
    double tx=m.a*x+m.c*y+m.e,ty=m.b*x+m.d*y+m.f;
    if (!isfinite(tx) || !isfinite(ty) || tx<-32768 || ty<-32768 ||
        tx>32767.99998 || ty>32767.99998) return -1;
    *out=(rmgui_draw_point_t){(int32_t)floor(tx*65536+0.5),(int32_t)floor(ty*65536+0.5)};
    return 0;
}
static int emit(svg_geometry *geometry, svg_matrix m, int verb, const double *v)
{
    rmgui_path_t *path=geometry->path;
    if (!path) return 0;
    rmgui_draw_point_t p[3];
    size_t count=verb==RMGUI_PATH_CLOSE?0:verb==RMGUI_PATH_CUBIC?3:verb==RMGUI_PATH_QUAD?2:1;
    for (size_t i=0;i<count;++i) if (point(m,v[i*2],v[i*2+1],&p[i])!=0) {
        geometry->range=1; return -1;
    }
    switch (verb) {
    case RMGUI_PATH_MOVE: return rmgui_path_move_to(path,p[0]);
    case RMGUI_PATH_LINE: return rmgui_path_line_to(path,p[0]);
    case RMGUI_PATH_QUAD: return rmgui_path_quad_to(path,p[0],p[1]);
    case RMGUI_PATH_CUBIC: return rmgui_path_cubic_to(path,p[0],p[1],p[2]);
    default: return rmgui_path_close(path);
    }
}
static int line(svg_geometry *path, svg_matrix m, int move, double x, double y)
{
    double v[2]={x,y};
    return emit(path,m,move?RMGUI_PATH_MOVE:RMGUI_PATH_LINE,v);
}
static int ellipse_arc(svg_geometry *path, svg_matrix m, double cx, double cy,
    double rx, double ry, double rotation, double start, double sweep, double ex, double ey)
{
    if (!path->path) return 0;
    double co=cos(rotation),si=sin(rotation);
    double bound=(fabs(m.a)+fabs(m.b)+fabs(m.c)+fabs(m.d))*fmax(rx,ry);
    if (!isfinite(bound) || bound>1e12) { path->range=1; return -1; }
    /* Chord sagitta <= 1/2048 device pixel before Q16 rounding. */
    double requested=ceil(fabs(sweep)*sqrt(fmax(bound,1)*256));
    if (requested<1) requested=1;
    if (requested>(double)(path->path->command_capacity-path->path->command_count)) return -1;
    size_t steps=(size_t)requested;
    for (size_t i=1;i<steps;++i) {
        double angle=start+sweep*(double)i/(double)steps;
        double x=rx*cos(angle),y=ry*sin(angle);
        if (line(path,m,0,cx+co*x-si*y,cy+si*x+co*y)!=0) return -1;
    }
    return line(path,m,0,ex,ey);
}
static int arc(svg_geometry *path, svg_matrix m, double ax, double ay,
    double rx, double ry, double rotation, int large, int sweep, double bx, double by)
{
    if (rx<0 || ry<0) return -1;
    if (ax==bx && ay==by) return 0;
    if (rx==0 || ry==0) return line(path,m,0,bx,by);
    if (!path->path) return 0;
    rotation=fmod(rotation,360)*SVG_PI/180;
    double co=cos(rotation),si=sin(rotation),dx=(ax-bx)/2,dy=(ay-by)/2;
    double x=co*dx+si*dy,y=-si*dx+co*dy;
    double lambda=(x/rx)*(x/rx)+(y/ry)*(y/ry);
    if (!isfinite(lambda)) { path->range=1; return -1; }
    if (lambda>1) { double gain=sqrt(lambda); rx*=gain; ry*=gain; }
    double nx=x/rx,ny=y/ry,norm=nx*nx+ny*ny;
    if (norm==0 || !isfinite(norm)) { path->range=1; return -1; }
    double gain=sqrt(fmax(0,(1-norm)/norm));
    if (large==sweep) gain=-gain;
    double ux=gain*ny,uy=-gain*nx;
    double cx=(ax+bx)/2+co*rx*ux-si*ry*uy;
    double cy=(ay+by)/2+si*rx*ux+co*ry*uy;
    double start=atan2(ny-uy,nx-ux),end=atan2(-ny-uy,-nx-ux);
    double delta=fmod(end-start,2*SVG_PI);
    if (sweep && delta<0) delta+=2*SVG_PI;
    if (!sweep && delta>0) delta-=2*SVG_PI;
    return ellipse_arc(path,m,cx,cy,rx,ry,rotation,start,delta,bx,by);
}
static void skip(svg_span *s)
{
    while (s->n && (isspace((unsigned char)*s->p) || *s->p==',')) { ++s->p; --s->n; }
}
static int flag(svg_span *s, int *out)
{
    skip(s);
    if (!s->n || (*s->p!='0' && *s->p!='1')) return -1;
    *out=*s->p-'0'; ++s->p; --s->n; return 0;
}
static int path_data(svg_span s, svg_matrix matrix, svg_geometry *path)
{
    char command=0,previous=0;
    double x=0,y=0,sx=0,sy=0,cx=0,cy=0;
    int moved=0;
    skip(&s);
    while (s.n) {
        if (isalpha((unsigned char)*s.p)) { command=*s.p; ++s.p; --s.n; }
        else if (!command) return -1;
        char upper=(char)toupper((unsigned char)command);
        int relative=islower((unsigned char)command);
        if (!moved && upper!='M') return -1;
        if (upper=='Z') {
            if (emit(path,matrix,RMGUI_PATH_CLOSE,NULL)!=0) return -1;
            x=sx; y=sy; previous='Z'; command=0; skip(&s); continue;
        }
        double v[6]={0};
        size_t count=upper=='H'||upper=='V'?1:upper=='M'||upper=='L'||upper=='T'?2:
            upper=='S'||upper=='Q'?4:upper=='C'?6:upper=='A'?0:SIZE_MAX;
        if (count==SIZE_MAX) return -1;
        if (upper=='A') {
            double rx,ry,rotation,bx,by;
            int large,sweep;
            if (rmgui__svg_number(&s,&rx)!=0 || rmgui__svg_number(&s,&ry)!=0 || rmgui__svg_number(&s,&rotation)!=0 ||
                flag(&s,&large)!=0 || flag(&s,&sweep)!=0 || rmgui__svg_number(&s,&bx)!=0 || rmgui__svg_number(&s,&by)!=0)
                return -1;
            if (relative) { bx+=x; by+=y; }
            if (arc(path,matrix,x,y,rx,ry,rotation,large,sweep,bx,by)!=0) return -1;
            x=bx; y=by;
        } else {
            for (size_t i=0;i<count;++i) if (rmgui__svg_number(&s,&v[i])!=0) return -1;
            if (upper=='H') { v[0]+=relative?x:0; v[1]=y; count=2; }
            else if (upper=='V') { v[1]=v[0]+(relative?y:0); v[0]=x; count=2; }
            else if (relative) for (size_t i=0;i<count;i+=2) { v[i]+=x; v[i+1]+=y; }
            int verb=RMGUI_PATH_LINE;
            if (upper=='M') {
                verb=RMGUI_PATH_MOVE; sx=v[0]; sy=v[1]; moved=1;
                command=relative?'l':'L';
            } else if (upper=='C') verb=RMGUI_PATH_CUBIC;
            else if (upper=='Q') verb=RMGUI_PATH_QUAD;
            else if (upper=='S') {
                v[4]=v[2]; v[5]=v[3]; v[2]=v[0]; v[3]=v[1];
                v[0]=(previous=='C'||previous=='S')?2*x-cx:x;
                v[1]=(previous=='C'||previous=='S')?2*y-cy:y;
                count=6; verb=RMGUI_PATH_CUBIC;
            } else if (upper=='T') {
                v[2]=v[0]; v[3]=v[1];
                v[0]=(previous=='Q'||previous=='T')?2*x-cx:x;
                v[1]=(previous=='Q'||previous=='T')?2*y-cy:y;
                count=4; verb=RMGUI_PATH_QUAD;
            }
            if (emit(path,matrix,verb,v)!=0) return -1;
            if (verb==RMGUI_PATH_CUBIC || verb==RMGUI_PATH_QUAD) { cx=v[count-4]; cy=v[count-3]; }
            x=v[count-2]; y=v[count-1];
        }
        if (!isfinite(x) || !isfinite(y) || !isfinite(cx) || !isfinite(cy)) return -1;
        previous=upper; skip(&s);
    }
    return 0;
}
static int value(const svg_node *node, const char *key, double fallback, double *out)
{
    svg_span s=rmgui__svg_attribute(node,key);
    *out=fallback;
    return s.n?rmgui__svg_scalar(s,out):0;
}
static int geometry(const svg_node *node, svg_matrix matrix, svg_geometry *path)
{
    double x,y,w,h,rx,ry;
    switch (node->kind) {
    case SVG_PATH: return path_data(rmgui__svg_attribute(node,"d"),matrix,path);
    case SVG_RECT:
        if (value(node,"x",0,&x)!=0 || value(node,"y",0,&y)!=0 ||
            value(node,"width",0,&w)!=0 || value(node,"height",0,&h)!=0 ||
            value(node,"rx",-1,&rx)!=0 || value(node,"ry",-1,&ry)!=0 || w<0 || h<0) return -1;
        if (rx<0 && rmgui__svg_attribute(node,"rx").n) return -1;
        if (ry<0 && rmgui__svg_attribute(node,"ry").n) return -1;
        if (!w || !h) return 0;
        if (rx<0) rx=ry<0?0:ry;
        if (ry<0) ry=rx;
        rx=fmin(rx,w/2); ry=fmin(ry,h/2);
        if (line(path,matrix,1,x+rx,y)!=0 || line(path,matrix,0,x+w-rx,y)!=0 ||
            arc(path,matrix,x+w-rx,y,rx,ry,0,0,1,x+w,y+ry)!=0 ||
            line(path,matrix,0,x+w,y+h-ry)!=0 || arc(path,matrix,x+w,y+h-ry,rx,ry,0,0,1,x+w-rx,y+h)!=0 ||
            line(path,matrix,0,x+rx,y+h)!=0 || arc(path,matrix,x+rx,y+h,rx,ry,0,0,1,x,y+h-ry)!=0 ||
            line(path,matrix,0,x,y+ry)!=0 || arc(path,matrix,x,y+ry,rx,ry,0,0,1,x+rx,y)!=0) return -1;
        return emit(path,matrix,RMGUI_PATH_CLOSE,NULL);
    case SVG_CIRCLE: case SVG_ELLIPSE:
        if (value(node,"cx",0,&x)!=0 || value(node,"cy",0,&y)!=0 ||
            value(node,node->kind==SVG_CIRCLE?"r":"rx",0,&rx)!=0 ||
            value(node,"ry",0,&ry)!=0 || rx<0 || ry<0) return -1;
        if (node->kind==SVG_CIRCLE) ry=rx;
        if (!rx || !ry) return 0;
        if (line(path,matrix,1,x+rx,y)!=0 ||
            ellipse_arc(path,matrix,x,y,rx,ry,0,0,2*SVG_PI,x+rx,y)!=0) return -1;
        return emit(path,matrix,RMGUI_PATH_CLOSE,NULL);
    case SVG_LINE:
        if (value(node,"x1",0,&x)!=0 || value(node,"y1",0,&y)!=0 ||
            value(node,"x2",0,&w)!=0 || value(node,"y2",0,&h)!=0 ||
            line(path,matrix,1,x,y)!=0 || line(path,matrix,0,w,h)!=0) return -1;
        return 0;
    case SVG_POLYLINE: case SVG_POLYGON: {
        svg_span s=rmgui__svg_attribute(node,"points"); int first=1;
        skip(&s);
        while (s.n) {
            if (rmgui__svg_number(&s,&x)!=0 || rmgui__svg_number(&s,&y)!=0 || line(path,matrix,first,x,y)!=0) return -1;
            first=0; skip(&s);
        }
        return !first && node->kind==SVG_POLYGON?emit(path,matrix,RMGUI_PATH_CLOSE,NULL):0;
    }
    default: return 0;
    }
}
int rmgui__svg_geometry(const svg_node *node, svg_matrix matrix, rmgui_path_t *path)
{
    if (path) { path->command_count=0; path->point_count=0; }
    svg_geometry context={path,0};
    int result=geometry(node,matrix,&context);
    return context.range?-2:result;
}
static int property_number(const svg_node *node, const char *key, double *out)
{
    svg_span s=rmgui__svg_property(node,key);
    if (!s.n || rmgui__svg_equal(s,"inherit")) return 0;
    return rmgui__svg_scalar(s,out);
}
int rmgui__svg_style_node(const svg_node *node, const svg_style *parent, svg_style *out)
{
    svg_style style=*parent;
    svg_span s=rmgui__svg_property(node,"fill"); if (s.n && !rmgui__svg_equal(s,"inherit")) style.fill=s;
    s=rmgui__svg_property(node,"stroke"); if (s.n && !rmgui__svg_equal(s,"inherit")) style.stroke=s;
    s=rmgui__svg_property(node,"color"); if (s.n && !rmgui__svg_equal(s,"inherit") && !rmgui__svg_equal(s,"currentColor")) style.color=s;
    s=rmgui__svg_property(node,"stroke-dasharray"); if (s.n && !rmgui__svg_equal(s,"inherit")) style.dash=s;
    if (property_number(node,"stroke-width",&style.width)!=0 ||
        property_number(node,"stroke-miterlimit",&style.miter)!=0 ||
        property_number(node,"stroke-dashoffset",&style.dash_offset)!=0 ||
        property_number(node,"fill-opacity",&style.fill_opacity)!=0 ||
        property_number(node,"stroke-opacity",&style.stroke_opacity)!=0 ||
        style.width<0 || style.miter<1) return -1;
    style.fill_opacity=fmax(0,fmin(1,style.fill_opacity));
    style.stroke_opacity=fmax(0,fmin(1,style.stroke_opacity));
    s=rmgui__svg_property(node,"stroke-linecap");
    if (s.n && !rmgui__svg_equal(s,"inherit")) {
        if (rmgui__svg_equal(s,"butt")) style.cap=RMGUI_PATH_CAP_BUTT;
        else if (rmgui__svg_equal(s,"round")) style.cap=RMGUI_PATH_CAP_ROUND;
        else if (rmgui__svg_equal(s,"square")) style.cap=RMGUI_PATH_CAP_SQUARE;
        else return -1;
    }
    s=rmgui__svg_property(node,"stroke-linejoin");
    if (s.n && !rmgui__svg_equal(s,"inherit")) {
        if (rmgui__svg_equal(s,"miter")) style.join=RMGUI_PATH_JOIN_MITER;
        else if (rmgui__svg_equal(s,"round")) style.join=RMGUI_PATH_JOIN_ROUND;
        else if (rmgui__svg_equal(s,"bevel")) style.join=RMGUI_PATH_JOIN_BEVEL;
        else return -1;
    }
    s=rmgui__svg_property(node,"fill-rule");
    if (s.n && !rmgui__svg_equal(s,"inherit")) {
        if (rmgui__svg_equal(s,"nonzero")) style.rule=RMGUI_DRAW_FILL_NONZERO;
        else if (rmgui__svg_equal(s,"evenodd")) style.rule=RMGUI_DRAW_FILL_EVEN_ODD;
        else return -1;
    }
    s=rmgui__svg_property(node,"visibility");
    if (s.n && !rmgui__svg_equal(s,"inherit")) {
        if (rmgui__svg_equal(s,"visible")) style.hidden=0;
        else if (rmgui__svg_equal(s,"hidden") || rmgui__svg_equal(s,"collapse")) style.hidden=1;
        else return -1;
    }
    svg_matrix transform;
    if (rmgui__svg_transform(rmgui__svg_property(node,"transform"),&transform)!=0) return -1;
    style.matrix=rmgui__svg_multiply(parent->matrix,transform);
    *out=style; return 0;
}
int rmgui__svg_validate_node(const svg_node *node, rmgui_svg_diagnostic_t *diagnostic)
{
    svg_style initial={0},style;
    initial.matrix=rmgui__svg_identity(); initial.width=1; initial.miter=4;
    initial.fill_opacity=initial.stroke_opacity=1;
    if (rmgui__svg_style_node(node,&initial,&style)!=0 || rmgui__svg_geometry(node,rmgui__svg_identity(),NULL)!=0)
        return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid SVG geometry or presentation value");
    static const char *const paints[]={"fill","stroke","color","stop-color"};
    for (size_t i=0;i<sizeof paints/sizeof paints[0];++i) {
        svg_span s=rmgui__svg_property(node,paints[i]); rmgui_color_t color;
        if (!s.n || rmgui__svg_equal(s,"inherit") || rmgui__svg_equal(s,"currentColor")) continue;
        if (s.n>5 && memcmp(s.p,"url(#",5)==0 && s.p[s.n-1]==')') continue;
        if (rmgui__svg_color(s,(svg_span){"black",5},&color)!=0)
            return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid SVG colour");
    }
    static const char *const numbers[]={"opacity","stop-opacity","stroke-dashoffset","x","y","x1","y1","x2","y2","cx","cy","r","rx","ry","fx","fy","fr","offset"};
    for (size_t i=0;i<sizeof numbers/sizeof numbers[0];++i) {
        svg_span s=rmgui__svg_property(node,numbers[i]); double number;
        if (!s.n) continue;
        if (s.p[s.n-1]=='%' && (node->kind==SVG_LINEAR || node->kind==SVG_RADIAL || node->kind==SVG_STOP)) --s.n;
        if (rmgui__svg_scalar(s,&number)!=0)
            return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid SVG numeric value");
    }
    svg_span s=rmgui__svg_property(node,"stroke-dasharray");
    if (s.n && !rmgui__svg_equal(s,"none") && !rmgui__svg_equal(s,"inherit")) {
        double total=0;
        while (s.n) {
            double number;
            if (rmgui__svg_number(&s,&number)!=0 || number<0) return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid dash array");
            total+=number; skip(&s);
        }
        if (!isfinite(total)) return rmgui__svg_issue(diagnostic,RMGUI_SVG_RANGE,node->offset,"Dash array overflow");
    }
    s=rmgui__svg_attribute(node,"gradientTransform"); svg_matrix matrix;
    if (rmgui__svg_transform(s,&matrix)!=0) return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid gradient transform");
    s=rmgui__svg_attribute(node,"gradientUnits");
    if (s.n && !rmgui__svg_equal(s,"objectBoundingBox") && !rmgui__svg_equal(s,"userSpaceOnUse"))
        return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid gradient units");
    s=rmgui__svg_attribute(node,"spreadMethod");
    if (s.n && !rmgui__svg_equal(s,"pad") && !rmgui__svg_equal(s,"reflect") && !rmgui__svg_equal(s,"repeat"))
        return rmgui__svg_issue(diagnostic,RMGUI_SVG_MALFORMED,node->offset,"Invalid gradient spread");
    s=rmgui__svg_attribute(node,"preserveAspectRatio");
    if (s.n && !rmgui__svg_equal(s,"xMidYMid meet") && !rmgui__svg_equal(s,"xMidYMid") && !rmgui__svg_equal(s,"none"))
        rmgui__svg_issue(diagnostic,RMGUI_SVG_UNSUPPORTED,node->offset,"Only centred meet or none aspect ratios are supported");
    if (rmgui__svg_attribute(node,"fr").n) rmgui__svg_issue(diagnostic,RMGUI_SVG_UNSUPPORTED,node->offset,"Radial focal radius is unsupported");
    s=rmgui__svg_property(node,"display");
    if (s.n && !rmgui__svg_equal(s,"none") && !rmgui__svg_equal(s,"inline"))
        rmgui__svg_issue(diagnostic,RMGUI_SVG_UNSUPPORTED,node->offset,"Unsupported display value");
    if (node->kind==SVG_SVG && node->parent!=SIZE_MAX)
        rmgui__svg_issue(diagnostic,RMGUI_SVG_UNSUPPORTED,node->offset,"Nested SVG viewports are unsupported");
    return 0;
}
