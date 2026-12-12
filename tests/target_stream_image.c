#include <rmgui/rmgui.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define W 43
#define H 37
#define CW 19
#define CH 17
#define CHILD_BYTES (CW * CH * 4)

struct storage {
    rmgui_draw_command_t commands[16];
    rmgui_draw_resource_t resources[8];
    union { max_align_t alignment; unsigned char bytes[1024]; } payload;
    rmgui_draw_stream_t stream;
};

static rmgui_target_t record(struct storage *storage,int width,int height)
{
    memset(storage,0,sizeof *storage);
    storage->stream=(rmgui_draw_stream_t){
        .commands=storage->commands,.command_capacity=16,
        .resources=storage->resources,.resource_capacity=8,
        .payload=storage->payload.bytes,.payload_capacity=sizeof storage->payload.bytes
    };
    return rmgui_target_record(&storage->stream,width,height);
}

static void initial(unsigned char *pixels,size_t bytes)
{
    for (size_t i=0;i<bytes;++i) pixels[i]=(unsigned char)(i*37+19);
}

static void digest(const char *name,const unsigned char *pixels,size_t bytes)
{
    uint64_t hash=UINT64_C(1469598103934665603);
    for (size_t i=0;i<bytes;++i) hash=(hash^pixels[i])*UINT64_C(1099511628211);
    printf("stream-image %s=%016llx\n",name,(unsigned long long)hash);
}

static rmgui_color_t button_color(int mutated)
{
    return mutated ? (rmgui_color_t){23,219,97,151} : (rmgui_color_t){211,47,83,151};
}

