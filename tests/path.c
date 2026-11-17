#include "rmgui/path.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#define Q 65536
#define W 64
#define H 64
static int failures;
static unsigned char pixels[W*H*4], other[W*H*4], saved[W*H*4];
static rmgui_fb_t fb={W,H,pixels}, oracle={W,H,other};
static const rmgui_rect_t clip={0,0,W,H};
static const rmgui_color_t ink={213,71,149,177};
static rmgui_path_command_t commands[128];
static rmgui_draw_point_t points[256];
static rmgui_draw_vertex_t vertices[8192],geometry[32768];
static rmgui_draw_crossing_t crossings[32768];
static rmgui_path_scratch_t scratch={vertices,8192,geometry,32768,crossings,32768};
static rmgui_path_t path;

static void expect(int condition,const char *message)
{
    if(!condition) {printf("FAIL %s\n",message);++failures;}
}
static rmgui_draw_point_t pt(int x,int y)
{
    return (rmgui_draw_point_t){x*Q,y*Q};
}
static void reset(void)
{
    path=(rmgui_path_t){commands,128,0,points,256,0};
    memset(pixels,0,sizeof pixels);
    memset(other,0,sizeof other);
}
static void scanline_spans(void)
{
    rmgui_draw_vertex_t v[520]={
        {{Q+2048,Q+2048},1},{{14*Q+2048,14*Q+2048},0},
        {{Q+2048,14*Q+2048},0},{{14*Q+2048,Q+2048},0},
        {{5*Q+2048,4*Q+2048},1},{{11*Q+2048,4*Q+2048},0},
        {{11*Q+2048,12*Q+2048},0},{{5*Q+2048,12*Q+2048},0}
    };
    /* Zero-area horizontal contours preserve winding but force the
     * sample-by-sample boundary route on every sample row. */
    for(int i=0;i<256;++i) {
        int32_t y=i*4096+2048;
        v[8+i*2]=(rmgui_draw_vertex_t){{-Q,y},1};
        v[9+i*2]=(rmgui_draw_vertex_t){{17*Q,y},0};
    }
    rmgui_fb_t a={16,16,pixels},b={16,16,other};
    rmgui_rect_t bounds={0,0,16,16};
    for(int mode=0;mode<2;++mode)for(int rule=0;rule<2;++rule) {
        for(size_t i=0;i<sizeof pixels;++i)
            pixels[i]=other[i]=(uint8_t)(i*17);
        expect(rmgui_draw_aa_contours(&a,bounds,v,8,(rmgui_draw_fill_rule_t)rule,
            ink,(rmgui_draw_mode_t)mode,crossings,32768)==0,"scanline span fill");
        expect(rmgui_draw_aa_contours(&b,bounds,v,520,(rmgui_draw_fill_rule_t)rule,
            ink,(rmgui_draw_mode_t)mode,crossings,32768)==0,"sample row reference fill");
        expect(memcmp(pixels,other,sizeof pixels)==0,
            "span accumulation preserves exact crossings, intersections and winding");
    }
}

static void edge_blocks(void)
{
    rmgui_draw_point_t p[320];
    rmgui_draw_vertex_t v[320];
    for(int side=0;side<4;++side)for(int i=0;i<80;++i) {
        int t=56*Q*i/80;
        rmgui_draw_point_t a=side==0?(rmgui_draw_point_t){4*Q+t,4*Q}:
            side==1?(rmgui_draw_point_t){60*Q,4*Q+t}:
            side==2?(rmgui_draw_point_t){60*Q-t,60*Q}:
            (rmgui_draw_point_t){4*Q,60*Q-t};
        a.x_q16+=2048;a.y_q16+=2048;
        p[side*80+i]=a;
        v[side*80+i]=(rmgui_draw_vertex_t){a,side==0 && i==0};
    }
    for(int mode=0;mode<2;++mode) {
        reset();
        memset(crossings,0xa5,sizeof crossings);
        rmgui_rect_t partial={2,3,61,60};
        expect(rmgui_draw_aa_contours(&fb,partial,v,320,RMGUI_DRAW_FILL_NONZERO,
            ink,(rmgui_draw_mode_t)mode,crossings,32768)==0,"edge block fill");
        rmgui_draw_aa_polygon(&oracle,partial,p,320,ink,(rmgui_draw_mode_t)mode);
        expect(memcmp(pixels,other,sizeof pixels)==0,
            "skipped edge blocks preserve contour closure and strict polygon coverage");
    }
}

