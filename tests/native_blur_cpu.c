#include "target_native_effects.h"
#include "target_composite.h"
#include "mask.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define W 9
#define H 7
#define BYTES (W*H*4)

struct storage {
    rmgui_draw_command_t commands[8];
    rmgui_draw_resource_t resources[4];
    union { max_align_t align; unsigned char bytes[1024]; } payload;
    rmgui_draw_stream_t stream;
};

static rmgui_target_t record(struct storage *s)
{
    memset(s,0,sizeof *s);
    s->stream=(rmgui_draw_stream_t){.commands=s->commands,.command_capacity=8,
        .resources=s->resources,.resource_capacity=4,
        .payload=s->payload.bytes,.payload_capacity=sizeof s->payload.bytes};
    return rmgui_target_record(&s->stream,W,H);
}

static rmgui_blur_desc_t description(float sigma)
{
    rmgui_rect_t all={0,0,W,H};
    return (rmgui_blur_desc_t){all,all,all,all,all,sigma,0,NULL,{255,255,255,255}};
}

static void initial(unsigned char *p)
{
    for (size_t i=0;i<BYTES;++i) p[i]=(unsigned char)(i*37+13);
}

static void reference_kernel(void)
{
    unsigned char input[BYTES],output[BYTES]={0},scratch[8192];
    rmgui_fb_t src={W,H,input},dst={W,H,output};
    rmgui_target_t t=rmgui_target_cpu(&dst);
    rmgui_composite_source_t source={RMGUI_COMPOSITE_IMAGE,{.image=&src}};
    rmgui_blur_desc_t d=description(0.75f);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        size_t i=((size_t)y*W+(size_t)x)*4;
        input[i]=(unsigned char)(x == 4 && y == 3 ? 255 : 0);
        input[i+1]=17; input[i+2]=43; input[i+3]=255;
    }
    size_t need=rmgui_blur_scratch_size(W,H,d.sigma);
    CHECK(need == W*H*(4+4*sizeof(double))+4*sizeof(double));
    CHECK(rmgui_image_blur_to(&t,&source,&d,scratch+1,need)==0);
    double sum=0;
    for (int k=-3;k<=3;++k) sum+=exp(-(double)(k*k)/(2*0.75*0.75));
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        int dx=x-4,dy=y-3;
        double value=abs(dx)>3 || abs(dy)>3 ? 0 :
            255*exp(-(double)(dx*dx+dy*dy)/(2*0.75*0.75))/(sum*sum);
        size_t i=((size_t)y*W+(size_t)x)*4;
        CHECK(output[i] == (unsigned char)floor(value+0.5));
        CHECK(output[i+1] == 17 && output[i+2] == 43 && output[i+3] == 255);
    }
    CHECK(output[4*W*3+4*4] > output[4*W*3+4*3]);
    CHECK(output[4*W*3] == 0);
}

static void zero_and_premultiplied(void)
{
    unsigned char input[BYTES],output[BYTES]={0},scratch[8192];
    initial(input);
    input[3]=0;
    rmgui_fb_t src={W,H,input},dst={W,H,output};
    rmgui_target_t t=rmgui_target_cpu(&dst);
    rmgui_composite_source_t source={RMGUI_COMPOSITE_IMAGE,{.image=&src}};
    rmgui_blur_desc_t d=description(0);
    CHECK(rmgui_blur_scratch_size(W,H,0)==BYTES);
    CHECK(rmgui_image_blur_to(&t,&source,&d,scratch,BYTES)==0);
    CHECK(memcmp(input,scratch,BYTES)==0);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        size_t i=((size_t)y*W+(size_t)x)*4;
        input[i]=x == 4 ? 255 : 0;
        input[i+1]=x == 4 ? 0 : 255;
        input[i+2]=0;
        input[i+3]=x == 4 ? 255 : 0;
    }
    d.sigma=1;
    CHECK(rmgui_image_blur_to(&t,&source,&d,scratch,sizeof scratch)==0);
    for (int x=1;x<8;++x) {
        CHECK(scratch[x*4] == 255);
        CHECK(scratch[x*4+1] == 0);
        CHECK(scratch[x*4+3] > 0);
    }
    d.source_rect=(rmgui_rect_t){4,0,1,H};
    CHECK(rmgui_image_blur_to(&t,&source,&d,scratch,sizeof scratch)==0);
    for (int y=0;y<H;++y) CHECK(scratch[y*4] == 255 && scratch[y*4+3] == 255);
}