/* The offscreen oracle calls only the original CPU primitives. */
static void cpu_button(rmgui_fb_t *surface,int mutated)
{
    rmgui_fb_clear(surface,(rmgui_color_t){0,0,0,0});
    rmgui_draw_fill_rect(surface,(rmgui_rect_t){2,2,14,11},button_color(mutated));
    rmgui_draw_aa_disc(surface,(rmgui_rect_t){1,1,CW-2,CH-2},
        (rmgui_draw_point_t){11*65536+12345,8*65536-7123},6*65536+319,
        (rmgui_color_t){41,103,231,137},RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_line(surface,(rmgui_rect_t){0,0,CW,CH},
        (rmgui_draw_point_t){2*65536+731,13*65536},
        (rmgui_draw_point_t){16*65536,4*65536+713},65536+28137,
        RMGUI_DRAW_CAP_ROUND,(rmgui_color_t){239,203,37,103},RMGUI_DRAW_MODE_OVER);
}

static void record_button(rmgui_target_t *target)
{
    rmgui_draw_fill_rect_to(target,(rmgui_rect_t){2,2,14,11},button_color(0));
    rmgui_draw_aa_disc_to(target,(rmgui_rect_t){1,1,CW-2,CH-2},
        (rmgui_draw_point_t){11*65536+12345,8*65536-7123},6*65536+319,
        (rmgui_color_t){41,103,231,137},RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_line_to(target,(rmgui_rect_t){0,0,CW,CH},
        (rmgui_draw_point_t){2*65536+731,13*65536},
        (rmgui_draw_point_t){16*65536,4*65536+713},65536+28137,
        RMGUI_DRAW_CAP_ROUND,(rmgui_color_t){239,203,37,103},RMGUI_DRAW_MODE_OVER);
}

static int compose(rmgui_target_t *parent,rmgui_target_t *child)
{
    rmgui_rect_t src={0,0,child->width,child->height};
    rmgui_rect_t dst={0,0,parent->width,parent->height};
    return rmgui_fb_composite_stream_to(parent,child,src,dst,dst,dst,0,NULL,dst,0,
        (rmgui_color_t){255,255,255,255});
}

static void image_oracle(void)
{
    unsigned char coverage[11*9];
    for (size_t i=0;i<sizeof coverage;++i) coverage[i]=(unsigned char)(17+i*43);
    rmgui_mask_t shape={11,9,coverage};
    for (int sample=0;sample<4;++sample) {
        for (int mutated=0;mutated<2;++mutated) {
            struct storage parent_store,child_store;
            rmgui_target_t parent=record(&parent_store,W,H);
            rmgui_target_t child=record(&child_store,CW,CH);
            if (sample&1) {
                ++parent_store.stream.payload;
                --parent_store.stream.payload_capacity;
            }
            unsigned char direct_bytes[W*H*4],replay_bytes[W*H*4],wrapper_bytes[W*H*4];
            unsigned char child_bytes[CHILD_BYTES],scratch[CHILD_BYTES];
            initial(direct_bytes,sizeof direct_bytes);
            memcpy(replay_bytes,direct_bytes,sizeof direct_bytes);
            memcpy(wrapper_bytes,direct_bytes,sizeof direct_bytes);
            memset(scratch,0xe7,sizeof scratch);
            rmgui_fb_t direct={W,H,direct_bytes},replay={W,H,replay_bytes};
            rmgui_fb_t wrapper={W,H,wrapper_bytes},surface={CW,CH,child_bytes};
            rmgui_target_t cpu_parent=rmgui_target_cpu(&direct);
            rmgui_target_t cpu_wrapper=rmgui_target_cpu(&wrapper);
            rmgui_target_t cpu_child=rmgui_target_cpu(&surface);
            cpu_button(&surface,mutated);
            record_button(&child);
            rmgui_rect_t src={1,1,CW-2,CH-2};
            rmgui_rect_t rect=sample<2 ? (rmgui_rect_t){4,5,31,27} :
                (rmgui_rect_t){9,8,11,9};
            rmgui_rect_t clip={7,6,27,23},rounded={5,4,29,29},shape_rect={3,7,33,21};
            rmgui_color_t tint={197,227,139,173};
            const rmgui_mask_t *mask=sample==3 ? NULL : &shape;
            rmgui_fb_composite_to(&cpu_parent,&surface,src,rect,clip,rounded,5,
                mask,shape_rect,sample&1,tint);
            CHECK(rmgui_fb_composite_stream_to(&cpu_wrapper,&cpu_child,src,rect,
                clip,rounded,5,mask,shape_rect,sample&1,tint)==0);
            CHECK(memcmp(direct_bytes,wrapper_bytes,sizeof direct_bytes)==0);
            CHECK(rmgui_fb_composite_stream_to(&parent,&child,src,rect,clip,rounded,
                5,mask,shape_rect,sample&1,tint)==0);
            CHECK(parent_store.stream.command_count==1 && child_store.stream.phase==1);
            CHECK(parent_store.commands[0].op==RMGUI_CMD_COMPOSITE);
            uint32_t resource=parent_store.commands[0].resource;
            CHECK(parent_store.resources[resource].kind==RMGUI_RESOURCE_SUBSTREAM);
            CHECK(parent_store.resources[resource].borrowed==&child_store.stream);
            CHECK(child_store.stream.resource_count==0);
            if (mutated) {
                rmgui_target_basic_args_t args;
                memcpy(&args,child_store.commands[0].data,sizeof args);
                args.color=button_color(1);
                memcpy(child_store.commands[0].data,&args,sizeof args);
            }
            CHECK(rmgui_target_submit(&parent_store.stream,&replay,scratch,sizeof scratch)==RMGUI_TARGET_OK);
            CHECK(memcmp(direct_bytes,replay_bytes,sizeof direct_bytes)==0);
            CHECK(child_store.stream.phase==2 && parent_store.resources[resource].borrowed==NULL);
            digest(mutated ? "mutated-source" : "source",child_bytes,sizeof child_bytes);
            digest(mutated ? "mutated-rgba" : "rgba",replay_bytes,sizeof replay_bytes);
        }
    }
}

/* An independent shape rect and the rounded edge both change where a
 * visible run starts. Use an opaque white blit to isolate rounded coverage
 * and a direct division oracle for the nearest source positions. */
static void clipped_composite(void)
{
    unsigned char coverage[7*5],samples[7*5*4];
    unsigned char rounded_bytes[W*H*4]={0},actual[W*H*4]={0};
    unsigned char white_px[]={255,255,255,255};
    rmgui_fb_t output={W,H,actual},rounded={W,H,rounded_bytes};
    rmgui_fb_t source={7,5,samples},solid={1,1,white_px};
    rmgui_mask_t shape={7,5,coverage};
    rmgui_target_t target=rmgui_target_cpu(&output);
    rmgui_color_t white={255,255,255,255};
    rmgui_rect_t src={1,1,5,3},rect={-5,-3,55,43},round_rect={0,0,W,H};
    rmgui_rect_t shape_rect={2,-2,35,31},clips[]={{0,0,19,H},{24,0,19,H}};
    for (size_t i=0;i<sizeof coverage;++i) {
        coverage[i]=(unsigned char)(i%4==0 ? 0 : 80+i*5);
        for (size_t c=0;c<3;++c)
            samples[4*i+c]=(unsigned char)(i*17+c*23);
        samples[4*i+3]=255;
    }
    for (size_t i=0;i<sizeof clips/sizeof clips[0];++i) {
        rmgui_fb_blit_masked(&rounded,&solid,(rmgui_rect_t){0,0,1,1},rect,
            clips[i],round_rect,16,white);
        rmgui_fb_composite_to(&target,&source,src,rect,clips[i],round_rect,16,
            &shape,shape_rect,1,white);
    }
    rmgui_fb_composite_to(&target,&source,src,rect,round_rect,round_rect,16,
        &shape,(rmgui_rect_t){INT_MAX,0,INT_MAX,H},1,white);
    for (int y=0;y<H;++y) {
        int sy=src.y+(y-rect.y)*src.h/rect.h;
        for (int x=0;x<W;++x) {
            int sx=src.x+(x-rect.x)*src.w/rect.w;
            size_t at=((size_t)y*W+(size_t)x)*4;
            unsigned a=(rounded_bytes[at+3]*rmgui_mask_sample(&shape,shape_rect,x,y)+127)/255;
            for (size_t c=0;c<4;++c)
                CHECK(actual[at+c]==(samples[(sy*source.width+sx)*4+c]*a+127)/255);
        }
    }
}

static void capacities(void)
{
    for (int failure=0;failure<3;++failure) {
        struct storage a,b;
        rmgui_target_t parent=record(&a,W,H),child=record(&b,CW,CH);
        if (failure==0) a.stream.resource_capacity=0;
        if (failure==1) a.stream.payload_capacity=0;
        if (failure==2) a.stream.command_capacity=0;
        CHECK(compose(&parent,&child)==-1);
        CHECK(a.stream.status==RMGUI_TARGET_CAPACITY);
        CHECK(a.stream.command_count==0 && a.stream.resource_count==0);
        CHECK(b.stream.phase==(failure==0 ? 0u : 1u));
        rmgui_target_discard(&a.stream);
        rmgui_target_discard(&b.stream);
    }
    struct storage a,b;
    rmgui_target_t parent=record(&a,W,H),child=record(&b,CW,CH);
    rmgui_target_refuse(&child,"child refused");
    CHECK(compose(&parent,&child)==-1 && a.stream.status==RMGUI_TARGET_REFUSED);
    CHECK(b.stream.phase==2);
    parent=record(&a,W,H);
    CHECK(compose(&parent,&parent)==-1 && a.stream.resource_count==0);
    CHECK(a.stream.status==RMGUI_TARGET_REFUSED);
}

static void nested_preflight(void)
{
    for (int failure=0;failure<11;++failure) {
        struct storage a,b,c;
        rmgui_target_t parent=record(&a,W,H),child=record(&b,CW,CH),leaf=record(&c,3,2);
        unsigned char pixels[W*H*4],before[W*H*4],scratch[CHILD_BYTES+3*2*4];
        unsigned char source_bytes[3*2*4]={31,71,137,163};
        rmgui_fb_t output={W,H,pixels},source={3,2,source_bytes};
        initial(pixels,sizeof pixels);
        memcpy(before,pixels,sizeof pixels);
        rmgui_fb_clear_to(&parent,(rmgui_color_t){23,51,91,197});
        rmgui_fb_blit_to(&leaf,&source,0,0);
        rmgui_layer_transform_t identity=RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&child,&leaf,(rmgui_rect_t){1,2,3,2},
            (rmgui_rect_t){0,0,CW,CH},&identity,NULL)==0);
        CHECK(compose(&parent,&child)==0);
        void *work=scratch;
        size_t bytes=sizeof scratch;
        rmgui_target_status_t expected=RMGUI_TARGET_INVALID;
        if (failure==0) { --bytes; expected=RMGUI_TARGET_CAPACITY; }
        if (failure==1) work=pixels;
        if (failure==2) work=source_bytes;
        if (failure==3) { source.width=2; expected=RMGUI_TARGET_RESOURCE_CHANGED; }
        if (failure==4) c.commands[0].op=UINT16_MAX;
        if (failure==5) a.commands[1].op=RMGUI_CMD_BLIT_FILTERED;
        if (failure==6) {
            rmgui_target_blit_args_t args;
            memcpy(&args,a.commands[1].data,sizeof args);
            ++args.extra;
            memcpy(a.commands[1].data,&args,sizeof args);
            ++a.stream.payload_bytes;
        }
        if (failure==7) {
            rmgui_target_array_args_t args;
            memcpy(&args,b.commands[0].data,sizeof args);
            ++args.offset;
            memcpy(b.commands[0].data,&args,sizeof args);
            ++b.stream.payload_bytes;
        }
        if (failure==8) a.resources[a.commands[1].resource].width++;
        if (failure==9) { work=NULL; expected=RMGUI_TARGET_CAPACITY; }
        if (failure==10) expected=RMGUI_TARGET_OK;
        CHECK(rmgui_target_submit(&a.stream,&output,work,bytes)==expected);
        CHECK((memcmp(before,pixels,sizeof pixels)==0)==(expected!=RMGUI_TARGET_OK));
        CHECK(a.stream.phase==2 && b.stream.phase==2 && c.stream.phase==2);
        CHECK(a.resources[0].borrowed==NULL && b.resources[0].borrowed==NULL && c.resources[0].borrowed==NULL);
    }
}