static void triangle(void)
{
    rmgui_draw_point_t p[3]={{7*Q+2048,8*Q+2048},{55*Q+2048,19*Q+2048},{17*Q+2048,57*Q+2048}};
    for(int mode=0;mode<2;++mode) {
        reset();
        expect(rmgui_path_move_to(&path,p[0])==0 && rmgui_path_line_to(&path,p[1])==0 &&
            rmgui_path_line_to(&path,p[2])==0 && rmgui_path_close(&path)==0,"triangle builder");
        rmgui_rect_t partial={11,5,35,37};
        expect(rmgui_path_fill(&fb,partial,&path,RMGUI_DRAW_FILL_NONZERO,ink,
            (rmgui_draw_mode_t)mode,&scratch)==0,"triangle fill");
        rmgui_draw_aa_polygon(&oracle,partial,p,3,ink,(rmgui_draw_mode_t)mode);
        expect(memcmp(pixels,other,sizeof pixels)==0,"convex polygon byte equivalence and clipping");
    }
}
static void winding(void)
{
    reset();
    expect(rmgui_path_rect(&path,pt(4,4),56*Q,56*Q)==0 &&
        rmgui_path_rect(&path,pt(16,16),32*Q,32*Q)==0,"nested contours");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_NONZERO,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "nonzero nested fill");
    expect(pixels[(32*W+32)*4+3]==ink.a,"same winding fills center");
    memset(pixels,0,sizeof pixels);
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "even odd nested fill");
    expect(pixels[(32*W+32)*4+3]==0 && pixels[(8*W+8)*4+3]==ink.a,"even odd hole");
    reset();
    expect(rmgui_path_rect(&path,pt(4,4),56*Q,56*Q)==0 &&
        rmgui_path_move_to(&path,pt(16,16))==0 && rmgui_path_line_to(&path,pt(16,48))==0 &&
        rmgui_path_line_to(&path,pt(48,48))==0 && rmgui_path_line_to(&path,pt(48,16))==0,
        "opposite open contour builder");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_NONZERO,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        pixels[(32*W+32)*4+3]==0,"opposite winding cancels and open contours close");
    reset();
    expect(rmgui_path_move_to(&path,pt(8,8))==0 && rmgui_path_line_to(&path,pt(56,56))==0 &&
        rmgui_path_line_to(&path,pt(8,56))==0 && rmgui_path_line_to(&path,pt(56,8))==0,
        "self intersection builder");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_NONZERO,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        pixels[(12*W+32)*4+3]==ink.a && pixels[(32*W+5)*4+3]==0,"self intersection regions");
}
static rmgui_path_stroke_t style(void)
{
    return (rmgui_path_stroke_t){6*Q,4*Q,RMGUI_PATH_CAP_BUTT,RMGUI_PATH_JOIN_MITER,NULL,0,0};
}
static void strokes(void)
{
    reset();
    rmgui_path_stroke_t s=style();
    expect(rmgui_path_move_to(&path,pt(10,16))==0 && rmgui_path_line_to(&path,pt(44,16))==0,
        "stroke line builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_ADD,&scratch)==0,"butt stroke");
    rmgui_draw_aa_line(&oracle,clip,pt(10,16),pt(44,16),s.width_q16,RMGUI_DRAW_CAP_BUTT,ink,RMGUI_DRAW_MODE_ADD);
    expect(memcmp(pixels,other,sizeof pixels)==0,"axis butt stroke byte equivalence");
    s.cap=RMGUI_PATH_CAP_SQUARE;
    memset(pixels,0,sizeof pixels);
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        pixels[(16*W+8)*4+3]!=0,"square cap extends endpoint");
    s.cap=RMGUI_PATH_CAP_ROUND;
    memset(pixels,0,sizeof pixels);
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        pixels[(16*W+8)*4+3]!=0 && pixels[(12*W+6)*4+3]==0,"round cap extent");
    reset();s=style();s.width_q16=8*Q;
    expect(rmgui_path_move_to(&path,pt(10,30))==0 && rmgui_path_line_to(&path,pt(30,30))==0 &&
        rmgui_path_line_to(&path,pt(30,50))==0,"join builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,"miter join");
    memcpy(saved,pixels,sizeof saved);memset(pixels,0,sizeof pixels);
    s.join=RMGUI_PATH_JOIN_BEVEL;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        memcmp(saved,pixels,sizeof pixels)!=0,"bevel clips miter point");
    memcpy(other,pixels,sizeof other);memset(pixels,0,sizeof pixels);
    s.join=RMGUI_PATH_JOIN_MITER;s.miter_limit_q16=Q;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        memcmp(other,pixels,sizeof pixels)==0,"miter limit falls back to bevel");
    s.join=RMGUI_PATH_JOIN_ROUND;memset(pixels,0,sizeof pixels);
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,"round join");
}
static void dashes(void)
{
    reset();
    const int32_t odd[3]={5*Q,3*Q,2*Q},even[6]={5*Q,3*Q,2*Q,5*Q,3*Q,2*Q};
    rmgui_path_stroke_t s=style();s.dashes_q16=odd;s.dash_count=3;s.dash_offset_q16=-3*Q;
    expect(rmgui_path_move_to(&path,pt(4,24))==0 && rmgui_path_line_to(&path,pt(58,24))==0,"dash builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,"odd negative dash offset");
    memcpy(other,pixels,sizeof pixels);memset(pixels,0,sizeof pixels);
    s.dashes_q16=even;s.dash_count=6;s.dash_offset_q16=17*Q;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        memcmp(other,pixels,sizeof pixels)==0,"odd dash duplication and modular offset");
    expect(pixels[(24*W+10)*4+3]==0 || pixels[(24*W+14)*4+3]==0,"dash gaps remain unpainted");
    reset();s=style();s.cap=RMGUI_PATH_CAP_SQUARE;
    expect(rmgui_path_rect(&path,pt(16,16),24*Q,24*Q)==0,"closed dash builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "solid closed stroke");
    memcpy(other,pixels,sizeof pixels);memset(pixels,0,sizeof pixels);
    const int32_t continuous[2]={1000*Q,100*Q};
    s.dashes_q16=continuous;s.dash_count=2;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        memcmp(other,pixels,sizeof pixels)==0,"closed on-dash seam joins without endpoint caps");
    path.command_count=0;path.point_count=0;s=style();s.cap=RMGUI_PATH_CAP_SQUARE;
    memset(pixels,0,sizeof pixels);
    expect(rmgui_path_move_to(&path,pt(16,16))==0 &&
        rmgui_path_line_to(&path,pt(40,16))==0 && rmgui_path_line_to(&path,pt(40,40))==0 &&
        rmgui_path_line_to(&path,pt(16,40))==0 && rmgui_path_line_to(&path,pt(16,16))==0 &&
        rmgui_path_close(&path)==0,"explicit closing segment builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
        memcmp(other,pixels,sizeof pixels)==0,"explicit closing segment preserves the closure join");
}
static void zero_dashes(void)
{
    const int32_t dots[]={0,12*Q},zeros[]={0,0,0};
    for(int cap=RMGUI_PATH_CAP_BUTT;cap<=RMGUI_PATH_CAP_SQUARE;++cap) {
        reset();
        expect(rmgui_path_move_to(&path,pt(8,24))==0 &&
            rmgui_path_line_to(&path,pt(56,24))==0,"zero dash path");
        rmgui_path_stroke_t s=style();s.width_q16=4*Q;s.cap=(rmgui_path_cap_t)cap;
        s.dashes_q16=dots;s.dash_count=2;
        expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,"zero painted dash accepts");
        for(int x=8;x<=56;x+=12)
            expect((pixels[(24*W+x)*4+3]!=0)==(cap!=RMGUI_PATH_CAP_BUTT),"zero dash cap centre and final endpoint");
        expect(pixels[(24*W+14)*4+3]==0,"zero dash gaps");
        if(cap==RMGUI_PATH_CAP_SQUARE) {
            for(int y=22;y<26;++y)for(int x=6;x<10;++x)
                expect(pixels[(y*W+x)*4+3]==ink.a,"square zero dash analytic coverage");
        }
        memset(pixels,0,sizeof pixels);s.dashes_q16=zeros;s.dash_count=3;
        expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,"all-zero sequence accepts");
        memcpy(other,pixels,sizeof pixels);memset(pixels,0,sizeof pixels);s.dash_count=0;
        expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0 &&
            !memcmp(other,pixels,sizeof pixels),"all-zero dash is exactly solid");
    }
}

