#include "rmgui/image_svg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static uint32_t digest=UINT32_C(2166136261);
static union { max_align_t alignment; unsigned char bytes[4*1024*1024]; } work;
static union { max_align_t alignment; unsigned char bytes[65536]; } nodes;
static unsigned char pixels[64*64*4],other[64*64*4],saved[64*64*4];
static rmgui_draw_command_t commands[16384];
static union { max_align_t alignment; unsigned char bytes[1024*1024]; } payload,submit;
static rmgui_svg_diagnostic_t diagnostic;

static void expect(int condition, const char *what)
{
    if (!condition) { fprintf(stderr,"FAIL image_svg: %s (%u at %zu: %s)\n",what,
        diagnostic.flags,diagnostic.offset,diagnostic.message?diagnostic.message:"none"); ++failures; }
}
static int parse(rmgui_svg_t *doc, const char *source, int strict)
{
    return rmgui_svg_parse(doc,source,strlen(source),nodes.bytes,sizeof nodes.bytes,strict,&diagnostic);
}
static void hash(const unsigned char *data, size_t length)
{
    for (size_t i=0;i<length;++i) digest=(digest^data[i])*UINT32_C(16777619);
}
static void parity(const char *source)
{
    rmgui_svg_t doc={0};
    if (parse(&doc,source,1)!=0) { expect(0,"parse parity specimen"); return; }
    memset(pixels,0,sizeof pixels); memset(other,0,sizeof other);
    rmgui_fb_t fb={64,64,pixels},replay={64,64,other};
    rmgui_target_t cpu=rmgui_target_cpu(&fb);
    rmgui_rect_t rect={0,0,64,64};
    expect(rmgui_svg_paint_to(&doc,&cpu,rect,rect,work.bytes,sizeof work.bytes,&diagnostic)==0,"CPU paint");
    rmgui_draw_stream_t stream={0}; stream.commands=commands; stream.command_capacity=16384;
    stream.payload=payload.bytes; stream.payload_capacity=sizeof payload.bytes;
    rmgui_target_t record=rmgui_target_record(&stream,64,64);
    expect(rmgui_svg_paint_to(&doc,&record,rect,rect,work.bytes,sizeof work.bytes,&diagnostic)==0,"record paint");
    expect(rmgui_target_finish(&stream)==RMGUI_TARGET_OK,"record finish");
    expect(rmgui_target_submit(&stream,&replay,submit.bytes,sizeof submit.bytes)==RMGUI_TARGET_OK,"record submit");
    expect(memcmp(pixels,other,sizeof pixels)==0,"CPU and record bytes equal");
    hash(pixels,sizeof pixels);
}
static void reference_rect(void)
{
    const char *source="<svg viewBox='0 0 16 16' width='16' height='16'><rect x='2.25' y='3.5' width='5.5' height='6.25' fill='rgb(100%,0%,0%)'/></svg>";
    rmgui_svg_t doc={0}; expect(parse(&doc,source,1)==0,"parse reference rect");
    for (int scale=1;scale<=2;++scale) {
        rmgui_fb_t fb={16*scale,16*scale,pixels};
        expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==0,"reference rect raster");
        int mismatch=0;
        for (int y=0;y<fb.height;++y) for (int x=0;x<fb.width;++x) {
            int covered=0;
            for (int sy=0;sy<16;++sy) for (int sx=0;sx<16;++sx) {
                double px=(x+(sx+0.5)/16)/scale,py=(y+(sy+0.5)/16)/scale;
                covered+=px>2.25 && px<7.75 && py>3.5 && py<9.75;
            }
            unsigned alpha=(unsigned)(covered*255+128)/256;
            const unsigned char *p=pixels+((size_t)y*(size_t)fb.width+(size_t)x)*4;
            mismatch+=p[3]!=alpha || (alpha && (p[0]!=255 || p[1] || p[2]));
        }
        expect(!mismatch,"hand-computed 16 by 16 rect coverage at 1x and 2x");
        hash(pixels,(size_t)fb.width*(size_t)fb.height*4);
    }
}
static void analytic_geometry(void)
{
    rmgui_svg_t doc={0};
    const char *source="<svg viewBox='0 0 32 32'><g transform='translate(4 6) scale(2 3)'><rect x='1' y='2' width='3' height='2' fill='blue'/></g></svg>";
    expect(parse(&doc,source,1)==0,"parse transform composition");
    rmgui_fb_t fb={32,32,pixels};
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==0,"transform raster");
    int mismatch=0;
    for (int y=0;y<32;++y) for (int x=0;x<32;++x)
        mismatch+=pixels[((size_t)y*32+(size_t)x)*4+3]!=(x>=6&&x<12&&y>=12&&y<18?255:0);
    expect(!mismatch,"translation times scale gives analytic [6,12] by [12,18]");
    source="<svg viewBox='0 0 32 32'><path d='M 24.5 16.2 A 8.3 8.3 0 1 1 7.9 16.2 A 8.3 8.3 0 1 1 24.5 16.2 Z' fill='white'/></svg>";
    expect(parse(&doc,source,1)==0,"parse analytic endpoint arcs");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==0,"arc raster");
    int difference=0;
    for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
        int inner=0,outer=0;
        for (int sy=0;sy<16;++sy) for (int sx=0;sx<16;++sx) {
            double dx=x+(sx+0.5)/16-16.2,dy=y+(sy+0.5)/16-16.2;
            double distance=dx*dx+dy*dy;
            inner+=distance<(8.3-1.0/256)*(8.3-1.0/256);
            outer+=distance<(8.3+1.0/256)*(8.3+1.0/256);
        }
        unsigned alpha=pixels[((size_t)y*32+(size_t)x)*4+3];
        /* Chord error plus Q8 vertex rounding is below 1/256 pixel. */
        difference+=alpha<(unsigned)(inner*255+128)/256 ||
            alpha>(unsigned)(outer*255+128)/256;
    }
    expect(!difference,"endpoint arcs stay inside analytic circle coverage error bounds");
    hash(pixels,32*32*4);
}
static void refusals(void)
{
    const char *source="<svg width='16' height='16'><rect width='16' height='16'/><text>unsupported</text><rect width='3' height='3' filter='url(#f)'/></svg>";
    rmgui_svg_t doc={0},sentinel={0}; sentinel.width=91;
    doc=sentinel;
    expect(parse(&doc,source,1)==-1 && doc.width==91 && (diagnostic.flags&RMGUI_SVG_UNSUPPORTED),"strict unsupported refusal preserves document");
    expect(parse(&doc,source,0)==0 && (diagnostic.flags&RMGUI_SVG_UNSUPPORTED) && diagnostic.count>=2,"permissive diagnostics");
    rmgui_fb_t fb={16,16,pixels}; memset(pixels,93,sizeof pixels); memcpy(saved,pixels,sizeof pixels);
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,1,&diagnostic)==-1 && !memcmp(saved,pixels,sizeof pixels),"workspace refusal preserves pixels");
    source="<svg><use href='#cycle'/><defs><g id='cycle'><use href='#cycle'/></g></defs></svg>";
    expect(parse(&doc,source,1)==0,"cyclic document syntax");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==-1 &&
        (diagnostic.flags&RMGUI_SVG_REFERENCE) && !memcmp(saved,pixels,sizeof pixels),"cyclic use refusal preserves pixels");
    source="<svg viewBox='0 0 16 16'><rect width='16' height='16'/><use href='#missing'/></svg>";
    expect(parse(&doc,source,1)==0,"missing reference syntax");
    rmgui_draw_stream_t stream={0}; stream.commands=commands; stream.command_capacity=16384;
    stream.payload=payload.bytes; stream.payload_capacity=sizeof payload.bytes;
    rmgui_target_t record=rmgui_target_record(&stream,16,16);
    expect(rmgui_svg_paint_to(&doc,&record,(rmgui_rect_t){0,0,16,16},(rmgui_rect_t){0,0,16,16},
        work.bytes,sizeof work.bytes,&diagnostic)==-1 && !stream.command_count && !stream.payload_bytes && stream.status==RMGUI_TARGET_OK,
        "record refusal rolls back logical stream");
}
static void registry(void)
{
    const char *source="<?xml version='1.0'?><!-- leading comment -->\n<svg width='7.5' height='5'><rect width='7.5' height='5' fill='rebeccapurple'/></svg>";
    const rmgui_image_codec_t *items[1]; rmgui_image_codecs_t codecs;
    expect(rmgui_image_codecs_init(&codecs,items,1)==0 && rmgui_image_codecs_add(&codecs,&rmgui_image_codec_svg)==0,"register SVG codec");
    rmgui_fb_t image={0};
    expect(rmgui_image_decode(&codecs,&image,(const uint8_t *)source,strlen(source),NULL)==0,"registry SVG decode");
    if (image.pixels) { expect(image.width==8 && image.height==5,"intrinsic ceil dimensions"); hash(image.pixels,8*5*4); rmgui_fb_free(&image); }
    rmgui_image_limits_t limits={2,4};
    image=(rmgui_fb_t){9,7,pixels};
    expect(rmgui_image_decode_svg(&image,(const uint8_t *)source,strlen(source),&limits)==-1 && image.pixels==pixels && image.width==9,"registry dimension refusal preserves output");
}
static void malformed(void)
{
    static const char *const bad[]={"", "<svg>","<svg></g>","<svg/><svg/>","<svg x='1' x='2'/>",
        "<svg><path d='L 1 2'/></svg>","<svg><path d='M0 0A2 2 0 2 0 3 4'/></svg>",
        "<svg><path d='M0 0Q1'/></svg>","<svg><rect width='NaN'/></svg>","<svg><rect width='1e999'/></svg>",
        "<!DOCTYPE svg [<!ENTITY x SYSTEM 'file:///etc/passwd'>]><svg/>","<svg style='fill red'/>","<svg><polygon points='0,1,2'/></svg>"};
    static const char *const bad_xml[]={"<svg 1bad='x'/>","<svg><1bad/></svg>",
        "<svg><!-- a--b --></svg>","<svg>\001</svg>","<svg>\xc0\xaf</svg>",
        "<svg>\xed\xa0\x80</svg>","<svg>\xf4\x90\x80\x80</svg>","<svg/>\xe2\x82",
        "outside<svg/>","<svg/>outside"};
    for (size_t i=0;i<sizeof bad_xml/sizeof bad_xml[0];++i) {
        rmgui_svg_t doc={0};
        expect(parse(&doc,bad_xml[i],0)==-1 && (diagnostic.flags&RMGUI_SVG_MALFORMED),
            "malformed XML refuses even permissively");
    }
    static const char *const unsupported[]={"<svg style='width:3'/>",
        "<svg><linearGradient href='#a'/></svg>","<svg><use width='4' href='#a'/></svg>",
        "<svg><rect width='4' height='4' viewBox='0 0 4 4'/></svg>",
        "<svg><rect><circle r='2'/></rect></svg>","<svg display='table'/>",
        "<svg><radialGradient fr='.2'/></svg>"};
    for (size_t i=0;i<sizeof unsupported/sizeof unsupported[0];++i) {
        rmgui_svg_t doc={0};
        expect(parse(&doc,unsupported[i],0)==0 && (diagnostic.flags&RMGUI_SVG_UNSUPPORTED),
            "ignored semantic explicitly diagnosed");
        expect(parse(&doc,unsupported[i],1)==-1,"strict ignored semantic refuses");
    }
    for (size_t i=0;i<sizeof bad/sizeof bad[0];++i) { rmgui_svg_t doc={0}; expect(parse(&doc,bad[i],1)==-1,"malformed fixture refused"); }
    const char *valid="<svg viewBox='0 0 32 32'><path d='M2 4h3v4l2-1q2 1 3 4t3 2c1 2 3 4 5 1s2-3 3 1a3 2 20 0 1 4 4z' stroke='red'/></svg>";
    size_t length=strlen(valid); char mutated[512];
    uint32_t random=1;
    for (size_t i=0;i<1200;++i) {
        memcpy(mutated,valid,length);
        random=random*UINT32_C(1664525)+UINT32_C(1013904223);
        size_t at=random%length;
        mutated[at]=(char)(random>>24);
        rmgui_svg_t doc={0};
        size_t n=i<length?i:length;
        if (rmgui_svg_parse(&doc,mutated,n,nodes.bytes,sizeof nodes.bytes,1,&diagnostic)==0) {
            rmgui_fb_t fb={32,32,pixels};
            (void)rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic);
        }
    }
    expect(rmgui_image_codec_svg.sniff(NULL,100)==0,"sniffer accepts NULL");
    for (size_t n=0;n<length;++n) (void)rmgui_image_codec_svg.sniff((const uint8_t *)valid,n);
}
static void analytic_presentation(void)
{
    rmgui_svg_t doc={0};
    rmgui_fb_t fb={32,32,pixels};
    expect(parse(&doc,"<svg viewBox='0 0 32 32'><g style='transform:translate(4 6) scale(2 3)'><rect x='1' y='2' width='3' height='2' fill='blue'/></g></svg>",1)==0,
        "inline style transform accepted");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==0,"inline transform paints");
    int mismatch=0;
    for (int y=0;y<32;++y) for (int x=0;x<32;++x)
        mismatch+=pixels[((size_t)y*32+(size_t)x)*4+3]!=(x>=6&&x<12&&y>=12&&y<18?255:0);
    expect(!mismatch,"inline transform independently checked");
    expect(parse(&doc,"<svg viewBox='0 0 32 32'><line x1='4' y1='16' x2='28' y2='16' stroke='red' stroke-width='4' stroke-dasharray='0 8' stroke-linecap='square'/></svg>",1)==0,
        "zero dash SVG syntax");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==0,"zero dash SVG raster");
    mismatch=0;
    for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
        int covered=0;
        for (int centre=4;centre<=28;centre+=8)
            covered|=x>=centre-2 && x<centre+2 && y>=14 && y<18;
        mismatch+=pixels[((size_t)y*32+(size_t)x)*4+3]!=(covered?255:0);
    }
    expect(!mismatch,"zero dash square caps match analytic boxes");
    hash(pixels,32*32*4);
    expect(parse(&doc,"<svg viewBox='0 0 32 32'><rect x='1e100' width='4' height='4'/></svg>",1)==0,"large finite coordinate syntax");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==-1 &&
        diagnostic.flags==RMGUI_SVG_RANGE,"coordinate range never classified as storage");
    expect(parse(&doc,"<svg viewBox='0 0 32 32'><path d='M2 4L28 4' fill='none' stroke='red' stroke-width='1e100'/></svg>",1)==0,"large finite stroke syntax");
    expect(rmgui_svg_decode_into(&doc,&fb,work.bytes,sizeof work.bytes,&diagnostic)==-1 &&
        diagnostic.flags==RMGUI_SVG_RANGE,"stroke range never classified as storage");
}