static void capture_aliases(void)
{
    for (int alias=0;alias<4;++alias) {
        struct storage a,b;
        rmgui_target_t parent=record(&a,W,H),child=record(&b,2,2);
        unsigned char pixels[W*H*4],before[W*H*4],scratch[2*2*4],captured[2*2*4];
        unsigned char source_bytes[2*2*4]={173,51,97,191};
        rmgui_fb_t output={W,H,pixels},source={2,2,source_bytes};
        rmgui_fb_t capture={2,2,captured};
        initial(pixels,sizeof pixels);
        memcpy(before,pixels,sizeof pixels);
        rmgui_fb_blit_to(&parent,&source,0,0);
        if (alias==0) capture.pixels=a.payload.bytes;
        if (alias==1) capture.pixels=source_bytes;
        if (alias==2) capture.pixels=pixels;
        rmgui_capture_to(&child,(rmgui_rect_t){0,0,2,2},&capture);
        CHECK(compose(&parent,&child)==0);
        CHECK(rmgui_target_submit(&a.stream,&output,scratch,sizeof scratch)==
            (alias==3 ? RMGUI_TARGET_OK : RMGUI_TARGET_INVALID));
        CHECK((memcmp(before,pixels,sizeof pixels)==0)==(alias!=3));
    }
}

