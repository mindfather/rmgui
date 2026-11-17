#include <rmgui/tooltip.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static uint32_t digest=UINT32_C(2166136261);
static void hash(const unsigned char *bytes, size_t n)
{ for (size_t i=0;i<n;++i) digest=(digest^bytes[i])*UINT32_C(16777619); }
static rmgui_draw_command_t commands[512];
static rmgui_draw_resource_t resources[8];
static unsigned char payload[4096];
static unsigned hook_calls;
static void rich(rmgui_target_t *target, rmgui_rect_t content, rmgui_rect_t clip, void *user)
{
    rmgui_color_t color=*(const rmgui_color_t *)user;
    ++hook_calls;
    rmgui_draw_fill_rect_to(target,rmgui_rect_intersect(content,clip),color);
}
static void timing(void)
{
    rmgui_tooltip_group_t g, before;
    rmgui_tooltip_t a={0}, b={0};
    rmgui_rect_t anchor={10,10,20,20};
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_POINTER_MOVE,.u.pointer={15,15,0,0}};
    assert(rmgui_tooltip_group_init(&g,100,40,200)==0);
    before=g;
    assert(rmgui_tooltip_input(&g,&a,(rmgui_rect_t){0},&in)==-1);
    assert(memcmp(&before,&g,sizeof g)==0);
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1);
    assert(!rmgui_tooltip_visible(&g,&a));
    assert(rmgui_tooltip_step(&g,99)==1 && !g.visible);
    assert(rmgui_tooltip_step(&g,1)==1 && rmgui_tooltip_visible(&g,&a));
    assert(rmgui_tooltip_step(&g,1000)==0);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    (void)rmgui_tooltip_input(&g,&a,anchor,&in);
    in.kind=RMGUI_INPUT_KIND_POINTER_LEAVE;
    (void)rmgui_tooltip_input(&g,&a,anchor,&in);
    assert(!g.hiding && g.visible); /* focus retains it */
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1 && g.hiding);
    assert(rmgui_tooltip_step(&g,39)==1 && g.visible);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1 && !g.hiding);
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1);
    assert(rmgui_tooltip_step(&g,50)==1 && !g.visible && g.warm_remaining_ms==190);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    assert(rmgui_tooltip_input(&g,&b,anchor,&in)==1 && g.visible);
    assert(!rmgui_tooltip_visible(&g,&a) && rmgui_tooltip_visible(&g,&b));
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_ESCAPE;
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1 && !g.active && b.blocked);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    (void)rmgui_tooltip_input(&g,&b,anchor,&in);
    assert(!g.active); /* no reopen while trigger stays */
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    (void)rmgui_tooltip_input(&g,&b,anchor,&in);
    assert(!b.blocked);
    assert(rmgui_tooltip_step(&g,UINT32_MAX)==1 && !g.warm_remaining_ms);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    assert(rmgui_tooltip_input(&g,&a,anchor,&in)==1 && !g.visible);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    assert(rmgui_tooltip_input(&g,&b,anchor,&in)==1 && g.active==&b && !g.visible);
    in.kind=RMGUI_INPUT_KIND_POINTER_PRESS;
    assert(rmgui_tooltip_input(&g,&b,anchor,&in)==1 && !g.active);
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    (void)rmgui_tooltip_input(&g,&b,anchor,&in);
    assert(rmgui_tooltip_group_init(&g,0,0,0)==0);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    (void)rmgui_tooltip_input(&g,&b,anchor,&in); assert(g.visible);
    in.kind=RMGUI_INPUT_KIND_WHEEL;
    assert(rmgui_tooltip_input(&g,&b,anchor,&in)==1 && !g.visible);
    assert(rmgui_tooltip_step(NULL,1)==-1 && rmgui_tooltip_step(&g,0)==0);
}
static void partition(void)
{
    rmgui_tooltip_group_t a,b;
    rmgui_tooltip_t sa={0},sb={0};
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_FOCUS_IN};
    rmgui_rect_t box={0,0,20,20};
    assert(rmgui_tooltip_group_init(&a,50,25,100)==0);
    assert(rmgui_tooltip_group_init(&b,50,25,100)==0);
    (void)rmgui_tooltip_input(&a,&sa,box,&in); (void)rmgui_tooltip_input(&b,&sb,box,&in);
    (void)rmgui_tooltip_step(&a,80);
    for (unsigned i=0;i<80;++i) (void)rmgui_tooltip_step(&b,1);
    assert(a.visible==b.visible && a.remaining_ms==b.remaining_ms);
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    (void)rmgui_tooltip_input(&a,&sa,box,&in); (void)rmgui_tooltip_input(&b,&sb,box,&in);
    (void)rmgui_tooltip_step(&a,80);
    for (unsigned i=0;i<80;++i) (void)rmgui_tooltip_step(&b,1);
    assert(a.visible==b.visible && a.warm_remaining_ms==b.warm_remaining_ms);
}
static void geometry_and_paint(void)
{
    const rmgui_rect_t bounds={0,0,96,80}, anchor={40,35,12,10}, clip={3,2,89,75};
    rmgui_style_ext_class_t classes[1];
    rmgui_style_ext_slot_t slots[3];
    rmgui_style_ext_t registry;
    const rmgui_style_ext_property_t descriptors[]={
        {.name="background",.kind=RMGUI_STYLE_EXT_COLOR},
        {.name="border",.kind=RMGUI_STYLE_EXT_COLOR},
        {.name="border-width",.kind=RMGUI_STYLE_EXT_LENGTH,.min=0,.max=8}};
    const rmgui_style_ext_value_t defaults[]={
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={40,60,80,171}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={210,180,60,230}},
        {.kind=RMGUI_STYLE_EXT_LENGTH,.integer=2}};
    rmgui_style_ext_resolved_property_t props[3];
    rmgui_style_ext_resolved_t style={.properties=props,.capacity=3};
    size_t id;
    rmgui_color_t color={170,40,90,190};
    rmgui_tooltip_placement_t p={0}, before;
    assert(rmgui_style_ext_init(&registry,classes,1,slots,3)==0);
    assert(rmgui_style_ext_register(&registry,"tooltip",descriptors,defaults,3,&id)==0);
    assert(rmgui_style_resolve_class(rmgui_style_builtin(),&registry,id,0,14,100,&style)==0);
    for (int side=0;side<4;++side) {
        unsigned char cpu[96*80*4], recorded[sizeof cpu];
        rmgui_fb_t a={96,80,cpu}, b={96,80,recorded};
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=512,
            .resources=resources,.resource_capacity=8,.payload=payload,.payload_capacity=sizeof payload};
        rmgui_target_t target=rmgui_target_record(&stream,96,80);
        assert(rmgui_tooltip_place(anchor,bounds,(rmgui_size_t){24,16},
            (rmgui_tooltip_side_t)side,2,4,3,&p)==0);
        assert(p.side==(rmgui_tooltip_side_t)side && p.content.w==18 && p.content.h==10);
        memset(cpu,23,sizeof cpu); memcpy(recorded,cpu,sizeof cpu);
        hook_calls=0;
        rmgui_tooltip_paint(&a,&style,&p,clip,rich,&color);
        rmgui_tooltip_paint_to(&target,&style,&p,clip,rich,&color);
        assert(hook_calls==2 && stream.status==RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
        assert(memcmp(cpu,recorded,sizeof cpu)==0); hash(cpu,sizeof cpu);
        rmgui_target_discard(&stream);
        stream.command_capacity=0;
        target=rmgui_target_record(&stream,96,80);
        rmgui_tooltip_paint_to(&target,&style,&p,clip,rich,&color);
        assert(stream.status==RMGUI_TARGET_CAPACITY);
        assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_CAPACITY);
        assert(memcmp(cpu,recorded,sizeof cpu)==0);
        rmgui_target_discard(&stream);
    }
    assert(rmgui_tooltip_place((rmgui_rect_t){1,1,3,3},bounds,
        (rmgui_size_t){40,20},RMGUI_TOOLTIP_TOP,2,5,3,&p)==0);
    assert(p.side==RMGUI_TOOLTIP_BOTTOM && p.rect.x==0);
    assert(rmgui_tooltip_place(anchor,bounds,(rmgui_size_t){INT_MAX,INT_MAX},
        RMGUI_TOOLTIP_RIGHT,INT_MAX,INT_MAX,INT_MAX,&p)==0);
    assert(p.rect.w==bounds.w && p.rect.h==bounds.h && p.content.w==0 && p.arrow.w==0);
    before=p;
    assert(rmgui_tooltip_place(anchor,bounds,(rmgui_size_t){0,1},RMGUI_TOOLTIP_TOP,0,0,0,&p)==-1);
    assert(memcmp(&before,&p,sizeof p)==0);
    assert(rmgui_tooltip_place((rmgui_rect_t){INT_MAX,0,1,1},bounds,
        (rmgui_size_t){1,1},RMGUI_TOOLTIP_TOP,0,0,0,&p)==-1);
    assert(memcmp(&before,&p,sizeof p)==0);
    {
        unsigned char bytes[16]={0}; rmgui_fb_t fb={2,2,bytes};
        rmgui_style_ext_resolved_t missing={0};
        hook_calls=0; rmgui_tooltip_paint(&fb,&missing,&p,bounds,rich,&color);
        assert(!hook_calls); for (size_t i=0;i<sizeof bytes;++i) assert(!bytes[i]);
    }
}
int main(int argc, char **argv)
{
    timing(); partition(); geometry_and_paint();
    if (argc>1 && strcmp(argv[1],"--digest")==0) printf("digest=%08x\n",(unsigned)digest);
    else puts("tooltip: PASS");
    return 0;
}