static void recording(int backdrop, int substream)
{
    unsigned char input[BYTES],direct[BYTES],replayed[BYTES],work[16384];
    unsigned char coverage[6]={0,64,255,255,128,0};
    rmgui_mask_t shape={3,2,coverage};
    initial(input); initial(direct); initial(replayed);
    rmgui_fb_t src={W,H,input},a={W,H,direct},b={W,H,replayed};
    rmgui_target_t cpu=rmgui_target_cpu(&a),cpu_child=rmgui_target_cpu(&src);
    struct storage parent_store,child_store;
    rmgui_target_t parent=record(&parent_store),child=record(&child_store);
    rmgui_blur_desc_t d=description(1.25f);
    d.source_rect=(rmgui_rect_t){1,1,7,5};
    d.rect=(rmgui_rect_t){-2,0,13,8};
    d.clip=(rmgui_rect_t){2,1,5,4};
    d.mask=(rmgui_rect_t){0,0,8,7}; d.radius=2;
    d.shape=&shape; d.shape_rect=(rmgui_rect_t){1,0,7,7};
    d.tint=(rmgui_color_t){173,231,91,203};
    if (backdrop) {
        rmgui_draw_fill_rect_to(&cpu,(rmgui_rect_t){1,1,4,5},(rmgui_color_t){255,7,31,255});
        rmgui_draw_fill_rect_to(&parent,(rmgui_rect_t){1,1,4,5},(rmgui_color_t){255,7,31,255});
        CHECK(rmgui_backdrop_blur_to(&cpu,&d,work,sizeof work)==0);
        CHECK(rmgui_backdrop_blur_to(&parent,&d,NULL,0)==0);
    } else {
        rmgui_composite_source_t cs={RMGUI_COMPOSITE_IMAGE,{.image=&src}},rs=cs;
        if (substream) {
            memset(input,0,sizeof input);
            rmgui_draw_fill_rect_to(&cpu_child,(rmgui_rect_t){1,1,6,4},(rmgui_color_t){31,127,239,173});
            rmgui_draw_fill_rect_to(&child,(rmgui_rect_t){1,1,6,4},(rmgui_color_t){31,127,239,173});
            cs=(rmgui_composite_source_t){RMGUI_COMPOSITE_SUBSTREAM,{.stream=&cpu_child}};
            rs=(rmgui_composite_source_t){RMGUI_COMPOSITE_SUBSTREAM,{.stream=&child}};
        }
        CHECK(rmgui_image_blur_to(&cpu,&cs,&d,work,sizeof work)==0);
        CHECK(rmgui_image_blur_to(&parent,&rs,&d,NULL,0)==0);
    }
    CHECK(rmgui_target_submit(&parent_store.stream,&b,work,sizeof work)==RMGUI_TARGET_OK);
    CHECK(memcmp(direct,replayed,BYTES)==0);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        if (x>=2 && x<7 && y>=1 && y<5) continue;
        if (backdrop && x>=1 && x<5 && y>=1 && y<6) continue;
        size_t i=((size_t)y*W+(size_t)x)*4;
        for (int c=0;c<4;++c) CHECK(direct[i+(size_t)c] == (unsigned char)((i+(size_t)c)*37+13));
    }
    if (substream) CHECK(child_store.stream.phase==2);
}

