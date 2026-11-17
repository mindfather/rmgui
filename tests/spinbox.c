#include <rmgui/spinbox.h>
#include <rmgui/target_font.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t digest=UINT32_C(2166136261);
static rmgui_draw_command_t commands[2048];
static rmgui_draw_resource_t resources[128];
static unsigned char payload[131072];
static unsigned char cpu[160*64*4], replay[sizeof cpu];
static rmgui_style_ext_resolved_property_t properties[5];
static rmgui_style_ext_resolved_t extension={.properties=properties,.capacity=5};
static const rmgui_spinbox_config_t config={.minimum=-100000,.maximum=100000,
    .step=5,.page_step=100,.repeat_delay_ms=100,.repeat_interval_ms=60,
    .accelerate_ms=400,.fast_interval_ms=15,.decimals=2};
static void hash(const unsigned char *bytes, size_t n)
{ for (size_t i=0;i<n;++i) digest=(digest^bytes[i])*UINT32_C(16777619); }
static void styles(void)
{
    rmgui_style_ext_class_t classes[1]; rmgui_style_ext_slot_t slots[5];
    rmgui_style_ext_t registry; size_t id;
    const rmgui_style_ext_property_t descriptors[]={
        {.name="button-width",.kind=RMGUI_STYLE_EXT_LENGTH,.min=0,.max=80},
        {.name="suffix-width",.kind=RMGUI_STYLE_EXT_LENGTH,.min=0,.max=80},
        {.name="background",.kind=RMGUI_STYLE_EXT_COLOR},
        {.name="border",.kind=RMGUI_STYLE_EXT_COLOR},
        {.name="text",.kind=RMGUI_STYLE_EXT_COLOR}};
    const rmgui_style_ext_value_t defaults[]={
        {.kind=RMGUI_STYLE_EXT_LENGTH,.integer=20},
        {.kind=RMGUI_STYLE_EXT_LENGTH,.integer=24},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={70,100,120,180}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={190,160,70,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={240,230,220,255}}};
    assert(rmgui_style_ext_init(&registry,classes,1,slots,5)==0);
    assert(rmgui_style_ext_register(&registry,"spinbox",descriptors,defaults,5,&id)==0);
    assert(rmgui_style_resolve_class(rmgui_style_builtin(),&registry,id,0,14,100,&extension)==0);
}
static void numeric(void)
{
    rmgui_spinbox_t s={0}, before;
    char text[64], snapshot[64];
    rmgui_spinbox_config_t c=config;
    rmgui_a11y_record_t record={0}, saved;
    memset(text,42,sizeof text); before=s; memcpy(snapshot,text,sizeof text);
    assert(rmgui_spinbox_init(&s,text,2,&c,0)==-1);
    assert(memcmp(&before,&s,sizeof s)==0 && memcmp(text,snapshot,sizeof text)==0);
    c.decimals=10;
    assert(rmgui_spinbox_init(&s,text,63,&c,0)==-1);
    c=config; c.step=0;
    assert(rmgui_spinbox_init(&s,text,63,&c,0)==-1);
    c=config;
    assert(rmgui_spinbox_init(&s,text,63,&c,1234)==0 && strcmp(text,"12.34")==0);
    assert(rmgui_field_adopt(&s.field,"-0.5",4)==0);
    assert(rmgui_spinbox_commit(&s)==0 && s.value==-50 && strcmp(text,"-0.50")==0);
    assert(rmgui_field_adopt(&s.field,"1",1)==0);
    assert(rmgui_spinbox_commit(&s)==0 && s.value==100 && strcmp(text,"1.00")==0);
    {
        const char *bad[]={"","-","+1"," 1","1 ",".5","1.","1.234","1e2","1000.01","-1000.01","2147483648","99999999999999999999999999999"};
        for (size_t i=0;i<sizeof bad/sizeof bad[0];++i) {
            assert(rmgui_field_adopt(&s.field,bad[i],strlen(bad[i]))==0);
            before=s; memcpy(snapshot,text,sizeof text);
            assert(rmgui_spinbox_commit(&s)==-1);
            assert(memcmp(&before,&s,sizeof s)==0 && memcmp(text,snapshot,sizeof text)==0);
            assert(rmgui_spinbox_a11y(&s,"mass",&record)==0 && (record.states&RMGUI_A11Y_STATE_INVALID));
            assert(rmgui_spinbox_revert(&s)==0 && strcmp(text,"1.00")==0);
        }
    }
    before=s; memcpy(snapshot,text,sizeof text);
    assert(rmgui_spinbox_set(&s,100001)==-1);
    assert(memcmp(&before,&s,sizeof s)==0 && memcmp(text,snapshot,sizeof text)==0);
    assert(rmgui_spinbox_a11y(&s,"mass",&record)==0);
    assert(record.role==RMGUI_A11Y_ROLE_SPINBUTTON && record.value==100 &&
        record.minimum==-100000 && record.maximum==100000 && record.step==5 && record.has_numeric);
    assert(rmgui_spinbox_action(&s,1,0)==0 && s.value==105);
    assert(rmgui_spinbox_action(&s,-1,0)==0 && s.value==100);
    assert(rmgui_spinbox_action(&s,0,-10)==0 && s.value==-10);
    s.field.states|=RMGUI_STYLE_STATE_DISABLED; before=s; memcpy(snapshot,text,sizeof text);
    assert(rmgui_spinbox_action(&s,1,0)==-1 && rmgui_spinbox_action(&s,0,0)==-1);
    assert(memcmp(&before,&s,sizeof s)==0 && memcmp(text,snapshot,sizeof text)==0);
    saved=record;
    assert(rmgui_spinbox_a11y(NULL,"bad",&record)==-1 && memcmp(&saved,&record,sizeof record)==0);
    c.minimum=INT32_MIN; c.maximum=INT32_MAX; c.decimals=9;
    assert(rmgui_spinbox_init(&s,text,63,&c,INT32_MIN)==0 && strcmp(text,"-2.147483648")==0);
    assert(rmgui_spinbox_commit(&s)==0 && s.value==INT32_MIN);
    assert(rmgui_spinbox_set(&s,INT32_MAX)==0 && strcmp(text,"2.147483647")==0);
    assert(rmgui_spinbox_commit(&s)==0 && s.value==INT32_MAX);
    c.decimals=0;
    assert(rmgui_spinbox_init(&s,text,63,&c,INT32_MIN)==0 && strcmp(text,"-2147483648")==0);
    assert(rmgui_spinbox_commit(&s)==0);
    c.minimum=c.maximum=7;
    assert(rmgui_spinbox_init(&s,text,63,&c,7)==0);
    assert(rmgui_spinbox_action(&s,1,0)==0 && s.value==7);
}
static void arrange(rmgui_spinbox_t *s, rmgui_field_layout_t *layout,
    rmgui_font_t *font, const rmgui_style_resolved_t *style, rmgui_rect_t box)
{
    rmgui_field_metrics_t metrics={.font=font,.font_px=14,
        .line_height=rmgui_font_line_height(14),.min_rows=1,.scale_percent=100};
    assert(rmgui_spinbox_layout(s,style,&extension,&metrics,box,layout)==0);
}
static void editing(rmgui_font_t *font, const rmgui_style_resolved_t *style)
{
    rmgui_spinbox_t s; char text[64]; rmgui_field_layout_t layout={0};
    rmgui_rect_t box={3,4,150,48};
    rmgui_spinbox_geometry_t g, saved;
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_FOCUS_IN};
    rmgui_input_result_t result;
    assert(rmgui_spinbox_init(&s,text,63,&config,0)==0);
    arrange(&s,&layout,font,style,box);
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.consumed && (s.field.states&RMGUI_STYLE_STATE_FOCUSED));
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_UP;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CHANGE && s.value==5);
    in.u.key.key=RMGUI_INPUT_KEY_PAGE_DOWN;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.consumed && s.value==-95);
    arrange(&s,&layout,font,style,box);
    rmgui_field_select_all(&s.field);
    in.kind=RMGUI_INPUT_KIND_TEXT; in.u.text.utf8="12.5"; in.u.text.length=4;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CHANGE && s.value==-95 && strcmp(text,"12.5")==0);
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_ENTER;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_SUBMIT && s.value==1250 && strcmp(text,"12.50")==0);
    arrange(&s,&layout,font,style,box);
    rmgui_field_select_all(&s.field);
    in.kind=RMGUI_INPUT_KIND_TEXT; in.u.text.utf8="oops"; in.u.text.length=4;
    (void)rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_ENTER;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CANCEL && s.value==1250 && strcmp(text,"12.50")==0);
    assert(rmgui_field_adopt(&s.field,"8.25",4)==0);
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CHANGE && s.value==825);
    assert(rmgui_field_adopt(&s.field,"bad",3)==0);
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CANCEL && s.value==825 && strcmp(text,"8.25")==0);
    assert(rmgui_field_adopt(&s.field,"99",2)==0);
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_ESCAPE;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CANCEL && strcmp(text,"8.25")==0);
    in.kind=RMGUI_INPUT_KIND_WHEEL; in.u.wheel.x=10; in.u.wheel.y=10; in.u.wheel.notches_y=INT_MIN;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CHANGE && s.value==config.maximum);
    in.u.wheel.notches_y=-1;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.consumed && result.kind!=RMGUI_INPUT_RESULT_CHANGE && s.value==config.maximum);
    assert(rmgui_spinbox_geometry(box,&extension,&g)==0 && g.field.w==106 && g.increment.h==24);
    saved=g;
    assert(rmgui_spinbox_geometry((rmgui_rect_t){INT_MAX,0,1,1},&extension,&g)==-1);
    assert(memcmp(&saved,&g,sizeof g)==0);
    assert(rmgui_spinbox_geometry((rmgui_rect_t){0,0,2,1},&extension,&g)==0);
    assert(g.field.w==0 && g.suffix.w==0 && g.decrement.h==1);
    assert(rmgui_spinbox_geometry(box,&extension,&g)==0);
    in.kind=RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.x=g.decrement.x+2; in.u.pointer.y=g.decrement.y+2;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.captured && s.hold==-1 && s.value==config.maximum-5);
    in.kind=RMGUI_INPUT_KIND_POINTER_RELEASE;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(!result.captured && !s.hold);
    s.field.states|=RMGUI_STYLE_STATE_DISABLED;
    in.kind=RMGUI_INPUT_KIND_POINTER_PRESS;
    result=rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_REFUSED && !result.captured);
    in.kind=RMGUI_INPUT_KIND_KEY; in.u.key.key=RMGUI_INPUT_KEY_DOWN;
    (void)rmgui_spinbox_input(&s,&layout,box,&extension,&in);
    assert(s.value==config.maximum-5);
}
static void repeat(rmgui_font_t *font, const rmgui_style_resolved_t *style)
{
    rmgui_spinbox_t a,b; char ta[64],tb[64];
    rmgui_field_layout_t la={0},lb={0}; rmgui_rect_t box={0,0,150,48};
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_POINTER_PRESS,.u.pointer={145,2,0,1}};
    assert(rmgui_spinbox_init(&a,ta,63,&config,0)==0);
    assert(rmgui_spinbox_init(&b,tb,63,&config,0)==0);
    arrange(&a,&la,font,style,box); arrange(&b,&lb,font,style,box);
    assert(rmgui_spinbox_input(&a,&la,box,&extension,&in).captured);
    assert(rmgui_spinbox_input(&b,&lb,box,&extension,&in).captured);
    assert(rmgui_spinbox_step(&a,2000)==1);
    for (unsigned i=0;i<2000;++i) (void)rmgui_spinbox_step(&b,1);
    assert(a.value==b.value && strcmp(ta,tb)==0 && a.held_ms==b.held_ms && a.next_repeat_ms==b.next_repeat_ms);
    assert(a.value>500 && rmgui_spinbox_step(&a,0)==0);
    in.kind=RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x=-1;
    assert(!rmgui_spinbox_input(&a,&la,box,&extension,&in).captured && !a.hold);
    assert(rmgui_spinbox_step(&a,UINT32_MAX)==0);
    b.field.states|=RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_spinbox_step(&b,UINT32_MAX)==0 && !b.hold);
}
static void painting(rmgui_font_t *font, const rmgui_style_resolved_t *style)
{
    rmgui_spinbox_t s; char text[64]; rmgui_field_layout_t layout={0};
    const rmgui_rect_t box={3,4,150,48},clip={6,7,146,43};
    const char glyphs[]="0123456789.-kg";
    rmgui_fb_t a={160,64,cpu},b={160,64,replay};
    rmgui_draw_stream_t stream={.commands=commands,.command_capacity=2048,
        .resources=resources,.resource_capacity=128,.payload=payload,.payload_capacity=sizeof payload};
    rmgui_target_t target=rmgui_target_record(&stream,160,64);
    assert(rmgui_spinbox_init(&s,text,63,&config,1250)==0); s.suffix="kg";
    arrange(&s,&layout,font,style,box);
    memset(cpu,23,sizeof cpu); memcpy(replay,cpu,sizeof cpu);
    assert(rmgui_font_prepare_to(font,&target,glyphs,strlen(glyphs),14)==0);
    rmgui_spinbox_paint(&a,font,style,&extension,box,clip,&s,&layout,RMGUI_FIELD_CARET_SHOWN);
    rmgui_spinbox_paint_to(&target,font,style,&extension,box,clip,&s,&layout,RMGUI_FIELD_CARET_SHOWN);
    assert(stream.status==RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
    assert(memcmp(cpu,replay,sizeof cpu)==0); hash(cpu,sizeof cpu);
    rmgui_target_discard(&stream);
    /* RECORD without prepared text refuses atomically, not a fake painter. */
    target=rmgui_target_record(&stream,160,64);
    rmgui_spinbox_paint_to(&target,font,style,&extension,box,clip,&s,&layout,RMGUI_FIELD_CARET_SHOWN);
    assert(stream.status==RMGUI_TARGET_REFUSED);
    assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_REFUSED);
    assert(memcmp(cpu,replay,sizeof cpu)==0);
    rmgui_target_discard(&stream);
}
int main(int argc, char **argv)
{
    int digest_mode=argc>1 && strcmp(argv[1],"--digest")==0;
    const char *path=argc>1+digest_mode?argv[1+digest_mode]:NULL;
    FILE *file; long length; unsigned char *data;
    rmgui_font_t font; rmgui_style_resolved_t style;
    if (!path || !(file=fopen(path,"rb"))) return 1;
    assert(fseek(file,0,SEEK_END)==0 && (length=ftell(file))>0);
    assert(fseek(file,0,SEEK_SET)==0);
    data=malloc((size_t)length); assert(data && fread(data,1,(size_t)length,file)==(size_t)length);
    assert(fclose(file)==0 && rmgui_font_init(&font,data,(size_t)length)==0);
    assert(rmgui_style_resolve(rmgui_style_builtin(),RMGUI_STYLE_CLASS_TEXT_FIELD,0,14,100,&style)==0);
    styles(); numeric(); editing(&font,&style); repeat(&font,&style); painting(&font,&style);
    if (digest_mode) printf("digest=%08x\n",(unsigned)digest); else puts("spinbox: PASS");
    rmgui_font_fini(&font); free(data); return 0;
}