static void curves(void)
{
    reset();
    expect(rmgui_path_move_to(&path,pt(6,32))==0 &&
        rmgui_path_quad_to(&path,pt(22,0),pt(32,32))==0 &&
        rmgui_path_cubic_to(&path,pt(42,64),pt(54,0),pt(58,32))==0 &&
        rmgui_path_arc_to(&path,pt(6,32),18*Q,9*Q,Q/8,3)==0 &&
        rmgui_path_close(&path)==0,"curve and rotated enlarged arc builders");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "mixed curves fill");
    memcpy(saved,pixels,sizeof saved);
    memset(pixels,0,sizeof pixels);
    rmgui_rect_t partial={17,13,21,24};
    expect(rmgui_path_fill(&fb,partial,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "curve clip");
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        int inside=x>=17 && x<38 && y>=13 && y<37;
        expect(memcmp(pixels+(y*W+x)*4,inside?saved+(y*W+x)*4:other,4)==0,"clip does not rebase curves");
    }
    reset();
    expect(rmgui_path_ellipse(&path,pt(32,32),23*Q,15*Q)==0 &&
        rmgui_path_rounded_rect(&path,pt(18,20),28*Q,24*Q,7*Q)==0,"ellipse and rounded rect helpers");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,RMGUI_DRAW_MODE_ADD,&scratch)==0 &&
        pixels[(32*W+32)*4+3]==0,"helper contours form hole");
    reset();
    expect(rmgui_path_move_to(&path,pt(8,8))==0 &&
        rmgui_path_arc_to(&path,pt(50,8),0,9*Q,0,0)==0 &&
        rmgui_path_arc_to(&path,pt(50,8),9*Q,9*Q,0,3)==0 &&
        rmgui_path_line_to(&path,pt(8,50))==0,"zero radius and coincident endpoint arcs");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_NONZERO,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "degenerate arc fill");
}
static void refusals(void)
{
    reset();
    expect(rmgui_path_line_to(&path,pt(2,2))==-1 && path.command_count==0,"drawing before move refuses");
    path.command_capacity=1;
    expect(rmgui_path_rect(&path,pt(2,2),20*Q,20*Q)==-1 && path.command_count==0 && path.point_count==0,
        "helper exhaustion is atomic");
    path.command_capacity=128;
    expect(rmgui_path_rect(&path,pt(2,2),20*Q,20*Q)==0,"refusal test rect");
    memset(pixels,19,sizeof pixels);memcpy(saved,pixels,sizeof pixels);
    size_t capacity=scratch.vertex_capacity;scratch.vertex_capacity=1;
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_NONZERO,ink,RMGUI_DRAW_MODE_OVER,&scratch)==-1 &&
        memcmp(saved,pixels,sizeof pixels)==0,"scratch exhaustion leaves pixels unchanged");
    scratch.vertex_capacity=capacity;
    rmgui_path_stroke_t s=style();const int32_t invalid_dash[1]={-1};s.dashes_q16=invalid_dash;s.dash_count=1;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==-1 &&
        memcmp(saved,pixels,sizeof pixels)==0,"negative dash refuses atomically");
    expect(rmgui_path_arc_to(&path,pt(4,4),-1,Q,0,0)==-1 &&
        rmgui_path_arc_to(&path,pt(4,4),Q,Q,0,4)==-1,"invalid arc refuses");
    expect(rmgui_path_rect(&path,(rmgui_draw_point_t){INT32_MAX,0},Q,Q)==-1,"Q16 overflow refuses");
    path.command_count=0;path.point_count=0;s=style();
    s.width_q16=8*Q;s.miter_limit_q16=64*Q;
    rmgui_draw_point_t a={INT32_MAX-24*Q,20*Q},b={INT32_MAX-4*Q,20*Q},
        c={INT32_MAX-24*Q,21*Q};
    expect(rmgui_path_move_to(&path,a)==0 && rmgui_path_line_to(&path,b)==0 &&
        rmgui_path_line_to(&path,c)==0,"unrepresentable miter builder");
    expect(rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==-1 &&
        memcmp(saved,pixels,sizeof pixels)==0,"unrepresentable miter refuses rather than silently beveling");
}
static uint32_t digest(void)
{
    uint32_t hash=2166136261u;
    for(size_t i=0;i<sizeof pixels;++i) {hash^=pixels[i];hash*=16777619u;}
    return hash;
}
static void target_parity(void)
{
    static rmgui_draw_command_t record_commands[4];
    static unsigned char payload[524288], replay_scratch[524288];
    rmgui_draw_stream_t stream={.commands=record_commands,.command_capacity=4,
        .payload=payload,.payload_capacity=sizeof payload};
    rmgui_target_t target=rmgui_target_record(&stream,W,H);
    reset();
    expect(rmgui_path_move_to(&path,pt(5,45))==0 &&
        rmgui_path_quad_to(&path,pt(25,2),pt(50,42))==0 &&
        rmgui_path_arc_to(&path,pt(5,45),25*Q,15*Q,Q/11,2)==0,
        "record curve builder");
    rmgui_path_stroke_t s=style();
    s.join=RMGUI_PATH_JOIN_ROUND;
    s.cap=RMGUI_PATH_CAP_ROUND;
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,
        RMGUI_DRAW_MODE_ADD,&scratch)==0 &&
        rmgui_path_stroke(&fb,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "direct path scene");
    expect(rmgui_path_fill_to(&target,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,
        RMGUI_DRAW_MODE_ADD,&scratch)==0 &&
        rmgui_path_stroke_to(&target,clip,&path,&s,ink,RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "record path scene");
    memset(points,0,sizeof points);
    memset(commands,0,sizeof commands);
    memset(vertices,0,sizeof vertices);
    memset(geometry,0,sizeof geometry);
    expect(rmgui_target_finish(&stream)==RMGUI_TARGET_OK &&
        rmgui_target_submit(&stream,&oracle,replay_scratch,sizeof replay_scratch)==RMGUI_TARGET_OK &&
        memcmp(pixels,other,sizeof pixels)==0,"path recording snapshots geometry and replays byte exactly");
}

