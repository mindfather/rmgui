#include <rmgui/toast.h>
#include <rmgui/paint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t digest=2166136261u;
static void hash(uint32_t n) { for (int i=0;i<4;++i) digest=(digest^((n>>(8*i))&255))*16777619u; }
static unsigned char direct[320*240*4], recorded[sizeof direct];
static rmgui_draw_command_t commands[256];
static rmgui_draw_resource_t resources[32];
static union { max_align_t alignment; unsigned char bytes[65536]; } payload;
static void parity(rmgui_toast_t *stack)
{
    rmgui_style_resolved_t styles[4]={{0}};
    for (int i=0;i<4;++i) {
        styles[i].border=(rmgui_color_t){180,210,240,255};
        styles[i].background=(rmgui_color_t){(uint8_t)(40+i*40),60,90,255};
        styles[i].text=(rmgui_color_t){250,250,250,255};
        styles[i].font_px=14;
    }
    rmgui_fb_t a={320,240,direct}, b={320,240,recorded};
    rmgui_draw_stream_t stream={.commands=commands,.command_capacity=256,
        .resources=resources,.resource_capacity=32,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    rmgui_target_t target=rmgui_target_record(&stream,320,240);
    rmgui_rect_t clip={0,0,320,240};
    rmgui_toast_paint(&a,NULL,styles,clip,stack);
    rmgui_toast_paint_to(&target,NULL,styles,clip,stack);
    assert(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
    assert(memcmp(direct,recorded,sizeof direct)==0);
    for (size_t i=0;i<sizeof direct;++i) digest=(digest^direct[i])*16777619u;
}
int main(int argc,char **argv)
{
    rmgui_toast_item_t items[4]; rmgui_toast_t s,before;
    assert(rmgui_toast_init(&s,items,4,2)==0);
    s.width=300; s.height=40; s.gap=4;
    assert(rmgui_toast_enqueue(&s,1,"Information",NULL,RMGUI_TOAST_INFO,100)==0);
    assert(rmgui_toast_enqueue(&s,2,"Saved","Undo",RMGUI_TOAST_SUCCESS,200)==0);
    assert(rmgui_toast_enqueue(&s,3,"Warning",NULL,RMGUI_TOAST_WARNING,50)==0);
    assert(rmgui_toast_enqueue(&s,4,"Failed",NULL,RMGUI_TOAST_ERROR,0)==0);
    before=s;
    assert(rmgui_toast_enqueue(&s,5,"Full",NULL,RMGUI_TOAST_ERROR,1)==-1);
    assert(memcmp(&s,&before,sizeof s)==0);
    rmgui_rect_t viewport={0,0,320,240}, rect;
    assert(rmgui_toast_arrange(&s,viewport)==0);
    assert(rmgui_toast_step(&s,90)==1);
    assert(items[0].remaining_ms==10 && items[1].remaining_ms==110 && items[2].remaining_ms==50);
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_POINTER_MOVE,.u.pointer={.x=25,.y=5}};
    rmgui_input_result_t result=rmgui_toast_input(&s,SIZE_MAX,&in);
    assert(!result.consumed && items[0].hovered);
    assert(rmgui_toast_step(&s,10)==1 && items[0].remaining_ms==10);
    in.kind=RMGUI_INPUT_KIND_POINTER_LEAVE;
    result=rmgui_toast_input(&s,SIZE_MAX,&in);
    assert(!result.captured);
    assert(rmgui_toast_step(&s,10)==1 && s.count==3 && items[0].id==2);
    assert(items[1].remaining_ms==50);
    assert(rmgui_toast_step(&s,50)==1 && s.count==2 && items[1].id==4);
    s.reduced_motion=1;
    assert(rmgui_toast_arrange(&s,viewport)==0);
    assert(rmgui_toast_rect(&s,1,&rect)==0 && rect.y==44);
    for (int corner=RMGUI_TOAST_TOP_LEFT;corner<=RMGUI_TOAST_BOTTOM_RIGHT;++corner) {
        s.corner=(rmgui_toast_corner_t)corner;
        assert(rmgui_toast_arrange(&s,viewport)==0);
        assert(rmgui_toast_rect(&s,1,&rect)==0); hash((uint32_t)rect.x); hash((uint32_t)rect.y);
    }
    rmgui_a11y_record_t record;
    assert(rmgui_a11y_from_toast(&s,1,&record)==0 && record.live==RMGUI_A11Y_LIVE_ASSERTIVE);
    parity(&s);
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_ENTER;
    result=rmgui_toast_input(&s,0,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_ACTION && result.value==2 && s.count==2);
    in.u.key.key=RMGUI_INPUT_KEY_DELETE;
    result=rmgui_toast_input(&s,0,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CANCEL && s.count==1);
    before=s; s.height=32768;
    assert(rmgui_toast_arrange(&s,viewport)==-1); s=before;
    assert(rmgui_toast_dismiss(&s,999)==-1);
    hash((uint32_t)s.count); hash(items[0].id);
    if (argc>1 && strcmp(argv[1],"--digest")==0) printf("%08x\n",digest);
    else puts("toast: PASS");
    return 0;
}
