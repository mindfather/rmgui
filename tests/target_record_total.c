#include "rmgui/draw_target.h"
#include "rmgui/target_layer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define W 41
#define H 37

static rmgui_draw_command_t commands[64];
static rmgui_draw_resource_t resources[16];
static union { max_align_t alignment; unsigned char bytes[8192]; } payload;
static rmgui_draw_stream_t stream;

static rmgui_target_t reset(void)
{
    stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=64,
        .resources=resources,.resource_capacity=16,
        .payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    return rmgui_target_record(&stream,W,H);
}

static void mutation_controls(void)
{
    for (int mutation=0;mutation<3;++mutation) {
        unsigned char expected[W*H*4]={0},actual[W*H*4]={0};
        rmgui_fb_t a={W,H,expected},b={W,H,actual};
        rmgui_target_t target=reset();
        rmgui_rect_t rect={3,5,19,17};
        rmgui_color_t red={201,17,29,193},blue={13,43,211,147};
        rmgui_draw_fill_rect(&a,rect,red);
        rmgui_draw_fill_rect(&a,rect,blue);
        rmgui_draw_fill_rect_to(&target,rect,red);
        rmgui_draw_fill_rect_to(&target,rect,blue);
        if (mutation==0) --stream.command_count;
        else if (mutation==1) {
            rmgui_draw_command_t temporary=commands[0];
            commands[0]=commands[1]; commands[1]=temporary;
        } else commands[1].data[0]^=127;
        CHECK(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
        CHECK(memcmp(expected,actual,sizeof expected)!=0);
    }
    puts("oracle detects dropped/reordered/altered source commands PASS");
}

static void capture_controls(void)
{
    for (int mutation=0;mutation<4;++mutation) {
        unsigned char a[W*H*4],b[W*H*4],before[W*H*4];
        unsigned char direct_capture[7*9*4],record_capture[7*9*4];
        for (size_t i=0;i<sizeof a;++i) a[i]=(unsigned char)(i*13+17);
        memcpy(b,a,sizeof a); memcpy(before,b,sizeof b);
        memset(record_capture,0x77,sizeof record_capture);
        rmgui_fb_t direct={W,H,a},destination={W,H,b};
        rmgui_fb_t ca={7,9,direct_capture},cb={7,9,record_capture};
        rmgui_target_t cpu=rmgui_target_cpu(&direct),target=reset();
        rmgui_color_t color={109,83,31,213};
        rmgui_draw_pixel_to(&cpu,0,0,color);
        rmgui_capture_to(&cpu,(rmgui_rect_t){-2,-3,7,9},&ca);
        rmgui_fb_blit_to(&cpu,&ca,19,17);
        rmgui_draw_pixel_to(&target,0,0,color);
        rmgui_capture_to(&target,(rmgui_rect_t){-2,-3,7,9},&cb);
        rmgui_fb_blit_to(&target,&cb,19,17);
        CHECK(record_capture[0]==0x77);
        if (mutation==1) commands[0].op=UINT16_MAX;
        if (mutation==2) {
            rmgui_draw_command_t temporary=commands[1];
            commands[1]=commands[2]; commands[2]=temporary;
        }
        if (mutation==3) {
            cb.pixels=b;
            resources[0].identity=(uint64_t)(uintptr_t)b;
        }
        rmgui_target_status_t status=rmgui_target_submit(&stream,&destination,NULL,0);
        if (mutation==0) {
            CHECK(status==RMGUI_TARGET_OK);
            CHECK(memcmp(a,b,sizeof a)==0);
            CHECK(memcmp(direct_capture,record_capture,sizeof direct_capture)==0);
        } else {
            CHECK(status==RMGUI_TARGET_INVALID);
            CHECK(memcmp(before,b,sizeof b)==0);
        }
    }
    puts("ordered capture/outside transparency; unknown op/forward capture/alias atomic negatives PASS");
}

static void frame_shadow_controls(void)
{
    for (int clipped=0;clipped<2;++clipped) {
        unsigned char a[W*H*4]={0},b[W*H*4]={0};
        rmgui_fb_t direct={W,H,a},destination={W,H,b};
        rmgui_target_t cpu=rmgui_target_cpu(&direct),target=reset();
        rmgui_rect_t rect={7,9,23,19},clip={clipped?11:0,clipped?13:0,W,H};
        rmgui_draw_frame_shadow_to(&cpu,rect,clip,7,6,(rmgui_color_t){31,49,113,171});
        rmgui_draw_frame_shadow_to(&target,rect,clip,7,6,(rmgui_color_t){31,49,113,171});
        CHECK(rmgui_target_submit(&stream,&destination,NULL,0)==RMGUI_TARGET_OK);
        CHECK(memcmp(a,b,sizeof a)==0);
        target=reset(); memset(b,0,sizeof b);
        rmgui_draw_frame_shadow_to(&target,rect,clip,7,6,(rmgui_color_t){31,49,113,171});
        rmgui_target_array_args_t array;
        memcpy(&array,commands[0].data,sizeof array);
        rmgui_target_shadow_args_t args;
        memcpy(&args,payload.bytes+array.offset,sizeof args);
        args.color.r^=127;
        memcpy(payload.bytes+array.offset,&args,sizeof args);
        CHECK(rmgui_target_submit(&stream,&destination,NULL,0)==RMGUI_TARGET_OK);
        CHECK(memcmp(a,b,sizeof a)!=0);
    }
    puts("frame-shadow clipped/full byte-exact and altered-command negative PASS");
}

int main(void)
{
    mutation_controls();
    capture_controls();
    frame_shadow_controls();
    puts("target_record_total PASS");
    return 0;
}