int main(int argc,char **argv)
{
    triangle();scanline_spans();edge_blocks();winding();strokes();dashes();zero_dashes();curves();refusals();target_parity();
    /* A mixed-curve/stroke scene is included in the cross-target receipt. */
    reset();
    expect(rmgui_path_move_to(&path,pt(3,40))==0 &&
        rmgui_path_cubic_to(&path,pt(8,1),pt(51,63),pt(60,16))==0 &&
        rmgui_path_arc_to(&path,pt(3,40),20*Q,12*Q,Q/7,1)==0,"digest builder");
    expect(rmgui_path_fill(&fb,clip,&path,RMGUI_DRAW_FILL_EVEN_ODD,ink,RMGUI_DRAW_MODE_ADD,&scratch)==0,
        "digest fill");
    rmgui_path_stroke_t s=style();const int32_t dash[2]={7*Q,4*Q};
    s.cap=RMGUI_PATH_CAP_ROUND;s.join=RMGUI_PATH_JOIN_ROUND;s.dashes_q16=dash;s.dash_count=2;
    expect(rmgui_path_stroke(&fb,clip,&path,&s,(rmgui_color_t){43,181,231,199},RMGUI_DRAW_MODE_OVER,&scratch)==0,
        "digest stroke");
    if(argc>1 && strcmp(argv[1],"--digest")==0)printf("digest=%08x\n",digest());
    else if(!failures)puts("path: ok");
    return failures?1:0;
}
