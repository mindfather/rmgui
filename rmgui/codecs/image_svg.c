#include "image_svg_internal.h"
#include <limits.h>
#include <stdlib.h>

typedef struct {
    size_t node, next;
    svg_style style;
    rmgui_target_t target, parent_target;
    rmgui_fb_t layer;
    int origin_x, origin_y, parent_x, parent_y, entered, used;
    double opacity;
    svg_arena saved_pixels;
} svg_frame;
typedef struct {
    const rmgui_svg_t *doc;
    rmgui_rect_t viewport, clip;
    rmgui_path_t path;
    rmgui_path_scratch_t scratch;
    rmgui_draw_vertex_t *capture;
    size_t vertex_capacity;
    int32_t *dashes;
    size_t dash_capacity;
    rmgui_gradient_stop_t *stops;
    size_t stop_capacity;
    svg_arena pixels;
    rmgui_svg_diagnostic_t *diagnostic;
    int dry;
} svg_painter;
typedef struct {
    svg_matrix inverse;
    double x1,y1,x2,y2,r,fx,fy;
    size_t count;
    int radial, spread;
} svg_gradient;

static int fail(svg_painter *p, unsigned flag, size_t offset, const char *message)
{
    return rmgui__svg_issue(p->diagnostic,flag,offset,message);
}
static int inverse(svg_matrix m, svg_matrix *out)
{
    double determinant=m.a*m.d-m.b*m.c;
    if (!isfinite(determinant) || fabs(determinant)<1e-30) return -1;
    svg_matrix result={m.d/determinant,-m.b/determinant,-m.c/determinant,m.a/determinant,0,0};
    result.e=-result.a*m.e-result.c*m.f; result.f=-result.b*m.e-result.d*m.f;
    *out=result; return 0;
}
static size_t reference(const rmgui_svg_t *doc, svg_span id)
{
    const svg_node *nodes=doc->nodes;
    if (!id.n || *id.p!='#') return SIZE_MAX;
    ++id.p; --id.n;
    for (size_t i=0;i<doc->count;++i) {
        svg_span name=rmgui__svg_attribute(&nodes[i],"id");
        if (name.n==id.n && name.n && memcmp(name.p,id.p,name.n)==0) return i;
    }
    return SIZE_MAX;
}
static int number(const svg_node *node, const char *key, double fallback, double *out)
{
    svg_span s=rmgui__svg_property(node,key);
    *out=fallback;
    return s.n?rmgui__svg_scalar(s,out):0;
}
static int coordinate(const svg_node *node, const char *key, double fallback,
    double percent_extent, double percent_origin, double *out)
{
    svg_span s=rmgui__svg_attribute(node,key);
    *out=fallback;
    if (!s.n) return 0;
    int percent=s.p[s.n-1]=='%'; if (percent) --s.n;
    double value;
    if (rmgui__svg_scalar(s,&value)!=0) return -1;
    *out=percent?percent_origin+value*percent_extent/100:value;
    return isfinite(*out)?0:-1;
}
static svg_span inherited_color(const rmgui_svg_t *doc, size_t index)
{
    const svg_node *nodes=doc->nodes;
    for (size_t count=0;index!=SIZE_MAX && count<doc->count;++count) {
        svg_span s=rmgui__svg_property(&nodes[index],"color");
        if (s.n && !rmgui__svg_equal(s,"inherit") && !rmgui__svg_equal(s,"currentColor")) return s;
        index=nodes[index].parent;
    }
    return (svg_span){"black",5};
}
static int gradient(svg_painter *p, svg_span paint, svg_matrix matrix,
    const double box[4], svg_gradient *out)
{
    svg_span id={paint.p+4,paint.n-5};
    size_t index=reference(p->doc,id);
    const svg_node *nodes=p->doc->nodes;
    if (index==SIZE_MAX || (nodes[index].kind!=SVG_LINEAR && nodes[index].kind!=SVG_RADIAL))
        return fail(p,RMGUI_SVG_REFERENCE,0,"Missing gradient reference");
    const svg_node *node=&nodes[index];
    int user=rmgui__svg_equal(rmgui__svg_attribute(node,"gradientUnits"),"userSpaceOnUse");
    double width=user?p->doc->view_box[2]:1,height=user?p->doc->view_box[3]:1;
    double origin_x=user?p->doc->view_box[0]:0,origin_y=user?p->doc->view_box[1]:0;
    svg_gradient g={0}; g.radial=node->kind==SVG_RADIAL;
    if (g.radial) {
        if (coordinate(node,"cx",origin_x+width/2,width,origin_x,&g.x1)!=0 ||
            coordinate(node,"cy",origin_y+height/2,height,origin_y,&g.y1)!=0 ||
            coordinate(node,"r",user?sqrt(width*width+height*height)/sqrt(8.0):0.5,
                sqrt((width*width+height*height)/2),0,&g.r)!=0 ||
            coordinate(node,"fx",g.x1,width,origin_x,&g.fx)!=0 ||
            coordinate(node,"fy",g.y1,height,origin_y,&g.fy)!=0 || g.r<0)
            return fail(p,RMGUI_SVG_RANGE,node->offset,"Invalid radial gradient coordinates");
    } else if (coordinate(node,"x1",origin_x,width,origin_x,&g.x1)!=0 ||
        coordinate(node,"y1",origin_y,height,origin_y,&g.y1)!=0 ||
        coordinate(node,"x2",origin_x+width,width,origin_x,&g.x2)!=0 ||
        coordinate(node,"y2",origin_y,height,origin_y,&g.y2)!=0)
        return fail(p,RMGUI_SVG_RANGE,node->offset,"Invalid linear gradient coordinates");
    svg_matrix transform;
    if (rmgui__svg_transform(rmgui__svg_attribute(node,"gradientTransform"),&transform)!=0)
        return fail(p,RMGUI_SVG_RANGE,node->offset,"Invalid gradient transform");
    if (!user) {
        svg_matrix bounds={box[2],0,0,box[3],box[0],box[1]};
        matrix=rmgui__svg_multiply(matrix,bounds);
    }
    matrix=rmgui__svg_multiply(matrix,transform);
    if (inverse(matrix,&g.inverse)!=0) return fail(p,RMGUI_SVG_RANGE,node->offset,"Singular gradient transform");
    svg_span spread=rmgui__svg_attribute(node,"spreadMethod");
    g.spread=rmgui__svg_equal(spread,"repeat")?1:rmgui__svg_equal(spread,"reflect")?2:0;
    svg_span current=inherited_color(p->doc,index);
    double last=0;
    for (size_t i=index+1;i<node->end;i=nodes[i].end) {
        if (nodes[i].kind!=SVG_STOP) continue;
        if (g.count>=p->stop_capacity || g.count>=INT_MAX) return fail(p,RMGUI_SVG_STORAGE,nodes[i].offset,"Gradient stop storage exhausted");
        double position=0,opacity=1;
        svg_span s=rmgui__svg_attribute(&nodes[i],"offset");
        if (s.n) {
            int percent=s.p[s.n-1]=='%'; if (percent) --s.n;
            if (rmgui__svg_scalar(s,&position)!=0) return fail(p,RMGUI_SVG_RANGE,nodes[i].offset,"Invalid stop offset");
            if (percent) position/=100;
        }
        position=fmax(last,fmax(0,fmin(1,position))); last=position;
        s=rmgui__svg_property(&nodes[i],"stop-color"); if (!s.n) s=(svg_span){"black",5};
        rmgui_color_t color;
        svg_span stop_current=rmgui__svg_property(&nodes[i],"color");
        if (!stop_current.n || rmgui__svg_equal(stop_current,"inherit") || rmgui__svg_equal(stop_current,"currentColor")) stop_current=current;
        if (rmgui__svg_color(s,stop_current,&color)!=0 || number(&nodes[i],"stop-opacity",1,&opacity)!=0)
            return fail(p,RMGUI_SVG_MALFORMED,nodes[i].offset,"Invalid gradient stop");
        color.a=(uint8_t)floor(color.a*fmax(0,fmin(1,opacity))+0.5);
        p->stops[g.count++]=(rmgui_gradient_stop_t){(uint16_t)floor(position*65535+0.5),color};
    }
    *out=g; return 0;
}
static rmgui_color_t gradient_color(svg_painter *p, const svg_gradient *g, double x, double y)
{
    double px=g->inverse.a*x+g->inverse.c*y+g->inverse.e;
    double py=g->inverse.b*x+g->inverse.d*y+g->inverse.f;
    double t;
    if (g->radial) {
        if (g->r==0) t=1;
        else {
            double fx=(g->fx-g->x1)/g->r,fy=(g->fy-g->y1)/g->r;
            double norm=hypot(fx,fy);
            if (norm>=1) { fx*=0.999999/norm; fy*=0.999999/norm; }
            double dx=(px-g->x1)/g->r-fx,dy=(py-g->y1)/g->r-fy;
            double a=dx*dx+dy*dy,b=fx*dx+fy*dy;
            double root=sqrt(fmax(0,b*b+a*(1-fx*fx-fy*fy)));
            double distance=a>0?(-b+root)/a:0;
            t=distance>0?1/distance:0;
        }
    } else {
        double dx=g->x2-g->x1,dy=g->y2-g->y1,denominator=dx*dx+dy*dy;
        t=denominator?((px-g->x1)*dx+(py-g->y1)*dy)/denominator:1;
    }
    if (!isfinite(t)) t=0;
    if (g->spread==1) t-=floor(t);
    else if (g->spread==2) { t=fmod(t,2); if (t<0) t+=2; if (t>1) t=2-t; }
    t=fmax(0,fmin(1,t));
    return rmgui_gradient_color(p->stops,(int)g->count,(uint16_t)floor(t*65535+0.5));
}
static int q16(double value, int32_t *out)
{
    if (!isfinite(value) || value<-32768 || value>32767.99998) return -1;
    *out=(int32_t)floor(value*65536+0.5); return 0;
}
static int capture(svg_painter *p, const svg_style *style, int stroke, double scale,
    size_t *count)
{
    rmgui_draw_command_t command;
    rmgui_draw_stream_t stream={0};
    stream.commands=&command; stream.command_capacity=1;
    stream.payload=(unsigned char *)p->capture;
    stream.payload_capacity=p->vertex_capacity*sizeof *p->capture;
    rmgui_target_t target=rmgui_target_record(&stream,1,1);
    rmgui_rect_t clip={0,0,1,1};
    rmgui_color_t white={255,255,255,255};
    int result;
    if (stroke) {
        rmgui_path_stroke_t spec={0};
        spec.cap=(rmgui_path_cap_t)style->cap; spec.join=(rmgui_path_join_t)style->join;
        if (q16(style->width*scale,&spec.width_q16)!=0 || spec.width_q16<=0 ||
            q16(style->miter,&spec.miter_limit_q16)!=0 || q16(style->dash_offset*scale,&spec.dash_offset_q16)!=0)
            return fail(p,RMGUI_SVG_RANGE,0,"Stroke values exceed signed Q16");
        svg_span dash=rmgui__svg_trim(style->dash);
        if (dash.n && !rmgui__svg_equal(dash,"none")) {
            double sum=0;
            while (dash.n) {
                double value;
                if (spec.dash_count==p->dash_capacity)
                    return fail(p,RMGUI_SVG_STORAGE,0,"Dash storage exhausted");
                if (rmgui__svg_number(&dash,&value)!=0 ||
                    q16(value*scale,&p->dashes[spec.dash_count])!=0 ||
                    p->dashes[spec.dash_count]<0 || (value>0 && !p->dashes[spec.dash_count]))
                    return fail(p,RMGUI_SVG_RANGE,0,"Dash values exceed signed Q16 precision");
                sum+=value; ++spec.dash_count;
                dash=rmgui__svg_trim(dash); if (dash.n && *dash.p==',') { ++dash.p; --dash.n; dash=rmgui__svg_trim(dash); }
            }
            if (!sum) spec.dash_count=0;
            spec.dashes_q16=p->dashes;
        }
        result=rmgui_path_stroke_to(&target,clip,&p->path,&spec,white,RMGUI_DRAW_MODE_OVER,&p->scratch);
    } else result=rmgui_path_fill_to(&target,clip,&p->path,(rmgui_draw_fill_rule_t)style->rule,
        white,RMGUI_DRAW_MODE_OVER,&p->scratch);
    if (result!=0 || stream.status!=RMGUI_TARGET_OK)
        return fail(p,RMGUI_SVG_STORAGE,0,"Flattened contour storage exhausted");
    if (!stream.command_count) { *count=0; return 0; }
    rmgui_target_contour_args_t args;
    memcpy(&args,command.data,sizeof args);
    if (args.offset!=0 || args.count>p->vertex_capacity)
        return fail(p,RMGUI_SVG_STORAGE,0,"Contour capture storage exhausted");
    *count=(size_t)args.count; return 0;
}
static int transformed(svg_painter *p, size_t count, svg_matrix matrix, double scale, int ox, int oy)
{
    for (size_t i=0;i<count;++i) {
        double x=p->capture[i].point.x_q16/(65536*scale);
        double y=p->capture[i].point.y_q16/(65536*scale);
        if (q16(matrix.a*x+matrix.c*y+matrix.e-ox,&p->capture[i].point.x_q16)!=0 ||
            q16(matrix.b*x+matrix.d*y+matrix.f-oy,&p->capture[i].point.y_q16)!=0)
            return fail(p,RMGUI_SVG_RANGE,0,"Transformed geometry exceeds signed Q16");
    }
    return 0;
}
static rmgui_rect_t local_clip(svg_painter *p, int ox, int oy)
{
    rmgui_rect_t c=p->clip; c.x-=ox; c.y-=oy; return c;
}
static __attribute__((noinline)) int contour(svg_painter *p, svg_frame *frame, size_t count, svg_span paint,
    double opacity, const double box[4], int rule)
{
    rmgui_color_t color;
    rmgui_rect_t clip=local_clip(p,frame->origin_x,frame->origin_y);
    if (paint.n>5 && memcmp(paint.p,"url(#",5)==0) {
        svg_gradient g={0};
        if (gradient(p,paint,frame->style.matrix,box,&g)!=0) return -1;
        size_t width=(size_t)p->viewport.w,height=(size_t)p->viewport.h;
        svg_arena saved=p->pixels;
        uint8_t *pixels=rmgui__svg_take(&p->pixels,width*height,4);
        if (!pixels) return fail(p,RMGUI_SVG_STORAGE,0,"Gradient coverage storage exhausted");
        if (!p->dry) memset(pixels,0,width*height*4);
        rmgui_fb_t mask={p->viewport.w,p->viewport.h,pixels};
        int dx=frame->origin_x-p->viewport.x,dy=frame->origin_y-p->viewport.y;
        for (size_t i=0;i<count;++i) {
            int64_t x=(int64_t)p->capture[i].point.x_q16+(int64_t)dx*65536;
            int64_t y=(int64_t)p->capture[i].point.y_q16+(int64_t)dy*65536;
            if (x<INT32_MIN || x>INT32_MAX || y<INT32_MIN || y>INT32_MAX)
                return fail(p,RMGUI_SVG_RANGE,0,"Gradient geometry exceeds signed Q16");
            p->capture[i].point.x_q16=(int32_t)x; p->capture[i].point.y_q16=(int32_t)y;
        }
        rmgui_fb_t empty={0};
        rmgui_rect_t mask_clip=p->clip; mask_clip.x-=p->viewport.x; mask_clip.y-=p->viewport.y;
        if (rmgui_draw_aa_contours(p->dry?&empty:&mask,mask_clip,p->capture,count,
                (rmgui_draw_fill_rule_t)rule,(rmgui_color_t){255,255,255,255},RMGUI_DRAW_MODE_OVER,
                p->scratch.crossings,p->scratch.crossing_capacity)!=0)
            return fail(p,RMGUI_SVG_STORAGE,0,"Gradient crossings storage exhausted");
        if (!p->dry) for (int y=0;y<mask.height;++y) for (int x=0;x<mask.width;++x) {
            unsigned coverage=pixels[((size_t)y*width+(size_t)x)*4+3];
            if (!coverage) continue;
            color=gradient_color(p,&g,p->viewport.x+x+0.5,p->viewport.y+y+0.5);
            color.a=(uint8_t)floor(color.a*opacity*coverage/255+0.5);
            if (color.a) rmgui_draw_pixel_to(&frame->target,x-dx,y-dy,color);
        }
        p->pixels=saved;
    } else {
        if (rmgui__svg_color(paint,frame->style.color,&color)!=0) return fail(p,RMGUI_SVG_MALFORMED,0,"Invalid paint colour");
        color.a=(uint8_t)floor(color.a*opacity+0.5);
        if (p->dry) {
            rmgui_fb_t empty={0};
            if (rmgui_draw_aa_contours(&empty,clip,p->capture,count,(rmgui_draw_fill_rule_t)rule,
                color,RMGUI_DRAW_MODE_OVER,p->scratch.crossings,p->scratch.crossing_capacity)!=0)
                return fail(p,RMGUI_SVG_STORAGE,0,"Contour crossings storage exhausted");
            return 0;
        }
        if (rmgui_draw_aa_contours_to(&frame->target,clip,p->capture,count,
            (rmgui_draw_fill_rule_t)rule,color,RMGUI_DRAW_MODE_OVER,p->scratch.crossings,p->scratch.crossing_capacity)!=0)
            return fail(p,RMGUI_SVG_STORAGE,0,"Contour target storage exhausted");
    }
    return 0;
}
static __attribute__((noinline)) int shape(svg_painter *p, svg_frame *frame)
{
    const svg_node *node=(const svg_node *)p->doc->nodes+frame->node;
    if (frame->style.hidden) return 0;
    svg_matrix matrix=frame->style.matrix;
    double scale=fmax(1,fmax(hypot(matrix.a,matrix.b),hypot(matrix.c,matrix.d)));
    svg_matrix local={scale,0,0,scale,0,0};
    int result=rmgui__svg_geometry(node,local,&p->path);
    if (result) return fail(p,result==-2?RMGUI_SVG_RANGE:RMGUI_SVG_STORAGE,node->offset,
        result==-2?"Path coordinates exceed signed Q16":"Path storage exhausted");
    size_t count;
    if (capture(p,&frame->style,0,scale,&count)!=0) return -1;
    if (!count) return 0;
    double box[4]={1e100,1e100,-1e100,-1e100};
    for (size_t i=0;i<count;++i) {
        double x=p->capture[i].point.x_q16/(65536*scale),y=p->capture[i].point.y_q16/(65536*scale);
        box[0]=fmin(box[0],x); box[1]=fmin(box[1],y); box[2]=fmax(box[2],x); box[3]=fmax(box[3],y);
    }
    box[2]-=box[0]; box[3]-=box[1];
    if (!rmgui__svg_equal(frame->style.fill,"none")) {
        if (transformed(p,count,matrix,scale,frame->origin_x,frame->origin_y)!=0 ||
            contour(p,frame,count,frame->style.fill,frame->style.fill_opacity,box,frame->style.rule)!=0) return -1;
    }
    if (frame->style.width>0 && !rmgui__svg_equal(frame->style.stroke,"none")) {
        if (capture(p,&frame->style,1,scale,&count)!=0) return -1;
        if (transformed(p,count,matrix,scale,frame->origin_x,frame->origin_y)!=0 ||
            contour(p,frame,count,frame->style.stroke,frame->style.stroke_opacity,box,RMGUI_DRAW_FILL_NONZERO)!=0) return -1;
    }
    return 0;
}
static int initialize(svg_painter *p, const rmgui_svg_t *doc, rmgui_rect_t viewport,
    rmgui_rect_t clip, void *workspace, size_t capacity, int dry,
    rmgui_svg_diagnostic_t *diagnostic, svg_frame **frames)
{
    *p=(svg_painter){0}; p->doc=doc; p->viewport=viewport; p->clip=clip; p->dry=dry; p->diagnostic=diagnostic;
    svg_arena arena={workspace,capacity};
    *frames=rmgui__svg_take(&arena,doc->count+1,sizeof **frames);
    p->dash_capacity=doc->length/2+1;
    p->dashes=rmgui__svg_take(&arena,p->dash_capacity,sizeof *p->dashes);
    p->stop_capacity=doc->count;
    p->stops=rmgui__svg_take(&arena,p->stop_capacity,sizeof *p->stops);
    if (!*frames || !p->dashes || !p->stops) return fail(p,RMGUI_SVG_STORAGE,0,"SVG state storage exhausted");
    size_t unit=sizeof(rmgui_path_command_t)+3*sizeof(rmgui_draw_point_t)+
        17*sizeof(rmgui_draw_vertex_t)+8*sizeof(rmgui_draw_crossing_t)+6*_Alignof(max_align_t);
    size_t n=arena.n/2/unit;
    if (!n) return fail(p,RMGUI_SVG_STORAGE,0,"SVG geometry storage exhausted");
    p->path.commands=rmgui__svg_take(&arena,n,sizeof *p->path.commands); p->path.command_capacity=n;
    p->path.points=rmgui__svg_take(&arena,n*3,sizeof *p->path.points); p->path.point_capacity=n*3;
    p->scratch.vertices=rmgui__svg_take(&arena,n,sizeof *p->scratch.vertices); p->scratch.vertex_capacity=n;
    p->scratch.geometry=rmgui__svg_take(&arena,n*8,sizeof *p->scratch.geometry); p->scratch.geometry_capacity=n*8;
    p->scratch.crossings=rmgui__svg_take(&arena,n*8,sizeof *p->scratch.crossings); p->scratch.crossing_capacity=n*8;
    p->capture=rmgui__svg_take(&arena,n*8,sizeof *p->capture); p->vertex_capacity=n*8;
    p->pixels=arena; return 0;
}
int rmgui__svg_render(const rmgui_svg_t *doc, rmgui_target_t *target, rmgui_rect_t viewport,
    rmgui_rect_t clip, void *workspace, size_t capacity, int dry, rmgui_svg_diagnostic_t *diagnostic)
{
    svg_painter painter,*p=&painter;
    svg_frame *frames;
    if (initialize(p,doc,viewport,clip,workspace,capacity,dry,diagnostic,&frames)!=0) return -1;
    const svg_node *nodes=doc->nodes;
    svg_style initial={0};
    initial.fill=(svg_span){"black",5}; initial.stroke=(svg_span){"none",4}; initial.color=initial.fill;
    initial.width=1; initial.miter=4; initial.fill_opacity=initial.stroke_opacity=1;
    double sx=viewport.w/doc->view_box[2],sy=viewport.h/doc->view_box[3];
    int stretch=rmgui__svg_equal(rmgui__svg_attribute(nodes,"preserveAspectRatio"),"none");
    if (!stretch) sx=sy=fmin(sx,sy);
    initial.matrix=(svg_matrix){sx,0,0,sy,viewport.x+(viewport.w-doc->view_box[2]*sx)/2-doc->view_box[0]*sx,
        viewport.y+(viewport.h-doc->view_box[3]*sy)/2-doc->view_box[1]*sy};
    size_t depth=1;
    memset(&frames[0],0,sizeof frames[0]); frames[0].style=initial; frames[0].target=*target;
    while (depth) {
        svg_frame *f=&frames[depth-1]; const svg_node *node=&nodes[f->node];
        if (!f->entered) {
            f->entered=1; f->next=f->node+1; f->opacity=1;
            if (node->kind==SVG_UNKNOWN || (node->kind==SVG_SVG && f->node!=0) ||
                node->kind==SVG_DEFS || node->kind==SVG_LINEAR || node->kind==SVG_RADIAL || node->kind==SVG_STOP ||
                rmgui__svg_equal(rmgui__svg_property(node,"display"),"none")) { --depth; continue; }
            svg_style parent=f->style;
            if (rmgui__svg_style_node(node,&parent,&f->style)!=0 || number(node,"opacity",1,&f->opacity)!=0)
                return fail(p,RMGUI_SVG_MALFORMED,node->offset,"Invalid SVG presentation");
            f->opacity=fmax(0,fmin(1,f->opacity));
            f->saved_pixels=p->pixels;
            if (f->opacity<1) {
                size_t pixels=(size_t)viewport.w*(size_t)viewport.h;
                uint8_t *data=rmgui__svg_take(&p->pixels,pixels,4);
                if (!data) return fail(p,RMGUI_SVG_STORAGE,node->offset,"Opacity layer storage exhausted");
                if (!dry) memset(data,0,pixels*4);
                f->parent_target=f->target; f->parent_x=f->origin_x; f->parent_y=f->origin_y;
                f->layer=(rmgui_fb_t){viewport.w,viewport.h,data}; f->target=rmgui_target_cpu(&f->layer);
                f->origin_x=viewport.x; f->origin_y=viewport.y;
            }
            if (node->kind>=SVG_RECT && node->kind<=SVG_PATH && shape(p,f)!=0) return -1;
            if (node->kind==SVG_USE) {
                double x=0,y=0;
                if (number(node,"x",0,&x)!=0 || number(node,"y",0,&y)!=0)
                    return fail(p,RMGUI_SVG_RANGE,node->offset,"Invalid use coordinates");
                svg_matrix translation={1,0,0,1,x,y}; f->style.matrix=rmgui__svg_multiply(f->style.matrix,translation);
            }
        }
        size_t child=SIZE_MAX;
        if (node->kind==SVG_USE && !f->used) {
            f->used=1;
            svg_span href=rmgui__svg_attribute(node,"href"); if (!href.n) href=rmgui__svg_attribute(node,"xlink:href");
            child=reference(doc,href);
            if (child==SIZE_MAX) return fail(p,RMGUI_SVG_REFERENCE,node->offset,"Missing or external use reference");
            for (size_t i=0;i<depth;++i) if (frames[i].node==child)
                return fail(p,RMGUI_SVG_REFERENCE,node->offset,"Cyclic use reference");
        } else if (node->kind==SVG_G || node->kind==SVG_SVG) {
            if (f->next<node->end) { child=f->next; f->next=nodes[child].end; }
        }
        if (child!=SIZE_MAX) {
            if (depth>doc->count) return fail(p,RMGUI_SVG_REFERENCE,node->offset,"Reference depth exceeds document");
            svg_frame *next=&frames[depth++]; memset(next,0,sizeof *next);
            next->node=child; next->style=f->style; next->target=f->target;
            next->origin_x=f->origin_x; next->origin_y=f->origin_y; continue;
        }
        if (f->opacity<1 && !dry) {
            for (int y=0;y<viewport.h;++y) for (int x=0;x<viewport.w;++x) {
                const uint8_t *pixel=f->layer.pixels+((size_t)y*(size_t)viewport.w+(size_t)x)*4;
                unsigned alpha=pixel[3];
                unsigned red=alpha?((unsigned)pixel[0]*255+alpha/2)/alpha:0;
                unsigned green=alpha?((unsigned)pixel[1]*255+alpha/2)/alpha:0;
                unsigned blue=alpha?((unsigned)pixel[2]*255+alpha/2)/alpha:0;
                rmgui_color_t color={(uint8_t)(red>255?255:red),(uint8_t)(green>255?255:green),
                    (uint8_t)(blue>255?255:blue),(uint8_t)floor(alpha*f->opacity+0.5)};
                if (color.a) rmgui_draw_pixel_to(&f->parent_target,viewport.x+x-f->parent_x,viewport.y+y-f->parent_y,color);
            }
        }
        p->pixels=f->saved_pixels;
        --depth;
    }
    if (!dry && target->kind==RMGUI_TARGET_RECORD && target->destination.record->status!=RMGUI_TARGET_OK)
        return fail(p,RMGUI_SVG_STORAGE,0,"Record target storage exhausted");
    return 0;
}
static int arguments(const rmgui_svg_t *doc, rmgui_target_t *target, rmgui_rect_t viewport,
    void *workspace, rmgui_svg_diagnostic_t *diagnostic)
{
    if (!doc || !doc->nodes || !doc->bytes || !doc->count || !target || target->width<=0 || target->height<=0 ||
        viewport.w<=0 || viewport.h<=0 || viewport.x<-32768 || viewport.y<-32768 ||
        (int64_t)viewport.x+viewport.w>32767 || (int64_t)viewport.y+viewport.h>32767 ||
        (size_t)viewport.w>SIZE_MAX/(size_t)viewport.h/4 || !workspace || (uintptr_t)workspace%_Alignof(max_align_t) ||
        (target->kind==RMGUI_TARGET_CPU && (!target->destination.cpu || !target->destination.cpu->pixels)) ||
        (target->kind==RMGUI_TARGET_RECORD && (!target->destination.record || target->destination.record->phase ||
            target->destination.record->status!=RMGUI_TARGET_OK)))
        return rmgui__svg_issue(diagnostic,RMGUI_SVG_RANGE,0,"Invalid SVG paint arguments");
    return 0;
}
int rmgui_svg_paint_to(const rmgui_svg_t *doc, rmgui_target_t *target,
    rmgui_rect_t viewport, rmgui_rect_t clip, void *workspace, size_t capacity,
    rmgui_svg_diagnostic_t *diagnostic)
{
    if (diagnostic) *diagnostic=(rmgui_svg_diagnostic_t){0};
    if (arguments(doc,target,viewport,workspace,diagnostic)!=0) return -1;
    clip=rmgui_rect_intersect(clip,viewport);
    if (target->kind==RMGUI_TARGET_RECORD) {
        rmgui_draw_stream_t saved=*target->destination.record;
        if (rmgui__svg_render(doc,target,viewport,clip,workspace,capacity,0,diagnostic)!=0) {
            *target->destination.record=saved; return -1;
        }
        return 0;
    }
    if (rmgui__svg_render(doc,target,viewport,clip,workspace,capacity,1,diagnostic)!=0) return -1;
    return rmgui__svg_render(doc,target,viewport,clip,workspace,capacity,0,diagnostic);
}
int rmgui_svg_decode_into(const rmgui_svg_t *doc, rmgui_fb_t *out,
    void *workspace, size_t capacity, rmgui_svg_diagnostic_t *diagnostic)
{
    if (diagnostic) *diagnostic=(rmgui_svg_diagnostic_t){0};
    if (!out || out->width<=0 || out->height<=0 || !out->pixels ||
        (size_t)out->width>SIZE_MAX/(size_t)out->height/4 || !workspace || (uintptr_t)workspace%_Alignof(max_align_t))
        return rmgui__svg_issue(diagnostic,RMGUI_SVG_RANGE,0,"Invalid SVG decode arguments");
    svg_arena arena={workspace,capacity};
    size_t bytes=(size_t)out->width*(size_t)out->height*4;
    uint8_t *pixels=rmgui__svg_take(&arena,bytes,1);
    if (!pixels) return rmgui__svg_issue(diagnostic,RMGUI_SVG_STORAGE,0,"Decode staging storage exhausted");
    memset(pixels,0,bytes);
    rmgui_fb_t staging={out->width,out->height,pixels};
    rmgui_target_t target=rmgui_target_cpu(&staging);
    rmgui_rect_t viewport={0,0,out->width,out->height};
    void *remaining=rmgui__svg_take(&arena,0,1);
    if (!remaining) return rmgui__svg_issue(diagnostic,RMGUI_SVG_STORAGE,0,"Decode workspace alignment exhausted");
    if (rmgui_svg_paint_to(doc,&target,viewport,viewport,remaining,arena.n,diagnostic)!=0) return -1;
    for (size_t i=0;i<bytes;i+=4) {
        unsigned alpha=pixels[i+3];
        for (size_t c=0;c<3;++c) {
            unsigned value=alpha?((unsigned)pixels[i+c]*255+alpha/2)/alpha:0;
            pixels[i+c]=(uint8_t)(value>255?255:value);
        }
    }
    memcpy(out->pixels,pixels,bytes); return 0;
}
static int sniff(const uint8_t *bytes, size_t length)
{
    if (!bytes) return 0;
    size_t pos=0;
    if (length>=3 && memcmp(bytes,"\xef\xbb\xbf",3)==0) pos=3;
    for (;;) {
        while (pos<length && (bytes[pos]==' ' || bytes[pos]=='\t' || bytes[pos]=='\n' || bytes[pos]=='\r')) ++pos;
        if (length-pos>=5 && memcmp(bytes+pos,"<?xml",5)==0) {
            pos+=5;
            while (length-pos>=2 && memcmp(bytes+pos,"?>",2)!=0) ++pos;
            if (length-pos<2) return 0;
            pos+=2;
        } else if (length-pos>=4 && memcmp(bytes+pos,"<!--",4)==0) {
            pos+=4;
            while (length-pos>=3 && memcmp(bytes+pos,"-->",3)!=0) ++pos;
            if (length-pos<3) return 0;
            pos+=3;
        } else break;
    }
    return length-pos>=4 && memcmp(bytes+pos,"<svg",4)==0 &&
        (length-pos==4 || bytes[pos+4]==' ' || bytes[pos+4]=='\t' || bytes[pos+4]=='\r' || bytes[pos+4]=='\n' || bytes[pos+4]=='>' || bytes[pos+4]=='/');
}
int rmgui_image_decode_svg(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
    const rmgui_image_limits_t *limits)
{
    const rmgui_image_limits_t defaults=RMGUI_IMAGE_LIMITS_DEFAULT;
    if (!limits) limits=&defaults;
    if (!out || !bytes || !length || limits->max_dimension<=0 || !limits->max_pixels ||
        length>SIZE_MAX/sizeof(svg_node)) return -1;
    void *nodes=malloc(length*sizeof(svg_node));
    if (!nodes) return -1;
    rmgui_svg_t doc; rmgui_svg_diagnostic_t diagnostic;
    if (rmgui_svg_parse(&doc,(const char *)bytes,length,nodes,length*sizeof(svg_node),1,&diagnostic)!=0 ||
        doc.width>limits->max_dimension || doc.height>limits->max_dimension ||
        doc.width>32767 || doc.height>32767) { free(nodes); return -1; }
    int width=(int)ceil(doc.width),height=(int)ceil(doc.height);
    if ((uint64_t)width*(uint64_t)height>limits->max_pixels || (size_t)width>SIZE_MAX/(size_t)height/4)
        { free(nodes); return -1; }
    size_t pixel_bytes=(size_t)width*(size_t)height*4;
    uint8_t *pixels=malloc(pixel_bytes);
    if (!pixels) { free(nodes); return -1; }
    rmgui_fb_t result={width,height,pixels};
    size_t capacity=65536;
    int status=-1;
    while (capacity) {
        void *workspace=malloc(capacity);
        if (!workspace) break;
        status=rmgui_svg_decode_into(&doc,&result,workspace,capacity,&diagnostic);
        free(workspace);
        if (!status || diagnostic.flags!=RMGUI_SVG_STORAGE || capacity>SIZE_MAX/2) break;
        capacity*=2;
    }
    free(nodes);
    if (status) { free(pixels); return -1; }
    *out=result; return 0;
}
const rmgui_image_codec_t rmgui_image_codec_svg={"SVG",sniff,rmgui_image_decode_svg};