static void depth_and_cycles(void)
{
    static struct storage stores[RMGUI_TARGET_LAYER_DEPTH_MAX+1];
    rmgui_target_t targets[RMGUI_TARGET_LAYER_DEPTH_MAX+1];
    for (int extra=0;extra<2;++extra) {
        unsigned count=RMGUI_TARGET_LAYER_DEPTH_MAX+(unsigned)extra;
        for (unsigned i=0;i<count;++i) targets[i]=record(&stores[i],1,1);
        rmgui_draw_pixel_to(&targets[count-1],0,0,(rmgui_color_t){93,137,211,173});
        for (unsigned i=count-1;i>0;--i) {
            int result=compose(&targets[i-1],&targets[i]);
            CHECK(result==((extra && i==1) ? -1 : 0));
        }
        unsigned char pixels[4]={17,31,43,53},scratch[RMGUI_TARGET_LAYER_DEPTH_MAX*4];
        rmgui_fb_t output={1,1,pixels};
        CHECK(rmgui_target_submit(&stores[0].stream,&output,scratch,sizeof scratch)==
            (extra ? RMGUI_TARGET_REFUSED : RMGUI_TARGET_OK));
        for (unsigned i=0;i<count;++i) rmgui_target_discard(&stores[i].stream);
    }
    struct storage a,b;
    rmgui_target_t parent=record(&a,1,1),child=record(&b,1,1);
    b.resources[0]=(rmgui_draw_resource_t){.kind=RMGUI_RESOURCE_SUBSTREAM,
        .borrowed=&a.stream,.width=1,.height=1};
    b.stream.resource_count=1;
    CHECK(compose(&parent,&child)==-1 && a.stream.status==RMGUI_TARGET_REFUSED);
    CHECK(a.stream.resource_count==0);
    rmgui_target_discard(&b.stream);
    rmgui_target_discard(&a.stream);
}

int main(void)
{
    image_oracle();
    clipped_composite();
    capacities();
    nested_preflight();
    capture_aliases();
    depth_and_cycles();
    puts("stream-image CPU-offscreen=record-source straight-RGBA mutation capacity depth aliases PASS");
    return 0;
}