static void failures(void)
{
    unsigned char input[BYTES],output[BYTES],before[BYTES],work[8192],saved[8192];
    initial(input); initial(output); memcpy(before,output,BYTES);
    memset(work,0xa5,sizeof work); memcpy(saved,work,sizeof work);
    rmgui_fb_t src={W,H,input},dst={W,H,output};
    rmgui_target_t cpu=rmgui_target_cpu(&dst);
    rmgui_composite_source_t source={RMGUI_COMPOSITE_IMAGE,{.image=&src}};
    rmgui_blur_desc_t d=description(1);
    size_t need=rmgui_blur_scratch_size(W,H,1);
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,work,need-1)==-1);
    CHECK(memcmp(before,output,BYTES)==0 && memcmp(saved,work,sizeof work)==0);
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,input,sizeof input)==-1);
    CHECK(memcmp(before,output,BYTES)==0);
    d.sigma=NAN;
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,work,sizeof work)==-1);
    d.sigma=-1;
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,work,sizeof work)==-1);
    d.sigma=INFINITY;
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,work,sizeof work)==-1);
    d.sigma=1; d.source_rect.x=1;
    CHECK(rmgui_image_blur_to(&cpu,&source,&d,work,sizeof work)==-1);
    CHECK(memcmp(before,output,BYTES)==0 && memcmp(saved,work,sizeof work)==0);
    CHECK(rmgui_blur_scratch_size(0,H,1)==SIZE_MAX);
    CHECK(rmgui_blur_scratch_size(W,H,INFINITY)==SIZE_MAX);
    CHECK(rmgui_blur_scratch_size(W,H,(float)INT_MAX)==SIZE_MAX);
    for (int failure=0;failure<9;++failure) {
        struct storage store;
        rmgui_target_t t=record(&store);
        d=description(1);
        rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){0,0,W,H},(rmgui_color_t){255,0,0,255});
        if (failure==0) store.stream.command_capacity=store.stream.command_count;
        if (failure==1) store.stream.resource_capacity=0;
        if (failure==2) store.stream.payload_capacity=0;
        int result=rmgui_image_blur_to(&t,&source,&d,NULL,0);
        if (failure<3) CHECK(result==-1); else CHECK(result==0);
        if (failure==3) {
            rmgui_target_blit_args_t args;
            memcpy(&args,store.commands[1].data,sizeof args);
            rmgui_target_blur_args_t p;
            memcpy(&p,store.stream.payload+args.extra,sizeof p);
            ++p.support;
            memcpy(store.stream.payload+args.extra,&p,sizeof p);
        }
        if (failure==4) store.commands[1].resource=UINT32_MAX;
        if (failure==5) store.commands[1].flags=1;
        if (failure==7) ++src.width;
        size_t capacity=failure==6 ? need-1 : sizeof work;
        CHECK(rmgui_target_submit(&store.stream,&dst,failure==8 ? output : work,capacity)!=RMGUI_TARGET_OK);
        src.width=W;
        CHECK(memcmp(before,output,BYTES)==0 && memcmp(saved,work,sizeof work)==0);
    }
}

static void nested_scratch(void)
{
    struct storage parent_store,child_store;
    rmgui_target_t parent=record(&parent_store),child=record(&child_store);
    rmgui_blur_desc_t d=description(1);
    rmgui_draw_fill_rect_to(&parent,(rmgui_rect_t){0,0,W,H},(rmgui_color_t){255,31,127,255});
    CHECK(rmgui_backdrop_blur_to(&child,&d,NULL,0)==0);
    rmgui_composite_source_t source={RMGUI_COMPOSITE_SUBSTREAM,{.stream=&child}};
    CHECK(rmgui_image_blur_to(&parent,&source,&d,NULL,0)==0);
    unsigned char pixels[BYTES]={0},work[16384];
    rmgui_fb_t dst={W,H,pixels};
    size_t exact=BYTES+rmgui_blur_scratch_size(W,H,1);
    CHECK(rmgui_target_submit(&parent_store.stream,&dst,work,exact)==RMGUI_TARGET_OK);
    for (size_t i=0;i<BYTES;i+=4)
        CHECK(pixels[i]==255 && pixels[i+1]==31 && pixels[i+2]==127 && pixels[i+3]==255);
}

int main(void)
{
    _Static_assert(sizeof(rmgui_draw_command_t)==64,"ABI5 command size");
    _Static_assert(RMGUI_CMD_AA_ELLIPSE==40 && RMGUI_CMD_IMAGE_BLUR==41 && RMGUI_CMD_BACKDROP_BLUR==42,"append-only opcodes");
    reference_kernel();
    zero_and_premultiplied();
    recording(0,0); recording(0,1); recording(1,0);
    failures();
    nested_scratch();
    puts("native blur CPU: ok");
    return 0;
}