int main(int argc, char **argv)
{
    reference_rect(); analytic_geometry(); analytic_presentation(); refusals(); registry(); malformed();
    parity("<svg viewBox='0 0 32 32'><defs><g id='icon'><rect x='2' y='2' width='8' height='8' rx='2'/></g></defs><g color='coral' fill='currentColor' transform='translate(2 1)'><use href='#icon'/><use href='#icon' x='12'/></g><ellipse cx='16' cy='22' rx='10' ry='4' fill='#3af' stroke='navy' stroke-width='.7'/></svg>");
    parity("<svg viewBox='0 0 32 32'><defs><linearGradient id='l' gradientTransform='rotate(20 .5 .5)'><stop offset='0' stop-color='gold'/><stop offset='100%' stop-color='royalblue'/></linearGradient><radialGradient id='r' fx='.3' fy='.4'><stop stop-color='white'/><stop offset='1' stop-color='red'/></radialGradient></defs><rect width='32' height='32' fill='url(#l)'/><circle cx='16' cy='16' r='10' fill='url(#r)'/></svg>");
    parity("<svg viewBox='0 0 32 32'><g opacity='.5'><rect x='3' y='3' width='15' height='15' fill='red'/><rect x='12' y='12' width='15' height='15' fill='blue'/></g><path d='M2 24 C8 5 23 5 29 24 S20 29 16 27 Q12 24 8 28 T2 24 Z' fill='none' stroke='green' stroke-width='1.2' stroke-linecap='round' stroke-linejoin='bevel' stroke-dasharray='2 1 3' stroke-dashoffset='-2'/></svg>");
    parity("<svg viewBox='0 0 32 32'><path d='M3 8L29 8M3 17L29 17M3 26L29 26' fill='none' stroke='coral' stroke-width='2' stroke-linecap='round' stroke-dasharray='0 6 0 0 3 2' stroke-dashoffset='-6'/></svg>");
    if (argc>1 && !strcmp(argv[1],"--digest")) printf("image_svg %08x\n",(unsigned)digest);
    else printf("image_svg: %s\n",failures?"FAIL":"PASS");
    return failures?1:0;
}
